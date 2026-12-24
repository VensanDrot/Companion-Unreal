#pragma once
#include "DesktopTravel.h"
#include "DesktopRecovery.h"
#include "Components/PoseableMeshComponent.h"

struct FDesktopMotion {
    using FBank=FDesktopMotionBank;
    using FTake=FBank::FTake;
    static constexpr int Count=FBank::Count;
    const FBank& Bank=FBank::Get();
    struct FBinding {
        int Bone=-1, Parent=-1, Ancestor=-1;
        FVector ToeOffset=FVector::ZeroVector;
        FQuat Align=FQuat::Identity, Residual=FQuat::Identity;
    };
    FBinding Map[Count];
    FDesktopPhrase Phrase;
    FDesktopRecovery Recovery;
    FQuat LastSample[Count];
    double LastHeight=0, FlightHeight=0;
    bool HasSample=false;
    double Tail=0,ReleaseAt=-1,ReleaseLength=0,ExitWeight=0,ExitWhole=0;
    FQuat ExitPose[Count];
    FQuat Yaw=FQuat::Identity;
    int Mapped=0, Active=-1, Pending=-1;
    int AutoPlays=0, Previews=0;
    int Heard=0, Spoken=0;
    bool Direct=false, Greeting=false;
    double ManualUntil=0;
    int SpeechClip(int Idea,bool Sitting) const {
        static const TCHAR* Groups[]={TEXT(""),TEXT("Gestures"),TEXT("Attention"),TEXT("Conversation"),
            TEXT("Conversation"),TEXT("Gestures"),TEXT("Gestures"),TEXT("Gestures"),TEXT("Gestures"),TEXT("Gestures")};
        static const TCHAR* Names[]={TEXT(""),TEXT("Head Nod Yes"),TEXT("Two-hand wave"),TEXT("Laugh"),
            TEXT("One-hand question"),TEXT("Thoughtful Head Shake"),TEXT("Acknowledging"),TEXT("Shaking Head No"),
            TEXT("Happy Hand Gesture"),TEXT("Relieved Sigh")};
        if(Idea<=0 || Idea>=int(UE_ARRAY_COUNT(Names))) return -1;
        if(Sitting) {
            if(Idea==2) return Bank.Find(TEXT("Seated"),TEXT("Beckon"));
            if(Idea==3) return Bank.Find(TEXT("Seated"),TEXT("Laugh"));
            if(Idea==4) return Bank.Find(TEXT("Seated"),TEXT("Conversation"));
            if(Idea==7) return Bank.Find(TEXT("Seated"),TEXT("Disbelief"));
            if(Idea==8) return Bank.Find(TEXT("Seated"),TEXT("Thumbs up"));
        }
        return Bank.Find(Groups[Idea],Names[Idea]);
    }
    TArray<int> Recent;
    double Next=3.6, Started=0, Span=0, Tempo=1, Weight=0, Whole=0, Grin=0;
    double PrevWave=0, ReadyAt=0, QuietUntil=0, Lead=0;
    bool StandFirst=false;
    bool Seated=false, WasSeated=false, Bound=false, Fading=false;
    TArray<FQuat> LastOutput;
    double Peak=0,PeakTime=0;
    int PeakJoint=-1;
    const bool Lab=FParse::Param(FCommandLine::Get(),TEXT("LibrarySmoke"));

