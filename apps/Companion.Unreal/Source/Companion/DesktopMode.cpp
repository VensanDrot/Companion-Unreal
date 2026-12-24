#include "DesktopMode.h"
#include "CompanionRetarget.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/LightComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "PoseSearch/AnimNode_MotionMatching.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Widgets/SWindow.h"
#include "Windows/WindowsHWrapper.h"

#include "Animation/AnimSequence.h"
#include "DesktopTravel.h"
#include "DesktopVoice.h"
#include "DesktopChair.h"
#include "PocketModels.h"
#include "PocketHands.h"
#include "InteractionRig.h"
#include "DesktopPropPose.h"
#include "DesktopFrames.h"
#include "DesktopReview.h"
#include "DesktopGallery.h"
#include "FootPlacement.h"

ADesktopMode::ADesktopMode() {
    DefaultPawnClass = nullptr;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

// Estimate reach once per model in its bind pose. Do not zoom the camera
// during a gesture. Some VRMs have long arms relative to the mesh bounds.
static float DesktopFraming(const USkeletalMesh* Mesh,FDesktopWindow& Window,const FAvatarLife& Life) {
    const auto& Ref=Mesh->GetRefSkeleton();
    TArray<FTransform> Rest=Ref.GetRefBonePose();
    for(int I=0;I<Rest.Num();++I) {
        const int Parent=Ref.GetParentIndex(I);
        if(Parent>=0) Rest[I]=Rest[I]*Rest[Parent];
    }
    const double Height=Mesh->GetBounds().BoxExtent.Z*2.;
    double Width=Height*1.175;
    for(const TCHAR* Prefix:{TEXT("J_Bip_L_"),TEXT("J_Bip_R_")}) {
        auto Bone=[&](const TCHAR* N){ return Ref.FindBoneIndex(FName(*(FString(Prefix)+N))); };
        int Shoulder=Bone(TEXT("UpperArm")), Elbow=Bone(TEXT("LowerArm")), Hand=Bone(TEXT("Hand"));
        if(Shoulder<0 || Elbow<0 || Hand<0) continue;
        auto At=[&](int I){return Rest[I].GetLocation();};
        int Tip=Bone(TEXT("Middle3"));
        double Reach=At(Shoulder).Z+FVector::Distance(At(Shoulder),At(Elbow))+
            FVector::Distance(At(Elbow),At(Hand))+(Tip<0?.10*Height:FVector::Distance(At(Hand),At(Tip))+.022*Height);
        Width=FMath::Max(Width,Reach/.928);
    }
    // Without authored secondary chains, loose hair and clothing can
    // extend behind a rolling shoulder. Reserve some space on both sides.
    // Offset the layered window by the same amount so feet stay anchored.
    const bool ExtraMargin=!Life.Enabled || Life.Sparse;
    Window.FrameFoot=ExtraMargin?.925:.965;
    return float(Width*(ExtraMargin?1.045:1.));
}

void ADesktopMode::BeginPlay() {
    Super::BeginPlay();
    Smoke = FParse::Param(FCommandLine::Get(),TEXT("CompanionSmoke"));
    auto* World = GetWorld();
    auto* PC = World->GetFirstPlayerController();
    FString Path;
    FFileHelper::LoadFileToString(Path,*(CompanionDataDir()/TEXT("AvatarPath.txt")));
    auto* Mesh = LoadObject<USkeletalMesh>(nullptr,*Path);
    auto* Type = LoadClass<ACharacter>(nullptr,TEXT("/Game/Blueprints/SandboxCharacter_CMC.SandboxCharacter_CMC_C"));
    if (!Mesh || !Type || !PC) {
        UE_LOG(LogTemp,Error,TEXT("DESKTOP missing assets or controller"));
#if !WITH_EDITOR
        if(!Smoke) FPlatformMisc::MessageBoxExt(EAppMsgType::Ok,TEXT("Companion could not load its character or animations. Please repair the installation."),TEXT("Companion"));
#endif
        FPlatformMisc::RequestExit(false);
        return;
    }
    auto* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0,0,-50),FRotator::ZeroRotator);
    Floor->SetMobility(EComponentMobility::Movable);
    Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
    Floor->SetActorScale3D(FVector(500,500,1));
    Driver = World->SpawnActor<ACharacter>(Type,FVector(0,0,100),FRotator::ZeroRotator);
    if (!Driver) { FPlatformMisc::RequestExit(false); return; }
    PC->Possess(Driver);
    PC->bShowMouseCursor = true;
    PC->SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    Driver->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    auto* Stage=World->SpawnActor<AActor>();
    Body = NewObject<UPoseableMeshComponent>(Stage);
    Stage->SetRootComponent(Body);
    Body->SetSkinnedAssetAndUpdate(Mesh);
    Body->RegisterComponent();
    Body->SetWorldLocation(FVector(0,0,2000));
    UE_LOG(LogTemp,Display,TEXT("DESKTOP source %s body %s bounds %s"), *GetNameSafe(Driver->GetMesh()->GetAnimInstance()),*Mesh->GetName(),*Body->Bounds.BoxExtent.ToString());
    FPhysicalDesktop Dpi;
    Overlay=new FDesktopWindow();
    Voice=new FDesktopVoice();
    Gallery=new FDesktopGallery();
    if(Smoke && FParse::Param(FCommandLine::Get(),TEXT("MotionReview"))) {
        Review=new FDesktopReview(FParse::Param(FCommandLine::Get(),TEXT("FinalReview")));
        Overlay->Allocate(FDesktopReview::Side);
        FApp::SetFixedDeltaTime(1./FDesktopReview::Rate);
        FApp::SetUseFixedTimeStep(true);
    }
    if(!Smoke) Overlay->Settings(true);
    if(!Smoke && (!WITH_EDITOR || FParse::Param(FCommandLine::Get(),TEXT("Menu")))) Overlay->VoiceRequest=6;
    if(!Smoke && FParse::Param(FCommandLine::Get(),TEXT("ChaseCursor"))) {
        Overlay->Mode=Follow;
        UE_LOG(LogTemp,Display,TEXT("CHASE started in follow mode"));
    }
    FString ImportSource;
    if(FParse::Value(FCommandLine::Get(),TEXT("CompanionAvatar="),ImportSource)) Overlay->StartImport(ImportSource);
    Travel=new FTravel();
    Travel->Portal.Bake();
    Travel->Chase.Init(Driver);
    Overlay->Map.Scan(Overlay->Size);
    if(Review) {
        Overlay->Mode=Stay;
        Travel->TestStep=99;
        Travel->Mind.Random.Initialize(37);
    } else if(Smoke) {
        RECT R=Overlay->Area;
        Overlay->Map.TestWindow=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOPMOST,L"STATIC",L"Companion test ledge",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
            LONG(Overlay->X-410),LONG(R.bottom-Overlay->Size*.7),820,220,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        Overlay->Map.NextWindow=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOPMOST,L"STATIC",L"Companion second ledge",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
            LONG(Overlay->X+490),LONG(R.bottom-Overlay->Size*1.15),480,220,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        RECT Box{};
        GetWindowRect(Overlay->Map.TestWindow,&Box);
        UE_LOG(LogTemp,Display,TEXT("TRAVEL fixture=(%ld %ld %ld %ld) work=(%ld %ld %ld %ld)"),Box.left,Box.top,Box.right,Box.bottom,R.left,R.top,R.right,R.bottom);
        FString Candidate;
        if(FParse::Param(FCommandLine::Get(),TEXT("TestAvatar")) &&
           FFileHelper::LoadFileToString(Candidate,*(FPaths::ProjectSavedDir()/TEXT("ImportResult.txt")))) Overlay->Pending=Candidate;
    }
    Bench=NewObject<USkeletalMeshComponent>(Stage);
    Bench->SetSkeletalMeshAsset(Driver->GetMesh()->GetSkeletalMeshAsset());
    Bench->SetVisibility(false);
    Bench->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Bench->RegisterComponent();
    Bench->SetComponentTickEnabled(false);
    for(auto Suffix:{TEXT("into_F_Lfoot"),TEXT("idle_loop"),TEXT("out_to_stand")}) {
        FString Name=FString(TEXT("M_interaction_bench_"))+Suffix;
        FString Asset=TEXT("/Game/Characters/UEFN_Mannequin/Animations/Interactions/Bench/")+Name+TEXT(".")+Name;
        auto* Seq=LoadObject<UAnimSequence>(nullptr,*Asset);
        Seats.Add(Seq);
        UE_LOG(LogTemp,Display,TEXT("TRAVEL bench %s duration %.2f"),*Name,Seq?Seq->GetPlayLength():0.f);
    }
    for(const TCHAR* Suffix:{TEXT("Loop_Fall"),TEXT("F_Land_Stand_Light_Rfoot")}) {
        FString Name=FString(TEXT("M_Neutral_Jump_"))+Suffix;
        FString Asset=TEXT("/Game/Characters/UEFN_Mannequin/Animations/Jump/")+Name+TEXT(".")+Name;
        Seats.Add(LoadObject<UAnimSequence>(nullptr,*Asset));
    }
    Accessories();
    Camera=NewObject<USceneCaptureComponent2D>(World->SpawnActor<AActor>());
    Camera->bCaptureEveryFrame=false;
    Camera->bCaptureOnMovement=false;
    Camera->ProjectionType=ECameraProjectionMode::Orthographic;
    Camera->OrthoWidth=DesktopFraming(Mesh,*Overlay,Life);
    Camera->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Camera->ShowOnlyComponent(Body);
    Camera->CaptureSource=SCS_SceneColorHDR;
    Camera->ShowFlags.SetAtmosphere(false);
    Camera->ShowFlags.SetFog(false);
    Camera->ShowFlags.SetDynamicShadows(false);
    Target=NewObject<UTextureRenderTarget2D>(this);
    Target->ClearColor=FLinearColor(0,0,0,1);
    Target->InitCustomFormat(Overlay->Size,Overlay->Size,PF_B8G8R8A8,false);
    Camera->TextureTarget=Target;
    Camera->GetOwner()->SetRootComponent(Camera);
    Camera->RegisterComponent();
    Camera->SetWorldLocationAndRotation(FVector(450,0,2000+Camera->OrthoWidth*.43),FRotator(0,180,0));
    Furniture=new FDesktopChair();
    Furniture->Build(Stage,Camera);
    Props=new FPocketModels();
    Props->Build(Stage,Camera);
    if(Review && Review->Rig.Enabled) {
        Gallery->Publish(*Overlay,true);
        const auto& Id=Review->Rig.Id;
        // Permit a prepared test rig without registering it in the user's gallery.
        if(FParse::Param(FCommandLine::Get(),TEXT("ReviewFixture"))) {
            TArray<FString> Models;
            IFileManager::Get().FindFiles(Models,*(FPaths::ProjectSavedDir()/TEXT("Mesh_*.txt")),true,false);
            for(const auto& Model:Models) {
                FString Asset;
                if(FFileHelper::LoadFileToString(Asset,*(FPaths::ProjectSavedDir()/Model)) &&
                   Asset.StartsWith(TEXT("/Game/Private/Life/")) && !Asset.Contains(TEXT("..")))
                    Overlay->Models.Add(FCrc::StrCrc32(*Asset),Asset);
            }
        }
        const auto* Selected=Overlay->Models.Find(FCString::Strtoui64(*Id,nullptr,16));
        if(Review->Rig.Failed || !Selected || !SelectAvatar(*Selected) || VoiceProfile!=FCString::Strtoui64(*Id,nullptr,16)) {
            UE_LOG(LogTemp,Error,TEXT("RIG FAIL cannot load gallery avatar %s"),*Id);
            FPlatformMisc::RequestExit(false);
            return;
        }
    }
    if(Voice->Studio.Testing) {
        Overlay->VoiceRequest=6;
        Travel->TestStep=99;
        Overlay->Mode=Stay;
        Overlay->RequestedSize=640;
    } else if(Smoke && Voice->Verify) {
        Overlay->VoiceRequest=4;
        Travel->TestStep=99;
        Overlay->Mode=Stay;
    } else if(!Smoke && FParse::Param(FCommandLine::Get(),TEXT("Friends"))) Overlay->VoiceRequest=7;
    else if(!Smoke && FParse::Param(FCommandLine::Get(),TEXT("Talk"))) Overlay->VoiceRequest=1;
    if(Smoke && Interactions->MotionClips.Lab) {
        Travel->TestStep=99;
        Travel->Pocket.Next=1000.;
        Travel->Mind.Next=1000.;
        Overlay->Mode=Roam;
        Overlay->RequestedSize=960;
        Interactions->MotionClips.Next=1.;
    }
    if(Smoke && FParse::Param(FCommandLine::Get(),TEXT("PocketSmoke"))) {
        Travel->TestStep=17;
        Overlay->Mode=Stay;
        Overlay->RequestedSize=1400;
    }
    // Broad, shadow-free studio lighting with fill on both walking profiles.
    for (auto Angles : { FRotator(-12,180,0), FRotator(-25,65,0), FRotator(-25,-65,0), FRotator(65,180,0) }) {
        auto* Key=NewObject<UDirectionalLightComponent>(Stage);
        Key->SetMobility(EComponentMobility::Movable);
        Key->SetWorldRotation(Angles);
        Key->SetCastShadows(false);
        Key->SetSpecularScale(.18f);
        Key->SetIntensity(Angles.Pitch>0 ? 1.05f : 2.7f);
        Key->RegisterComponent();
    }
    if(auto Window=GEngine->GameViewport->GetWindow()) Window->HideWindow();
    GEngine->GameViewport->bDisableWorldRendering=true;
    Pipeline=new FDesktopFrames();
    GEngine->bSmoothFrameRate=false;
    GEngine->SetMaxFPS(Review?0:Overlay->Refresh());
    ReportAt=FPlatformTime::Seconds();
    Ready=true;
}

