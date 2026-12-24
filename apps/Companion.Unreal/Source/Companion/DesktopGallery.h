#pragma once
#include "DesktopWindow.h"
#include "CompanionData.h"
#include "DesktopFrames.h"
#include "AvatarLife.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/PoseableMeshComponent.h"

// One short-lived studio per cache miss. It never replaces the desktop mesh,
// changes the saved avatar, or photographs the user's screen.
struct FDesktopGallery {
    static constexpr int Side=1280;
    TArray<uint32> Waiting;
    AActor* Studio=nullptr;
    UPoseableMeshComponent* Model=nullptr;
    USceneCaptureComponent2D* Lens=nullptr;
    uint32 Rendering=0;
    double At=0;
    const FString Folder=FPaths::ProjectSavedDir()/TEXT("Gallery");
    FString Thumbnail(uint32 Id) const { return Folder/FString::Printf(TEXT("%08X-v2.bgra"),Id); }
    void Publish(FDesktopWindow& W,bool DiscoverOnly=false) {
        W.LibraryDirty=false;
        IFileManager::Get().MakeDirectory(*Folder,true);
        FString Lines;
        Waiting.Reset();
        W.Models.Reset();
        auto Add=[&](const FString& Path,FString Label,const TCHAR* Kind) {
            if(!Path.StartsWith(TEXT("/Game/Private/")) || Path.Contains(TEXT(".."))) return;
            if(!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path))) return;
            const uint32 Id=FCrc::StrCrc32(*Path);
            if(W.Models.Contains(Id)) return;
            W.Models.Add(Id,Path);
            Label.ReplaceInline(TEXT("\t"),TEXT(" "));
            Label.ReplaceInline(TEXT("\n"),TEXT(" "));
            Label.ReplaceInline(TEXT("\r"),TEXT(" "));
            Lines+=FString::Printf(TEXT("A\t%08X\t%s\t%s\n"),Id,Kind,*Label);
            if(Rendering!=Id && IFileManager::Get().FileSize(*Thumbnail(Id))!=Side*Side*4) Waiting.Add(Id);
        };
        TArray<FString> Labels;
        FString Root=CompanionDataDir();
#if WITH_EDITOR
        IFileManager::Get().FindFiles(Labels,*(Root/TEXT("Model_*.label")),true,false);
#else
        Labels.Add(TEXT("Model_Bundled.label"));
