#pragma once

// Track the physical desktop pointer in capture coordinates. X increases
// toward screen right, Y toward the top, in fractions of the overlay size.
struct FCursorReach {
    struct FArm {
        int Upper=-1, Lower=-1, Hand=-1, Knuckle=-1;
        double Weight=0;
        FVector2D Aim=FVector2D::ZeroVector;
        bool Valid() const { return Upper>=0 && Lower>=0 && Hand>=0; }
    };
    FArm Arms[2];
    FVector2D Pointer=FVector2D::ZeroVector;
    int Active=-1;
    bool Tracking=false, JustCaught=false, Contact=false;
    FVector2D Velocity=FVector2D::ZeroVector, Strike=FVector2D::ZeroVector;
    int Attempt=-1, Hits=0, Misses=0;
    double Phase=0, Cooldown=0, Dwell=0, Delight=0, Grip=0;
    int Watching=-1;
    FRandomStream PlayRandom{719};

    // Wind up, commit briefly to a predicted point, and close the fingers.
    // A pointer which slips away after commitment can genuinely escape.
    void Play(double Dt) {
        JustCaught=false;
        Delight=FMath::Max(0.,Delight-Dt*1.35);
        Cooldown=FMath::Max(0.,Cooldown-Dt);
        if(Watching!=Active) { Watching=Active; Dwell=0; if(Active>=0) Cooldown=0; }
        if(Attempt>=0 && (!Tracking || Active!=Attempt || Phase>=.92)) {
            Attempt=-1;
            Cooldown=FMath::Max(Cooldown,.18);
        }
        if(Active>=0 && Attempt<0 && Cooldown<=0) {
            Dwell+=Dt;
            if(Dwell>.14 && Velocity.Size()<2.8) {
                Attempt=Active;
                Phase=Dwell=0;
                Contact=false;
                Cooldown=PlayRandom.FRandRange(1.45f,2.15f);
            }
        }
        Grip=0;
        if(Attempt<0) return;
        Phase+=Dt;
        if(Phase<.14 || Phase==Dt) Strike=Pointer+(Velocity*.065).GetClampedToMaxSize(.045);
        Grip=FMath::SmoothStep(.225,.325,Phase)*(1.-FMath::SmoothStep(.47,.71,Phase));
    }

    void CheckContact(UPoseableMeshComponent* Mesh,const USceneCaptureComponent2D* Camera) {
        if(Attempt<0 || Contact || Phase<.235) return;
        auto& A=Arms[Attempt];
        const auto Wrist=Mesh->GetBoneLocation(Mesh->GetBoneName(A.Hand));
        const auto Palm=A.Knuckle>=0?FMath::Lerp(Wrist,Mesh->GetBoneLocation(Mesh->GetBoneName(A.Knuckle)),.72):Wrist;
        const auto D=Palm-Camera->GetComponentLocation();
        const FVector2D P=FVector2D(D|Camera->GetRightVector(),D|Camera->GetUpVector())/Camera->OrthoWidth;
        if((P-Pointer).Size()<(A.Knuckle>=0?.042:.054)) {
            ++Hits;
            Contact=JustCaught=true;
            Delight=1.;
        } else if(Phase>.35) {
            ++Misses;
            Contact=true;
            Cooldown=.58;
        }
    }

    void Init(UPoseableMeshComponent* Mesh) {
        *this=FCursorReach{};
        for(int I=0; I<2; ++I) {
            FString Prefix=I?TEXT("J_Bip_R_"):TEXT("J_Bip_L_");
            auto Index=[&](const TCHAR* Part){return Mesh->GetBoneIndex(FName(*(Prefix+Part)));};
            Arms[I].Upper=Index(TEXT("UpperArm"));
            Arms[I].Lower=Index(TEXT("LowerArm"));
            Arms[I].Hand=Index(TEXT("Hand"));
            Arms[I].Knuckle=Index(TEXT("Middle1"));
        }
    }

