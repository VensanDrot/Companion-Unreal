#pragma once
#include "Core/PBIKBody.h"
#include "Core/PBIKSolver.h"

// Native Full Body IK distributes a reach across both clavicles, spine,
// hips and legs. Only include the paths to our effectors (never springs).
struct FBodyInteraction {
    FPBIKSolver Solver;
    TArray<int32> Bones;
    struct FGoal { int32 Id=-1, Bone=-1; };
    FGoal Goals[5];
    bool Ready=false;
    int Frames=0;
    double MaxLean=0.,MaxSlip=0.;
    void Init(UPoseableMeshComponent* Body,const TArray<FTransform>& Bind) {
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        int Hip=Body->GetBoneIndex("J_Bip_C_Hips");
        if(Hip<0) return;
        static const FName Ends[]={"J_Bip_L_Hand","J_Bip_R_Hand","J_Bip_L_Foot","J_Bip_R_Foot","J_Bip_C_Head"};
        TBitArray<> Path(false,Bind.Num());
        for(int I=0;I<5;++I) {
            int B=Goals[I].Bone=Body->GetBoneIndex(Ends[I]);
            while(B!=Hip && B>=0) {
                Path[B]=true;
                B=Ref.GetParentIndex(B);
            }
            if(B!=Hip) return;
        }
        Path[Hip]=true;
        for(int I=0;I<Bind.Num();++I) if(Path[I]) {
            int Parent=Bones.IndexOfByKey(Ref.GetParentIndex(I));
            Solver.AddBone(Ref.GetBoneName(I),Parent,Bind[I].GetLocation(),Bind[I].GetRotation(),I==Hip);
            Bones.Add(I);
        }
        for(int I=0;I<5;++I) {
            Goals[I].Id=Solver.AddEffector(Ends[I]);
            if(Goals[I].Id<0) return;
        }
        Ready=Solver.Initialize();
        if(!Ready) return;
        for(int I=0;I<Bones.Num();++I) {
            const auto Name=Ref.GetBoneName(Bones[I]).ToString();
            if(auto* Settings=Solver.GetBoneSettings(I)) {
                if(Bones[I]==Hip) Settings->RotationStiffness=.89f;
                else if(Name.Contains(TEXT("_C_"))) Settings->RotationStiffness=.68f;
                else if(Name.Contains(TEXT("Shoulder"))) Settings->RotationStiffness=.43f;
            }
        }
    }

    void Solve(UPoseableMeshComponent* Body,TArray<FTransform>& Pose,const FPocketActivity& Hands,
               double Width,double Seat) {
        double Weight=FMath::Max(Hands.Main.Weight,Hands.Other.Weight);
        if(!Ready || Weight<.001) return;
        auto& Local=Body->BoneSpaceTransforms;
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        const FTransform& Component=Body->GetComponentTransform();
        for(int I=0;I<Bones.Num();++I) Solver.SetBoneTransform(I,Pose[Bones[I]]);
        for(int I=0;I<5;++I) {
            const auto& End=Pose[Goals[I].Bone];
            FVector Goal=End.GetLocation();
            PBIK::FEffectorSettings E;
            E.PullChainAlpha=0.f;
            if(I<2) {
                const auto& Hand=Hands.Hand(I?1:-1);
                Goal=Component.InverseTransformPosition(FVector(0,0,2000)+Hand.Point*(Width*.01));
                E.PositionAlpha=Hand.Weight;
                E.StrengthAlpha=.76f*Hand.Weight;
                E.PinRotation=0;
                E.PullChainAlpha=.34f;
            } else if(I==4) {
                E.StrengthAlpha=.22f;
                E.PinRotation=.5f;
            }
            Solver.SetEffectorGoal(Goals[I].Id,Goal,End.GetRotation(),E);
        }
        FPBIKSolverSettings Settings;
        Settings.Iterations=12;
        Settings.OverRelaxation=1.12f;
        Settings.MaxAngle=8.f;
        Settings.bAllowStretch=false;
        Settings.RootBehavior=Seat>.01 ? EPBIKRootBehavior::PinToInput : EPBIKRootBehavior::Free;
        Solver.Solve(Settings);
        TArray<FTransform,TInlineAllocator<48>> Result;
        Result.SetNum(Bones.Num());
        for(int I=0;I<Bones.Num();++I) {
            Solver.GetBoneGlobalTransform(I,Result[I]);
            if(Result[I].ContainsNaN() || !Result[I].GetRotation().IsNormalized()) return;
        }
        // Keep the source limb lengths. Limit movement of the support base,
        // then let the two-link pass refine wrists and restore foot contacts.
        int Hip=Bones[0];
        for(int I=0;I<Bones.Num();++I) {
            int B=Bones[I], Parent=Ref.GetParentIndex(B);
            FQuat Frame=I?Result[Bones.IndexOfByKey(Parent)].GetRotation():
                (Parent<0?FQuat::Identity:Pose[Parent].GetRotation());
            FQuat Desired=Frame.Inverse()*Result[I].GetRotation();
            FQuat Input=Local[B].GetRotation();
            const double Limit=FMath::DegreesToRadians(I==0?3.:12.);
            const double Mix=Weight*FMath::Min(.53,Limit/FMath::Max(1.e-6,Input.AngularDistance(Desired)));
            Local[B].SetRotation(FQuat::Slerp(Input,Desired,Mix).GetNormalized());
            if(B==Hip && Seat<.01) {
                FVector Shift=(Result[I].GetLocation()-Pose[B].GetLocation()).GetClampedToMaxSize(Width*.015);
                Local[B].AddToTranslation((Parent<0?Shift:Pose[Parent].InverseTransformVector(Shift))*(.48*Weight));
            }
        }
        int Spine=Body->GetBoneIndex("J_Bip_C_Spine");
        if(Spine>=0) {
            const int P=Ref.GetParentIndex(Spine);
            const auto Prev=P>=0?Pose[P].GetRotation().Inverse()*Pose[Spine].GetRotation():Pose[Spine].GetRotation();
            MaxLean=FMath::Max(MaxLean,FMath::RadiansToDegrees(Prev.AngularDistance(Local[Spine].GetRotation())));
        }
        for(int I=0;I<Pose.Num();++I) {
            int P=Ref.GetParentIndex(I);
            Pose[I]=P<0?Local[I]:Local[I]*Pose[P];
        }
        ++Frames;
    }
};
