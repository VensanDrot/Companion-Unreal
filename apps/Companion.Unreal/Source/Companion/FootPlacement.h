#pragma once

// Work in the avatar's component space, after motion blending. A single
// ankle-to-ball vector cannot define sole roll or the neutral shoe pitch.
struct FCompanionFeet {
    struct FLeg {
        int Hip=-1,Knee=-1,Foot=-1,Toe=-1;
        double Pitch=0, Yaw=0, RestPitch=0;
        double Support=0;
        FQuat LastShoe=FQuat::Identity;
        bool ShoeReady=false;
        bool Valid() const { return Hip>=0 && Knee>=0 && Foot>=0; }
    };
    FLeg Legs[2];
    double Standing=0;
    bool Initialized=false;

    void Init(UPoseableMeshComponent* Body, USkeletalMeshComponent* Driver) {
        *this=FCompanionFeet{};
        const auto& Ref=Driver->GetSkinnedAsset()->GetRefSkeleton();
        auto SourceBind=[&](FName N) {
            FTransform T=FTransform::Identity;
            for(int I=Ref.FindBoneIndex(N);I>=0;I=Ref.GetParentIndex(I))
                T=T*Ref.GetRefBonePose()[I];
            return T.GetTranslation();
        };
        for(int I=0;I<2;++I) {
            auto& L=Legs[I];
            FString Prefix=I?TEXT("J_Bip_R_"):TEXT("J_Bip_L_");
            L.Hip=Body->GetBoneIndex(FName(*(Prefix+TEXT("UpperLeg"))));
            L.Knee=Body->GetBoneIndex(FName(*(Prefix+TEXT("LowerLeg"))));
            L.Foot=Body->GetBoneIndex(FName(*(Prefix+TEXT("Foot"))));
            L.Toe=Body->GetBoneIndex(FName(*(Prefix+TEXT("ToeBase"))));
            L.RestPitch=(SourceBind(I?"ball_r":"ball_l")-SourceBind(I?"foot_r":"foot_l")).Rotation().Pitch;
        }
        Initialized=false;
    }

    // Raise the lower ankle to the shared support plane. Solve the knee in
    // the original bend plane without stretching or scaling either segment.
    static void Bend(const FLeg& L,double Raise,const FVector& Forward,
                     TArray<FTransform>& Local,TArray<FTransform>& Pose) {
        if(Raise<.0001) return;
        FVector A=Pose[L.Hip].GetLocation(), B=Pose[L.Knee].GetLocation(), C=Pose[L.Foot].GetLocation();
        FVector End=C+FVector::UpVector*Raise;
        double Upper=(B-A).Size(), Lower=(C-B).Size(), Length=(End-A).Size();
        if(Length<=FMath::Abs(Upper-Lower)+.001 || Length>=Upper+Lower) return;
        FVector Axis=(End-A)/Length;
        double Along=(Length*Length+Upper*Upper-Lower*Lower)/(2*Length);
        FVector Pole=FVector::VectorPlaneProject(B-A,Axis);
        // A tucked or turned leg may point away from the camera. Forcing
        // that knee forward flips the bend even for a submillimetre lift.
        if(Pole.Size()<.02*Upper) Pole=FVector::VectorPlaneProject(Forward,Axis);
        FVector Knee=A+Axis*Along+Pole.GetSafeNormal()*FMath::Sqrt(FMath::Max(0.,Upper*Upper-Along*Along));
        FQuat OldHip=Pose[L.Hip].GetRotation();
        FQuat NewHip=FQuat::FindBetweenNormals((B-A).GetSafeNormal(),(Knee-A).GetSafeNormal())*OldHip;
        FQuat NewKnee=FQuat::FindBetweenNormals((C-B).GetSafeNormal(),(End-Knee).GetSafeNormal())*Pose[L.Knee].GetRotation();
        Local[L.Hip].SetRotation((Local[L.Hip].GetRotation()*OldHip.Inverse()*NewHip).GetNormalized());
        Local[L.Knee].SetRotation((NewHip.Inverse()*NewKnee).GetNormalized());
        Pose[L.Hip].SetRotation(NewHip);
        Pose[L.Knee]=Local[L.Knee]*Pose[L.Hip];
        Pose[L.Foot]=Local[L.Foot]*Pose[L.Knee];
    }

