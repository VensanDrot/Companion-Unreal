#pragma once

// Solve two links in component space after locomotion, retaining the
// retargeter's rotations on any intermediate twist bones.
inline void PoseDesktopProps(const FTravel& T,UPoseableMeshComponent* Body,TArray<FTransform>& Pose,const TArray<FTransform>& Bind,
                             double Width,double BindYaw,FInteractionRig& Rig,const FPocketActivity& Hands) {
    auto& FullBody=Rig.Full;
    const FChairCue Cue(T.ChairProgress);
    const double Pull=Cue.Reach;
    const auto& Ladder=T.Climb;
    const auto& Pocket=T.Pocket;
    if(Pull<=0 && Ladder.Blend<=0 && !Pocket.Active() && Rig.LapWeight[0]<=0 && Rig.LapWeight[1]<=0) return;
    FTransform Foot[2];
    for(int I=0;I<2;++I) if(FullBody.Ready) Foot[I]=Pose[FullBody.Goals[I+2].Bone];
    FullBody.Solve(Body,Pose,Hands,Width,T.Seat);
    const FVector Right=FRotator(0,BindYaw,0).RotateVector(FVector::ForwardVector);
    const FVector Up=FVector::UpVector;
    const FVector Forward=Right^Up;
    const double Z=Body->GetComponentLocation().Z-2000.;
    for(int S:{-1,1}) {
        FString Prefix=S>0?TEXT("J_Bip_R_"):TEXT("J_Bip_L_");
        auto Index=[&](const TCHAR* Part){return Body->GetBoneIndex(FName(*(Prefix+Part)));};
        const auto& H=Hands.Hand(S);
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        FQuat Orientation=H.Alignment;
        bool Aligned=H.Aligned;
        auto Solve=[&](bool Arm,FVector Dest,FVector Pole,double Weight) {
            int A=Index(Arm?TEXT("UpperArm"):TEXT("UpperLeg"));
            int B=Index(Arm?TEXT("LowerArm"):TEXT("LowerLeg"));
            int C=Index(Arm?TEXT("Hand"):TEXT("Foot"));
            if(A<0 || B<0 || C<0) return;
            const FVector P=Pose[A].GetLocation(), U=Pose[B].GetLocation()-P;
            const FVector V=Pose[C].GetLocation()-Pose[B].GetLocation();
            const double L=U.Size(), R=V.Size();
            if(L<.1 || R<.1) return;
            FVector Axis=Dest-P;
            const bool Plant=!Arm && Ladder.Blend<=0;
            // Measure before normalization. A planted target uses the full
            // limb length, while a free hand eases into extension.
            double D=Plant?FMath::Clamp(Axis.Size(),FMath::Abs(L-R)+.0001,L+R-.0001):
                FMath::Clamp(Axis.Size(),FMath::Abs(L-R)+.01,(L+R)*.992);
            if(Arm) {
                // Ease into extension. A hard reach limit makes the elbow
                // change speed abruptly as the wrist crosses that limit.
                double Span=L+R, Soft=.13*Span, Start=Span-Soft;
                if(D>Start) D=Span-Soft*FMath::Exp(-(Axis.Size()-Start)/Soft);
            }
            if(!Axis.Normalize()) return;
            double Along=(L*L-R*R+D*D)/(2.*D);
            if(Plant) {
                const FVector Plane=FVector::VectorPlaneProject(U,Axis);
                if(!Plane.IsNearlyZero()) Pole=Plane;
            }
            FVector Elbow=Axis*Along+FVector::VectorPlaneProject(Pole,Axis).GetSafeNormal()*
                FMath::Sqrt(FMath::Max(0.,L*L-Along*Along));
            FQuat Q=FQuat::FindBetweenNormals(U/L,Elbow.GetSafeNormal());
            FQuat Bend=FQuat::FindBetweenNormals(V/R,Q.UnrotateVector((D*Axis-Elbow).GetSafeNormal()));
            auto Turn=[&](int Bone,FQuat Change) {
                auto& Local=Body->BoneSpaceTransforms[Bone];
                auto World=Pose[Bone].GetRotation();
                auto New=Local.GetRotation()*World.Inverse()*Change*World;
                Local.SetRotation(FQuat::Slerp(Local.GetRotation(),New,Weight).GetNormalized());
            };
            if(Arm && Aligned && Ref.GetParentIndex(C)==B) {
                // Distribute pronation along the forearm. Twisting the hand
                // alone pinches the sleeve and makes the glove look broken.
                FQuat Rest=Q*Bend*Pose[B].GetRotation()*Ref.GetRefBonePose()[C].GetRotation();
                FQuat Roll=Orientation*Rest.Inverse();
                FVector Line=(D*Axis-Elbow).GetSafeNormal();
                const double Axial=FVector(Roll.X,Roll.Y,Roll.Z)|Line;
                const double Twist=FMath::UnwindRadians(2.*FMath::Atan2(Axial,Roll.W));
                double Amount=FMath::Clamp(Twist*.74,-1.47,1.47);
                // Suppress branch switching near the 180-degree singularity.
                Amount*=1.-FMath::SmoothStep(2.62,double(PI),FMath::Abs(Twist));
                Bend=FQuat(Q.UnrotateVector(Line),Amount)*Bend;
            }
            Turn(A,Q);
            Turn(B,Bend);
            if(!Arm) {
                // Point each boot toward the rungs rather than retaining
                // the idle clip's outward-facing stance.
                FQuat Shoe=Bind[C].GetRotation();
                int Toe=Index(TEXT("ToeBase"));
                if(Toe>=0) {
                    FVector Neutral=(Bind[Toe].GetLocation()-Bind[C].GetLocation()).GetSafeNormal2D();
                    if(!Neutral.IsNearlyZero()) Shoe=FQuat::FindBetweenNormals(Neutral,Forward)*Shoe;
                }
                if(Plant) Shoe=Foot[S>0?1:0].GetRotation();
                Turn(C,(Q*Bend).Inverse()*Shoe*Pose[C].GetRotation().Inverse());
            } else if(Aligned) {
                Turn(C,(Q*Bend).Inverse()*Orientation*Pose[C].GetRotation().Inverse());
            }
        };
        // A bench take may place the hands in mid-air when retargeted.
        // Use the actual thigh and knuckle frames, then lift from this pose
        // for a prop. The free hand keeps its own independent lap contact.
        const int SideIndex=S>0?1:0;
        const double Seat=Rig.LapWeight[SideIndex];
        if(Seat>0) {
            const int A=Index(TEXT("UpperLeg")),B=Index(TEXT("LowerLeg")),W=Index(TEXT("Hand"));
            const int M=Index(TEXT("Middle1")),I=Index(TEXT("Index1")),J=Index(TEXT("Little1"));
            if(A>=0 && B>=0 && W>=0 && M>=0 && I>=0 && J>=0) {
                const auto& Key=Rig.Lap[SideIndex];
                const auto Thigh=Pose[B].GetLocation()-Pose[A].GetLocation();
                const auto Along=Thigh.GetSafeNormal();
                const auto Top=FVector::VectorPlaneProject(Up,Along).GetSafeNormal();
                const auto Palm=Bind[M].GetLocation()-Bind[W].GetLocation();
                const auto Cross=Bind[I].GetLocation()-Bind[J].GetLocation();
                const auto Aim=(Along*.47+Forward*.53-Right*S*FMath::Clamp(Key.Inward+.10,.04,.32)
                              +Top*FMath::Clamp(Key.Pitch,-.11,.08)).GetSafeNormal();
                const auto Across=-S*Right+Top*FMath::Clamp(Key.Roll*.51,.06,.3);
                if(!Top.IsZero() && !(Palm^Cross).IsNearlyZero() && !(Aim^Across).IsNearlyZero()) {
                    Orientation=FRotationMatrix::MakeFromXY(Aim,Across).ToQuat()*
                        FRotationMatrix::MakeFromXY(Palm,Cross).ToQuat().Inverse()*Bind[W].GetRotation();
                    Aligned=true;
                    FVector Target=Pose[A].GetLocation()+Thigh*FMath::Clamp(Key.Slide,.48,.66)+
                        Top*(Thigh.Size()*.193+Palm.Size()*.14)+Right*S*Thigh.Size()*.022;
                    Solve(true,Target,Right*S*.54-Up-Forward*.6,Seat);
                    if(H.Weight>0) {
                        for(int K=0;K<Pose.Num();++K) {
                            int Parent=Ref.GetParentIndex(K);
                            const auto& L=Body->BoneSpaceTransforms[K];
                            Pose[K]=Parent>=0?L*Pose[Parent]:L;
                        }
                    }
                }
            }
        }
        if(H.Weight>0) {
            Orientation=H.Alignment;
            Aligned=H.Aligned;
            FVector D=FVector(0,0,2000)+H.Point*(Width*.01);
            FVector Pole=Ladder.Blend>0 ? Right*S*.7-Up-Forward*.45 : Right*S*.54-Up-Forward*.24;
            if(H.Trigger>0) Pole=FMath::Lerp(Pole,Forward*.52-Up+Right*S*.18,H.Trigger);
            Solve(true,Body->GetComponentTransform().InverseTransformPosition(D),Pole,H.Weight);
        }
        if(Ladder.Blend>0) {
            double Swing;
            double Height=Ladder.Lift(S,false,Swing);
            FVector D=Right*(S*.116)+Forward*(.122-.078*Swing)+Up*Height;
            Solve(false,D*Width-Up*Z,Forward+Right*(S*.22),Ladder.Blend);
        } else if(FullBody.Ready && T.Seat<.01 && (Hands.Main.Weight>0 || Hands.Other.Weight>0)) {
            const int Side=S>0?1:0;
            const FVector Goal=Foot[Side].GetLocation();
            Solve(false,Goal,Forward,1.);
            if(T.PocketTest) {
                FTransform Check=FTransform::Identity;
                for(int B=FullBody.Goals[Side+2].Bone;B>=0;B=Ref.GetParentIndex(B))
                    Check=Check*Body->BoneSpaceTransforms[B];
                FullBody.MaxSlip=FMath::Max(FullBody.MaxSlip,FVector::Distance(Check.GetLocation(),Goal)*100./Width);
            }
        }
    }
}
