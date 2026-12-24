#pragma once
#include "DesktopPortal.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

// One chair per scene capture. All pieces are components owned by the stage,
// outside the avatar skeleton, so neither imports nor physics move the feet.
struct FDesktopChair {
    USceneComponent* Root=nullptr;
    void Build(AActor* Stage,USceneCaptureComponent2D* Camera) {
        Root=NewObject<USceneComponent>(Stage);
        Stage->AddInstanceComponent(Root);
        Root->RegisterComponent();
        auto* Cylinder=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
        auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        auto* Material=LoadObject<UMaterial>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        auto Part=[&](UStaticMesh* Mesh,FVector P,FVector Scale,FColor Color,FRotator Rotation=FRotator::ZeroRotator) {
            auto* Piece=NewObject<UStaticMeshComponent>(Stage);
            Stage->AddInstanceComponent(Piece);
            Piece->SetupAttachment(Root);
            Piece->SetStaticMesh(Mesh);
            Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Piece->SetCastShadow(false);
            Piece->SetRelativeLocationAndRotation(P,Rotation);
            Piece->SetRelativeScale3D(Scale*.01);
            Piece->SetMaterial(0,Material);
            if(auto* M=Piece->CreateDynamicMaterialInstance(0))
                M->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Color));
            Piece->RegisterComponent();
            Camera->ShowOnlyComponent(Piece);
        };
        auto Rod=[&](FVector A,FVector B,double Diameter,FColor Color) {
            Part(Cylinder,(A+B)*.5,FVector(Diameter,Diameter,(A-B).Size()),Color,FRotationMatrix::MakeFromZ(B-A).Rotator());
        };
        const FColor Wood(147,76,48), Brass(252,184,95), Teal(39,148,148), Seam(20,77,86), Fabric(72,187,177);
        for(double S:{-1.,1.}) {
            for(double D:{-1.,1.}) {
                FVector Bottom(19*D,28*S,0),Top(14*D,21*S,40);
                Rod(Bottom,Top,4.4,Wood);
                Rod(Bottom,FMath::Lerp(Bottom,Top,.14),4.65,Brass);
            }
            Rod(FVector(-16,S*23,38),FVector(-26,S*27,82),4.3,Wood);
            Part(Sphere,FVector(-19,S*26,75),FVector(11,18,34),Teal);
        }
        Part(Cylinder,FVector(0,0,39),FVector(49,70,5),Wood);
        Part(Cylinder,FVector(0,0,42),FVector(52,74,2),Brass);
        Part(Cylinder,FVector(0,0,45),FVector(54,76,6),Teal);
        Part(Cylinder,FVector(0,0,47.6),FVector(54.4,76.4,1.1),Seam);
        Part(Sphere,FVector(0,0,48),FVector(54,76,10),Fabric);
        Part(Sphere,FVector(-24,0,78),FVector(15,77,42),Seam);
        Part(Sphere,FVector(-22,0,79),FVector(15,76,40),Teal);
        for(int I=-2;I<=2;++I)
            Part(Sphere,FVector(-14.8-1.0*I*I,I*14,78),FVector(3,3.6,3.6),Brass);
        Root->SetVisibility(false,true);
    }
    void Draw(double Progress,double Side,double Width,FVector Hip,double Sit) {
        const FChairCue Cue(Progress);
        const bool Visible=Cue.Reveal>.001;
        if(Visible!=Root->IsVisible()) Root->SetVisibility(Visible,true);
        if(!Visible) return;
        const double Scale=Width/230.;
        const double Pull=Cue.Pull;
        // Freeze the chair on the floor while the pelvis lowers onto the cushion.
        double Height=FMath::Lerp(53.*Scale,FMath::Clamp(Hip.Z-2000.-8.*Scale,42.*Scale,60.*Scale),
            FMath::SmoothStep(.72,1.,Sit));
        // The chair emerges about its center, then settles feet-first.
        const double Reveal=Cue.Reveal;
        const double Lift=Width*(FChairCue::Height*(1.-Reveal)+.028*FMath::Sin(PI*Reveal));
        Root->SetWorldScale3D(FVector(Scale,Scale,Height/53.)*Reveal);
        const double Depth=FMath::Lerp(-46.,-28.,FMath::SmoothStep(.76,1.,Sit))+33.*Cue.Reach;
        Root->SetWorldLocationAndRotation(
            FVector(Depth*Scale,-Side*Width*Cue.Across,2000+Lift),
            FRotator(0,Side*(8.-58.*(1.-Pull)),Side*6.*FMath::Sin(PI*Pull)));
    }
};