void ADesktopMode::Tick(float Dt) {
    Super::Tick(Dt);
    if (!Ready) return;
    FPhysicalDesktop Dpi;
    Dt=FMath::Min(Dt,.08f);
    Step=Dt;
    Time+=Dt;
    if(Review) Review->Before(*Overlay,Time);
    if(Smoke && !Review && !Voice->Studio.Testing && !Voice->Verify && !Interactions->MotionClips.Lab && Time>=17 && Time-Step<17)
        Overlay->Menu(POINT{LONG(Overlay->X),LONG(Overlay->Y-500)});
    Overlay->PollImport();
    if(!Overlay->Pending.IsEmpty()) {
        Travel->Pocket.Cancel();
        if(SelectAvatar(Overlay->Pending)) Imported=true;
        else if(!Smoke) MessageBoxW(Overlay->Handle,TEXT("Unable to activate mesh. Keeping previous model."),TEXT("Companion"),MB_OK);
        Overlay->Pending.Reset();
    }
    if(Driver->GetActorLocation().X>18000 && !Travel->Air)
        Driver->SetActorLocation(FVector(0,0,Driver->GetActorLocation().Z),false,nullptr,ETeleportType::TeleportPhysics);
    if(Smoke && Overlay->Import.IsValid()) { Time=0; return; }
    Voice->Tick(*Overlay,*Travel,Time,VoiceProfile);
    Interactions->MotionClips.Before(*Travel,*Overlay,Time);
    Travel->Update(*Overlay,Driver,Time,Dt,Camera->OrthoWidth,Smoke);
    Heading=FMath::Lerp(Travel->Facing,174.,Travel->Climb.Blend);
    if(Travel->Mind.InviteTime>2.2 && Travel->Mind.InviteTime+Dt>=2.25) Life.FlickAt=Life.Clock;
    SampleSeat();
    ChaseMoved|=Overlay->Mode==Follow && Driver->GetVelocity().X>50;
    Grabbed|=Travel->Hold>.7;
    auto* Source=Driver->GetMesh();
    auto* Anim=Source->GetAnimInstance();
    // Finish parallel animation evaluation before reading the node and bones.
    Source->GetBoneSpaceTransforms();
    if (Anim) {
        for (TFieldIterator<FStructProperty> P(Anim->GetClass());P;++P) {
            if(P->Struct!=FAnimNode_MotionMatching::StaticStruct()) continue;
            auto& Match=P->ContainerPtrToValuePtr<FAnimNode_MotionMatching>(Anim)->GetMotionMatchingState().SearchResult;
            if(Smoke && Overlay->Mode==Follow && !Travel->Air && Travel->Chase.Gait>0 && Match.SelectedAnim) {
                const auto Name=Match.SelectedAnim->GetName();
                Travel->Chase.RunClip|=Name.Contains(TEXT("_Run_Loop")) || Name.Contains(TEXT("_Sprint_"));
            }
            if (Match.SelectedAnim && !Clips.Contains(Match.SelectedAnim->GetFName())) {
                JumpMatch|=Match.SelectedAnim->GetName().Contains(TEXT("Jump"));
                Clips.Add(Match.SelectedAnim->GetFName());
                UE_LOG(LogTemp,Display,TEXT("DESKTOP %s %s speed %.1f"),*GetNameSafe(Match.SelectedDatabase.Get()),*Match.SelectedAnim->GetName(),Driver->GetVelocity().Size());
            }
        }
    }
    Pose();
    if(!Review) Gallery->Tick(GetWorld(),*Overlay,Time);
    if(!Voice->Verify && !Voice->Studio.Report(Voice->Pipe,Interactions->MotionClips,*Travel,Time))
        Voice->Failed(*Overlay);
    Render();
    if(Review) return;
    if(Voice->Studio.Testing) {
        if(Overlay->StudioResult || Time>100 || Overlay->VoiceError) {
            UE_LOG(LogTemp,Display,TEXT("DESKTOP %s STUDIO frames=%d"),Overlay->StudioResult==1 && Frames>20?TEXT("PASS"):TEXT("FAIL"),Frames);
#if !WITH_EDITOR
            FFileHelper::SaveStringToFile(Overlay->StudioResult==1 && Frames>20?TEXT("PASS"):TEXT("FAIL"),*(FPaths::ProjectSavedDir()/TEXT("StudioTest.txt")));
#endif
            Ready=false;
            FPlatformMisc::RequestExit(false);
        }
    } else if(Smoke && Voice->Verify) {
        if(Voice->Stage==1) Voice->Tests|=1;
        if(Voice->Stage==3 && Interactions->MotionClips.Spoken && Life.Weights.Num()==12) {
            if(Voice->Mood==2 && Life.Weights[1]>.32f && Life.Weights[10]>.33f) Voice->Tests|=2;
            if(Voice->Mood==5 && Life.Weights[4]>.27f && Life.Weights[11]>.33f) Voice->Tests|=4;
        }
        if(Voice->Tests==7 && !Voice->Stage && Life.Weights[11]<.01f && !Interactions->MotionClips.Spoken) Voice->Tests|=8;
        if(Time>16 || Voice->Tests==15) {
            UE_LOG(LogTemp,Display,TEXT("DESKTOP %s VOICE checks=%d"),Voice->Tests==15?TEXT("PASS"):TEXT("FAIL"),Voice->Tests);
#if !WITH_EDITOR
            FFileHelper::SaveStringToFile(Voice->Tests==15?TEXT("PASS"):TEXT("FAIL"),*(FPaths::ProjectSavedDir()/TEXT("VoiceTest.txt")));
#endif
            Ready=false; FPlatformMisc::RequestExit(false);
        }
    } else if(Smoke) CheckSmoke();
}
void ADesktopMode::EndPlay(const EEndPlayReason::Type Reason) {
    if(Body) Body->SetTextureForceResidentFlag(false);
    if(Pipeline) {
        ENQUEUE_RENDER_COMMAND(ReleaseCompanionFrames)([Queue=Pipeline](FRHICommandListImmediate&){delete Queue;});
        Pipeline=nullptr;
    }
    delete Solver;
    delete Feet;
    delete Review;
    delete Interactions;
    delete Props;
    delete Furniture;
    delete Travel;
    Gallery->Release();
    delete Gallery;
    delete Voice;
    delete Overlay;
    Super::EndPlay(Reason);
}
bool ADesktopMode::SelectAvatar(const FString& Path) {
    if(!Path.StartsWith(TEXT("/Game/Private/Models/")) && !Path.StartsWith(TEXT("/Game/Private/Life/")) &&
       Path!=TEXT("/Game/Private/Preview/CompanionWalk/SkeletalMeshes/CompanionWalk.CompanionWalk")) return false;
    auto* Mesh=LoadObject<USkeletalMesh>(nullptr,*Path);
    if(!Mesh || Mesh->GetBounds().BoxExtent.Z<1) return false;
    const auto& Ref=Mesh->GetRefSkeleton();
    for(auto Bone:{TEXT("J_Bip_C_Hips"),TEXT("J_Bip_C_Head"),TEXT("J_Bip_L_Foot"),TEXT("J_Bip_R_Foot")})
        if(Ref.FindBoneIndex(FName(Bone))==INDEX_NONE) return false;
    FString File=FPaths::ProjectSavedDir()/TEXT("AvatarPath.txt");
    if(!Smoke && (!FFileHelper::SaveStringToFile(Path,*(File+TEXT(".new"))) ||
        !IFileManager::Get().Move(*File,*(File+TEXT(".new")),true))) return false;
    Body->SetTextureForceResidentFlag(false);
    Body->EmptyOverrideMaterials();
    Body->EmptyMaterialSlotsOverlayMaterial();
    Body->SetSkinnedAssetAndUpdate(Mesh);
    Accessories();
    Camera->OrthoWidth=DesktopFraming(Mesh,*Overlay,Life);
    Camera->SetWorldLocation(FVector(450,0,2000+Camera->OrthoWidth*.43));
    UE_LOG(LogTemp,Display,TEXT("TRAVEL switched avatar %s"),*Mesh->GetName());
    return true;
}

