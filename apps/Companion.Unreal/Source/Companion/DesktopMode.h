#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AvatarLife.h"
#include "DesktopMode.generated.h"

UCLASS()
class ADesktopMode : public AGameModeBase {
    GENERATED_BODY()
public:
    ADesktopMode();
    virtual void BeginPlay() override;
    virtual void Tick(float Delta) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UPROPERTY() TObjectPtr<ACharacter> Driver;
    UPROPERTY() TObjectPtr<class UPoseableMeshComponent> Body;
    UPROPERTY() TObjectPtr<class USceneCaptureComponent2D> Camera;
    UPROPERTY() TObjectPtr<class UTextureRenderTarget2D> Target;
    struct FDesktopReview* Review=nullptr;
    struct FDesktopGallery* Gallery=nullptr;
    struct FDesktopVoice* Voice=nullptr;
    uint32 VoiceProfile=0;
    struct FDesktopWindow* Overlay = nullptr;
    struct FDesktopFrames* Pipeline=nullptr;
    TArray<FColor> Pixels;
    double ReportAt=0;
    int32 LastFrames=0;
    UPROPERTY() TObjectPtr<class UIKRetargeter> RetargetAsset;
    struct FCompanionRetarget* Solver=nullptr;
    struct FCompanionFeet* Feet=nullptr;
    struct FTravel* Travel=nullptr;
    UPROPERTY() TObjectPtr<class USkeletalMeshComponent> Bench;
    UPROPERTY() TArray<TObjectPtr<class UAnimSequence>> Seats;
    UPROPERTY() TObjectPtr<class UAnimSequence> Active;
    bool SelectAvatar(const FString& Path);
    void SampleSeat();
    double BindYaw=0, Step=0;
    TArray<FQuat> Smoothed;
    FAvatarLife Life;
    TArray<int32> Tail, Ears;
    void Accessories();
    bool Imported=false, JumpMatch=false, ChaseMoved=false, Grabbed=false, Seated=false;
    TSet<FName> Clips;
    int Frames=0, NextShot=2;
    double Time = 0, Heading = 0, SeatWeight=0;
    bool Smoke = false, Ready = false;
    struct FDesktopChair* Furniture=nullptr;
    struct FInteractionRig* Interactions=nullptr;
    struct FPocketModels* Props=nullptr;
    void CheckSmoke();
    void Pose();
    void Render();
};
