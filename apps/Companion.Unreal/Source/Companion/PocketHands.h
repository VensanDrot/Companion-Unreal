#pragma once
#include "PocketActivity.h"
#include "Components/PoseableMeshComponent.h"

namespace PocketHands {
    // Apply the twist to the torso only, preserving bench contact and both
    // planted feet. Rebuild component transforms before solving the arms.
    inline void Turn(UPoseableMeshComponent* Body,TArray<FTransform>& Pose,double Angle) {
        if(FMath::Abs(Angle)<.0001) return;
        auto& Local=Body->BoneSpaceTransforms;
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        const int Spine=Body->GetBoneIndex("J_Bip_C_Spine");
        const int Chest=Body->GetBoneIndex("J_Bip_C_Chest");
        const int Upper=Body->GetBoneIndex("J_Bip_C_UpperChest");
        double Sum=(Spine>=0?.33:0.)+(Chest>=0?.46:0.)+(Upper>=0?.21:0.);
        if(Sum<=0) return;
        for(int I=0;I<Pose.Num();++I) {
            int Parent=Ref.GetParentIndex(I);
            if(Parent<0) continue;
            double W=I==Spine?.33:I==Chest?.46:I==Upper?.21:0.;
            if(W>0) {
                auto Axis=Pose[Parent].GetRotation().UnrotateVector(FVector::UpVector);
                FQuat Delta(Axis,FMath::DegreesToRadians(Angle*W/Sum));
                Local[I].SetRotation((Delta*Local[I].GetRotation()).GetNormalized());
            }
            Pose[I]=Local[I]*Pose[Parent];
        }
    }

