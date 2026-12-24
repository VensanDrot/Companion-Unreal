#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AvatarLife.h"
#include "LabMode.generated.h"

UCLASS()
class ALabMode : public AGameModeBase {
    GENERATED_BODY()
public:
    ALabMode();
    void BeginPlay() override;
    void Tick(float Dt) override;
    void EndPlay(const EEndPlayReason::Type Reason) override;
    void Select(int Index);
    void Seek(double Alpha);
    void Action(int Code);
    void Evaluate(float Dt);
    TArray<FString> Names;
    int Choice=-1,View=1,Rate=2;
    double Time=0,Length=1, Blend=0, TestClock=0, Angle=-25;
    bool Paused=false, Test=false, Ready=false, IK=true, Repeat=true;
    int CaptureIn=0,Shot=0,LastSample=-1;
    double MaxIKDelta=0;
    FAvatarLife Life;
    int Mood=0;
    bool Physics=true;
    int ChangedClips=0;
    int Detail=0, RefreshHz=0, Fps=0;
    double LastTickTime=0, MeasureSeconds=0;
    TArray<float> FrameMs;
    void UpdateDisplay();
    void UpdateCamera(float Dt);
    UPROPERTY() TArray<TObjectPtr<class UStaticMeshComponent>> Benches;
    float Speeds[4]={.25f,.5f,1.f,1.5f};
    UPROPERTY() TObjectPtr<class USkeletalMeshComponent> Sampler;
    UPROPERTY() TObjectPtr<class USkeletalMeshComponent> Landing;
    UPROPERTY() TObjectPtr<class UPoseableMeshComponent> Left;
    UPROPERTY() TObjectPtr<class UPoseableMeshComponent> Right;
    UPROPERTY() TArray<TObjectPtr<class UAnimSequence>> Clips;
    UPROPERTY() TObjectPtr<class UIKRetargeter> Rig;
    UPROPERTY() TObjectPtr<class ACameraActor> Lens;
    struct FCompanionRetarget* Solver=nullptr;
    TArray<FTransform> From;
    TSharedPtr<class SMotionPanel> Panel;
};