    void Apply(UPoseableMeshComponent* Mesh,const USceneCaptureComponent2D* Camera,
               const TArray<FTransform>& Pose,double Dt) {
        if(!Arms[0].Valid() || !Arms[1].Valid()) return;
        if(!Tracking && Active<0 && Arms[0].Weight==0 && Arms[1].Weight==0) { Play(Dt); return; }
        const auto& Body=Mesh->GetComponentTransform();
        const auto Right=Body.InverseTransformVectorNoScale(Camera->GetRightVector());
        const auto Up=Body.InverseTransformVectorNoScale(Camera->GetUpVector());
        const auto Toward=Body.InverseTransformVectorNoScale(-Camera->GetForwardVector());
        const auto Center=Body.InverseTransformPosition(Camera->GetComponentLocation());
        const double Width=Camera->OrthoWidth;
        auto Project=[&](FVector P) {
            return FVector2D((P-Center)|Right,(P-Center)|Up)/Width;
        };
        const double LeftX=Project(Pose[Arms[0].Upper].GetLocation()).X;
        const double RightX=Project(Pose[Arms[1].Upper].GetLocation()).X;
        const double Offset=Pointer.X-(LeftX+RightX)*.5;
        // Shoulders overlap in side view. Keep the previous choice until
        // they separate. Release at the midline instead of flickering.
        if(!Tracking || FMath::Abs(Offset)<.018) Active=-1;
        else if(FMath::Abs(Offset)>.032 && FMath::Abs(RightX-LeftX)>.012)
            Active=Offset*(RightX-LeftX)>0 ? 1 : 0;

        Play(Dt);
        for(int I=0; I<2; ++I) {
            FArm& A=Arms[I];
            if(I==Active) {
                if(A.Weight==0) A.Aim=Pointer;
                FVector2D Goal=Pointer;
                if(Attempt==I) {
                    const double Anticipate=FMath::SmoothStep(.0,.10,Phase)*(1.-FMath::SmoothStep(.1,.22,Phase));
                    const double Lock=FMath::SmoothStep(.1,.18,Phase)*(1.-FMath::SmoothStep(.35,.56,Phase));
                    Goal=FMath::Lerp(Pointer,Strike,Lock);
                    Goal=FMath::Lerp(Goal,Project(Pose[A.Upper].GetLocation()),Anticipate*.20);
                    Goal.Y+=.024*Grip;
                }
                A.Aim+=(Goal-A.Aim)*(1.-FMath::Exp(-Dt*(Attempt==I?36.:21.)));
            }
            double Request=I==Active?1.:0.;
            if(Attempt==I) Request=1.-.68*FMath::SmoothStep(.72,.92,Phase);
            else if(Cooldown>0 && Watching==I && Dwell==0) Request=.32;
            A.Weight+=(Request-A.Weight)*(1.-FMath::Exp(-Dt*(I==Active?14.:18.)));
            if(A.Weight<.001) { A.Weight=0; continue; }
            const FVector Shoulder=Pose[A.Upper].GetLocation();
            const FVector Elbow=Pose[A.Lower].GetLocation();
            const FVector Wrist=Pose[A.Hand].GetLocation();
            const FVector Arm=Elbow-Shoulder, Forearm=Wrist-Elbow;
            const double U=Arm.Size(), L=Forearm.Size(), Span=U+L;
            if(U<.01 || L<.01) continue;

            // A small depth offset keeps the elbow bent near the torso.
            // Reserve some length for the palm at the end of the wrist.
            const FVector2D Delta=(A.Aim-Project(Shoulder))*Width;
            FVector Target=Right*Delta.X+Up*Delta.Y;
            Target*=FMath::Max(.0,1.-.12*Span/FMath::Max(.01,Target.Size()));
            const double Extend=Attempt==I?FMath::SmoothStep(.12,.23,Phase)*(1.-FMath::SmoothStep(.38,.62,Phase)):0.;
            Target+=Toward*(Span*(.38-.12*Extend));
            const FVector Axis=Target.GetSafeNormal();
            const double D=FMath::Clamp(Target.Size(),FMath::Abs(U-L)+.01,Span*.987);
            const double Along=(U*U-L*L+D*D)/(2.*D);
            const double Bend=FMath::Sqrt(FMath::Max(0.,U*U-Along*Along));
            const double Side=((I==1)==(RightX>LeftX))?1.:-1.;
            const FVector Pole=FVector::VectorPlaneProject(-Up+Right*(.38*Side),Axis).GetSafeNormal();
            const FVector UpperGoal=Axis*Along+Pole*Bend;
            const FVector LowerGoal=Axis*D-UpperGoal;
            const FQuat Swing=FQuat::FindBetweenNormals(Arm/U,UpperGoal.GetSafeNormal());
            const FQuat BendRotation=FQuat::FindBetweenNormals(Forearm/L,Swing.UnrotateVector(LowerGoal.GetSafeNormal()));
            // Apply rotations relative to the retargeted pose so any
            // intermediate twist bones retain their authored transforms.
            auto Rotate=[&](int Bone,const FQuat& Change){
                auto& Local=Mesh->BoneSpaceTransforms[Bone];
                const auto Global=Pose[Bone].GetRotation();
                const auto Goal=Local.GetRotation()*Global.Inverse()*Change*Global;
                Local.SetRotation(FQuat::Slerp(Local.GetRotation(),Goal,A.Weight).GetNormalized());
            };
            Rotate(A.Upper,Swing);
            Rotate(A.Lower,BendRotation);
            if(A.Knuckle>=0) {
                // Guide the palm along the forearm instead of leaving a limp wrist.
                const auto Fingers=Pose[A.Knuckle].GetLocation()-Wrist;
                const auto AxisPalm=(Swing*BendRotation).UnrotateVector(LowerGoal.GetSafeNormal());
                const auto Palm=FQuat::FindBetweenNormals(Fingers.GetSafeNormal(),AxisPalm);
                Rotate(A.Hand,FQuat::Slerp(FQuat::Identity,Palm,.63));
            }
        }
    }
};
