#pragma once

// Screen-space gaze. Compute offsets from the animated face, then distribute
// them across the neck, head and eyes before hair and ear physics are evaluated.
struct FCursorAttention {
    int Head=-1, Neck=-1, Eyes[2]={-1,-1}, Left=-1, Right=-1;
    FVector2D HeadAngle=FVector2D::ZeroVector, EyeAngle=FVector2D::ZeroVector;
    double Tilt=0, Focus=0;
    int Checks=0;
    void Init(UPoseableMeshComponent* Mesh) {
        *this=FCursorAttention{};
        Head=Mesh->GetBoneIndex("J_Bip_C_Head");
        Neck=Mesh->GetBoneIndex("J_Bip_C_Neck");
        Eyes[0]=Mesh->GetBoneIndex("J_Adj_L_FaceEye");
        Eyes[1]=Mesh->GetBoneIndex("J_Adj_R_FaceEye");
        Left=Mesh->GetBoneIndex("J_Bip_L_UpperLeg");
        Right=Mesh->GetBoneIndex("J_Bip_R_UpperLeg");
        UE_LOG(LogTemp,Display,TEXT("CHASE head=%d neck=%d eyes=%d,%d"),Head,Neck,Eyes[0],Eyes[1]);
    }

    void Apply(UPoseableMeshComponent* Mesh,const USceneCaptureComponent2D* Camera,
               const TArray<FTransform>& Pose,const TArray<FTransform>& Bind,
               FVector2D Pointer,double Weight,double Delight,double Dt) {
        if(Head<0 || Left<0 || Right<0) return;
        auto& Local=Mesh->BoneSpaceTransforms;
        const auto& Body=Mesh->GetComponentTransform();
        const FVector X=Body.InverseTransformVectorNoScale(Camera->GetRightVector());
        const FVector Z=Body.InverseTransformVectorNoScale(Camera->GetUpVector());
        const FVector Out=Body.InverseTransformVectorNoScale(-Camera->GetForwardVector());
        const FVector Center=Body.InverseTransformPosition(Camera->GetComponentLocation());
        FVector Origin=Pose[Head].GetLocation();
        if(Eyes[0]>=0 && Eyes[1]>=0)
            Origin=(Pose[Eyes[0]].GetLocation()+Pose[Eyes[1]].GetLocation())*.5;
        const FVector2D Delta=Pointer-FVector2D((Origin-Center)|X,(Origin-Center)|Z)/Camera->OrthoWidth;
        const FVector Across=Bind[Right].GetLocation()-Bind[Left].GetLocation();
        const auto Rest=(Across^FVector::UpVector).GetSafeNormal();
        const auto Forward=Pose[Head].GetRotation().RotateVector(Bind[Head].GetRotation().UnrotateVector(Rest));
        const double Facing=FMath::RadiansToDegrees(FMath::Atan2(Forward|X,Forward|Out));
        const double Pitch=FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Forward|Z,-1.,1.)));
        const double YawGoal=FMath::RadiansToDegrees(FMath::Atan2(Delta.X,.34));
        const double PitchGoal=FMath::RadiansToDegrees(FMath::Atan2(Delta.Y,FMath::Sqrt(.34*.34+Delta.X*Delta.X)));
        // Fade while turning away. Don't try to look through the back of the skull.
        const double W=Weight*(1.-FMath::SmoothStep(90.,142.,FMath::Abs(Facing)));
        Focus+=(W-Focus)*(1.-FMath::Exp(-Dt*12.));
        const FVector2D Total((YawGoal-Facing)*W,(PitchGoal-Pitch)*W);
        const FVector2D Goal(FMath::Clamp(Total.X*.73,-37.,37.),FMath::Clamp(Total.Y*.73,-26.,20.));
        HeadAngle+=(Goal-HeadAngle)*(1.-FMath::Exp(-Dt*7.5));
        const FVector2D EyeGoal(FMath::Clamp(Total.X-HeadAngle.X,-11.,11.),FMath::Clamp(Total.Y-HeadAngle.Y,-8.,8.));
        EyeAngle+=(EyeGoal-EyeAngle)*(1.-FMath::Exp(-Dt*29.));
        const double Curiosity=FMath::Clamp(Delta.X*4.,-1.,1.)*(2.+Delight*6.)*W;
        Tilt+=(Curiosity-Tilt)*(1.-FMath::Exp(-Dt*5.));
        const auto Horizontal=FQuat(Z,FMath::DegreesToRadians(-Facing)).RotateVector(X);
        auto Rotation=[&](FVector2D Angles,double Roll) {
            return FQuat(Z,FMath::DegreesToRadians(-Angles.X))*
                   FQuat(Horizontal,FMath::DegreesToRadians(Angles.Y))*
                   FQuat(Forward,FMath::DegreesToRadians(Roll));
        };
        auto Rotate=[&](int I,FQuat Change) {
            if(I<0) return;
            const auto Global=Pose[I].GetRotation();
            Local[I].SetRotation((Local[I].GetRotation()*Global.Inverse()*Change*Global).GetNormalized());
        };
        auto HeadTurn=Rotation(HeadAngle,Tilt);
        if(Neck>=0) {
            const auto NeckTurn=FQuat::Slerp(FQuat::Identity,HeadTurn,.28);
            Rotate(Neck,NeckTurn);
            HeadTurn=NeckTurn.Inverse()*HeadTurn;
        }
        Rotate(Head,HeadTurn);
        for(int Eye:Eyes) Rotate(Eye,Rotation(EyeAngle,0));
    }
};
