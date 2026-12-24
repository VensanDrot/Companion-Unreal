#pragma once
#include "ProceduralMeshComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

// Generate the panels once in unit space. The pole, hem and tassels
// share the same rotating frame as the canopy.
struct FPocketCanopy {
    UProceduralMeshComponent* Mesh=nullptr;
    static constexpr int Panels=10;
    void Build(AActor* Stage,USceneCaptureComponent2D* Camera,UMaterial* Base) {
        Mesh=NewObject<UProceduralMeshComponent>(Stage);
        Stage->AddInstanceComponent(Mesh);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCastShadow(false);
        Mesh->SetVisibility(false);
        Mesh->RegisterComponent();
        Camera->ShowOnlyComponent(Mesh);
        constexpr int N=12;
        const FColor Tints[]={FColor(241,75,116),FColor(174,43,92),FColor(255,196,111),FColor(77,38,75)};
        for(int Section=0;Section<4;++Section) {
            TArray<FVector> V,Normals;
            TArray<int32> Tri;
            for(int Panel=0;Panel<Panels;++Panel) {
                if(Section<2 && Section!=Panel%2) continue;
                int Start=V.Num();
                for(int I=0;I<=N;++I) for(int J=0;J<=N;++J) {
                    const double T=double(J)/N;
                    double R=double(I)/N;
                    if(Section==2) R=.971+.032*R;
                    const double A=2.*PI*(Panel+T)/Panels;
                    double Scallop=FMath::Square(FMath::Sin(PI*T));
                    double H=1.-.34*R-.66*R*R+.13*Scallop*R*R*R;
                    if(Section==2) H+=.012;
                    FVector Axis(FMath::Cos(A),FMath::Sin(A),0);
                    V.Add(Axis*(R*(1.-.035*Scallop))+FVector(0,0,H));
                    FVector Normal=(Axis*(.34+1.32*R)+FVector::UpVector).GetSafeNormal();
                    Normals.Add(Section==3?-Normal:Normal);
                    if(!I || !J) continue;
                    int D=Start+I*(N+1)+J, B=D-1,C=D-N-1,X=C-1;
                    if(Section==3) Tri.Append({X,B,D,X,D,C});
                    else Tri.Append({X,D,B,X,C,D});
                }
            }
            Mesh->CreateMeshSection_LinearColor(Section,V,Tri,Normals,{}, {}, {},false);
            auto* M=Mesh->CreateDynamicMaterialInstance(Section,Base);
            if(M) M->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Tints[Section]));
        }
    }
};