    void BindModel(const FReferenceSkeleton& Ref,const TArray<FTransform>& Bind,double BindYaw,FDesktopWindow& W) {
        Bound=true;
        if(Lab) Next=1.;
        Yaw=FRotator(0,BindYaw,0).Quaternion();
        TArray<int> Lookup;
        Lookup.Init(-1,Bind.Num());
        for(int I=0;I<Count;++I) {
            auto& M=Map[I];
            M.Bone=Ref.FindBoneIndex(FName(*(FString(TEXT("J_Bip_"))+Bank.Joint[I])));
            if(M.Bone<0) continue;
            ++Mapped;
            M.Parent=Ref.GetParentIndex(M.Bone);
            Lookup[M.Bone]=I;
        }
        for(auto& M:Map) {
            for(int P=M.Parent;P>=0;P=Ref.GetParentIndex(P))
                if(Lookup[P]>=0) { M.Ancestor=Lookup[P]; break; }
        }
        // Keep the avatar's proportions. Rotate A-pose limbs to the source
        // rest axes and align each palm from its own row of knuckles.
        for(int S:{6,29}) {
            auto Axis=[&](int A,int B,bool Source) -> FVector {
                if(Source) return Yaw.RotateVector(Bank.Rest[S+B]-Bank.Rest[S+A]);
                int U=Map[S+A].Bone,V=Map[S+B].Bone;
                if(U<0 || V<0) return FVector::ZeroVector;
                return Bind[V].GetLocation()-Bind[U].GetLocation();
            };
            for(int K:{1,2,4,5,6}) {
                FVector A=Axis(K,K+1,false),B=Axis(K,K+1,true);
                if(A.Normalize() && B.Normalize() && (A|B)>.4)
                    Map[S+K].Align=FQuat::FindBetweenNormals(A,B);
            }
            // Toe joints are optional in VRM. Reconstruct a contact point
            // in the ankle's bind frame, scaled by this character's shin.
            auto& Foot=Map[S+6];
            if(Foot.Bone>=0 && Map[S+7].Bone<0) {
                const double Scale=Axis(5,6,false).Size()/FMath::Max(.01,Axis(5,6,true).Size());
                Foot.ToeOffset=Bind[Foot.Bone].GetRotation().UnrotateVector(Axis(6,7,true)*Scale);
            }
            FVector A=Axis(3,14,false),B=Axis(20,11,false);
            FQuat Palm=Map[S+2].Align;
            if(A.Normalize() && B.Normalize() && FMath::Abs(A|B)<.9) {
                auto Target=FRotationMatrix::MakeFromXY(A,B).ToQuat();
                auto Source=FRotationMatrix::MakeFromXY(Axis(3,14,true),Axis(20,11,true)).ToQuat();
                FQuat Q=(Source*Target.Inverse()).GetNormalized();
                if(Q.AngularDistance(Palm)<1.7) Palm=Q;
            }
            Map[S+3].Align=Palm;
            for(int K=8;K<23;++K) Map[S+K].Align=Palm;
        }
        W.MotionNames.Reset(); W.MotionGroups.Reset();
        if(Map[0].Bone>=0) for(const auto& C:Bank.Takes) {
            W.MotionNames.Add(C.Title);
            W.MotionGroups.Add(C.Group);
        }
        UE_LOG(LogTemp,Display,TEXT("MIXAMO mapped=%d/%d yaw=%.1f menu=%d"),Mapped,Count,BindYaw,W.MotionNames.Num());
    }
    // Contextual shuffle with a recent-history penalty. Reserve stunts,
    // combat, travel and object takes for direct previews or state cues.
    int Choose(FTravel& T,bool Sitting,bool ForGreeting=false) const {
        int Best=-1;
        double Total=0;
        for(int I=0;I<Bank.Takes.Num();++I) {
            const auto& C=Bank.Takes[I];
            const auto& N=C.Title;
            double Score=0;
            if(Sitting) {
                if(C.In(TEXT("Seated")) && N!=TEXT("Sit down") && N!=TEXT("Stand up") &&
                   N!=TEXT("Startled chair exit") && (ForGreeting || C.FootPlay() || N==TEXT("Breathing")))
                    Score=C.FootPlay()?1.3:1.;
            } else if(C.In(TEXT("Idle"))) {
                Score=T.Mind.Still>7?2.:1.;
                if(N==TEXT("Sad") || (N==TEXT("Yawn") && T.Mind.Still<5)) continue;
            } else if(C.In(TEXT("Gestures"))) {
                if(N.Contains(TEXT("Angry")) || N.Contains(TEXT("Annoyed")) || N.Contains(TEXT("Dismissing")) ||
                   N.Contains(TEXT("Sarcastic")) || N.Contains(TEXT("Shaking Head No"))) continue;
                Score=.82;
            } else if(C.In(TEXT("Dances")) && !T.Anchor.Window) Score=.74;
            else if(C.In(TEXT("Conversation")) && ForGreeting) Score=.6;
            else if(N==TEXT("Two-hand wave")) Score=.8;
            else if(N==TEXT("Reach over ledge") && T.Anchor.Window) Score=1.;
            else if(N==TEXT("Breakdance Ready") && !T.Anchor.Window) Score=.24;
            if(ForGreeting && Score>0) {
                if(N.Contains(TEXT("wave")) || N==TEXT("Beckon")) Score=3.;
                else if(!N.Contains(TEXT("Nod")) && !N.Contains(TEXT("Happy")) &&
                        N!=TEXT("Thumbs up") && N!=TEXT("Laugh")) Score=0;
            }
            if(Score<=0) continue;
            int Last=Recent.Find(I);
            if(Last>=0) Score*=Last==Recent.Num()-1?0.:.06;
            Total+=Score;
            if(Total>0 && T.Mind.Random.FRand()*Total<Score) Best=I;
        }
        return Best;
    }
    void Start(int Id,double Now,FTravel& T,FDesktopWindow& W,bool Preview) {
        if(!Bank.Takes.IsValidIndex(Id)) return;
        const auto& C=Bank.Takes[Id];
        Greeting=false;
        Active=Id; Direct=Preview; Pending=-1; Started=Now; Seated=T.Seat>.98;
        Tempo=Preview?1.:T.Mind.Range(.95,1.04);
        // Give short takes room to enter and release without losing their
        // first and last contacts. Seat changes use the bench clock instead.
        Phrase.Build(Bank,Id);
        bool Stunt=C.In(TEXT("Breakdance")) || C.Title.Contains(TEXT("Roll"));
        bool Pivot=C.Title.Contains(TEXT("Turn")) || C.Title.Contains(TEXT("Cover"));
        Lead=Stunt?.55:C.Whole()?.41:.30;
        Tail=Pivot?.72:Stunt?.62:C.Whole()?.48:.36;
        Span=Phrase.Duration/Tempo+Lead+Tail;
        if(C.Transition()) {
            Lead=Tail=0;
            Span=C.Title==TEXT("Sit down")?1.15:.92;
            Tempo=C.Seconds/Span;
        }
        Recent.Remove(Id); Recent.Add(Id);
        if(Recent.Num()>8) Recent.RemoveAt(0);
        if(Preview) ++Previews; else ++AutoPlays;
        W.MotionBusy=true; W.MotionIndex=Id;
        T.Goal=W.X;
        Next=Now+Span+T.Mind.Range(6.,14.);
        UE_LOG(LogTemp,Display,TEXT("MIXAMO %s %s/%s duration=%.2f seated=%d"),Preview?TEXT("preview"):TEXT("auto"),*C.Group,*C.Title,Span,Seated);
    }
    void Stop(FDesktopWindow& W,double Now,bool Replace=false) {
        if(Active>=0 && Direct) {
            ManualUntil=Now+2.;
            Next=FMath::Max(Next,ManualUntil);
        }
        Greeting=false;
        if(Active>=0 && !Bank.Takes[Active].Transition() && (Weight>.001 || Whole>.001 || Fading)) {
            if(Replace && HasSample && Whole>.86)
                Recovery.Choose(Bank,LastSample,LastHeight,Now);
            ReleaseAt=Now; ExitWeight=Weight; ExitWhole=Whole;
            // Let a large turn finish and retain an outgoing leg-only cue
            // even when its upper-body weight is zero.
            double Arc=0;
            for(int I:{0,1,7,8,10,11,30,31,33,34})
                Arc=FMath::Max(Arc,FQuat::Identity.AngularDistance(Map[I].Residual));
            ReleaseLength=Recovery.Active(Now)?Recovery.Blend:FMath::Clamp(.18+.11*Arc+.13*Whole,.22,.65);
            for(int I=0;I<Count;++I) ExitPose[I]=Map[I].Residual;
        }
        Active=Pending=W.MotionIndex=-1;
        Spoken=0;
        W.MotionBusy=false;
        QuietUntil=Now+.45;
    }
    // Resolve explicit commands before autonomous travel makes its decision.
    void Before(FTravel& T,FDesktopWindow& W,double Now) {
        if(Bank.Takes.IsEmpty()) return;
        if(W.VoiceEngaged) {
            if(T.Mind.Playing) T.Mind.Stop(Now,4.);
            if(!T.Air && W.Mode==Roam) T.Goal=W.X;
            if(Active>=0 && !Direct && !Spoken) Stop(W,Now);
        }
        if(Spoken && Spoken!=W.VoiceTurn) Stop(W,Now);
        if(Active>=0 && !Direct && !Spoken &&
            !(W.Options & (Greeting?FDesktopWindow::GreetAuto:FDesktopWindow::GesturesAuto))) Stop(W,Now);
        int Cmd=W.MotionRequest;
        W.MotionRequest=0;
        if(W.Request==Wave && !W.MotionNames.IsEmpty()) {
            int Hello=T.WantSeat?Bank.Find(TEXT("Seated"),TEXT("Beckon")):Bank.Find(TEXT("Attention"),TEXT("Two-hand wave"));
            if(Hello>=0) { Cmd=FDesktopWindow::MotionBase+Hello; W.Request=0; }
        }
        if(W.Drag || W.Released || W.Request || Cmd) {
            if(!Cmd && Recovery.Active(Now)) {
                Recovery.Id=-1;
                ReleaseAt=Now; ExitWeight=Weight; ExitWhole=Whole;
                ReleaseLength=.35;
                for(int I=0;I<Count;++I) ExitPose[I]=Map[I].Residual;
            }
            Stop(W,Now,Cmd!=0);
            Next=Now+6;
            if(Cmd) {
                T.WaveTime=0;
                ManualUntil=Now+2.;
                if(Cmd==FDesktopWindow::MotionStop) {
                    T.Mind.Stop(Now,5.);
                    T.Pocket.Next=FMath::Max(T.Pocket.Next,Now+5.);
                    return;
                }
                QuietUntil=Now+.08;
                Pending=Cmd==FDesktopWindow::MotionRandom?Choose(T,T.Seat>.98):Cmd-FDesktopWindow::MotionBase;
                if(!Bank.Takes.IsValidIndex(Pending)) { Pending=-1; return; }
                if(W.Mode==Follow) W.Mode=Stay;
                StandFirst=Bank.Takes[Pending].Title==TEXT("Sit down") && (T.Seat>0 || T.WantSeat);
                if(!T.Air) T.Goal=W.X;
                T.Mind.Stop(Now,4.);
                T.Pocket.Pending=0;
                if(T.Pocket.Active()) T.Pocket.FinishEarly();
            }
        }
        if(Pending>=0 || (Active>=0 && Direct) || Now<ManualUntil) {
            T.Mind.Next=FMath::Max(T.Mind.Next,Now+.4);
            T.Pocket.Next=FMath::Max(T.Pocket.Next,Now+.4);
        }
        if(Recovery.Active(Now)) return;
        if(Pending>=0 && !T.Air && !T.Climb.Active && !T.Pocket.Active() && T.Recover<=0 && !W.Drag) {
            const auto& C=Bank.Takes[Pending];
            if(StandFirst && T.Seat<=0 && T.ChairProgress<=0 && !T.WantSeat) StandFirst=false;
            if(StandFirst) {
                if(T.WantSeat) W.Request=Stand;
            } else if(C.Sitting() && !T.WantSeat) W.Request=Chair;
            else if(C.Transition() && C.Title!=TEXT("Sit down") && T.Seat>=.999 && Now>=QuietUntil) {
                Start(Pending,Now,T,W,true);
                W.Request=Stand;
            }
            else if(!C.Sitting() && T.WantSeat) W.Request=Stand;
            else if(C.Whole() && T.Anchor.Window) W.Request=Down;
        }
        W.MotionBusy=Pending>=0 || Active>=0 || (W.VoiceEngaged && W.Mode!=Follow);
    }
    void Update(FTravel& T,FDesktopWindow& W,double Now,double Speed,bool Smoke) {
        if(Recovery.Active(Now)) return;
        const bool OnSeat=T.Seat>=.999;
        const bool Settled=OnSeat || (T.Seat<=0 && !T.WantSeat && T.ChairProgress<=0);
        bool Clear=!W.Drag && !T.Air && !T.Climb.Active && !T.Pocket.Active() && !W.PocketItem &&
                   T.Hold<.04 && T.Landing<=0 && T.Recover<=0 && !T.Chasing && Settled;
        if(Pending>=0 && !StandFirst && Bank.Takes[Pending].Title==TEXT("Sit down") && T.WantSeat && T.SeatTime>0 && T.Seat<.999)
            Start(Pending,Now,T,W,true);
        if(Active>=0) {
            bool Interrupted=Bank.Takes[Active].Transition()?T.Air || W.Drag:!Clear || OnSeat!=Seated;
            if(Interrupted || Now-Started>=Span) Stop(W,Now);
        }
        if(OnSeat && !WasSeated) ReadyAt=Now+.38;
        WasSeated=OnSeat;
        bool Invite=T.WaveTime>PrevWave;
        PrevWave=T.WaveTime;
        if(!W.VoiceTurn) Heard=0;
        if(!Clear || Active>=0 || Speed>18 || T.Walk>0) return;
        if(W.VoiceEngaged && Pending<0) {
            if(W.VoiceTurn && Heard!=W.VoiceTurn) {
                Heard=W.VoiceTurn;
                int Id=SpeechClip(W.VoiceGesture,OnSeat);
                if(Id>=0) {
                    Start(Id,Now,T,W,false);
                    Spoken=Heard;
                    UE_LOG(LogTemp,Display,TEXT("VOICE gesture=%s"),*Bank.Takes[Id].Title);
                }
            }
            return;
        }
        if(Pending>=0) {
            const auto& C=Bank.Takes[Pending];
            if(!C.Transition() && Now>=QuietUntil && C.Sitting()==OnSeat && !(C.Whole() && T.Anchor.Window))
                Start(Pending,Now,T,W,true);
        } else if(Invite) {
            int Id=T.Mind.InviteTime>0?Choose(T,OnSeat,true):Bank.Find(OnSeat?TEXT("Seated"):TEXT("Attention"),OnSeat?TEXT("Beckon"):TEXT("Two-hand wave"));
            Start(Id,Now,T,W,false);
            Greeting=Active>=0;
        } else if((!Smoke || Lab) && (W.Options&FDesktopWindow::GesturesAuto) && W.Mode==Roam && Now>=QuietUntil && Now>=Next && Now>=ReadyAt &&
                  !W.MenuResult.IsValid() && !W.PickerResult.IsValid() && T.WaveTime<=0)
            Start(Choose(T,OnSeat),Now,T,W,false);
    }

