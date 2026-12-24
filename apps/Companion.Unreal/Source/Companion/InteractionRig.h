#pragma once
#include "DesktopTravel.h"
#include "DesktopChair.h"
#include "PocketModels.h"
#include "PocketHands.h"
#include "BodyInteraction.h"
#include "FingerContact.h"
#include "DesktopMotion.h"

struct FInteractionRig {
    FBodyInteraction Full;
    FHandMotion Motion;
    FDesktopMotion MotionClips;
    FHandSample Lap[2];
    double LapWeight[2]={};
    FFingerContact Fingers[2][5];
    FPocketActivity Auxiliary;
    bool Initialized=false;
    int Mapped=0;
    enum { Projector=FPocketActivity::Count, Chair, Ladder, Total };
    struct FStats {
        int Samples=0, Hits=0;
        double Before=0, After=0, Peak=0, At=0;
        int Digit=-1;
        bool Support=false;
    };
    FStats Stats[Total];
    bool Valid=true;

    // Warming this once per avatar also invalidates every previous joint
    // correction when the user switches models.
    void RestHands(const FTravel& T,UPoseableMeshComponent* Body,const TArray<FTransform>& Bind,double Width,double Time) {
        if(!Initialized) {
            Full.Init(Body,Bind);
            for(int I=0;I<2;++I) for(int D=0;D<5;++D) {
                Fingers[I][D].Init(Body,Bind,I?1:-1,D,100./Width);
                Mapped+=Fingers[I][D].Radius>0;
            }
            Initialized=true;
            UE_LOG(LogTemp,Display,TEXT("CONTACT calibration digits=%d fbik=%d bones=%d pad=%.3f length=%.3f"),
                   Mapped,Full.Ready,Full.Bones.Num(),Fingers[1][1].Radius,Fingers[1][1].Length);
        }
        // Benchmark and bench clips may already contain a fist or a pointing
        // index. Rebuild from the import pose, never curl on top of the clip.
        auto& Local=Body->BoneSpaceTransforms;
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        const FChairCue Cue(T.ChairProgress);
        for(int I=0;I<2;++I) {
            const int S=I?1:-1;
            const auto Idle=Motion.Idle(false,S,Time);
            Lap[I]=Motion.Idle(true,S,Time);
            const double Wave=I && T.WaveTime>0?FMath::SmoothStep(0.,.29,FMath::Min(T.WaveTime,2.2-T.WaveTime)):0.;
            const double Catch=T.Reach.Attempt==I?T.Reach.Grip:0.;
            const double Reach=T.Reach.Arms[I].Weight;
            const double Pull=S*T.ChairSide<0?Cue.Reach:0.;
            LapWeight[I]=FMath::SmoothStep(.43,.97,T.Seat)*(1.-Wave)*(1.-Reach)*(1.-T.Hold)*(1.-Pull);
            const double Active=FMath::Clamp(FMath::Max3(T.Hold,Reach,Pull)+T.Climb.Blend,0.,1.);
            double Grip=FMath::Max3(.73*T.Hold,Reach*(.055+.93*Catch),Pull*(.04+.62*Cue.Grip));
            Grip=FMath::Max(Grip,T.Climb.Blend*.67);
            for(int D=0;D<5;++D) {
                const auto& Finger=Fingers[I][D];
                if(Finger.Radius<=0) continue;
                for(int J=0;J<3;++J) {
                    int B=Finger.Bone[J];
                    const auto Parent=Bind[Ref.GetParentIndex(B)].GetRotation();
                    auto Q=Ref.GetRefBonePose()[B].GetRotation();
                    if(D==4) {
                        // Fold the thumb diagonally toward the index base.
                        const double Fold=FMath::Lerp(.32+.08*LapWeight[I],Grip,Active)*(1.-.85*Wave);
                        const double Sweep=(J==0?20.:J==1?30.:13.)*Fold;
                        const double Flex=(J==0?25.:J==1?14.:6.)*Fold;
                        FVector Axis=Parent.UnrotateVector(Bind[Ref.GetParentIndex(Finger.Bone[0])].GetRotation().RotateVector(Finger.Spread));
                        Q=FQuat(Finger.Axis[J],FMath::DegreesToRadians(Flex))*FQuat(Axis,FMath::DegreesToRadians(-S*Sweep))*Q;
                    } else {
                        const int K=D*3+J;
                        const double Rest=FMath::Lerp(Idle.Bend[K]*.87,Lap[I].Bend[K]*.59,LapWeight[I]);
                        const double Angle=FMath::Lerp(FMath::Clamp(Rest,2.,J==2?19.:39.)*(1.-.90*Wave),
                            Grip*(J==0?51.:J==1?78.:39.)*(.91+D*.045),Active);
                        Q=FQuat(Finger.Axis[J],FMath::DegreesToRadians(Angle))*Q;
                        if(!J) Q=FQuat(Finger.Spread,FMath::DegreesToRadians(S*(1.35-D)*(1.55+Wave*2.5)*(1.-Grip)))*Q;
                    }
                    Local[B].SetRotation(Q.GetNormalized());
                }
            }
        }
    }
    const FPocketActivity& Prepare(FTravel& T,const FDesktopChair& Seat,UPoseableMeshComponent* Body,
                                 const TArray<FTransform>& Bind,double Width) {
        if(T.Pocket.Active()) {
            PocketHands::Prepare(T.Pocket,Body,Bind,Width);
            return T.Pocket;
        }
        auto& A=Auxiliary;
        A.Main={}; A.Other={};
        const FChairCue Cue(T.ChairProgress);
        if(T.Climb.Blend>0) {
            A.Side=1.;
            for(int S:{-1,1}) {
                auto& Hand=S>0?A.Main:A.Other;
                double Swing;
                double Height=T.Climb.Lift(S,true,Swing);
                // The DIB ladder is behind the avatar. Its rails sit at
                // +/-42.6 percent of the actual ladder bitmap width.
                const double Open=FMath::SmoothStep(0.,.56,Swing);
                const double Rail=T.Climb.Width*.426*100./T.Climb.Size;
                // Move outward from the rail before sliding up it. The
                // opposite palm stays wrapped around the supporting rail.
                Hand.Contact=FVector(-15.+4.2*Swing,-S*(Rail+.32+.85*Open),2.3+Height*100.);
                Hand.Aim=FVector(-1.,-.15*S,.16).GetSafeNormal();
                Hand.Across=FVector::UpVector;
                Hand.Weight=T.Climb.Blend;
                Hand.Curl=.67-.42*Open;
            }
        } else if(Cue.Reach>0) {
            A.Side=-T.ChairSide;
            auto& H=A.Main;
            const auto& Frame=Seat.Root->GetComponentTransform();
            FVector Grip=Frame.TransformPosition(FVector(-18,A.Side*19.,94.));
            FVector Target=(Grip-FVector(0,0,2000))*(100./Width);
            H.Contact=FMath::Lerp(FVector(-5.,A.Side*23.,37.),Target,Cue.Grip);
            H.Aim=Frame.TransformVectorNoScale(FVector(-.85,0,-.52)).GetSafeNormal();
            H.Across=Frame.TransformVectorNoScale(FVector(0,A.Side,0));
            H.Weight=Cue.Reach;
            H.Curl=.62*Cue.Grip;
        }
        PocketHands::Prepare(A,Body,Bind,Width);
        return A;
    }