    // Calibrate from the mesh's own knuckle spacing. Preserve each phalanx's
    // local axes and lengths, including rigs using mirrored bone frames.
    inline void Prepare(FPocketActivity& P,UPoseableMeshComponent* Body,
                        const TArray<FTransform>& Bind,double Width) {
        auto& Local=Body->BoneSpaceTransforms;
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        const double Unit=100./Width;
        for(int S:{-1,1}) {
            bool Primary=S*P.Side>0;
            auto& H=Primary?P.Main:P.Other;
            if(H.Weight<=0) continue;
            auto Prefix=S>0?TEXT("J_Bip_R_"):TEXT("J_Bip_L_");
            auto Index=[&](const TCHAR* Name){return Body->GetBoneIndex(FName(*(FString(Prefix)+Name)));};
            const int Wrist=Index(TEXT("Hand")), Middle=Index(TEXT("Middle1"));
            int First=Index(TEXT("Index1")),Last=Index(TEXT("Little1"));
            if(Last<0) Last=Index(TEXT("Ring1"));
            H.Point=H.Contact-H.Aim*3.5;
            if(Wrist<0 || Middle<0 || First<0 || Last<0) continue;
            auto At=[&](int I){return Bind[I].GetLocation();};
            FVector F=(At(Middle)-At(Wrist)).GetSafeNormal();
            FVector Across=FVector::VectorPlaneProject(At(First)-At(Last),F).GetSafeNormal();
            if(F.IsNearlyZero() || Across.IsNearlyZero()) continue;
            const FVector Into=(F^Across)*S;
            const FQuat RefFrame=FRotationMatrix::MakeFromXY(F,Across).ToQuat();
            const FQuat Target=FRotationMatrix::MakeFromXY(H.Aim,H.Across).ToQuat();
            const FQuat Delta=Target*RefFrame.Inverse();
            H.Alignment=Body->GetComponentQuat().Inverse()*Delta*Bind[Wrist].GetRotation();
            H.Aligned=true;
            // The handle sits inside the fingers, offset from the knuckle.
            // A tap or a yo-yo string instead attaches near the index tip.
            FVector Grip=(At(Middle)-At(Wrist))*Unit;
            const double Span=Grip.Size();
            const double Pad=FMath::Clamp((At(First)-At(Last)).Size()*Unit*.15,Span*.078,Span*.14);
            double Thickness=.31*Span;
            if(H.Trigger>0) Thickness=FMath::Lerp(Thickness,.98+Pad,H.Trigger);
            else if(Primary && P.Item==P.Phone) Thickness=.43+Pad;
            else if(Primary && P.Item==P.Coffee) Thickness=.51+Pad;
            else if(Primary && P.Item==P.Parasol) Thickness=.72+Pad;
            else if(P.Item==P.Book) Thickness=.79+Pad;
            // Make room for the most prominent knuckle, including
            // asymmetrical or pre-curved imported hands.
            double Ridge=0;
            for(int Knuckle:{First,Last,Index(TEXT("Ring1"))})
                if(Knuckle>=0) Ridge=FMath::Max(Ridge,((At(Knuckle)-At(Middle))|Into)*Unit);
            if(P.Item==P.Empty) Thickness=1.30+Pad;
            if(P.Item!=P.Yoyo || H.Trigger>0)
                Thickness+=FMath::Min(Ridge,Pad)+.12;
            Grip+=F*(Span*.10)+Into*Thickness;
            if(H.Pointing>0) {
                int Distal=Index(TEXT("Index3"));
                if(Distal>=0) {
                    FVector Tip=(At(Distal)-At(Wrist))*Unit+F*(.23*Span);
                    Grip=FMath::Lerp(Grip,Tip,H.Pointing);
                }
            }
            H.Socket=Bind[Wrist].GetRotation().UnrotateVector(Grip);
            H.Point=H.Contact-Delta.RotateVector(Grip);
            const TCHAR* Fingers[]={TEXT("Index"),TEXT("Middle"),TEXT("Ring"),TEXT("Little")};
            for(int Digit=0;Digit<4;++Digit) {
                double Curl=H.Curl*(.90+.07*Digit);
                if(Digit==0) {
                    Curl=FMath::Lerp(Curl,.055,H.Pointing);
                    Curl=FMath::Lerp(Curl,.27+.23*P.Ray,H.Trigger);
                } else if(H.Pointing>0 && !Primary) Curl+=H.Pointing*.18;
                for(int J=1;J<=3;++J) {
                    int I=Index(*FString::Printf(TEXT("%s%d"),Fingers[Digit],J));
                    if(I<0) continue;
                    int Parent=Ref.GetParentIndex(I);
                    if(Parent<0) continue;
                    double Angle=(J==1?58.:J==2?89.:48.)*Curl;
                    if(H.Trigger>0.) {
                        // Mixamo's distal joints are straight on both grip takes.
                        // Wrap those around this handle, with a separate trigger finger.
                        const double Key=P.ProjectorPose.Bend[Digit*3+J-1];
                        double Flex=J==3?38.:FMath::Clamp(Key,35.,J==1?66.:86.);
                        if(!Digit) Flex=(J==1?8.:J==2?38.:19.)+(J==2?18.:4.)*P.Ray;
                        Angle=FMath::Lerp(Angle,Flex,H.Trigger);
                    }
                    // Hook the fingertip around a flat cover without driving
                    // the base knuckle through the phone or the pages.
                    if((P.Item==P.Book || P.Item==P.Phone) && !H.Trigger && !H.Pointing)
                        Angle*=J==1?.72:1.21;
                    FVector Axis=Bind[Parent].GetRotation().UnrotateVector(-S*Across);
                    FQuat Bend(Axis,FMath::DegreesToRadians(Angle));
                    auto Goal=Bend*Ref.GetRefBonePose()[I].GetRotation();
                    Local[I].SetRotation(FQuat::Slerp(Local[I].GetRotation(),Goal,H.Weight).GetNormalized());
                }
            }
            // Oppose the thumb across the handle instead of curling it
            // parallel to the four fingers.
            for(int J=1;J<=3;++J) {
                int I=Index(*FString::Printf(TEXT("Thumb%d"),J));
                if(I<0) continue;
                int Parent=Ref.GetParentIndex(I);
                if(Parent<0) continue;
                const double Close=FMath::Min(1.,H.Curl*1.36);
                const double Sweep=(J==1?21.:J==2?34.:22.)*Close;
                const double Flex=(J==1?31.:J==2?13.:-12.)*Close;
                const FQuat Q=Bind[Parent].GetRotation();
                FQuat TurnThumb(Q.UnrotateVector(-(F^Across)),FMath::DegreesToRadians(Sweep));
                FQuat Press(Q.UnrotateVector(-S*Across),FMath::DegreesToRadians(Flex));
                auto Goal=Press*TurnThumb*Ref.GetRefBonePose()[I].GetRotation();
                Local[I].SetRotation(FQuat::Slerp(Local[I].GetRotation(),Goal,H.Weight).GetNormalized());
            }
        }
    }