    // The native solver owns travel, bench contact and the world trajectory.
    // Secondary samples follow the actual activity clock, including reversal.
    struct FLayer {
        int Id=-1;
        double Phase=0, Spine=0, Arms=0, Legs=0, Pelvis=0, Fingers=0;
    };
    FLayer Cue(const FTravel& T,double Now) const {
        auto& P=T.Pocket;
        auto& L=T.Climb;
        if(L.Blend>0) return {Bank.Find(TEXT("Traversal"),TEXT("Ladder - climb")),
            FMath::Fmod(L.Phase*.5,1.),L.Blend*.38,L.Blend*.23};
        if(T.Air || T.Hold>.05 || T.Recover>0) return {};
        if(T.Seat>0 && T.Seat<1) {
            double W=FMath::Sin(PI*T.Seat);
            return {Bank.Find(TEXT("Seated"),T.SeatTime>0?TEXT("Sit down"):TEXT("Stand up")),
                T.SeatTime>0?T.Seat:1.-T.Seat,.45*W,.64*W};
        }
        if(T.ChairProgress>0 && T.ChairProgress<1) {
            double X=T.ChairProgress;
            bool Cast=X<.48;
            double W=FMath::Sin(PI*(Cast?X/.48:(X-.48)/.52));
            return {Cast?Bank.Find(TEXT("Magic"),TEXT("Standing 1H Cast Spell 01")):
                Bank.Find(TEXT("Props"),TEXT("Pull chair - start")),Cast?X/.48:(X-.48)/.52,.27*W,.34*W};
        }
        if(P.Active()) {
            if(P.Gun>.01) return {Bank.Find(TEXT("Projector"),TEXT("Pistol Idle")),P.EdgeTime()*.3,
                P.Gun*.12,P.Gun*.18};
            if(P.Use>.01 && (P.Item==FPocketActivity::Phone || P.Item==FPocketActivity::Coffee))
                return {Bank.Find(TEXT("Props"),P.Item==FPocketActivity::Phone?TEXT("Standing text"):TEXT("Seated drink")),
                    .38+.25*P.T()/FMath::Max(P.Duration,.1),P.Use*.14,P.Use*.19};
            return {};
        }
        if(T.Reach.Tracking) return {Bank.Find(TEXT("Attention"),TEXT("Reach for cursor")),
            .45,.13,0};
        if(T.Walk>0 && !T.Chasing) return {Bank.Find(TEXT("Gait"),TEXT("Walking")),FMath::Fmod(Now,1.),.1,0};
        return {};
    }
    double Lift=0;
    void Apply(FTravel& T,FDesktopWindow& W,UPoseableMeshComponent* Body,const TArray<FTransform>& Bind,
               TArray<FTransform>& Pose,double BindYaw,double Now,double Dt,double Speed,bool Smoke) {
        if(Bank.Takes.IsEmpty()) return;
        auto& Local=Body->BoneSpaceTransforms;
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        if(!Bound) {
            BindModel(Ref,Bind,BindYaw,W);
            if(Lab) T.Goal=W.X;
        }
        if(Map[0].Bone<0) return;
        Update(T,W,Now,Speed,Smoke);
        FLayer Layer;
        double Alpha=0,Smile=0,Full=0;
        if(Active>=0) {
            const auto& C=Bank.Takes[Active];
            const double Elapsed=Now-Started;
            double Fade=FMath::Min(.34,Span*.32);
            Alpha=C.Transition()?FMath::SmoothStep(0.,Fade,FMath::Min(Elapsed,Span-Elapsed)):
                FMath::Min(FMath::SmoothStep(0.,Lead,Elapsed),FMath::SmoothStep(0.,Tail,Span-Elapsed));
            Full=C.Whole()?Alpha:0.;
            bool Feet=C.FootPlay();
            // Ease the source clock into the first contact and out of the
            // last without sacrificing any of the short takes to blending.
            double At=(Elapsed-Lead)*Tempo;
            double Ramp=C.Transition()?0.:FMath::Min(.14,Phrase.Duration*.32);
            if(Ramp>0 && At<Ramp) At=FMath::Square(FMath::Max(0.,At+Ramp))/(4*Ramp);
            else if(Ramp>0 && At>Phrase.Duration-Ramp)
                At=Phrase.Duration-FMath::Square(FMath::Max(0.,Phrase.Duration-At+Ramp))/(4*Ramp);
            Layer={Active,At,Alpha*(Feet?.26:1.),Feet?0.:Alpha,
                   Feet?Alpha*.68:Full,Full,C.Digits>0?Alpha*.88:0.};
            if(C.In(TEXT("Dances")) || C.In(TEXT("Attention")) || C.Title.Contains(TEXT("Happy")) ||
               C.Title.Contains(TEXT("Laugh")) || C.Title==TEXT("Beckon") || C.Title==TEXT("Thumbs up")) Smile=.74*Alpha;
            if(Feet) Alpha=0;
        } else if(Recovery.Active(Now)) {
            Alpha=Full=FMath::SmoothStep(0.,.26,Recovery.Duration-(Now-Recovery.Start));
            Layer={Recovery.Id,0.,Alpha,Alpha,Alpha,Alpha,Alpha*.88};
        } else Layer=Cue(T,Now);
        double Release=ReleaseAt>=0?1.-FMath::SmoothStep(0.,ReleaseLength,Now-ReleaseAt):0.;
        if(Release<=0) ReleaseAt=-1;
        else {
            Alpha=FMath::Max(Alpha,ExitWeight*Release);
            Full=FMath::Max(Full,ExitWhole*Release);
        }
        const double Response=1.-FMath::Exp(-Dt*32.);
        Weight+=(Alpha-Weight)*(Alpha<Weight?1.-FMath::Exp(-Dt*16.):Response);
        Whole+=(Full-Whole)*(Full<Whole?1.-FMath::Exp(-Dt*16.):Response);
        Grin+=(Smile-Grin)*(1.-FMath::Exp(-Dt*11.));
        const bool Playing=Bank.Takes.IsValidIndex(Layer.Id);
        HasSample=false;
        if(!Playing && !Fading) { Lift=FlightHeight=0; return; }
        FQuat Sample[Count];
        double Height=0, Airborne=0;
        if(Playing) {
            const auto& C=Bank.Takes[Layer.Id];
            double Y=Active>=0?Phrase.Sample(Layer.Phase,Sample):
                Recovery.Active(Now)?Recovery.Sample(Bank,Now,Sample):C.Sample(Layer.Phase,Sample);
            if(Active>=0 && C.Whole()) {
                HasSample=true; LastHeight=Y;
                for(int I=0;I<Count;++I) LastSample[I]=Sample[I];
                // In the aerial turnover both feet AND hands leave the
                // floor. Preserve the authored hip arc through that gap.
                if(C.Title==TEXT("Breakdance Freezes"))
                    Airborne=FMath::SmoothStep(.48,.57,Y)*FMath::Min(.55,Y*.77)*Full;
            }
            if(C.Title.Contains(TEXT("Jump"))) Height=FMath::Clamp(Y-.555,0.,.15)*Full;
            for(int I=0;I<Count;++I)
                Sample[I]=(Yaw*Sample[I]*Yaw.Inverse()*Map[I].Align).GetNormalized();
        }
        FlightHeight+=(Airborne-FlightHeight)*Response;
        Lift+=(Height-Lift)*(Height<Lift?1.-FMath::Exp(-Dt*9.):Response);
        Fading=false;
        for(int I=0;I<Count;++I) {
            auto& M=Map[I];
            if(M.Bone<0) continue;
            const int K=I<6?-1:(I-6)%23;
            double Influence=I==0?Layer.Pelvis:I<6?Layer.Spine:K<4?Layer.Arms:K<8?Layer.Legs:Layer.Fingers;
            const FQuat Base=Local[M.Bone].GetRotation();
            FQuat Target=FQuat::Identity;
            if(Playing && Influence>0) {
                // Collapse optional chest/shoulder and intermediate twist
                // joints by differencing the nearest mapped ancestor.
                const FQuat Parent=M.Parent<0?FQuat::Identity:
                    M.Ancestor<0?Pose[M.Parent].GetRotation():Sample[M.Ancestor]*Bind[M.Parent].GetRotation();
                const FQuat Desired=(Parent.Inverse()*Sample[I]*Bind[M.Bone].GetRotation()).GetNormalized();
                Target=FQuat::Slerp(FQuat::Identity,Desired*Base.Inverse(),Influence);
            }
            // Fade only the correction. Never feed a clip or a solved grip
            // back into the next frame's native locomotion pose.
            if(Release>0) Target=FQuat::Slerp(Target,ExitPose[I],Release);
            const double Gap=M.Residual.AngularDistance(Target);
            const double Rate=Playing?Response:1.-FMath::Exp(-Dt*16.);
            const double Limit=K>=8?13.:Release>0?6.5:Active>=0 && Bank.Takes[Active].In(TEXT("Breakdance"))?11.:9.;
            const double Step=FMath::Min(Rate,Dt*Limit/FMath::Max(.00001,Gap));
            M.Residual=FQuat::Slerp(M.Residual,Target,Step).GetNormalized();
            if(!Playing && FMath::Abs(M.Residual.W)>.99999999) M.Residual=FQuat::Identity;
            else Fading=true;
            Local[M.Bone].SetRotation((M.Residual*Base).GetNormalized());
        }
        for(int I=0;I<Pose.Num();++I) {
            int P=Ref.GetParentIndex(I);
            Pose[I]=P<0?Local[I]:Local[I]*Pose[P];
        }
    }
    double Floor(double Ground,const TArray<FTransform>& Pose,double Width) const {
        if(Whole<.001) return Ground;
        double Low=Ground;
        // Include the palm, finger pads and skull in the support plane.
        // A wrist-only test cuts off the hand during freezes and rolls.
        for(int I=0;I<Count;++I) {
            int B=Map[I].Bone;
            if(B<0) continue;
            const int K=I<6?-1:(I-6)%23;
            const double Pad=I==5?.105:I==0?.09:I<4?.064:K>=8?.022:K==3?.044:K==7?.018:K==6?.032:.045;
            Low=FMath::Min(Low,Pose[B].GetLocation().Z-Width*Pad);
            if(K==6 && !Map[I].ToeOffset.IsNearlyZero()) {
                const FVector Tip=Pose[B].GetLocation()+Pose[B].GetRotation().RotateVector(Map[I].ToeOffset);
                Low=FMath::Min(Low,Tip.Z-Width*.018);
            }
        }
        if(FlightHeight>.001)
            Low=FMath::Min(Low,Pose[Map[0].Bone].GetLocation().Z-Width*FlightHeight);
        return FMath::Lerp(Ground,Low,FMath::SmoothStep(0.,.39,Whole))-Width*Lift*.76;
    }
};