void ADesktopMode::Accessories() {
    // The detached capture is not a regular streaming view.
    delete Interactions;
    Interactions=new FInteractionRig();
    Overlay->MotionBusy=false;
    Overlay->MotionIndex=-1;
    Overlay->MotionRequest=0;
    VoiceProfile=FCrc::StrCrc32(*Body->GetSkinnedAsset()->GetPathName());
    Life.Init(Body);
    Travel->Reach.Init(Body);
    Travel->Attention.Init(Body);
    Body->SetForcedLOD(1);
    Body->SetTextureForceResidentFlag(true);
    delete Solver;
    Solver=nullptr;
    FString Path=CompanionRigPath(Cast<USkeletalMesh>(Body->GetSkinnedAsset()));
    RetargetAsset=nullptr;
    if(!Path.IsEmpty()){
        RetargetAsset=LoadObject<UIKRetargeter>(nullptr,*Path.TrimStartAndEnd());
        auto* Mesh=Cast<USkeletalMesh>(Body->GetSkinnedAsset());
        if(CompanionRigMatches(RetargetAsset,Mesh)) {
            Solver=new FCompanionRetarget();
            if(!Solver->Init(Driver->GetMesh()->GetSkeletalMeshAsset(),Mesh,RetargetAsset)) {
                delete Solver;Solver=nullptr;
            }
        }
    }
    UE_LOG(LogTemp,Display,TEXT("DESKTOP retarget %s"),Solver?TEXT("native IK"):TEXT("unmapped avatar fallback"));
    if(!Feet) Feet=new FCompanionFeet();
    Feet->Init(Body,Driver->GetMesh());
    Smoothed.Reset();
    if(Travel) for(auto& State:Travel->Pocket.Arms) State.Valid=false;
    Tail.Reset(); Ears.Reset();
    for(int I=0;I<Body->GetNumBones();++I) {
        FString N=Body->GetBoneName(I).ToString().ToLower();
        if(N.Contains(TEXT("end"))) continue;
        if(N.Contains(TEXT("foxtail")) || N.StartsWith(TEXT("tail"))) Tail.Add(I);
        if(N.Contains(TEXT("catear")) || N.Contains(TEXT("bunnyear"))) Ears.Add(I);
    }
    UE_LOG(LogTemp,Display,TEXT("TRAVEL tail bones %d ear bones %d"),Tail.Num(),Ears.Num());
}