    template<class Sample>
    double Solve(const FReferenceSkeleton& Ref,const TArray<FTransform>& Bind,
                 TArray<FTransform>& Local,TArray<FTransform>& Pose,Sample Point,
                 double BindYaw,double Dt,double Weight,bool Trace,double Authored=0.) {
        double Rate=Initialized?1-FMath::Exp(-Dt*28):1.;
        Standing+=Rate*(Weight-Standing);
        Initialized=true;
        const FVector Forward=FRotator(0,BindYaw,0).RotateVector(FVector(0,-1,0));
        double Ground=DBL_MAX;
        for(int I=0;I<2;++I) {
            auto& L=Legs[I];
            if(!L.Valid()) continue;
            FVector D=Point(I?"ball_r":"ball_l")-Point(I?"foot_r":"foot_l");
            FVector Shoe=L.Toe>=0?Bind[L.Toe].GetLocation()-Bind[L.Foot].GetLocation():Forward;
            double RestYaw=Shoe.Rotation().Yaw;
            double RawYaw=FMath::UnwindDegrees(D.Rotation().Yaw+90.);
            double Sign=I?1.:-1.;
            double Stance=Sign*FMath::Clamp(RawYaw*Sign*.45,3.,12.);
            double Yaw=FMath::Lerp(FMath::Clamp(RawYaw,-42.,42.),Stance,Standing);
            double Pitch=FMath::Clamp(D.Rotation().Pitch-L.RestPitch,-62.,38.);
            // Suppress small mocap noise on planted feet. Keep heel lift
            // and toe-off when the character takes a step.
            Pitch*=FMath::SmoothStep(2.,9.,FMath::Abs(Pitch))*(1.-Standing);
            L.Pitch+=Rate*(Pitch-L.Pitch);
            L.Yaw+=Rate*(Yaw-L.Yaw);
            double Ankle=Bind[L.Foot].GetLocation().Z;
            double Radians=FMath::DegreesToRadians(L.Pitch);
            double Pivot=L.Pitch<0 ? Shoe.Size2D() : Ankle*.36;
            double Height=Ankle*FMath::Cos(Radians)+Pivot*FMath::Abs(FMath::Sin(Radians));
            L.Support=Pose[L.Foot].GetLocation().Z-Height;
            Ground=FMath::Min(Ground,L.Support);
            // Use the horizontal heading only, then pitch about the shoe's
            // own lateral axis. A yaw change must never tip a sole sideways.
            FQuat Turn=FQuat(FVector::UpVector,FMath::DegreesToRadians(BindYaw-90+L.Yaw-RestYaw));
            FVector Right=(FVector::UpVector^Shoe).GetSafeNormal();
            FQuat Rot=Turn*FQuat(Right,-Radians)*Bind[L.Foot].GetRotation();
            // The animation layer has already blended the local ankle.
            // Release the world lock early, before a turn can cross 180°.
            if(Authored>0) Rot=FQuat::Slerp(Rot,Pose[L.Foot].GetRotation(),FMath::SmoothStep(0.,.45,Authored));
            int Parent=Ref.GetParentIndex(L.Foot);
            if(Parent>=0) {
                FQuat Relative=(Pose[Parent].GetRotation().Inverse()*Rot).GetNormalized();
                if(L.ShoeReady && Authored>.001) {
                    double Arc=L.LastShoe.AngularDistance(Relative);
                    if(Arc>Dt*10.) Relative=FQuat::Slerp(L.LastShoe,Relative,Dt*10./Arc);
                }
                L.ShoeReady=true;
                L.LastShoe=Relative;
                Local[L.Foot].SetRotation(Relative);
            }
        }
        if(Ground==DBL_MAX) return 0;
        if(Legs[0].Valid() && Legs[1].Valid()) {
            double Gap=FMath::Abs(Legs[0].Support-Legs[1].Support);
            double Correction=Standing*FMath::Min(Gap,Bind[Legs[0].Foot].GetLocation().Z*.25);
            Correction*=1.-FMath::SmoothStep(0.,.32,Authored);
            Ground+=Correction;
            for(auto& L:Legs) {
                if(Ref.GetParentIndex(L.Knee)!=L.Hip || Ref.GetParentIndex(L.Foot)!=L.Knee) continue;
                FQuat Shoe=Pose[L.Knee].GetRotation()*Local[L.Foot].GetRotation();
                Bend(L,Ground-L.Support,Forward,Local,Pose);
                Local[L.Foot].SetRotation((Pose[L.Knee].GetRotation().Inverse()*Shoe).GetNormalized());
            }
            if(Trace && Standing>.995) {
                auto Offset=[&](const FLeg& L) {return Pose[L.Foot].GetLocation().Z-Bind[L.Foot].GetLocation().Z-Ground;};
                UE_LOG(LogTemp,Display,TEXT("FEET sole offsets %.3f %.3f pitch %.2f %.2f yaw %.2f %.2f"),
                    Offset(Legs[0]),Offset(Legs[1]),Legs[0].Pitch,Legs[1].Pitch,Legs[0].Yaw,Legs[1].Yaw);
            }
        }
        return Ground;
    }
};
