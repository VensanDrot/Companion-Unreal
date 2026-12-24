#include "AvatarLife.h"
#include "CompanionData.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/MorphTarget.h"
#include "Materials/MaterialInterface.h"

const TCHAR* FAvatarLife::Label(int Index) {
    static const TCHAR* Names[]={TEXT("Auto"),TEXT("Neutral"),TEXT("Smile"),TEXT("Joy"),
        TEXT("Surprise"),TEXT("Angry"),TEXT("Sorrow"),TEXT("Wink"),TEXT("Blink")};
    return Names[FMath::Clamp(Index,0,8)];
}

void FAvatarLife::Init(UPoseableMeshComponent* Mesh) {
    *this=FAvatarLife{};
    auto* Asset=Cast<USkeletalMesh>(Mesh->GetSkinnedAsset());
    if(!Asset) return;
    const auto Path=Asset->GetPathName();
    const FString Prefix=TEXT("/Game/Private/Life/V");
    if(!Path.StartsWith(Prefix)) {
        // A GLB may have joint chains but no spring metadata. Only infer
        // unambiguous accessory links. Keep face and material handling off.
        const auto& Ref=Asset->GetRefSkeleton();
        const int Num=Ref.GetNum();
        ByBone.Init(-1,Num);
        Global.SetNum(Num);
        TArray<int> Children;
        Children.Init(0,Num);
        for(int I=1;I<Num;++I) if(Ref.GetParentIndex(I)>=0) ++Children[Ref.GetParentIndex(I)];
        for(int E=1;E<Num;++E) {
            int B=Ref.GetParentIndex(E);
            if(B<=0 || Children[B]!=1 || Ref.GetParentIndex(B)<0) continue;
            const FString Name=Ref.GetBoneName(B).ToString();
            const FString Child=Ref.GetBoneName(E).ToString();
            EType Type=Name.Contains(TEXT("FoxTail")) || Name.StartsWith(TEXT("Tail"))?Tail:
                Name.Contains(TEXT("Hair"))?Hair:
                Name.Contains(TEXT("CatEar")) || Name.Contains(TEXT("BunnyEar"))?Ear:Accessory;
            if(Type==Accessory || Child.StartsWith(TEXT("J_Bip_"))) continue;
            int Prior=ByBone[Ref.GetParentIndex(B)];
            int Depth=Prior>=0 && Joints[Prior].Type==Type?Joints[Prior].Depth+1:0;
            ByBone[B]=Joints.Add(FJoint{B,E,Depth,Type,Type==Tail?.8:1.,.5,Type==Tail?2.2:1.6,
                Name.Contains(TEXT("_L_"))?-1.:1.});
        }
        UE_LOG(LogTemp,Display,TEXT("LIFE inferred accessory links=%d"),Joints.Num());
        return;
    }
    FString Key=Path.Mid(Prefix.Len(),16);
    FString Folder=Prefix+Key+TEXT("/");
    TArray<FString> Lines;
    if(!FFileHelper::LoadFileToStringArray(Lines,*(CompanionDataDir()/("Motion_"+Key+".txt")))) return;
    Head=Mesh->GetBoneIndex("J_Bip_C_Head");
    Neck=Mesh->GetBoneIndex("J_Bip_C_Neck");
    EyeL=Mesh->GetBoneIndex("J_Adj_L_FaceEye");
    EyeR=Mesh->GetBoneIndex("J_Adj_R_FaceEye");
    int Count=Mesh->GetNumBones();
    ByBone.Init(-1,Count);
    Global.SetNum(Count);
    const auto& Skeleton=Asset->GetRefSkeleton();
    TArray<FTransform> Rest=Skeleton.GetRefBonePose();
    for(int I=0;I<Count;++I) {
        int Parent=Skeleton.GetParentIndex(I);
        if(Parent>=0) Rest[I]=Rest[I]*Rest[Parent];
    }
    int& Toon=ToonCount;
    int& Ink=OutlineCount;
    for(const auto& Line:Lines) {
        TArray<FString> F;
        Line.ParseIntoArrayWS(F);
        if(F.Num()==8 && F[0]=="S") {
            int B=Mesh->GetBoneIndex(*F[2]), E=Mesh->GetBoneIndex(*F[3]);
            if(B<=0 || E<0 || Asset->GetRefSkeleton().GetParentIndex(E)!=B) continue;
            EType Type=F[1]=="Hair"?Hair:F[1]=="CatEar"?Ear:F[1]=="FoxTail"?Tail:Accessory;
            ByBone[B]=Joints.Add(FJoint{B,E,FCString::Atoi(*F[7]),Type,
                FCString::Atod(*F[4]),FCString::Atod(*F[5]),FCString::Atod(*F[6]),F[2].Contains("_L_")?-1.:1.});
        } else if(F.Num()==6 && F[0]=="K") {
            int B=Mesh->GetBoneIndex(*F[2]), Source=Mesh->GetBoneIndex(*F[3]);
            if(B<=0 || Source<0 || Skeleton.GetParentIndex(B)<0) continue;
            const auto& Parent=Rest[Skeleton.GetParentIndex(B)];
            // Infer the rest direction after Interchange axis conversion.
            FVector Axis=Parent.GetRotation().UnrotateVector(Rest[Source].GetLocation()-Rest[B].GetLocation()).GetSafeNormal();
            if(F[1]=="roll") Axis=F[4]=="X"?FVector::ForwardVector:F[4]=="Y"?FVector::UpVector:FVector::RightVector;
            Helpers.Add({B,Source,F[1]=="aim",F[1]=="roll",Axis,FCString::Atod(*F[5])});
        } else if(F.Num()==6 && F[0]=="C") {
            int B=Mesh->GetBoneIndex(*F[1]);
            if(B>=0) Colliders.Add(FCollider{B,FVector(FCString::Atod(*F[2]),FCString::Atod(*F[3]),FCString::Atod(*F[4])),FCString::Atod(*F[5])});
        } else if(F.Num()==3 && F[0]=="M") {
            ++ExpectedToon;
            if(F[2]=="1") ++ExpectedOutline;
            int Slot=FCString::Atoi(*F[1]);
            if(Slot<0 || Slot>=Mesh->GetNumMaterials()) continue;
            auto Load=[&](FString Stem){
                FString Name=Stem+F[1];
                return LoadObject<UMaterialInterface>(nullptr,*(Folder+Name+"."+Name));
            };
            if(auto* Mat=Load("Toon")) { Mesh->SetMaterial(Slot,Mat); ++Toon; }
            if(F[2]=="1") if(auto* Outline=Load("Ink")) { Mesh->SetOverlayMaterial(Outline,true,Slot); ++Ink; }
        }
    }
    // A sparse VRM can have anonymous, untagged strands. Only use long,
    // single-child branches off the head or centre of the pelvis, and only
    // constrain them against the floor. Never bend a mapped humanoid chain.
    Sparse=Joints.Num()<2;
    if(Sparse) {
        const int Hips=Mesh->GetBoneIndex("J_Bip_C_Hips");
        const int L=Mesh->GetBoneIndex("J_Bip_L_UpperLeg"),R=Mesh->GetBoneIndex("J_Bip_R_UpperLeg");
        TArray<int> Child;
        Child.Init(-1,Count);
        for(int I=1;I<Count;++I) {
            int P=Skeleton.GetParentIndex(I);
            if(P>=0) Child[P]=Child[P]==-1?I:-2;
        }
        const double Height=Asset->GetBounds().BoxExtent.Z*2.;
        for(int B=1;B<Count;++B) {
            int P=Skeleton.GetParentIndex(B);
            if(P<0 || (P!=Head && P!=Hips)) continue;
            if(P==Hips && L>=0 && R>=0) {
                FVector Across=(Rest[R].GetLocation()-Rest[L].GetLocation()).GetSafeNormal();
                if(FMath::Abs((Rest[B].GetLocation()-Rest[P].GetLocation())|Across)>.035*Height) continue;
            }
            int Last=B,N=0;
            double Length=0.;
            for(;Last>=0;Last=Child[Last]) {
                const FString Name=Mesh->GetBoneName(Last).ToString();
                if(ByBone[Last]>=0 || Name.StartsWith(TEXT("J_Bip_")) || Name.StartsWith(TEXT("J_Adj_"))) {
                    Last=-1; break;
                }
                if(Child[Last]<0) break;
                Length+=FVector::Distance(Rest[Last].GetLocation(),Rest[Child[Last]].GetLocation());
                ++N;
            }
            if(Last<0 || Child[Last]!=-1 || N<2 || Length<Height*(P==Head?.075:.20)) continue;
            for(int I=B;I!=Last;I=Child[I])
                ByBone[I]=Joints.Add(FJoint{I,Child[I],0,P==Head?Hair:Tail,1.,.5,Height*.026,1.,true});
        }
    }
    UE_LOG(LogTemp,Display,TEXT("LIFE limb helpers=%d"),Helpers.Num());
    SphereCenters.SetNum(Colliders.Num());
    const auto& Morphs=Asset->GetMorphTargets();
    Mesh->MorphTargetWeights.Init(0.f,Morphs.Num());
    for(FName Name: {FName("LifeFun"),FName("LifeJoy"),FName("LifeSurprised"),FName("LifeAngry"),
        FName("LifeSorrow"),FName("LifeBlinkL"),FName("LifeBlink"),FName("LifeA"),FName("LifeI"),FName("LifeU"),FName("LifeE"),FName("LifeO")}) {
        int Slot=Morphs.IndexOfByPredicate([Name](const auto& M){return M && M->GetFName()==Name;});
        Expressions.Add(Slot);
    }
    Weights.Init(0.f,Expressions.Num());
    Enabled=Head>=0;
    int Faces=0;
    for(int Id:Expressions) if(Id>=0) ++Faces;
    UE_LOG(LogTemp,Display,TEXT("LIFE springs=%d spheres=%d morphs=%d faces=%d toon=%d outlines=%d"),
        Joints.Num(),Colliders.Num(),Morphs.Num(),Faces,Toon,Ink);
}