    void Contact(const FTravel& T,const FDesktopChair& Seat,const FPocketModels& Props,
                 UPoseableMeshComponent* Body,double Width,double Dt,bool Smoke) {
        const auto& P=T.Pocket;
        const auto& Hands=P.Active()?P:Auxiliary;
        FGripShapes Shapes;
        auto Add=[&](UStaticMeshComponent* Mesh) {
            const auto& X=Mesh->GetComponentTransform();
            const FVector Extent=X.GetScale3D().GetAbs()*(10000./Width);
            if(Extent.GetMin()<.01) return;
            UStaticMesh* Asset=Mesh->GetStaticMesh();
            auto Type=Asset==Props.Ball?FGripShape::Ellipsoid:Asset==Props.Tube?FGripShape::Cylinder:FGripShape::Box;
            Shapes.Emplace(Type,(X.GetLocation()-FVector(0,0,2000))*(100./Width),Extent,X.GetRotation());
        };
        if(P.Active()) {
            for(int I=0;I<Props.Visible;++I) if(Props.Parts[I].Solid) Add(Props.Parts[I].Mesh);
        } else if(T.Climb.Blend>0) {
            for(double S:{-1.,1.}) Shapes.Emplace(FGripShape::Cylinder,
                FVector(-15.,S*T.Climb.Width*.426*100./T.Climb.Size,48.),FVector(2.5,2.5,132.),FQuat::Identity);
        } else if(Hands.Main.Weight>0 && Seat.Root->IsVisible()) {
            for(USceneComponent* Child:Seat.Root->GetAttachChildren()) if(auto* Mesh=Cast<UStaticMeshComponent>(Child)) Add(Mesh);
        }
        bool Changed=false;
        for(int I=0;I<2;++I) {
            const auto& H=Hands.Hand(I?1:-1);
            int Id=!P.Active()?(T.Climb.Blend>0?Ladder:Chair):H.Trigger>0?Projector:P.Item;
            bool Stable=H.Weight>.95 && (!P.Active()?H.Curl>.36:Id==Projector?P.Gun>.96:P.Grasp>.96);
            for(auto& Digit:Fingers[I]) {
                const bool Switch=Id==Projector && H.Trigger>.9 && &Digit==Fingers[I];
                const FVector Target=Switch?P.TriggerTip()+P.Barrel*(.24+Digit.Radius)+P.BarrelUp*.17:FVector::ZeroVector;
                auto Measure=Digit.Solve(Body,Shapes,Width,H.Weight,FMath::Max(H.Curl,H.Pointing),Dt,Switch?&Target:nullptr);
                if(!Measure.Tested) continue;
                Changed=true;
                if(Smoke && Stable) {
                    auto& Stat=Stats[Id];
                    ++Stat.Samples;
                    Stat.Before+=Measure.Before;
                    Stat.After+=Measure.After;
                    if(Measure.After>Stat.Peak) {
                        Stat.Peak=Measure.After; Stat.At=P.Age;
                        Stat.Digit=int(&Digit-&Fingers[I][0]);
                        Stat.Support=(I?1:-1)*P.Side<0;
                    }
                    Stat.Hits+=Measure.Gap<.14;
                    Valid&=FMath::IsFinite(Measure.After);
                }
            }
        }
        if(Changed) {
            Body->MarkRefreshTransformDirty();
            Body->RefreshBoneTransforms();
        }
    }