    // Filter the final local transforms, after the IK and reach layers.
    // Bound angular travel and ease back into locomotion on an interruption.
    inline void Settle(FPocketActivity& P,UPoseableMeshComponent* Body,double Dt,bool Blending) {
        // A chair reach takes over from a free arm in mid-gesture. Keep the
        // final rotation continuous across that change of IK pole/ownership.
        const bool Smooth=P.Active() || Blending;
        static const FName Joints[]={"J_Bip_L_UpperArm","J_Bip_L_LowerArm","J_Bip_L_Hand",
                                     "J_Bip_R_UpperArm","J_Bip_R_LowerArm","J_Bip_R_Hand"};
        for(int I=0;I<6;++I) {
            auto& State=P.Arms[I];
            if(!Smooth && !State.Valid) continue;
            int Id=Body->GetBoneIndex(Joints[I]);
            if(Id<0) { State.Valid=false; continue; }
            auto& Bone=Body->BoneSpaceTransforms[Id];
            FQuat Goal=Bone.GetRotation();
            if(!State.Valid) State.Value=Goal;
            double Arc=State.Value.AngularDistance(Goal);
            if(!Smooth && Arc<.009) { State.Valid=false; continue; }
            State.Valid=true;
            double Limit=FMath::DegreesToRadians(I%3==2?550.:455.)*Dt;
            double Weight=FMath::Min(1.-FMath::Exp(-Dt*48.),Limit/FMath::Max(Arc,1.e-7));
            State.Value=FQuat::Slerp(State.Value,Goal,Weight).GetNormalized();
            Bone.SetRotation(State.Value);
        }
    }

    inline FVector Contact(const FPocketActivity::FHand& H,const FTransform& Wrist,double Width) {
        if(!H.Aligned) return H.Contact+(Wrist.GetLocation()-FVector(0,0,2000))*(100./Width)-H.Point;
        return (Wrist.GetLocation()-FVector(0,0,2000))*(100./Width)+Wrist.GetRotation().RotateVector(H.Socket);
    }
    inline void Attach(FPocketActivity& P,UPoseableMeshComponent* Body,double Width) {
        if(!P.Active()) return;
        if(P.Size>0.) {
            FName Wrist=P.Side>0?FName("J_Bip_R_Hand"):FName("J_Bip_L_Hand");
            FVector Actual=Contact(P.Main,Body->GetSocketTransform(Wrist),Width);
            // Leave the object in the portal as the palm opens, even
            // though the model is still visible at full size.
            P.Object+=(Actual-P.Main.Contact)*P.Grasp;
        }
        if(P.Gun>0.) {
            FName Wrist=P.Side>0?FName("J_Bip_L_Hand"):FName("J_Bip_R_Hand");
            const auto Solved=Body->GetSocketTransform(Wrist);
            FVector Actual=Contact(P.Other,Solved,Width);
            // Re-aim around the solved hand, not the nominal wrist. The
            // short handle offset converges rapidly relative to gate distance.
            // During draw and stow the gun follows the rendered hand, including
            // any residual wrist roll from the smoothing pass. Blend into a
            // world-space aim only as the ray comes on.
            const FQuat Goal=Body->GetComponentQuat()*P.Other.Alignment;
            const FQuat Difference=P.Other.Aligned?Solved.GetRotation()*Goal.Inverse():FQuat::Identity;
            const double Lock=FMath::SmoothStep(.52,1.,P.Sight);
            const FQuat Follow=FQuat::Slerp(Difference,FQuat::Identity,Lock).GetNormalized();
            P.Barrel=Follow.RotateVector(P.Barrel);
            P.BarrelUp=Follow.RotateVector(P.BarrelUp);
            P.Emitter=Actual+P.HandleOffset();
            if(Lock<=0) return;
            const FVector Carry=P.Barrel;
            const FVector Up=FMath::Lerp(P.BarrelUp,FVector::UpVector,Lock);
            for(int I=0;I<6;++I) {
                FVector ToGate=P.Center-P.Emitter;
                if(ToGate.Size()<4.) break;
                P.Barrel=FMath::Lerp(Carry,ToGate.GetSafeNormal(),Lock).GetSafeNormal();
                P.BarrelUp=FVector::VectorPlaneProject(Up,P.Barrel).GetSafeNormal();
                P.Emitter=Actual+P.HandleOffset();
            }
        }
    }
}
