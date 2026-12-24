#pragma once
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Engine/SkeletalMesh.h"
#include "CompanionData.h"

inline bool CompanionRigMatches(UIKRetargeter* Rig,USkeletalMesh* Avatar) {
#if WITH_EDITOR
    return Rig && Rig->GetPreviewMesh(ERetargetSourceOrTarget::Target)==Avatar;
#else
    // The editor-only preview mesh may be stripped. The cooker stages
    // one matching rig and the solver validates the skeleton at init.
    return Rig && Avatar;
#endif
}

struct FCompanionRetarget {
    FIKRetargetProcessor Processor;
    FRetargetProfile Profile;
    TArray<FTransform> Input;
    bool Init(USkeletalMesh* Source,USkeletalMesh* Avatar,UIKRetargeter* Rig) {
        if(!Source || !Avatar || !Rig) return false;
        FRetargetInitParameters Params;
        Params.SourceSkeletalMesh=Source;
        Params.TargetSkeletalMesh=Avatar;
        Params.RetargeterAsset=Rig;
        Params.CustomProfile=&Profile;
        Processor.Initialize(Params);
        return Processor.IsInitialized();
    }
    bool Run(const FReferenceSkeleton& Source,const TArray<FTransform>& Local,
             const FReferenceSkeleton& Target,TArray<FTransform>& Output,float Dt,bool IK) {
        if(Local.Num()!=Source.GetNum() || !Processor.IsInitialized()) return false;
        Input.SetNum(Local.Num());
        for(int i=0;i<Local.Num();++i) {
            int Parent=Source.GetParentIndex(i);
            Input[i]=Parent<0?Local[i]:Local[i]*Input[Parent];
            Input[i].SetScale3D(FVector::OneVector);
        }
        Profile.bForceAllIKOff=!IK;
        FRetargetRunParameters Params;
        Params.SourceGlobalPose=&Input;
        Params.Profile=&Profile;
        Params.DeltaTime=Dt;
        const auto& Pose=Processor.RunRetargeter(Params);
        if(Pose.Num()!=Target.GetNum()) return false;
        Output.SetNum(Pose.Num());
        for(int i=0;i<Pose.Num();++i) {
            int P=Target.GetParentIndex(i);
            Output[i]=P<0?Pose[i]:Pose[i].GetRelativeTransform(Pose[P]);
            if(Output[i].ContainsNaN()) return false;
        }
        return true;
    }
};

inline FString CompanionRigPath(const USkeletalMesh* Mesh) {
    FString Value;
    const FString Prefix=TEXT("/Game/Private/Life/V");
    if(Mesh && Mesh->GetPathName().StartsWith(Prefix)) {
        FString Key=Mesh->GetPathName().Mid(Prefix.Len(),16);
        if(FFileHelper::LoadFileToString(Value,*(CompanionDataDir()/("Rig_"+Key+".txt"))))
            return Value.TrimStartAndEnd();
    }
    FFileHelper::LoadFileToString(Value,*(CompanionDataDir()/TEXT("RetargetPath.txt")));
    return Value.TrimStartAndEnd();
}