void ADesktopMode::SampleSeat() {
    double S=Travel->Seat;
    SeatWeight=0;
    if(S<=0 && !Travel->Dropping && Travel->Recover<=0) return;
    int Index=Travel->Dropping?3:Travel->Recover>0?4:Travel->SeatTime<=0?2:(S<1?0:1);
    UAnimSequence* Seq=Seats[Index];
    if(!Seq) return;
    if(Active!=Seq) {
        Active=Seq;
        Bench->PlayAnimation(Seq,Index==1);
        Bench->SetComponentTickEnabled(false);
    }
    double Len=Seq->GetPlayLength();
    // Isolate the pelvis lowering and rising portions of the 5.9 bench takes.
    // The entry begins with a long approach, and both takes include idle holds.
    double Pos=Index==1?FMath::Fmod(Travel->SeatTime-1.15,Len):
        Index==0?3.00+1.42*S:.52+(1.-S)*1.3;
    if(Index==3) {
        Pos=FMath::Fmod(Travel->Flight,Len);
        Travel->FallPoseSeen=true;
    } else if(Index==4) {
        Pos=.50+FTravel::RecoveryTime-Travel->Recover;
        Travel->LandPoseSeen=true;
    }
    Bench->SetPosition(FMath::Clamp(Pos,0.,Len),false);
    Bench->TickAnimation(0,false);
    Bench->RefreshBoneTransforms();
    SeatWeight=Index==3?1.:Index==4?FMath::SmoothStep(0.,.31,Travel->Recover):FMath::SmoothStep(0.,.32,S);
    if(S==1.) Seated=true;
}

