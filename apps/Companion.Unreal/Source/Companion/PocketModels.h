#pragma once
#include "PocketActivity.h"
#include "PocketCanopy.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

// Reuse a small pool of movable parts. No asset loads, object construction
// or collision queries on the frame that a portal opens.
struct FPocketModels {
    struct FPart {
        UStaticMeshComponent* Mesh=nullptr;
        bool Solid=true;
        UMaterialInstanceDynamic* Material=nullptr;
        FColor Tint=FColor::Transparent;
    };
    FPocketCanopy Canopy;
    TArray<FPart> Parts;
    UStaticMesh *Ball=nullptr,*Box=nullptr,*Tube=nullptr;
    int Used=0,Visible=0;
    double Scale=1;
    void Build(AActor* Stage,USceneCaptureComponent2D* Camera) {
        Ball=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        Box=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
        Tube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
        auto* Mat=LoadObject<UMaterial>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        Canopy.Build(Stage,Camera,Mat);
        for(int I=0;I<40;++I) {
            auto* M=NewObject<UStaticMeshComponent>(Stage);
            Stage->AddInstanceComponent(M);
            M->SetMobility(EComponentMobility::Movable);
            M->SetStaticMesh(I%3==0?Ball:I%3==1?Box:Tube);
            M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            M->SetCastShadow(false);
            M->SetVisibility(false);
            M->SetMaterial(0,Mat);
            auto* MID=M->CreateDynamicMaterialInstance(0);
            M->RegisterComponent();
            Camera->ShowOnlyComponent(M);
            Parts.Add(FPart{M,true,MID});
        }
    }
    void Part(UStaticMesh* Shape,FVector P,FVector Size,FColor Color,FQuat Q=FQuat::Identity) {
        if(Size.GetMin()<.001 || !Parts.IsValidIndex(Used)) return;
        auto& Slot=Parts[Used++];
        Slot.Solid=true;
        auto* M=Slot.Mesh;
        if(M->GetStaticMesh()!=Shape) M->SetStaticMesh(Shape);
        if(Color!=Slot.Tint && Slot.Material) {
            Slot.Material->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Color));
            Slot.Tint=Color;
        }
        M->SetWorldTransform(FTransform(Q,FVector(0,0,2000)+P*Scale,Size*(Scale*.01)));
        if(!M->IsVisible()) M->SetVisibility(true);
    }
    void Rod(FVector A,FVector B,double D,FColor C) {
        Part(Tube,(A+B)*.5,FVector(D,D,(A-B).Size()),C,FRotationMatrix::MakeFromZ(B-A).ToQuat());
    }
    void Draw(const FPocketActivity& P,double Width) {
        Used=0;
        Scale=Width*.01;
        const bool Show=P.Active() && P.Item==FPocketActivity::Parasol && P.Size>.001;
        if(Show!=Canopy.Mesh->IsVisible()) Canopy.Mesh->SetVisibility(Show);
        if(P.Active()) DrawActive(P);
        for(int I=Used;I<Visible;++I) Parts[I].Mesh->SetVisibility(false);
        Visible=Used;
    }

    void DrawActive(const FPocketActivity& P) {
        const FColor Ink(25,27,54),Milk(255,242,211),Gold(255,179,66),Mint(80,255,206),Sea(24,156,158),
            Rose(252,89,120),Plum(101,53,128),Berry(173,52,95),Paper(255,234,187);
        const double S=P.Side, K=P.Size,U=P.T();
        if(P.Gun>.001) {
            // A pocket projector with twin brass coils and a mint plasma core.
            const FVector Aim=P.Barrel;
            const FVector Up=P.BarrelUp;
            const FVector O=P.Emitter;
            auto Barrel=[&](double Y,double Z=0.) { return O+(Aim*Y+Up*Z)*P.Gun; };
            Rod(Barrel(-1.12,-.9),Barrel(-2.01,-6.1),1.85*P.Gun,Ink);
            Rod(Barrel(-2.06,-6.36),Barrel(-1.98,-5.85),2.18*P.Gun,Gold);
            Rod(Barrel(.79,-1.38),P.TriggerTip(),.48*P.Gun,Gold);
            Rod(Barrel(-3),Barrel(5),3.55*P.Gun,Ink);
            Rod(Barrel(-2.5),Barrel(1.55),3.64*P.Gun,Milk);
            Rod(Barrel(1.5),Barrel(5.6),2.66*P.Gun,Mint);
            for(double T:{1.6,3.6,5.55}) Rod(Barrel(T),Barrel(T+.51),4.*P.Gun,Gold);
            Rod(Barrel(6),Barrel(7.2),3.22*P.Gun,Sea);
            Part(Ball,Barrel(7.15),FVector(2.75+P.Ray)*P.Gun,Mint);
            Part(Ball,Barrel(-.5,2.05),FVector(1.75)*P.Gun,Sea);
            if(P.Ray>.01) {
                const int FX=Used;
                const auto Tip=FMath::Lerp(Barrel(7.),P.Center,FMath::Min(1.,P.Ray*2));
                Rod(Barrel(7.),Tip,.62*P.Ray,Mint);
                Part(Ball,Tip,FVector(2.8*P.Ray),Milk);
                Part(Ball,Barrel(7.5),FVector(2.,1.,5.)*P.Ray,Milk);
                for(int I=FX;I<Used;++I) Parts[I].Solid=false;
            }
        }
        if(K<=.001) return;
        const FQuat R=P.Orientation;
        auto At=[&](double X,double Y,double Z) { return P.Object+R.RotateVector(FVector(X,Y,Z)*K); };
        auto Add=[&](UStaticMesh* M,FVector Pt,FVector Size,FColor Tint,FRotator Rot=FRotator::ZeroRotator) {
            Part(M,Pt,Size*K,Tint,R*Rot.Quaternion());
        };
        switch(P.Item) {
        case FPocketActivity::Phone: {
            // Screen faces the avatar. Camera lenses and a daisy face the viewer.
            Add(Box,At(0,0,0),{.87,4.65,8.65},Ink);
            Add(Box,At(.13,0,0),{.78,4.49,8.49},Rose);
            Add(Box,At(-.46,0,0),{.11,4.25,8.21},Mint);
            Add(Box,At(.56,1.09,2.62),{.2,1.86,2.68},Berry);
            for(double Z:{2.,3.23}) {
                Add(Ball,At(.72,1.1,Z),{.5,1.13,1.13},Ink);
                Add(Ball,At(.95,1.24,Z+.16),{.11,.32,.32},Mint);
            }
            for(int I=0;I<6;++I) Add(Ball,At(.54,.69*FMath::Cos(I*PI/3),-.58+.69*FMath::Sin(I*PI/3)),{.18,.69,.69},Milk);
            Add(Ball,At(.61,0,-.58),{.22,.88,.88},Gold);
            if(P.Flash>0) {
                const int FX=Used;
                Add(Ball,At(1,0,2.6),FVector(.5,7,.79)*P.Flash,Milk);
                Add(Ball,At(1,0,2.6),FVector(.5,.8,7)*P.Flash,Milk);
                for(int I=FX;I<Used;++I) Parts[I].Solid=false;
            }
            break;
        }
        case FPocketActivity::Book: {
            const double Open=29.+44.*(1.-P.Use);
            for(double Side:{1.,-1.}) {
                FRotator Q(0,Side*Open,0);
                auto Page=[&](double X,double Y,double Z) {
                    FVector V=Q.RotateVector({X,Side*Y,Z});
                    return At(V.X,V.Y,V.Z);
                };
                Add(Box,Page(-.7,5,0),{1.45,9.85,12.6},Paper,Q);
                Add(Box,Page(.17,5,0),{.38,10.25,13.3},Plum,Q);
                for(double Z:{-5.82,5.82}) Add(Box,Page(.4,5,Z),{.11,9.36,.17},Gold,Q);
                for(double Y:{.55,9.45}) Add(Box,Page(.4,Y,0),{.11,.17,11.7},Gold,Q);
                Add(Box,Page(.42,5,.1),{.15,2.45,2.45},Gold,FRotator(0,Side*Open,45));
                Add(Ball,Page(.56,5,.1),{.22,1.52,1.52},Mint,Q);
            }
            Add(Tube,At(.08,0,0),{1.68,1.68,13.42},Berry);
            for(double Z:{-5.,-4.,4.,5.}) Add(Tube,At(.08,0,Z),{1.84,1.84,.35},Gold);
            Add(Box,At(-.35,-2,-6.),{.3,1.08,3.8},Rose);
            // The page rotates about its binding and lifts above the spine.
            double Flip=PI*P.Turn;
            FRotator Leaf(0,-S*(Open+(180.-2*Open)*P.Turn),0);
            if(P.Action>.001) Add(Box,At(-2+4.45*FMath::Sin(Leaf.Yaw*PI/180.)*S,-4.45*S*FMath::Cos(Leaf.Yaw*PI/180.),1.15*FMath::Sin(Flip)),
                {.15,9.,12.45*FMath::Min(1.,P.Action*3)},Milk,Leaf);
            break;
        }
        case FPocketActivity::Coffee: {
            Add(Tube,At(0,0,0),{6.1,6.1,6.2},Sea);
            Add(Tube,At(0,0,2.97),{6.32,6.32,.55},Milk);
            Add(Tube,At(0,0,3.25),{5.53,5.53,.1},FColor(67,34,29));
            Add(Tube,At(0,0,-2.95),{5.94,5.94,.55},Gold);
            Add(Ball,At(3.,0,0),{.3,2.9,2.9},Milk);
            Add(Ball,At(3.18,0,0),{.34,1.75,1.75},Gold);
            for(int I=0;I<10;++I) {
                auto Loop=[&](double A){return At(0,S*(2.72+2.65*FMath::Sin(A)),1.92*FMath::Cos(A));};
                Rod(Loop(PI*I/10),Loop(PI*(I+1)/10),.83*K,Sea);
            }
            const int Steam=Used;
            for(int I=0;I<3;++I) {
                double V=FMath::Frac(U*.86+I*.333);
                double W=K*(1.-P.Action)*P.Use*FMath::Sin(PI*V);
                Part(Ball,At(0,0,3.4)+FVector(.1,FMath::Sin(8*V+I),6*V),FVector(.54,.5,2.5)*W,Milk);
            }
            for(int I=Steam;I<Used;++I) Parts[I].Solid=false;
            break;
        }
        case FPocketActivity::Parasol: {
            double Open=P.Action;
            const double H=P.Object.Z+K*36.;
            FVector Crown=FMath::Lerp(At(0,0,10.2),FVector(P.Object.X-13,S*(3+1.85*FMath::Sin(U*2.)),H),Open);
            Crown.Z=FMath::Min(89.3,Crown.Z);
            Rod(At(0,0,-3.3),Crown,.53*K,Gold);
            Rod(At(0,0,-3.8),At(0,0,2),1.4*K,Ink);
            Add(Ball,At(0,0,-3.7),{2,2,2},Gold);
            const double Radius=(1.9+19.4*Open)*K;
            const double Depth=(8.1+.7*Open)*K;
            FQuat Q=R*FRotator(3*Open,0,-S*6*Open).Quaternion()*FRotator(0,P.Turn,0).Quaternion();
            const FVector C=Crown-Q.RotateVector(FVector(0,0,Depth));
            Canopy.Mesh->SetWorldTransform(FTransform(Q,FVector(0,0,2000)+C*Scale,FVector(Radius,Radius,Depth)*Scale));
            for(int I=0;I<FPocketCanopy::Panels;++I) {
                double A=2*PI*I/FPocketCanopy::Panels;
                auto Edge=C+Q.RotateVector(FVector(FMath::Cos(A),FMath::Sin(A),0))*Radius;
                Part(Ball,Edge,FVector(1.02*K*Open),Gold);
            }
            Part(Ball,Crown,FVector(1.4,1.4,2.65)*K,Gold);
            break;
        }
        case FPocketActivity::Yoyo: {
            // The string hangs under gravity. Rotate both halves and the
            // spinning hub in the palm's heading around the same axle.
            FVector Bob=At(0,S*P.Turn,0)-FVector::UpVector*(P.Line*K);
            auto Axle=[&](double X){return Bob+R.RotateVector(FVector(X*K,0,0));};
            Rod(P.Object,Bob,.21*K,Milk);
            for(double X:{-1.,1.}) Add(Tube,Axle(X),{5.4,5.4,1.45},Rose,FRotator(90,0,0));
            Add(Ball,Axle(1.78),{.34,4.34,4.34},Ink);
            Add(Box,Axle(2),{.23,2.45,2.45},Mint,FRotator(0,0,P.Line*19));
            Add(Ball,Axle(2.24),FVector(1.32),Gold);
            break;
        }
        default: break;
        }
    }
};