#endif
        Labels.Sort();
        for(const auto& Name:Labels) {
            FString Path,Label;
            if(FFileHelper::LoadFileToString(Label,*(Root/Name)) &&
               FFileHelper::LoadFileToString(Path,*(Root/FPaths::ChangeExtension(Name,TEXT("txt")))))
                Add(Path,Label,Path.StartsWith(TEXT("/Game/Private/Life/"))?TEXT("VRM"):TEXT("GLB"));
        }
        Add(TEXT("/Game/Private/Preview/CompanionWalk/SkeletalMeshes/CompanionWalk.CompanionWalk"),TEXT("Original companion"),TEXT("Built-in"));
        if(DiscoverOnly) return;
        for(int I=0;I<W.MotionNames.Num();++I)
            Lines+=FString::Printf(TEXT("M\t%d\t%s\t%s\n"),I,*W.MotionGroups[I],*W.MotionNames[I]);
        const FString File=Folder/TEXT("library.tsv");
        if(FFileHelper::SaveStringToFile(Lines,*(File+TEXT(".new")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
            IFileManager::Get().Move(*File,*(File+TEXT(".new")),true);
        UE_LOG(LogTemp,Display,TEXT("GALLERY saved=%d motions=%d pending=%d"),W.Models.Num(),W.MotionNames.Num(),Waiting.Num());
    }
    void Release() {
        if(Studio) {
            Model->SetTextureForceResidentFlag(false);
            Studio->Destroy();
            Model=nullptr; Lens=nullptr; Studio=nullptr; Rendering=0;
        }
    }
    void Prepare(UWorld* World,USkeletalMesh* Mesh,uint32 Id) {
        Rendering=Id;
        Studio=World->SpawnActor<AActor>();
        Model=NewObject<UPoseableMeshComponent>(Studio);
        Studio->SetRootComponent(Model);
        Model->SetSkinnedAssetAndUpdate(Mesh);
        Model->RegisterComponent();
        Model->SetForcedLOD(1);
        Model->SetTextureForceResidentFlag(true);
        const auto& Ref=Mesh->GetRefSkeleton();
        auto& Local=Model->BoneSpaceTransforms;
        Local=Ref.GetRefBonePose();
        auto Rest=Local;
        for(int I=0;I<Rest.Num();++I) {
            int P=Ref.GetParentIndex(I);
            if(P>=0) Rest[I]=Rest[I]*Rest[P];
        }
        auto Pos=[&](const TCHAR* N) {
            int B=Model->GetBoneIndex(FName(N));
            return B>=0?Rest[B].GetLocation():FVector::ZeroVector;
        };
        const double Yaw=(Pos(TEXT("J_Bip_R_UpperLeg"))-Pos(TEXT("J_Bip_L_UpperLeg"))).Rotation().Yaw;
        for(int S:{-1,1}) {
            FString Prefix=S<0?TEXT("J_Bip_L_"):TEXT("J_Bip_R_");
            FQuat Previous=FQuat::Identity;
            auto Aim=[&](const TCHAR* A,const TCHAR* B,FVector D) {
                int I=Model->GetBoneIndex(FName(*(Prefix+A))),J=Model->GetBoneIndex(FName(*(Prefix+B)));
                if(I<0 || J<0 || Ref.GetParentIndex(I)<0) return;
                auto V=(Rest[J].GetLocation()-Rest[I].GetLocation()).GetSafeNormal();
                if(V.IsNearlyZero()) return;
                FQuat Turn=FQuat::FindBetweenNormals(V,FRotator(0,Yaw,0).RotateVector(D.GetSafeNormal()));
                FQuat Parent=Rest[Ref.GetParentIndex(I)].GetRotation();
                Local[I].SetRotation((Parent.Inverse()*Previous.Inverse()*Turn*Rest[I].GetRotation()).GetNormalized());
                Previous=Turn;
            };
            Aim(TEXT("UpperArm"),TEXT("LowerArm"),FVector(S*.26,.12,-1.));
            Aim(TEXT("LowerArm"),TEXT("Hand"),FVector(S*.12,-.36,-1.));
        }
        FVector Center=Mesh->GetBounds().Origin;
        double Width=Mesh->GetBounds().BoxExtent.Z*2.16;
        const FString Asset=Mesh->GetPathName();
        double Turn=Asset.Contains(TEXT("/Preview/"))?32.:Asset.Contains(TEXT("/Models/"))?-28.:Yaw>90.?-14.:6.;
        FRotator Rotation(0,90.-Yaw+Turn,0);
        FVector Pivot(0,3000,2000);
        Model->SetWorldLocationAndRotation(Pivot-Rotation.RotateVector(Center),Rotation);
        FAvatarLife Life;
        Life.Init(Model);
        if(Life.Enabled) {
            Life.Apply(Model,0,2,0,false,false);
            Life.Face(Model,0,2,0);
        }
        Model->MarkRefreshTransformDirty();
        Model->RefreshBoneTransforms();
        Lens=NewObject<USceneCaptureComponent2D>(Studio);
        Lens->bCaptureEveryFrame=false;
        Lens->bCaptureOnMovement=false;
        Lens->ProjectionType=ECameraProjectionMode::Orthographic;
        Lens->OrthoWidth=Width;
        Lens->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        Lens->ShowOnlyComponent(Model);
        Lens->CaptureSource=SCS_SceneColorHDR;
        Lens->ShowFlags.SetAtmosphere(false);
        Lens->ShowFlags.SetFog(false);
        Lens->ShowFlags.SetDynamicShadows(false);
        auto* Target=NewObject<UTextureRenderTarget2D>(Lens);
        Target->ClearColor=FLinearColor(0,0,0,1);
        Target->InitCustomFormat(Side,Side,PF_B8G8R8A8,false);
        Lens->TextureTarget=Target;
        Lens->RegisterComponent();
        Lens->SetWorldLocationAndRotation(Pivot+FVector(450,0,0),FRotator(0,180,0));
    }
    void Tick(UWorld* World,FDesktopWindow& W,double Now) {
        if(W.LibraryDirty) Publish(W);
        if(Now<At) return;
        if(Studio) {
            Lens->CaptureScene();
            TArray<FColor> Raw,Result;
            FReadSurfaceDataFlags Flags(RCM_UNorm);
            Flags.SetLinearToGamma(false);
            if(Lens->TextureTarget->GameThread_GetRenderTargetResource()->ReadPixels(Raw,Flags) && Raw.Num()==Side*Side) {
                Result.SetNumUninitialized(Raw.Num());
                FDesktopFrames::Composite(Result.GetData(),Raw.GetData(),Raw.Num());
                int Lit=0;
                for(const auto& Pixel:Result) Lit+=Pixel.A>65;
                if(Lit>500) {
                    FString Path=Thumbnail(Rendering);
                    if(FFileHelper::SaveArrayToFile(TArrayView<const uint8>(reinterpret_cast<const uint8*>(Result.GetData()),Result.Num()*4),*(Path+TEXT(".new"))))
                        IFileManager::Get().Move(*Path,*(Path+TEXT(".new")),true);
                }
                UE_LOG(LogTemp,Display,TEXT("GALLERY preview %08X pixels=%d"),Rendering,Lit);
            }
            Release();
            At=Now+.15;
        } else if(!Waiting.IsEmpty() && !W.Import.IsValid()) {
            uint32 Id=Waiting.Pop();
            if(auto* Path=W.Models.Find(Id)) if(auto* Mesh=LoadObject<USkeletalMesh>(nullptr,**Path)) {
                Prepare(World,Mesh,Id);
                Lens->CaptureScene();
                At=Now+1.1;
            }
        }
    }
};