// Reconstruct local rotations from component-space limb directions. This keeps
// the imported skeleton's segment lengths, bind rotations and accessory hierarchy.
void ADesktopMode::Pose() {
    auto* Source=Driver->GetMesh();
    auto& Local=Body->BoneSpaceTransforms;
    const auto& Ref=Body->GetSkinnedAsset()->GetRefSkeleton();
    Local=Ref.GetRefBonePose();
    TArray<FTransform> Bind, Current;
    Bind.SetNum(Local.Num());
    Current.SetNum(Local.Num());
    for(int i=0;i<Local.Num();++i) {
        int Parent=Ref.GetParentIndex(i);
        Bind[i]=Parent<0?Local[i]:Local[i]*Bind[Parent];
    }
    auto Rest=[&](FName N){int I=Body->GetBoneIndex(N); return I<0?FVector::ZeroVector:Bind[I].GetLocation();};
    BindYaw=(Rest("J_Bip_R_UpperLeg")-Rest("J_Bip_L_UpperLeg")).Rotation().Yaw;
    auto BenchLocation=[this](FName N){return Bench->GetSocketTransform(N,RTS_Component).GetLocation();};
    double SeatYaw=SeatWeight>0 ? -(BenchLocation("thigh_r")-BenchLocation("thigh_l")).Rotation().Yaw : 0;
    auto Point=[&](FName Name) {
        FVector P=FRotator(0,-90,0).RotateVector(Source->GetRelativeRotation().RotateVector(Source->GetSocketTransform(Name,RTS_Component).GetLocation()));
        if(SeatWeight>0) P=FMath::Lerp(P,FRotator(0,SeatYaw,0).RotateVector(BenchLocation(Name)),SeatWeight);
        return P;
    };
    auto Aim=[&](FName Bone,FName Child,FName From,FName To) {
        int I=Body->GetBoneIndex(Bone), J=Body->GetBoneIndex(Child);
        if(I<0 || J<0) return;
        FVector V=Bind[J].GetLocation()-Bind[I].GetLocation();
        FVector D=Point(To)-Point(From);
        D=FRotator(0,BindYaw,0).RotateVector(D);
        if (V.Normalize() && D.Normalize())
            Current[I].SetRotation(FQuat::FindBetweenNormals(V,D)*Bind[I].GetRotation());
    };
    // Bind transforms also serve as the default for bones with no explicit target.
    Current=Bind;
    auto Torso=[&](FName Bone,FName Left,FName Right,FName Base,FName Top) {
        int I=Body->GetBoneIndex(Bone);
        if (I<0) return;
        FVector Across=Point(Right)-Point(Left), Up=Point(Top)-Point(Base);
        if(Across.Normalize() && Up.Normalize())
            Current[I].SetRotation(FRotationMatrix::MakeFromZX(Up,Across).ToQuat()*Bind[I].GetRotation());
    };
    // Blend the bench and locomotion on the source skeleton before solving.
    TBitArray<> Guided(false,Local.Num());
    bool Native=false;
    if(Solver) {
        TArray<FTransform> Pose=Source->GetBoneSpaceTransforms();
        if(SeatWeight>0 && Pose.Num()==Bench->GetBoneSpaceTransforms().Num()) {
            const auto& BenchPose=Bench->GetBoneSpaceTransforms();
            for(int i=0;i<Pose.Num();++i) {
                auto B=BenchPose[i];
                if(i==0) B.SetRotation(FRotator(0,SeatYaw-180.,0).Quaternion()*B.GetRotation());
                Pose[i].BlendWith(B,SeatWeight);
            }
        }
        Pose[0].SetTranslation(FVector::ZeroVector);
        Native=Solver->Run(Source->GetSkinnedAsset()->GetRefSkeleton(),Pose,Ref,Local,Step,true);
        if(Native) {
            // The desktop controller already owns heading and world travel.
            Local[0].SetRotation(FRotator(0,180+BindYaw,0).Quaternion()*Local[0].GetRotation());
            Local[0].SetTranslation(FVector::ZeroVector);
            for(int I=0;I<Local.Num();++I){
                int P=Ref.GetParentIndex(I);
                Current[I]=P<0?Local[I]:Local[I]*Current[P];
            }
        } else Local=Ref.GetRefBonePose();
    }
    if(!Native) Torso("J_Bip_C_Hips","thigh_l","thigh_r","pelvis","spine_02");
    if(!Native) Torso("J_Bip_C_Chest","upperarm_l","upperarm_r","spine_02","neck_01");
    int Head=Body->GetBoneIndex("J_Bip_C_Head");
    if(Head>=0 && !Native) {
        FVector Across=Point("upperarm_r")-Point("upperarm_l");
        FQuat Look=FRotationMatrix::MakeFromZX(FVector::UpVector,Across).ToQuat();
        Current[Head].SetRotation(Look*Bind[Head].GetRotation());
    }
    for(auto Side:{TEXT("L"),TEXT("R")}) {
        FString A=FString(TEXT("J_Bip_"))+Side+TEXT("_"), B=FString(TEXT("_"))+FString(Side).ToLower();
        double Sign=Side[0]=='L'?-1.:1.;
        auto Segment=[&](const TCHAR* Bone,const TCHAR* Child,const TCHAR* From,const TCHAR* To) {
            if(!Native) Aim(FName(*(A+Bone)),FName(*(A+Child)),FName(*(From+B)),FName(*(To+B)));
        };
        Segment(TEXT("UpperArm"),TEXT("LowerArm"),TEXT("upperarm"),TEXT("lowerarm"));
        Segment(TEXT("LowerArm"),TEXT("Hand"),TEXT("lowerarm"),TEXT("hand"));
        Segment(TEXT("UpperLeg"),TEXT("LowerLeg"),TEXT("thigh"),TEXT("calf"));
        Segment(TEXT("LowerLeg"),TEXT("Foot"),TEXT("calf"),TEXT("foot"));

        auto Guide=[&](const TCHAR* Bone,const TCHAR* Child,FVector D,double Alpha) {
            if(Alpha<=0) return;
            int I=Body->GetBoneIndex(FName(*(A+Bone))), J=Body->GetBoneIndex(FName(*(A+Child)));
            if(I<0 || J<0) return;
            FVector V=(Bind[J].GetLocation()-Bind[I].GetLocation()).GetSafeNormal();
            Guided[I]=true;
            FQuat To=FQuat::FindBetweenNormals(V,FRotator(0,BindYaw,0).RotateVector(D.GetSafeNormal()))*Bind[I].GetRotation();
            Current[I].SetRotation(FQuat::Slerp(Current[I].GetRotation(),To,Alpha));
        };
        // Add small asynchronous kicks and a counter-swing while held.
        double Swing=FMath::Sin(Time*7+Sign*.8), H=Travel->Hold;
        Guide(TEXT("UpperArm"),TEXT("LowerArm"),FVector(Sign,-.23,.25+.23*Swing),H);
        Guide(TEXT("LowerArm"),TEXT("Hand"),FVector(Sign*.45,-.45,.8+.3*Swing),H);
        Guide(TEXT("UpperLeg"),TEXT("LowerLeg"),FVector(.17*Sign+Travel->Sway*.5,-.27-.32*Swing,-1),H);
        Guide(TEXT("LowerLeg"),TEXT("Foot"),FVector(Sign*.13,.6-.37*Swing,-1),H);
        if(Sign>0 && Travel->WaveTime>0 && Overlay->MotionNames.IsEmpty()) {
            double T=Travel->WaveTime, Weight=FMath::SmoothStep(0.,.36,FMath::Min(T,2.2-T));
            Guide(TEXT("UpperArm"),TEXT("LowerArm"),FVector(1,-.23,.25),Weight);
            Guide(TEXT("LowerArm"),TEXT("Hand"),FVector(.45*FMath::Sin(T*11),-.18,1),Weight);
        }
    }
    for(int i=0;i<Local.Num();++i) {
        int Parent=Ref.GetParentIndex(i);
        if(Parent<0) continue;
        if(Native && i!=Head && !Guided[i]) {
            Current[i]=Local[i]*Current[Parent];
            continue;
        }
        if(!Current[i].GetRotation().Equals(Bind[i].GetRotation(),1e-7))
            Local[i].SetRotation(Current[Parent].GetRotation().Inverse()*Current[i].GetRotation());
        Current[i]=Local[i]*Current[Parent];
    }
    // Smooth discontinuities between the pose search, bench and gesture layers.
    // Stay in parent space so smoothing never changes the length of a limb.
    if(Smoothed.Num()!=Local.Num()) {
        Smoothed.Reset();
        for(const auto& T:Local) Smoothed.Add(T.GetRotation());
    }
    double Rate=1-FMath::Exp(-Step*(Travel->Seat>0?17.:33.));
    for(int I=0;I<Local.Num();++I) {
        Smoothed[I]=FQuat::Slerp(Smoothed[I],Local[I].GetRotation(),Rate);
        Local[I].SetRotation(Smoothed[I]);
        int Parent=Ref.GetParentIndex(I);
        Current[I]=Parent<0?Local[I]:Local[I]*Current[Parent];
    }
    const FChairCue Cue(Travel->ChairProgress);
    auto& Pocket=Travel->Pocket;
    Interactions->RestHands(*Travel,Body,Bind,Camera->OrthoWidth,Time);
    auto& Library=Interactions->MotionClips;
    Library.Apply(*Travel,*Overlay,Body,Bind,Current,BindYaw,Time,Step,Driver->GetVelocity().Size2D(),Smoke);
    for(double& WeightOnLap:Interactions->LapWeight) WeightOnLap*=1.-Library.Weight;
    PocketHands::Turn(Body,Current,Pocket.Twist());
    if(!Life.Enabled && (Overlay->Options&FDesktopWindow::Physics)) for(int J=0;J<Tail.Num();++J) {
        if(Life.ByBone.IsValidIndex(Tail[J]) && Life.ByBone[Tail[J]]>=0) continue;
        double T=Time*2.65-J*.55;
        double Angle=FMath::Sin(T)*(5.+Travel->Hold*4.)+Travel->Sway*4.;
        Local[Tail[J]].ConcatenateRotation(FRotator(2.5*FMath::Cos(T),0,Angle).Quaternion());
    }
    if(!Life.Enabled && (Overlay->Options&FDesktopWindow::Physics)) for(int I:Ears) {
        if(Life.ByBone.IsValidIndex(I) && Life.ByBone[I]>=0) continue;
        double Side=Body->GetBoneName(I).ToString().Contains(TEXT("_L_"))?-1.:1.;
        double Beat=FMath::Fmod(Time+(Side+1)*.105,5.2);
        double Flick=Beat<.42 ? FMath::Sin(Beat*30)*FMath::Exp(-Beat*6)*15 : 0;
        Local[I].ConcatenateRotation(FRotator(0,0,Side*(Flick+Travel->Hold*6)).Quaternion());
    }
    double Plant=(Travel->Air || Driver->GetCharacterMovement()->IsFalling()) ? 0. :
        (1.-FMath::SmoothStep(2.,85.,Driver->GetVelocity().Size2D())) *
        (1.-Travel->Hold) * (Travel->Recover>0?1.:1.-SeatWeight);
    double Ground=Feet->Solve(Ref,Bind,Local,Current,Point,BindYaw,Step,Plant*(1.-Library.Whole),Smoke && !Review && Time>=NextShot,Library.Whole);
    Ground=Library.Floor(Ground,Current,Camera->OrthoWidth);
    auto& Climb=Travel->Climb;
    Ground+=Climb.Blend*Camera->OrthoWidth*(.064+.009*FMath::Cos(Climb.Phase*2.*PI));
    int Hip=Body->GetBoneIndex("J_Bip_C_Hips");
    double Base=Rest("J_Bip_C_Hips").Z;
    double Crouch=Travel->Air && !Travel->Started ? FMath::Clamp(1.-Travel->Delay/.17,0.,1.) : 0.;
    Crouch+=FMath::Sin(PI*Travel->Landing/.38);
    if(Hip>=0) {
        double H=Current[Hip].GetLocation().Z-Ground;
        Travel->HipHeight=H*Overlay->Size/Camera->OrthoWidth;
        Overlay->Lift=Travel->Dropping ? Travel->FallOffset(Overlay->Y) :
            (Travel->Anchor.Window ? (H-Base*.07) : 0.)*Overlay->Size/Camera->OrthoWidth*FMath::SmoothStep(0.,.9,Travel->Seat);
    }
    double Tilt=Travel->Hold*(Travel->Sway*18+4*FMath::Sin(Time*5));
    Tilt+=Climb.Blend*3.*FMath::Sin(PI*Climb.Phase);
    Tilt+=FMath::Sin(Travel->Mind.InviteTime*PI*1.78)*3.5*FMath::SmoothStep(0.,.4,Travel->Mind.InviteTime);
    Tilt+=Travel->ChairSide*7.*FMath::Square(FMath::Sin(PI*Travel->ChairProgress));
    FQuat Lean=FRotator(0,0,Tilt).Quaternion();
    FVector Shift=FVector(0,0,Base)-Lean.RotateVector(FVector(0,0,Base));
    Body->SetWorldLocationAndRotation(FVector(0,0,2000-Ground-Crouch*Base*.048)+Shift,Lean*FRotator(0,90+Heading-BindYaw,0).Quaternion());
    if(Pocket.Active()) {
        auto StagePoint=[&](FName Name,FVector Fallback) {
            int I=Body->GetBoneIndex(Name);
            if(I<0) return Fallback;
            auto P=Body->GetComponentTransform().TransformPosition(Current[I].GetLocation());
            return (P-FVector(0,0,2000))*(100./Camera->OrthoWidth);
        };
        FVector L=StagePoint("J_Bip_L_UpperArm",FVector(0,0,60-SeatWeight*18));
        FVector R=StagePoint("J_Bip_R_UpperArm",L);
        FVector Face=StagePoint("J_Bip_C_Head",(L+R)*.5+FVector(0,0,6));
        FVector Eyes=(StagePoint("J_Adj_L_FaceEye",Face+FVector(4,0,5))+
                      StagePoint("J_Adj_R_FaceEye",Face+FVector(4,0,5)))*.5;
        const bool Left=Pocket.Side>0;
        const FVector Shoulder=Left?L:R;
        const FVector Elbow=StagePoint(Left?"J_Bip_L_LowerArm":"J_Bip_R_LowerArm",Shoulder);
        const FVector Wrist=StagePoint(Left?"J_Bip_L_Hand":"J_Bip_R_Hand",Elbow);
        const double Span=FVector::Dist(Shoulder,Elbow)+FVector::Dist(Elbow,Wrist);
        Pocket.Pose((L.Z+R.Z)*.5,Eyes+FVector(.6,0,-3.),(L.X+R.X)*.5,
                    Shoulder,Span,Travel->Seat>.5,Interactions->Motion);
    }
    Furniture->Draw(Travel->ChairProgress,Travel->ChairSide,Camera->OrthoWidth,
        Body->GetComponentTransform().TransformPosition(Current[Hip].GetLocation()),Travel->Seat);
    const auto& Hands=Interactions->Prepare(*Travel,*Furniture,Body,Bind,Camera->OrthoWidth);
    PoseDesktopProps(*Travel,Body,Current,Bind,Camera->OrthoWidth,BindYaw,*Interactions,Hands);
    auto& Reach=Travel->Reach;
    Reach.Apply(Body,Camera,Current,Step);
    PocketHands::Settle(Pocket,Body,Step*(Travel->PocketTest?2.4:1.),
        Travel->ChairProgress>0 || Travel->Seat>0 || Library.Weight>.001 || Library.Fading);
    const double Interest=(Travel->Chasing || Travel->Mind.InviteTime>0)?1.:.56*(1.-FMath::SmoothStep(2.,5.,Travel->Chase.Still));
    const double Weight=Interest*(1.-Climb.Blend)*(1.-Travel->Hold)*(Travel->Air?.45:1.);
    const FVector2D Prop(Travel->ChairSide*FMath::Max(.13,Cue.Across),-.08);
    FVector2D Watch=FMath::Lerp(Reach.Pointer,Prop,Cue.Look);
    double InterestWeight=FMath::Lerp(Weight,1.,Cue.Look);
    if(Pocket.Active()) {
        // Match gaze to the real depth of the portal, not the OS pointer plane.
        double Turn=FMath::Abs(Pocket.Twist())/52.;
        Watch=FMath::Lerp(Watch,FVector2D(-Pocket.Focus.Y*(1.+1.7*Turn),Pocket.Focus.Z-43.)*.01,Pocket.Look);
        InterestWeight=FMath::Lerp(InterestWeight,1.,Pocket.Look);
    }
    Travel->Attention.Apply(Body,Camera,Current,Bind,Watch,InterestWeight*(1.-Library.Weight*.86)*((Overlay->Options&FDesktopWindow::Gaze) || Pocket.Active() || Travel->Chasing ? 1.:0.),Reach.Delight,Step);
    Life.Looking=Travel->Attention.Focus>.05;
    Life.PlaySmile=FMath::Max3(.52*Cue.Look,Reach.Delight,FMath::SmoothStep(0.,.7,Travel->Mind.InviteTime));
    Life.PlaySmile=FMath::Max(double(Life.PlaySmile),Library.Grin);
    if(Pocket.Active()) Life.PlaySmile=Pocket.Smile*Pocket.Look;
    int Motion=Travel->Hold>.15?8:Travel->Air?4:Travel->Seat>.5?5:Driver->GetVelocity().Size2D()>160?2:0;
    Life.TalkMood=Voice->Stage==3?Voice->Mood:Voice->Stage==1?1:Voice->Stage==2?0:-1;
    Life.Mouth=Voice->Stage==3?Voice->Level/255.f:0.f;
    Life.Vowel=Voice->Vowel;
    Life.SupportPlane=Library.Whole>.01?Ground:-DBL_MAX;
    Life.TailClearance=Library.Phrase.Roll?Camera->OrthoWidth*.06*Library.Whole:0.;
    Life.Apply(Body,Step,0,Motion,(Overlay->Options&FDesktopWindow::Physics)!=0,Motion==0 && Driver->GetVelocity().Size2D()<12 && !Overlay->VoiceEngaged);
    Body->MarkRefreshTransformDirty();
    Body->RefreshBoneTransforms();
    PocketHands::Attach(Pocket,Body,Camera->OrthoWidth);
    Props->Draw(Pocket,Camera->OrthoWidth);
    Interactions->Contact(*Travel,*Furniture,*Props,Body,Camera->OrthoWidth,Step*(Travel->PocketTest?2.4:1.),Smoke);
    auto& Portal=Travel->Portal;
    Portal.Spell=0.;
    if(Cue.Gate>.01) {
        const bool Left=Travel->ChairSide>0;
        FName Tip=Left?FName("J_Bip_L_Index3"):FName("J_Bip_R_Index3");
        if(Body->GetBoneIndex(Tip)<0) Tip=Left?FName("J_Bip_L_Hand"):FName("J_Bip_R_Hand");
        if(Body->GetBoneIndex(Tip)>=0) {
            auto Project=[&](FVector V) {
                return FVector2D(-V.Y/Camera->OrthoWidth-Travel->ChairSide*FChairCue::Center,
                                 FChairCue::Height-(V.Z-2000.)/Camera->OrthoWidth);
            };
            Portal.Finger=Project(Body->GetBoneLocation(Tip));
            Portal.Back=Cue.Reveal>.001 ? Project(Furniture->Root->GetComponentTransform().TransformPosition(
                FVector(-19,11*Travel->ChairSide,93))) : FVector2D::ZeroVector;
            Portal.Spell=FMath::SmoothStep(.10,.24,Travel->ChairProgress)*(1.-FMath::SmoothStep(.52,.68,Travel->ChairProgress));
        }
    }
    Reach.CheckContact(Body,Camera);
    if(Reach.JustCaught) {
        Life.FlickAt=Life.Clock;
        Life.SwishAt=Life.Clock;
    }
}
void ADesktopMode::Render() {
    if(Smoke && !Review && !Voice->Studio.Testing && Time>14 && Time<14.2 && !Overlay->Drag) Overlay->RequestedSize=1400;
    if(Overlay->RequestedSize && Time-Overlay->LastResize>.065) {
        Overlay->Allocate(Overlay->RequestedSize);
        Overlay->RequestedSize=0;
        Overlay->LastResize=Time;
    }
    if(Target->SizeX!=Overlay->Size) Target->ResizeTarget(Overlay->Size,Overlay->Size);
    if(Review && Review->Rig.Enabled) {
        if(!Review->Rig.Step(Interactions->MotionClips,Body,Time,Camera->OrthoWidth)) {
            Ready=false; FPlatformMisc::RequestExit(false); return;
        }
        if(!Review->Rig.Save) return;
    }
    // Move spare margin from under the soles to above the head for raised
    // hands. Keep the logical camera stable for cursor and prop targeting.
    const FVector Origin=Camera->GetComponentLocation();
    Camera->SetWorldLocation(Origin+FVector::UpVector*(Camera->OrthoWidth*(Overlay->FrameFoot-.93)));
    Camera->CaptureScene();
    Camera->SetWorldLocation(Origin);
    if(Review) {
        if(!Review->Capture(Interactions->MotionClips,Body,Target,Time)) {
            Ready=false; FPlatformMisc::RequestExit(false);
        }
        return;
    }
    Pipeline->Pump(Target->GameThread_GetRenderTargetResource(),Overlay->Size);
    double Now=FPlatformTime::Seconds();
    if(Now-ReportAt>=2) {
        Overlay->FPS=FMath::RoundToInt((Frames-LastFrames)/(Now-ReportAt));
        LastFrames=Frames;
        ReportAt=Now;
        GEngine->SetMaxFPS(Overlay->Refresh());
        UE_LOG(LogTemp,Display,TEXT("OVERLAY fps=%d hz=%d size=%d monitors=%d windowEdges=%d"),Overlay->FPS,Overlay->Hz,Overlay->Size,Overlay->Map.Count,Overlay->Map.Edges.Num()-Overlay->Map.Count);
    }
    if(!Pipeline->Take(Overlay->Size,Pixels)) return;
    if(!Overlay->Bits) return;
    auto* Dst=static_cast<FColor*>(Overlay->Bits);
    FDesktopFrames::Composite(Dst,Pixels.GetData(),Pixels.Num());
    Voice->Studio.Capture(Dst,Overlay->Size,VoiceProfile,Time);
    // Count a sparse sample. Full-resolution per-pixel statistics cost
    // several milliseconds at larger sizes and are unnecessary for health checks.
    int Opaque=0;
    for(int I=0;I<Pixels.Num();I+=67) Opaque+=Dst[I].A>150;
    Opaque*=67;
    if(Overlay->Present() && Opaque>Pixels.Num()/500 && Opaque<Pixels.Num()/2) ++Frames;
    Travel->DrawPortal(*Overlay,Time);
    if(!Smoke && Time>8 && !Frames) {
        UE_LOG(LogTemp,Error,TEXT("DESKTOP overlay not visible"));
        FPlatformMisc::RequestExit(false);
    }
    if(Voice->Studio.Testing) return;
    if(Smoke && Time>=16.56 && Time-Step<16.56) {
        FString File=FPaths::ProjectSavedDir()/TEXT("ShotCatch.bmp");
        FFileHelper::CreateBitmap(*File,Overlay->Size,Overlay->Size,Dst);
    }
    if (Smoke && Time>=NextShot) {
        UE_LOG(LogTemp,Display,TEXT("DESKTOP stage=%s camera=%s visible=%d center=%s"),*Body->Bounds.Origin.ToString(),*Camera->GetComponentLocation().ToString(),int(Body->IsVisible()),*Dst[Pixels.Num()/2+Overlay->Size/2].ToString());
        FString File=FPaths::ProjectSavedDir()/FString::Printf(TEXT("Shot%d.bmp"),NextShot);
        FFileHelper::CreateBitmap(*File,Overlay->Size,Overlay->Size,Dst);
        UE_LOG(LogTemp,Display,TEXT("DESKTOP pixels=%d frame=%d"),Opaque,Frames);
        UE_LOG(LogTemp,Display,TEXT("DESKTOP speed=%.1f foot=%s"),Driver->GetVelocity().Size(),*Driver->GetMesh()->GetSocketTransform("foot_l",RTS_Component).GetLocation().ToString());
        NextShot+=1;
    }
}