void FAvatarLife::Face(UPoseableMeshComponent* Mesh, double Dt, int Mood, int Motion) {
    if(Clock>BlinkAt+.25) BlinkAt=Clock+Random.FRandRange(2.4f,5.2f);
    double T=Clock-BlinkAt;
    double Blink=FMath::SmoothStep(0.,.07,T)*(1.-FMath::SmoothStep(.09,.21,T));
    float Desired[12]={};
    if(Mood==0) {
        double Phase=FMath::Fmod(Clock,18.);
        Desired[0]=.12+.42*FMath::SmoothStep(2.,3.,Phase)*(1-FMath::SmoothStep(5.,7.,Phase));
        if(Motion==4 || Motion==8) { Desired[0]=0;Desired[2]=Motion==4?.55f:.78f; }
        if(Motion==2 || Motion==5) Desired[0]=.48f;
        if(Phase>12 && Phase<15 && Motion<4) Desired[1]=.65*FMath::Sin((Phase-12)*PI/3.);
    } else if(Mood>=2 && Mood<=8) Desired[Mood-2]=1;
    if(Mood==0 && PlaySmile>0.) {
        Desired[0]=FMath::Max(Desired[0],float(.8*PlaySmile));
        Desired[1]*=1.-PlaySmile;
    }
    if(Mood!=1 && Mood!=7 && Mood!=8) Desired[6]=Blink*(1.-Desired[1]);
    if(TalkMood>=0) {
        for(int I=0;I<6;++I) Desired[I]=0;
        switch(TalkMood) {
            case 1: Desired[0]=.54f; break;
            case 2: Desired[1]=.73f; break;
            case 3: Desired[2]=.74f; break;
            case 4: Desired[3]=.57f; break;
            case 5: Desired[4]=.55f; break;
            case 6: Desired[0]=.71f; break;
            default: Desired[0]=.09f; break;
        }
        Desired[6]=Blink*(1.-Desired[1]);
        // VRM mood expressions may already include an open mouth.
        for(int I=0;I<5;++I) Desired[I]*=1.f-.52f*Mouth;
        int Slot=7+FMath::Clamp(Vowel,0,4);
        if(Expressions[Slot]<0) Slot=7;
        Desired[Slot]=Mouth;
    }
    const auto& Targets=CastChecked<USkeletalMesh>(Mesh->GetSkinnedAsset())->GetMorphTargets();
    Mesh->ActiveMorphTargets.Reset();
    for(int I=0;I<Expressions.Num();++I) {
        int Index=Expressions[I];
        if(!Targets.IsValidIndex(Index)) continue;
        float A=Dt<=0 ? 1.f : 1.f-FMath::Exp(-Dt*(I==6?80.:I>=7?39.:11.));
        Weights[I]=FMath::Lerp(Weights[I],Desired[I],A);
        Mesh->MorphTargetWeights[Index]=Weights[I];
        if(Weights[I]>.0001f) Mesh->ActiveMorphTargets.Add(Targets[Index],Index);
    }
    Mesh->MarkRenderDynamicDataDirty();
}

