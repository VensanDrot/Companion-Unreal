#include "DesktopMode.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "DesktopTravel.h"
#include "PocketModels.h"
#include "PocketHands.h"
#include "InteractionRig.h"

void ADesktopMode::CheckSmoke() {
    auto& M=Interactions->MotionClips;
    if(M.Lab) {
        auto Crossed=[&](double T){ return Time>=T && Time-Step<T; };
        auto Preview=[&](const TCHAR* Group,const TCHAR* Label) {
            Overlay->MotionRequest=FDesktopWindow::MotionBase+M.Bank.Find(Group,Label);
        };
        if(Crossed(.45)) {
            bool Valid=M.Mapped>=15 && M.Bank.Takes.Num()==204 && Overlay->MotionNames.Num()==204;
            const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
            auto Bind=Ref.GetRefBonePose();
            for(int I=0;I<Bind.Num();++I) {
                int P=Ref.GetParentIndex(I);
                if(P>=0) Bind[I]=Bind[I]*Bind[P];
            }
            int FramesChecked=0, Sections=0;
            for(int Index=0;Index<M.Bank.Takes.Num();Index++) {
                const auto& Take=M.Bank.Takes[Index];
                FDesktopPhrase Phrase;
                Phrase.Build(M.Bank,Index);
                bool Included=false;
                for(const auto& Part:Phrase.Parts) {
                    ++Sections;
                    Included|=Part.Take==&Take && Part.Offset==0.;
                    // Check the assembled clock against the original take,
                    // including lead-ins, loops and offset recoveries.
                    for(double Fraction:{.02,.25,.5,.75,.98}) {
                        FQuat Actual[M.Count], Expected[M.Count];
                        double At=FMath::Lerp(Part.Start,Part.End,Fraction);
                        Phrase.Sample(At,Actual);
                        Part.Take->Sample(FMath::Lerp(Part.Offset,1.,Fraction),Expected);
                        for(int J=0;J<M.Count;++J) {
                            auto Goal=Phrase.View*Part.Facing*Expected[J];
                            Valid&=Actual[J].IsNormalized() && Actual[J].AngularDistance(Goal)<.001;
                        }
                    }
                }
                Valid&=Included;
                for(int J=1;J<Phrase.Parts.Num();J++) {
                    const auto& Part=Phrase.Parts[J];
                    FQuat A[M.Count], B[M.Count];
                    Phrase.Sample(Part.Start-.0001,A);
                    Phrase.Sample(Part.Start,B);
                    for(int K:{0,1,2,3,7,8,10,11,30,31,33,34}) {
                        double Angle=FMath::RadiansToDegrees(A[K].AngularDistance(B[K]));
                        if(Angle>25.) UE_LOG(LogTemp,Warning,TEXT("MIXAMO seam %s part=%d bone=%d angle=%.2f"),*Take.Title,J,K,Angle);
                        Valid&=Angle<35.;
                    }
                }
                for(int F=0;F<Take.Frames;++F) {
                    FQuat Samples[FDesktopMotion::Count];
                    Take.Sample((F+.35)/Take.Frames,Samples);
                    for(int I=0;I<M.Count;++I)
                        Samples[I]=M.Yaw*Samples[I]*M.Yaw.Inverse()*M.Map[I].Align;
                    for(int I=0;I<M.Count;++I) {
                        const auto& B=M.Map[I];
                        if(B.Bone<0) continue;
                        FQuat Parent=B.Parent<0?FQuat::Identity:Bind[B.Parent].GetRotation();
                        if(B.Ancestor>=0) Parent=Samples[B.Ancestor]*Parent;
                        auto Q=Parent.Inverse()*Samples[I]*Bind[B.Bone].GetRotation();
                        Valid&=!Q.ContainsNaN() && Q.IsNormalized();
                    }
                    ++FramesChecked;
                }
            }
            UE_LOG(LogTemp,Display,TEXT("MIXAMO validated samples=%d valid=%d sections=%d"),FramesChecked,Valid,Sections);
            if(Valid) Travel->ActivityChecks|=1;
        }
        if(Crossed(2.8)) Preview(TEXT("Attention"),TEXT("Two-hand wave"));
        if(Crossed(4.75)) Preview(TEXT("Dances"),TEXT("Twist"));
        if(Crossed(8.1)) Preview(TEXT("Seated"),TEXT("Thumbs up"));
        if(Crossed(14.1)) Overlay->MotionRequest=FDesktopWindow::MotionStop;
        if(Crossed(15.)) Preview(TEXT("Seated"),TEXT("Stand up"));
        if(Crossed(17.4)) Preview(TEXT("Seated"),TEXT("Sit down"));
        if(Crossed(17.25) && Travel->Seat<.01 && !Travel->WantSeat) Travel->ActivityChecks|=32;
        if(Crossed(21.5) && Travel->Seat>.99 && Travel->WantSeat) Travel->ActivityChecks|=128;
        if(M.Active>=0 && M.Weight>.65) {
            if(M.AutoPlays && !M.Previews) Travel->ActivityChecks|=2;
            const auto& C=M.Bank.Takes[M.Active];
            if(C.Title==TEXT("Two-hand wave")) Travel->ActivityChecks|=4;
            if(C.Title==TEXT("Twist") && M.Whole>.6) Travel->ActivityChecks|=8;
            if(C.Title==TEXT("Thumbs up") && Travel->Seat>.99) Travel->ActivityChecks|=16;
        }
        if(M.LastOutput.Num()==Body->BoneSpaceTransforms.Num() && Time>1.45 && Step>0 && Step<.025) {
            for(int I:{1,2,3,4,5,6,7,8,9,29,30,31,32}) {
                int B=M.Map[I].Bone;
                if(B<0) continue;
                double Angle=M.LastOutput[B].AngularDistance(Body->BoneSpaceTransforms[B].GetRotation());
                if(Angle>M.Peak) { M.Peak=Angle; M.PeakTime=Time; M.PeakJoint=I; }
            }
        }
        M.LastOutput.Reset();
        for(const auto& B:Body->BoneSpaceTransforms) M.LastOutput.Add(B.GetRotation());
        for(const auto& B:Body->BoneSpaceTransforms)
            if(B.ContainsNaN() || !B.IsRotationNormalized()) Travel->ActivityChecks|=64;
        auto Capture=[&](double When,const TCHAR* Id) {
            if(Crossed(When) && Overlay->Bits) {
                FString File=FPaths::ProjectSavedDir()/FString::Printf(TEXT("ShotMotion%s.bmp"),Id);
                FFileHelper::CreateBitmap(*File,Overlay->Size,Overlay->Size,static_cast<FColor*>(Overlay->Bits));
            }
        };
        Capture(2.47,TEXT("Auto")); Capture(4.28,TEXT("Wave")); Capture(6.6,TEXT("Dance"));
        Capture(7.6,TEXT("Turn")); Capture(12.4,TEXT("Seat")); Capture(13.2,TEXT("Lap"));
        if(Time>22.) {
            FString Requested;
            const bool NeedImport=FParse::Value(FCommandLine::Get(),TEXT("CompanionAvatar="),Requested);
            UE_LOG(LogTemp,Display,TEXT("MIXAMO peak upper-body step %.2f degrees on joint %d at %.2fs"),
                   FMath::RadiansToDegrees(M.Peak),M.PeakJoint,M.PeakTime);
            bool Good=M.Peak<.65 && (!NeedImport || Imported) && Travel->ActivityChecks==191 && M.Previews==5 &&
                      M.AutoPlays>=1 && !Overlay->MotionBusy && M.Weight<.01 && Frames>20;
            UE_LOG(LogTemp,Display,TEXT("DESKTOP %s MIXAMO checks=%d auto=%d previews=%d imported=%d"),
                Good?TEXT("PASS"):TEXT("FAIL"),Travel->ActivityChecks,M.AutoPlays,M.Previews,Imported);
#if !WITH_EDITOR
            Good &= Solver && Life.Enabled && Interactions->Motion.Ready && !Seats.Contains(nullptr) && Clips.Num()>0 && Overlay->Models.Num()==1;
            const FString Summary=FString::Printf(TEXT("%s motions=%d hands=%d IK=%d life=%d seats=%d matchedClips=%d models=%d checks=%d previews=%d frames=%d"),
                Good?TEXT("PASS"):TEXT("FAIL"),M.Bank.Takes.Num(),Interactions->Motion.Ready,Solver!=nullptr,Life.Enabled,!Seats.Contains(nullptr),Clips.Num(),Overlay->Models.Num(),Travel->ActivityChecks,M.Previews,Frames);
            FFileHelper::SaveStringToFile(Summary,*(FPaths::ProjectSavedDir()/TEXT("PackageTest.txt")));
#endif
            Ready=false;
            FPlatformMisc::RequestExit(false);
        }
        return;
    }
    if(Smoke && Time>=17 && Travel->TestStep==6) {
        auto& R=Travel->Reach;
        int Check=Time<17.5?1:Time>=18.5 && Time<19.5?2:Time>=20.5?4:0;
        if(Check && !(Travel->ReachChecks & Check)) {
            bool Ok=Check==4 && R.Active<0 && R.Arms[0].Weight<.01 && R.Arms[1].Weight<.01;
            if(Check!=4 && R.Active>=0) {
                auto Wrist=Body->GetBoneLocation(Body->GetBoneName(R.Arms[R.Active].Hand));
                auto D=Wrist-Camera->GetComponentLocation();
                FVector2D Hand((D|Camera->GetRightVector())/Camera->OrthoWidth,(D|Camera->GetUpVector())/Camera->OrthoWidth);
                Ok=Hand.X*R.Pointer.X>0 && (Hand-R.Pointer).Size()<.10 && R.Arms[1-R.Active].Weight<.01;
                if(Ok) UE_LOG(LogTemp,Display,TEXT("REACH pointer %.2f %.2f wrist %.2f %.2f arm %d"),R.Pointer.X,R.Pointer.Y,Hand.X,Hand.Y,R.Active);
            }
            if(Ok) Travel->ReachChecks|=Check;
        }
    }

    if(Smoke && Time>17 && Time<19.5) {
        auto& A=Travel->Attention;
        if(Time<17.5 && A.HeadAngle.X< -4 && (A.Eyes[0]<0 || A.EyeAngle.X< -1)) A.Checks|=1;
        if(Time>18.5 && A.HeadAngle.X>4 && A.HeadAngle.Y< -4 && (A.Eyes[0]<0 || A.EyeAngle.X>1)) A.Checks|=2;
    }
    if(Smoke && Time>23.25 && Travel->Attention.HeadAngle.Y>3.) Travel->Attention.Checks|=4;
    auto& Portal=Travel->Portal;
    const auto& L=Travel->Climb;
    const FChairCue Cue(Travel->ChairProgress);
    const int Dim=Overlay->Size;
    if(Portal.Visible && IsWindowVisible(Portal.Handle) &&
       (GetWindowLongPtrW(Portal.Handle,GWL_EXSTYLE)&WS_EX_TRANSPARENT)) {
        int Key=0;
        if(Cue.Gate>.98 && Cue.Reveal>.44 && Cue.Reveal<.72) Key=Travel->ChairWanted?1:2;
        if(L.Active && L.Gate>.98 && L.Shown>L.Height*.28 && IsWindowVisible(L.Handle))
            Key=(L.Descending?16:4)*(L.Elapsed>L.Mount?2:1);
        if(Key && !(Travel->PortalChecks & Key)) {
            // Capture only the three Companion layers. Include the full portal.
            int Lit=0;
            for(int I=0;I<Portal.W*Portal.H;I+=17) {
                const auto& P=Portal.Bits[I];
                if(P.A>200 && P.G>205) ++Lit;
            }
            if(Lit>Portal.W*Portal.H/2000) {
                Travel->PortalChecks|=Key;
                TArray<FColor> Frame;
                Frame.Init(FColor(23,25,36),Dim*Dim);
                auto DrawLayer=[&](HWND Window,FColor* Buffer,int Stride,int Offset) {
                    RECT R{},A{};
                    GetWindowRect(Window,&R);
                    GetWindowRect(Overlay->Handle,&A);
                    int DX=R.left-A.left,DY=R.top-A.top;
                    for(int Y=FMath::Max(0,-DY);Y<FMath::Min(Dim-DY,int(R.bottom-R.top));++Y)
                    for(int X=FMath::Max(0,-DX);X<FMath::Min(Dim-DX,int(R.right-R.left));++X) {
                        const auto& P=Buffer[(Y+Offset)*Stride+X];
                        auto& Q=Frame[(Y+DY)*Dim+X+DX];
                        auto Mix=[&](int U,int V){return uint8(FMath::Min(255,U+(255-P.A)*V/255));};
                        Q=FColor(Mix(P.R,Q.R),Mix(P.G,Q.G),Mix(P.B,Q.B));
                    }
                };
                DrawLayer(Portal.Handle,Portal.Bits,Portal.W,0);
                if(Key>=4) DrawLayer(L.Handle,L.Bits,L.Width,L.Descending!=(L.Elapsed>L.Mount)?0:L.Height-L.Shown);
                DrawLayer(Overlay->Handle,static_cast<FColor*>(Overlay->Bits),Dim,0);
                FString File=FPaths::ProjectSavedDir()/FString::Printf(TEXT("ShotPortal%d.bmp"),Key);
                FFileHelper::CreateBitmap(*File,Dim,Dim,Frame.GetData());
                UE_LOG(LogTemp,Display,TEXT("PORTAL stage=%d lit=%d"),Key,Lit);
            }
        }
    }
    auto& Ladder=Travel->Climb;
    if(!Travel->CapturedClimb && Ladder.Active && Ladder.Phase>3.3 && IsWindowVisible(Ladder.Handle)) {
        // Composite just the two application buffers for inspection, never the desktop.
        const int N=Overlay->Size;
        TArray<FColor> Frame;
        Frame.Append(static_cast<FColor*>(Overlay->Bits),N*N);
        int Y0=FMath::RoundToInt(Overlay->Y-Overlay->FrameFoot*N-Ladder.Bottom+Ladder.Height);
        for(int Y=0;Y<N;++Y) if(Y0+Y>=0 && Y0+Y<Ladder.Height) {
            for(int X=0;X<Ladder.Width;++X) {
                FColor& P=Frame[Y*N+(N-Ladder.Width)/2+X];
                if(P.A<8) P=Ladder.Bits[(Y0+Y)*Ladder.Width+X];
            }
        }
        FFileHelper::CreateBitmap(*(FPaths::ProjectSavedDir()/TEXT("ShotLadder.bmp")),N,N,Frame.GetData());
        Travel->CapturedClimb=true;
    }
    const bool PropsOnly=FParse::Param(FCommandLine::Get(),TEXT("PocketSmoke"));
    auto& P=Travel->Pocket;
    if(Travel->TestStep==17 && Time>1.) {
        Travel->PocketTest=true;
        Travel->TestStep=18;
        Travel->Mind.Still=15;
        Travel->Mind.Next=Time+6.;
        Travel->ActionAt=P.Next=Time;
        Overlay->Mode=Roam;
    }
    if(Travel->TestStep==18 && P.Active() && Travel->PocketStarts==2 && P.Age<.2) {
        static bool SavedLap=false;
        if(!SavedLap && Travel->Seat>.98) {
            SavedLap=true;
            FFileHelper::CreateBitmap(*(FPaths::ProjectSavedDir()/TEXT("ShotLap.bmp")),Dim,Dim,static_cast<FColor*>(Overlay->Bits));
        }
    }
    if(Travel->TestStep==18 && P.Active() && Props->Visible>0) {
        int Bit=1<<P.Item;
        {
            static int LastActivity=-1;
            static double LastAge=0,Peak=0;
            static FQuat Previous[6],PreviousProp=FQuat::Identity;
            static int Mask=0;
            static const FName Names[]={"J_Bip_L_UpperArm","J_Bip_L_LowerArm","J_Bip_L_Hand",
                                        "J_Bip_R_UpperArm","J_Bip_R_LowerArm","J_Bip_R_Hand"};
            bool First=LastActivity!=Travel->PocketStarts;
            if(First) { LastActivity=Travel->PocketStarts; Mask=0; Peak=0; }
            double Dt=P.Age-LastAge;
            for(int I=0;I<6;++I) {
                int Id=Body->GetBoneIndex(Names[I]);
                if(Id<0) continue;
                auto Q=Body->BoneSpaceTransforms[Id].GetRotation();
                if(!First && Dt>0) {
                    double Speed=FMath::RadiansToDegrees(Previous[I].AngularDistance(Q))/Dt;
                    if(Speed>Peak) {
                        Peak=Speed;
                        if(Speed>700.) UE_LOG(LogTemp,Display,TEXT("MOTION spike id=%d age=%.2f %s rate=%.0f"),P.Item,P.Age,*Names[I].ToString(),Speed);
                    }
                }
                Previous[I]=Q;
            }
            if(!First && Dt>0 && P.EdgeTime()<P.Intro) {
                const double Rate=FMath::RadiansToDegrees(PreviousProp.AngularDistance(P.Orientation))/Dt;
                if(!FMath::IsFinite(Rate) || Rate>120.) {
                    UE_LOG(LogTemp,Error,TEXT("TRANSFER rotation spike id=%d age=%.2f rate=%.1f"),P.Item,P.Age,Rate);
                    Travel->MotionOK=false;
                }
            }
            PreviousProp=P.Orientation;
            LastAge=P.Age;
            if(!FMath::IsFinite(Peak) || Peak>570.) Travel->MotionOK=false;
            if(P.Gun>.99 && P.Ray>.92) {
                FName Bone=P.Side>0?FName("J_Bip_L_Hand"):FName("J_Bip_R_Hand");
                FVector Grip=PocketHands::Contact(P.Other,Body->GetSocketTransform(Bone),Camera->OrthoWidth);
                FVector Handle=P.Emitter-P.HandleOffset();
                const int ShotBit=P.Age<P.Intro?1024:2048;
                if(!(Mask&ShotBit)) {
                    Mask|=ShotBit;
                    FName Elbow=P.Side>0?FName("J_Bip_L_LowerArm"):FName("J_Bip_R_LowerArm");
                    FName Mid=P.Side>0?FName("J_Bip_L_Middle1"):FName("J_Bip_R_Middle1");
                    if(Body->GetBoneIndex(Mid)>=0 && Body->GetBoneIndex(Elbow)>=0) {
                        auto Wrist=Body->GetBoneLocation(Bone);
                        auto Palm=(Body->GetBoneLocation(Mid)-Wrist).GetSafeNormal();
                        auto Forearm=(Wrist-Body->GetBoneLocation(Elbow)).GetSafeNormal();
                        double Bend=FMath::RadiansToDegrees(FMath::Acos(Forearm|Palm));
                        if(!FMath::IsFinite(Bend) || Bend>60. || (Palm|P.Barrel)<.92) Travel->MotionOK=false;
                        UE_LOG(LogTemp,Display,TEXT("HAND shot=%d side=%.0f return=%d wrist=%.1f align=%.2f extension=%.1f"),
                            LastActivity,P.Side,ShotBit==2048,Bend,Palm|P.Barrel,P.Side*Grip.Y);
                    }
                    FString File=FPaths::ProjectSavedDir()/FString::Printf(TEXT("ShotGun%d-%d.bmp"),LastActivity,int(ShotBit==2048));
                    FFileHelper::CreateBitmap(*File,Dim,Dim,static_cast<FColor*>(Overlay->Bits));
                }
                double Miss=FVector::Dist(Handle,Grip);
                double Aim=FVector::Dist(P.Center,P.Emitter+P.Barrel*((P.Center-P.Emitter)|P.Barrel));
                Travel->GripError=FMath::Max(Travel->GripError,Miss);
                Travel->AimError=FMath::Max(Travel->AimError,Aim);
                Travel->Fired|=P.Age<P.Intro?1:2;
            }
            Travel->PeakSpeed=FMath::Max(Travel->PeakSpeed,Peak);
            if(PropsOnly && (LastActivity==1 || LastActivity==2)) {
                const double Keys[]={.28,.41,.54,.64,1.01,1.17,1.35};
                for(int I=0;I<int(UE_ARRAY_COUNT(Keys));++I) {
                    const bool Return=P.Age>P.Intro+P.Duration;
                    const int Flag=1<<(12+I+(Return?7:0));
                    const double Phase=Return?P.Age-P.Intro-P.Duration:P.Age;
                    if(Phase>=Keys[I] && Phase<1.6 && !(Mask&Flag)) {
                        Mask|=Flag;
                        FString File=FPaths::ProjectSavedDir()/FString::Printf(TEXT("ShotDraw%d-%d-%d.bmp"),LastActivity,int(Return),I);
                        FFileHelper::CreateBitmap(*File,Dim,Dim,static_cast<FColor*>(Overlay->Bits));
                    }
                }
            }
            const double Times[]={1.31,1.52,1.87,2.21,2.57,3.76,P.End()-2.04,P.End()-1.55,P.End()-1.30};
            for(int I=0;I<int(UE_ARRAY_COUNT(Times));++I) if(PropsOnly && (LastActivity==4 || I==1 || I==3 || I==7) && P.Age>=Times[I] && !(Mask&(1<<I))) {
                Mask|=1<<I;
                FString File=FPaths::ProjectSavedDir()/FString::Printf(TEXT("ShotMotion%d-%d.bmp"),LastActivity,I);
                FFileHelper::CreateBitmap(*File,Overlay->Size,Overlay->Size,static_cast<FColor*>(Overlay->Bits));
            }
        }
        // Count a transfer only when the full-size prop faces the opening.
        const double D=P.EdgeTime();
        if(!P.Orientation.IsNormalized()) Travel->MotionOK=false;
        if(P.Item==P.Coffee && P.Action==0. && P.Orientation.GetUpVector().Z<.999)
            Travel->MotionOK=false;
        if(Portal.Visible && P.Gate>.65 && D>=1.30 && D<=1.56 && P.Size>.99 &&
           P.Orientation.GetForwardVector().Y*P.Side>.4) {
            if(!((P.Age<P.Intro?Travel->PocketGates:Travel->PocketReturns)&Bit))
                UE_LOG(LogTemp,Display,TEXT("TRANSFER id=%d side=%.0f age=%.2f yaw=%.1f up=%.4f"),
                    P.Item,P.Side,P.Age,P.Orientation.Rotator().Yaw,P.Orientation.GetUpVector().Z);
            if(P.Age<P.Intro) Travel->PocketGates|=Bit;
            else Travel->PocketReturns|=Bit;
        }
        const double Stamp[]={0,5.34,3.01,1.8,2.,.53};
        bool Shot=P.T()>Stamp[P.Item] && P.T()<Stamp[P.Item]+.17 && P.Use>.98;
        if(Travel->PocketStarts>1 && Shot && !(Travel->PocketShots&Bit)) {
            // Measure the actual wrist, after retargeting and the two-link solve.
            FName Bone=P.Side>0?FName("J_Bip_R_Hand"):FName("J_Bip_L_Hand");
            auto Hand=(Body->GetBoneLocation(Bone)-FVector(0,0,2000))*(100./Camera->OrthoWidth);
            double Error=FVector::Dist(Hand,P.Main.Point);
            UE_LOG(LogTemp,Display,TEXT("POCKET contact id=%d wrist=%.2f parts=%d seated=%d"),P.Item,Error,Props->Visible,Travel->Seat>.99);
            FString Path=FPaths::ProjectSavedDir()/FString::Printf(TEXT("ShotPocket%d.bmp"),P.Item);
            FFileHelper::CreateBitmap(*Path,Overlay->Size,Overlay->Size,static_cast<FColor*>(Overlay->Bits));
            if(Error<4.5 && Props->Visible>=5 && (Travel->Seat>.99)==(P.Item<=FPocketActivity::Coffee))
                Travel->PocketShots|=Bit;
        }
        if(P.Ray>.95 && !(Travel->PocketShots&1)) {
            FFileHelper::CreateBitmap(*(FPaths::ProjectSavedDir()/TEXT("ShotPocket0.bmp")),Overlay->Size,Overlay->Size,static_cast<FColor*>(Overlay->Bits));
            Travel->PocketShots|=1;
        }
    }
    if(Travel->TestStep==18 && Travel->PocketStarts && !P.Active() && !P.Pending && !Overlay->Request) {
        Overlay->Mode=Stay;
        int Id=Travel->PocketStarts;
        if(Id==1 && !Travel->WantSeat) Overlay->Request=SitEdge;
        else if(Id==FPocketActivity::Parasol && Travel->WantSeat) Overlay->Request=Stand;
        else if(Id>=FPocketActivity::Count) Travel->TestStep=19;
        else Overlay->Request=FPocketActivity::MenuBase+Id;
    }
    if(Time>115 || Travel->TestStep==19) {
        const int All=(1<<FPocketActivity::Count)-1;
        UE_LOG(LogTemp,Display,TEXT("MOTION peak=%.1f grip=%.3f aim=%.3f fired=%d"),Travel->PeakSpeed,Travel->GripError,Travel->AimError,Travel->Fired);
        bool Stacked=false;
        auto& Map=Overlay->Map;
        for(int I=0;I<Map.Count;++I) Stacked|=Map.Above(I,Map.Edges[I].Mid())>=0;
        FString RequestedModel;
        bool CheckImport=FParse::Param(FCommandLine::Get(),TEXT("TestAvatar")) ||
            FParse::Value(FCommandLine::Get(),TEXT("CompanionAvatar="),RequestedModel);
        const bool PropsOK=(!CheckImport || Imported) && Interactions->Report(PropsOnly,Stacked) && Travel->MotionOK && Travel->GripError<.15 && Travel->AimError<.15 && Travel->Fired==3 && Travel->AutoSeen && Travel->PocketShots==All &&
            Travel->PocketGates==(All-1) && Travel->PocketReturns==(All-1) && !Props->Visible && !Portal.Visible && !P.Active();
        UE_LOG(LogTemp,Display,TEXT("POCKET checks=%d in=%d out=%d auto=%d clean=%d"),Travel->PocketShots,Travel->PocketGates,Travel->PocketReturns,Travel->AutoSeen,!Props->Visible);
        if(PropsOnly) {
            UE_LOG(LogTemp,Display,TEXT("DESKTOP %s props"),PropsOK?TEXT("PASS"):TEXT("FAIL"));
            Ready=false;
            FPlatformMisc::RequestExit(false);
            return;
        }
        UE_LOG(LogTemp,Display,TEXT("EXPLORE checks=%d step=%d stacked=%d climbs=%d"),
            Travel->ActivityChecks,Travel->TestStep,Stacked,Travel->Climbs);
        UE_LOG(LogTemp,Display,TEXT("CHASE gaze=%d sprint/run=%d clip=%d catches=%d misses=%d"),
            Travel->Attention.Checks,Travel->Chase.Ran,Travel->Chase.RunClip,Travel->Reach.Hits,Travel->Reach.Misses);
        UE_LOG(LogTemp,Display,TEXT("TRAVEL hops=%d seated=%d chase=%d grab=%d jumpMatch=%d"),Travel->Hops,Seated,ChaseMoved,Grabbed,JumpMatch);
        UE_LOG(LogTemp,Display,TEXT("PORTAL checks=%d hidden=%d"),Travel->PortalChecks,!Portal.Visible);
        bool Passed=PropsOK && Travel->PortalChecks==(Stacked?63:3) && !Portal.Visible && (!Stacked || Travel->CapturedClimb) && Travel->ActivityChecks==(Stacked?15:7) && Travel->TestStep==19 && (!Stacked || Travel->Climbs==2) && Travel->Attention.Checks==7 && Travel->Chase.Ran && Travel->Chase.RunClip &&
            Travel->Reach.Hits>=1 && Travel->Reach.Misses>=1 && Travel->ReachChecks==7 && Frames>10 && Clips.Num()>1 && Travel->Hops>=4 && Travel->WindowTransfers>0 &&
            Travel->Falls==1 && Travel->FallPoseSeen && Travel->LandPoseSeen && !Travel->Rose &&
            (!Life.Enabled || (Solver && Life.ToonCount==Life.ExpectedToon && Life.OutlineCount==Life.ExpectedOutline)) && Travel->Crossed && Seated && ChaseMoved && Grabbed && JumpMatch;
        UE_LOG(LogTemp,Display,TEXT("DESKTOP %s clips=%d x=%.1f"),Passed?TEXT("PASS"):TEXT("FAIL"),Clips.Num(),Driver->GetActorLocation().X);
        Ready=false;
        FPlatformMisc::RequestExit(false);
    }
}