    bool Report(bool PropsOnly,bool Stacked) const {
        UE_LOG(LogTemp,Display,TEXT("CONTACT fbik frames=%d spine=%.2f mapped=%d footDrift=%.3f"),Full.Frames,Full.MaxLean,Mapped,Full.MaxSlip);
        bool OK=Valid && Full.Ready && Full.Frames>0 && Full.MaxLean>.001 && Full.MaxSlip<1.4;
        for(int I=1;I<Total;++I) {
            if((PropsOnly && I>=Chair) || (!Stacked && I==Ladder)) continue;
            const auto& S=Stats[I];
            const TCHAR* Name=I==Projector?TEXT("projector"):I==Chair?TEXT("chair"):I==Ladder?TEXT("ladder"):FPocketActivity::Label(I);
            UE_LOG(LogTemp,Display,TEXT("CONTACT %s samples=%d close=%d penetration=%.4f -> %.4f peak=%.3f finger=%d support=%d age=%.2f"),
                Name,S.Samples,S.Hits,S.Before/FMath::Max(1,S.Samples),S.After/FMath::Max(1,S.Samples),S.Peak,S.Digit,S.Support,S.At);
            if(Mapped==10) OK&=S.Samples>0 && S.Hits>0 && S.After<=S.Before+.001*S.Samples;
        }
        return OK;
    }
};