void FAvatarLife::Apply(UPoseableMeshComponent* Mesh, double Dt, int Mood, int Motion, bool Physics, bool Idle) {
    if(!Enabled && Joints.IsEmpty()) return;
    auto& Local=Mesh->BoneSpaceTransforms;
    if(Local.Num()!=ByBone.Num()) return;
    const auto& Ref=Mesh->GetSkinnedAsset()->GetRefSkeleton();
    const auto& Bind=Ref.GetRefBonePose();
    Dt=FMath::Clamp(Dt,0.,.05);
    Clock+=Dt;
    if(Enabled) Face(Mesh,Dt,Mood,Motion);
    if(!Helpers.IsEmpty()) {
        // Helper bones are separate branches of the skeleton. Evaluate
        // against the final limb pose before integrating attached springs.
        for(int I=0;I<Local.Num();++I) {
            int Parent=Ref.GetParentIndex(I);
            Global[I]=Parent<0?Local[I]:Local[I]*Global[Parent];
        }
        for(const FHelper& H:Helpers) {
            auto& Bone=Local[H.Bone];
            const auto& Rest=Bind[H.Bone].GetRotation();
            FQuat Goal;
            if(H.Aim) {
                const auto& Parent=Global[Ref.GetParentIndex(H.Bone)];
                auto Direction=Parent.InverseTransformPosition(Global[H.Source].GetLocation())-Bone.GetLocation();
                if(H.Axis.IsNearlyZero() || !Direction.Normalize()) continue;
                Goal=FQuat::FindBetweenNormals(H.Axis,Direction)*Rest;
            } else {
                auto Delta=Bind[H.Source].GetRotation().Inverse()*Local[H.Source].GetRotation();
                if(H.Roll) Delta=FQuat(H.Axis,Delta.GetTwistAngle(H.Axis));
                Goal=Rest*Delta;
            }
            Bone.SetRotation(FQuat::Slerp(Rest,Goal,H.Weight).GetNormalized());
        }
    }
    if(!Physics) {Reset=true;return;}
    if(Clock>FlickAt+.58) FlickAt=Clock+Random.FRandRange(1.6f,4.4f);
    if(Enabled && Idle && !Looking) {
        double Gaze=FMath::Sin(Clock*1.32)+.4*FMath::Sin(Clock*2.5);
        Local[Head].ConcatenateRotation(FRotator(1.4*FMath::Sin(Clock*1.7),3*Gaze,2*FMath::Sin(Clock*1.17)).Quaternion());
        if(Neck>=0) Local[Neck].ConcatenateRotation(FRotator(.9*FMath::Sin(Clock*1.7),0,0).Quaternion());
        for(int I:{EyeL,EyeR}) if(I>=0)
            Local[I].ConcatenateRotation(FRotator(0,2.6*FMath::Sin(Clock*1.32+.4),0).Quaternion());
    }
    // Pose body colliders before moving any strand, irrespective of bone order.
    auto Compose=[&](int I) {
        int P=Ref.GetParentIndex(I);
        Global[I]=P<0?Local[I]:Local[I]*Global[P];
    };
    for(int I=0;I<Local.Num();++I) Compose(I);
    for(int I=0;I<Colliders.Num();++I) {
        const auto& C=Colliders[I];
        SphereCenters[I]=Global[C.Bone].TransformPosition(C.Offset);
    }
    for(int I=0;I<Local.Num();++I) {
        Compose(I);
        if(ByBone[I]<0) continue;
        auto& J=Joints[ByBone[I]];
        if(J.GroundOnly && SupportPlane==-DBL_MAX) continue;
        const auto Origin=Global[I].GetLocation();
        const auto Vector=Global[I].TransformVector(Bind[J.End].GetLocation());
        const double Len=Vector.Size();
        if(Len<.01) continue;
        const auto Rest=Vector/Len;
        auto Goal=Rest;
        const auto Parent=Global[Ref.GetParentIndex(I)].GetRotation();
        if(J.GroundOnly) {
            J.Tip=Origin+Vector;
            J.Velocity=FVector::ZeroVector;
        } else if(J.Type==Tail) {
            const double Wave=Clock*(Motion==2?4.6:2.4)-.58*J.Depth;
            double Lift=J.Depth==0?19.:J.Depth==1?6.:-1.;
            Lift+=4.*FMath::Sin(Wave+.8);
            double Swing=(J.Depth==0?23.:7.)*FMath::Sin(Wave);
            if(Motion==8) Lift+=4.;
            double Burst=Clock-SwishAt-J.Depth*.055;
            if(Burst>0 && Burst<1.25) {
                double Envelope=FMath::Sin(PI*Burst/1.25);
                Swing+=Envelope*FMath::Sin(Burst*12)*(J.Depth?10.:39.);
                Lift+=Envelope*(J.Depth?1.:12.);
            }
            auto Q=FQuat(FVector::UpVector,FMath::DegreesToRadians(Swing))*FQuat(FVector::ForwardVector,FMath::DegreesToRadians(Lift));
            Goal=(Parent*Q*Parent.Inverse()).RotateVector(Rest);
        } else if(J.Type==Ear) {
            double T=Clock-FlickAt-(J.Side>0?.09:0.);
            double Twitch=T>0 && T<.48?FMath::Sin(29*T)*FMath::Exp(-T*7)*34.:0.;
            double Fold=Mood==6?23.:Motion==8?14.:0.;
            double A=J.Side*(Twitch+Fold+3*FMath::Sin(Clock*2.2+J.Side));
            Goal=(Parent*FQuat(FVector::RightVector,FMath::DegreesToRadians(A))*Parent.Inverse()).RotateVector(Rest);
        } else if(J.Type==Hair) {
            // Long locks fall independently as the neck turns or tips.
            // Retain the authored curve near the scalp and on short bangs.
            double Pull=Len>7. ? (.15+.19*J.Depth)*FMath::Clamp(1.25+Rest.Z,.25,1.) : .025;
            Goal=(Rest+FVector(.02*FMath::Sin(Clock*2.1+I*.13),.01,-Pull)).GetSafeNormal();
        }
        // Damped tip in component space. Angular limits keep extreme input and
        // jumps in the timeline from folding a strand through the face.
        auto Target=Origin+Goal*Len;
        if(Reset || FVector::Dist(J.Tip,Target)>Len*3.+20.) {
            J.Tip=Target;
            J.Velocity=FVector::ZeroVector;
        }
        int Steps=FMath::Max(1,FMath::CeilToInt(Dt*120.));
        const double H=Dt/Steps;
        double Omega=(J.Type==Ear?40.:J.Type==Tail?22.:30.)*FMath::Sqrt(J.Stiffness);
        for(int K=0;K<Steps;++K) {
            auto Prior=J.Tip;
            J.Velocity+=(Target-J.Tip)*(Omega*Omega*H);
            J.Velocity*=FMath::Exp(-Omega*(.96+J.Drag)*H);
            J.Tip+=H*J.Velocity;
            if(!J.GroundOnly && J.Type==Hair) for(int C=0;C<Colliders.Num();++C) {
                auto Offset=J.Tip-SphereCenters[C];
                // Respect the initial clearance of strands authored against the scalp.
                double Radius=FMath::Min(Colliders[C].Radius+J.Radius,FVector::Distance(Target,SphereCenters[C]));
                if(Offset.SizeSquared()<Radius*Radius) J.Tip=SphereCenters[C]+Offset.GetSafeNormal()*Radius;
            }
            auto Axis=(J.Tip-Origin).GetSafeNormal();
            double Limit=J.Type==Hair?(Len>7.?.21:.14):J.Type==Tail?.32:.38;
            Axis=(Goal+(Axis-Goal).GetClampedToMaxSize(Limit)).GetSafeNormal();
            // Floor contact during rolls, freezes and seated floor work.
            // Slide along the plane without shortening a strand or lifting
            // the avatar by the tail. Keep the previous tangent at a pole.
            if(SupportPlane>-DBL_MAX && (J.Type==Tail || J.Type==Hair || J.Type==Ear)) {
                double Clearance=FMath::Max(J.Radius,J.Type==Tail?FMath::Max(3.5,TailClearance):1.6);
                double MinZ=FMath::Clamp((SupportPlane+Clearance-Origin.Z)/Len,-1.,1.);
                if(Axis.Z<MinZ) {
                    FVector Tangent=Axis.GetSafeNormal2D();
                    auto Earlier=(Prior-Origin).GetSafeNormal2D();
                    if(Axis.Size2D()<.24 && !Earlier.IsNearlyZero()) Tangent=Earlier;
                    if(Tangent.IsNearlyZero()) Tangent=FVector::RightVector;
                    Axis=Tangent*FMath::Sqrt(1.-MinZ*MinZ)+FVector::UpVector*MinZ;
                }
            }
            J.Tip=Origin+Len*Axis;
            if(H>0) J.Velocity=FVector::VectorPlaneProject((J.Tip-Prior)/H,Axis).GetClampedToMaxSize(350.);
        }
        auto Delta=FQuat::FindBetweenNormals(Rest,(J.Tip-Origin).GetSafeNormal());
        Peak[J.Type]=FMath::Max(Peak[J.Type],FMath::RadiansToDegrees(Delta.GetAngle()));
        Local[I].SetRotation((Parent.Inverse()*Delta*Parent*Local[I].GetRotation()).GetNormalized());
        Compose(I);
    }
    Reset=false;
}
