#pragma once

// Work in the same normalized coordinates as the grip solver. The solids
// follow the final rendered transforms, including non-uniform scale.
struct FGripShape {
    enum EKind { Box, Cylinder, Ellipsoid };
    EKind Kind=Box;
    FVector Center,Half;
    FQuat Inverse;
    double Bound=0;
    FGripShape(EKind Type,FVector P,FVector Size,FQuat Q)
        : Kind(Type),Center(P),Half(Size*.5),Inverse(Q.Inverse()),Bound(Half.Size()) {}
    double Distance(const FVector& Point) const {
        FVector V=Inverse.RotateVector(Point-Center).GetAbs();
        if(Kind==Cylinder) {
            double R=FMath::Sqrt(FMath::Square(V.X/Half.X)+FMath::Square(V.Y/Half.Y));
            double X=(R-1.)*FMath::Min(Half.X,Half.Y), Z=V.Z-Half.Z;
            return X>0 && Z>0 ? FMath::Sqrt(X*X+Z*Z) : FMath::Max(X,Z);
        }
        if(Kind==Ellipsoid) {
            FVector P=V/Half;
            const double K=P.Size();
            return K<1.e-6?-Half.GetMin():K*(K-1.)/(P/Half).Size();
        }
        FVector D=V-Half;
        return D.GetMax()<=0?D.GetMax():D.ComponentMax(FVector::ZeroVector).Size();
    }
};
using FGripShapes=TArray<FGripShape,TInlineAllocator<56>>;

struct FFingerContact {
    // Three rotating phalanges, two skin samples per segment, and an
    // independent base spread axis (opposition for the thumb).
    int Bone[3]={-1,-1,-1};
    FVector Axis[3],Spread,Tip;
    double Radius=0,Length=0;
    bool Thumb=false;
    struct FAngles { double V[4]={}; };
    FAngles Previous;
    struct FResult { double Before=0,After=0,Gap=100; bool Tested=false; };

    void Init(UPoseableMeshComponent* Body,const TArray<FTransform>& Bind,int S,int Digit,double Unit) {
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        const TCHAR* Names[]={TEXT("Index"),TEXT("Middle"),TEXT("Ring"),TEXT("Little"),TEXT("Thumb")};
        auto Part=[&](const TCHAR* Name) {
            return Body->GetBoneIndex(FName(*(FString(S>0?TEXT("J_Bip_R_"):TEXT("J_Bip_L_"))+Name)));
        };
        int Hand=Part(TEXT("Hand")),Mid=Part(TEXT("Middle1")),First=Part(TEXT("Index1")),Last=Part(TEXT("Little1"));
        if(Last<0) Last=Part(TEXT("Ring1"));
        if(Hand<0 || Mid<0 || First<0 || Last<0) return;
        for(int J=0;J<3;++J) {
            Bone[J]=Part(*FString::Printf(TEXT("%s%d"),Names[Digit],J+1));
            if(Bone[J]<0 || Ref.GetParentIndex(Bone[J])<0 ||
               (J && Ref.GetParentIndex(Bone[J])!=Bone[J-1])) return;
        }
        auto Pos=[&](int I){return Bind[I].GetLocation();};
        FVector Front=(Pos(Mid)-Pos(Hand)).GetSafeNormal();
        FVector Width=Pos(First)-Pos(Last);
        FVector Across=FVector::VectorPlaneProject(Width,Front).GetSafeNormal();
        if(Front.IsZero() || Across.IsZero()) return;
        Thumb=Digit==4;
        double Span=(Pos(Mid)-Pos(Hand)).Size();
        double Spacing=Width.Size()/(Last==Part(TEXT("Little1"))?3.:2.);
        auto A=Pos(Bone[1])-Pos(Bone[0]);
        auto B=Pos(Bone[2])-Pos(Bone[1]);
        if(Span<.01 || A.Size()<.01 || B.Size()<.01) return;
        // Prefer an end marker on rigs exporting one. VRM often ends at
        // the last knuckle, so estimate the remaining pad from the phalanx.
        FVector End=B*(Thumb?.87:.78);
        for(int I=Bone[2]+1;I<Bind.Num();++I) if(Ref.GetParentIndex(I)==Bone[2]) {
            FVector E=Pos(I)-Pos(Bone[2]);
            if(E.Size()>.4*B.Size() && E.Size()<1.6*B.Size() && E.Dot(B)>0) { End=E; break; }
        }
        Tip=Bind[Bone[2]].InverseTransformVector(End);
        Length=(A.Size()+B.Size()+End.Size())*Unit;
        double R=FMath::Clamp(Spacing*.44,Span*.078,Span*.14);
        Radius=R*Unit*(Thumb?1.17:Digit==3?.84:1.);
        const FVector Normal=(Front^Across)*S;
        for(int J=0;J<3;++J) {
            FQuat Q=Bind[Ref.GetParentIndex(Bone[J])].GetRotation();
            FVector Hinge=-S*Across;
            if(Thumb) {
                auto Curl=(B.GetSafeNormal()^Normal).GetSafeNormal();
                if(!Curl.IsZero()) Hinge=Curl;
            }
            Axis[J]=Q.UnrotateVector(Hinge);
            if(!J) Spread=Q.UnrotateVector(Normal);
        }
    }

    FResult Solve(UPoseableMeshComponent* Body,const FGripShapes& Shapes,double Width,
                  double Weight,double Close,double Dt,const FVector* Trigger=nullptr) {
        FResult Out;
        if(Radius<=0 || Weight<.01 || Shapes.IsEmpty()) { Previous={}; return Out; }
        auto& Local=Body->BoneSpaceTransforms;
        const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
        const auto Parent=Body->GetBoneTransform(Ref.GetParentIndex(Bone[0]));
        const double Unit=100./Width;
        auto Stage=[&](const FVector& P){return (P-FVector(0,0,2000))*Unit;};
        const FVector Root=Stage(Parent.TransformPosition(Local[Bone[0]].GetLocation()));
        TArray<const FGripShape*,TInlineAllocator<32>> Nearby;
        for(auto& Shape:Shapes)
            if(FVector::DistSquared(Shape.Center,Root)<FMath::Square(Shape.Bound+Length+Radius+.24))
                Nearby.Add(&Shape);
        if(Nearby.IsEmpty()) { Previous={}; return Out; }
        Out.Tested=true;
        FTransform Base[3]={Local[Bone[0]],Local[Bone[1]],Local[Bone[2]]};
        auto Joint=[&](int J,const FAngles& Angles) {
            FTransform T=Base[J];
            FQuat Q=FQuat(Axis[J],Angles.V[J])*T.GetRotation();
            if(!J) Q=FQuat(Spread,Angles.V[3])*Q;
            T.SetRotation(Q.GetNormalized());
            return T;
        };
        // Minimize penetration first. A small attraction pulls the finger
        // pad toward a nearby surface without snapping an open hand shut.
        auto Score=[&](const FAngles& Angles,double& Depth,double& Gap) {
            Depth=0; Gap=100;
            double Cost=0.;
            FTransform Current=Parent;
            FVector From=Root;
            for(int J=0;J<3;++J) {
                Current=Joint(J,Angles)*Current;
                FVector To=Stage(Current.TransformPosition(J==2?Tip:Base[J+1].GetLocation()));
                const double R=Radius*(1.-.084*J);
                for(double T:{.25,.63,1.}) {
                    FVector Sample=FMath::Lerp(From,To,T);
                    double D=100.;
                    for(auto* Shape:Nearby) {
                        if(FVector::DistSquared(Sample,Shape->Center)>FMath::Square(Shape->Bound+R+.75)) continue;
                        D=FMath::Min(D,Shape->Distance(Sample)-R);
                    }
                    Depth=FMath::Max(Depth,-D);
                    if(J>0) Gap=FMath::Min(Gap,FMath::Abs(D));
                    Cost+=FMath::Square(FMath::Min(0.,D+.035))*18.;
                }
                if(Trigger && J==2) {
                    // Target the distal pad in front of the moving switch.
                    // A generic nearest surface can be the barrel instead.
                    const FVector Pad=FMath::Lerp(From,To,.65);
                    Cost+=1.15*FMath::Min(5.,FVector::DistSquared(Pad,*Trigger));
                }
                From=To;
            }
            Cost+=.21*Close*FMath::Square(FMath::Min(.65,Gap));
            for(int J=0;J<4;++J)
                Cost+=.033*FMath::Square(Angles.V[J])+.045*FMath::Square(Angles.V[J]-Previous.V[J]);
            return Cost;
        };
        FAngles A;
        double Gap,Depth;
        double Best=Score(A,Out.Before,Gap);
        Out.Gap=Gap;
        if(Out.Before<.0001 && (Gap>.66 || Close<.06) &&
           FMath::Abs(Previous.V[0])+FMath::Abs(Previous.V[1])+FMath::Abs(Previous.V[2])+FMath::Abs(Previous.V[3])<.001) return Out;
        auto Try=[&](const FAngles& Trial) {
            double C=Score(Trial,Depth,Gap);
            if(C<Best) { A=Trial; Best=C; }
        };
        // Limit extension as the original finger pose opens. Start on the
        // outside of a narrow handle even if the initial bend crossed it.
        const double Flex=Thumb?1.:FMath::Clamp(.1+Close*1.45,.16,1.);
        const double Upper[]={Trigger?.22:.49,.60,.46,Thumb?.65:Trigger?.12:.24};
        const double Lower[]={Trigger?-.15:-.80*Flex,Trigger?-.33:-1.06*Flex,
                              Trigger?-.26:-.66*Flex,Thumb?-.65:Trigger?-.12:-.24};
        Try(Previous);
        if(Out.Before>.12) {
            FAngles Open;
            Open.V[0]=Lower[0]*Weight;
            Open.V[1]=Lower[1]*Weight*.7;
            Try(Open);
        }
        for(double Step:{.33,.15,.064,.027}) {
            if(Step>.07 && Best<.012 && Out.Before<.07) continue;
            for(int J:{0,3,1,2}) {
                FAngles Start=A;
                for(double Sign:{-1.,1.}) {
                    auto Test=Start;
                    Test.V[J]=FMath::Clamp(Start.V[J]+Sign*Step,Lower[J]*Weight,Upper[J]*Weight);
                    Try(Test);
                }
            }
        }
        // Damped release and bounded angular velocity prevent flicker
        // when a fingertip grazes a moving edge.
        for(int J=0;J<4;++J) {
            const double Limit=Dt*(Out.Before>.04?10.:6.);
            A.V[J]=FMath::Clamp(Previous.V[J]+FMath::Clamp(A.V[J]-Previous.V[J],-Limit,Limit),Lower[J]*Weight,Upper[J]*Weight);
        }
        Score(A,Out.After,Out.Gap);
        for(int J=0;J<3;++J) Local[Bone[J]]=Joint(J,A);
        Previous=A;
        return Out;
    }
};
