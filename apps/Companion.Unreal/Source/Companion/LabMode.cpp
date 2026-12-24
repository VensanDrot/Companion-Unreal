#include "LabMode.h"
#include "CompanionRetarget.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "MotionPanel.h"
#include "Widgets/SWindow.h"
#include "Windows/WindowsHWrapper.h"

ALabMode::ALabMode() {
    DefaultPawnClass=nullptr;
    HUDClass=nullptr;
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.bStartWithTickEnabled=true;
    PrimaryActorTick.TickGroup=TG_PostUpdateWork;
}
void ALabMode::BeginPlay(){
    Super::BeginPlay();
    Test=FParse::Param(FCommandLine::Get(),TEXT("LabTest"));
    auto* W=GetWorld();
    auto* PC=W->GetFirstPlayerController();
    auto LoadPath=[](FString Name){
        FString Path;
        FFileHelper::LoadFileToString(Path,*(FPaths::ProjectSavedDir()/Name));
        return Path.TrimStartAndEnd();
    };
    auto* Base=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin"));
    auto* Avatar=LoadObject<USkeletalMesh>(nullptr,*LoadPath(TEXT("AvatarPath.txt")));
    Rig=LoadObject<UIKRetargeter>(nullptr,*CompanionRigPath(Avatar));
    Solver=new FCompanionRetarget();
    if(!Rig || Rig->GetPreviewMesh(ERetargetSourceOrTarget::Target)!=Avatar || !Solver->Init(Base,Avatar,Rig)) {
        UE_LOG(LogTemp,Error,TEXT("LAB missing assets or IK setup failed"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    UE_LOG(LogTemp,Display,TEXT("LAB IK ready %s -> %s"),*Base->GetName(),*Avatar->GetName());
    auto* Stage=W->SpawnActor<AActor>();
    auto Make=[Stage](USkeletalMesh* Mesh){
        auto* C=NewObject<UPoseableMeshComponent>(Stage);
        C->SetSkinnedAssetAndUpdate(Mesh);
        C->SetCastShadow(true);
        C->SetBoundsScale(3.f);
        C->RegisterComponent();
        return C;
    };
    Left=Make(Base); Right=Make(Avatar);
    Life.Init(Right);
    Right->SetTextureForceResidentFlag(true);
    Right->SetForcedLOD(1);
    auto MakeSampler=[Stage,Base](){
        auto* Hidden=NewObject<USkeletalMeshComponent>(Stage);
        Hidden->SetSkeletalMeshAsset(Base);
        Hidden->SetVisibility(false);
        Hidden->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        Hidden->RegisterComponent();
        Hidden->SetComponentTickEnabled(false);
        return Hidden;
    };
    Sampler=MakeSampler();
    Landing=MakeSampler();
    auto* Land=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Characters/UEFN_Mannequin/Animations/Jump/M_Neutral_Jump_F_Land_Stand_Light_Rfoot.M_Neutral_Jump_F_Land_Stand_Light_Rfoot"));
    if(!Land){ FPlatformMisc::RequestExit(false);return; }
    Landing->PlayAnimation(Land,false);
    Landing->SetComponentTickEnabled(false);
    auto Clip=[this](const TCHAR* Name,FString Path) {
        FString Id=TEXT("/Game/Characters/UEFN_Mannequin/Animations/")+Path+TEXT(".")+FPaths::GetCleanFilename(Path);
        auto* A=LoadObject<UAnimSequence>(nullptr,*Id);
        if(!A) {UE_LOG(LogTemp,Error,TEXT("LAB Missing %s"),*Id);return;}
        Names.Add(Name); Clips.Add(A);
        UE_LOG(LogTemp,Display,TEXT("LAB %s %.2fs"),Name,A->GetPlayLength());
    };
    Clip(TEXT("Idle"),TEXT("Idle/M_Neutral_Stand_Idle_Loop"));
    Clip(TEXT("Walk"),TEXT("Walk/M_Neutral_Walk_Loop_F"));
    Clip(TEXT("Run"),TEXT("Run/M_Neutral_Run_Loop_F"));
    Clip(TEXT("Turn"),TEXT("Idle/M_Neutral_Stand_Turn_180_L"));
    Clip(TEXT("Jump"),TEXT("Jump/M_Neutral_Jump_F_Start_Stand_Lfoot"));
    Clip(TEXT("Sit down"),TEXT("Interactions/Bench/M_interaction_bench_into_F_Lfoot"));
    Clip(TEXT("Stand up"),TEXT("Interactions/Bench/M_interaction_bench_out_to_stand"));
    Clip(TEXT("Crouch"),TEXT("Crouch/M_Neutral_Crouch_Loop_F"));
    Clip(TEXT("Grab"),TEXT("Idle/M_Neutral_Stand_Idle_Loop"));
    if(Clips.Num()!=9) {FPlatformMisc::RequestExit(false);return;}

    auto Light=[Stage](FRotator Rot,FColor Color,float Intensity){
        auto* L=NewObject<UDirectionalLightComponent>(Stage);
        L->SetMobility(EComponentMobility::Movable);
        L->SetWorldRotation(Rot);
        L->SetLightColor(FLinearColor(Color));
        L->SetIntensity(Intensity);
        L->SetCastShadows(false);
        L->SetSpecularScale(.12f);
        L->RegisterComponent();
    };
    Light(FRotator(-35,-128,0),FColor(255,232,219),2.5f);
    Light(FRotator(-8,-35,0),FColor(231,236,255),1.48f);
    Light(FRotator(-32,85,0),FColor(165,223,255),3.25f);
    Light(FRotator(60,-90,0),FColor(226,231,255),.86f);
    auto Surface=[Stage](bool Disc,FVector Pos,FVector Scale,FLinearColor Color){
        auto* C=NewObject<UStaticMeshComponent>(Stage);
        C->SetMobility(EComponentMobility::Movable);
        C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,Disc?TEXT("/Engine/BasicShapes/Cylinder.Cylinder"):TEXT("/Engine/BasicShapes/Cube.Cube")));
        C->SetWorldLocation(Pos); C->SetWorldScale3D(Scale);
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->SetCastShadow(false);
        C->RegisterComponent();
        C->SetMaterial(0,LoadObject<UMaterial>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
        if(auto* M=C->CreateDynamicMaterialInstance(0)) M->SetVectorParameterValue(TEXT("Color"),Color);
        return C;
    };
    Surface(false,FVector(0,-350,0),FVector(30,.1,30),FLinearColor(.018f,.026f,.044f));
    Surface(false,FVector(0,0,-6),FVector(30,30,.1),FLinearColor(.031f,.043f,.067f));
    for(double X:{-108.,108.}) {
        Surface(true,FVector(X,0,-1.4),FVector(1.58,1.58,.018),FLinearColor(.08f,.115f,.16f));
        Surface(true,FVector(X,0,-.6),FVector(1.56,1.56,.012),FLinearColor(.048f,.064f,.092f));
        Surface(true,FVector(X,0,.01),FVector(.85,.46,.0001),FLinearColor(.009f,.012f,.017f));
        auto* Seat=Surface(false,FVector(X,0,20),FVector(.76,.47,.4),FLinearColor(.095f,.135f,.19f));
        Seat->SetVisibility(false);
        Benches.Add(Seat);
    }
    Lens=W->SpawnActor<ACameraActor>();
    auto* Cam=Lens->GetCameraComponent();
    Cam->ProjectionMode=ECameraProjectionMode::Orthographic;
    Cam->bConstrainAspectRatio=false;
    Cam->bOverrideAspectRatioAxisConstraint=true;
    Cam->AspectRatioAxisConstraint=AspectRatio_MaintainXFOV;
    Cam->OrthoWidth=560;
    Cam->PostProcessSettings.bOverride_AmbientOcclusionIntensity=true;
    Cam->PostProcessSettings.AmbientOcclusionIntensity=0;
    Cam->PostProcessSettings.bOverride_BloomIntensity=true;
    Cam->PostProcessSettings.BloomIntensity=0;
    Cam->PostProcessSettings.bOverride_VignetteIntensity=true;
    Cam->PostProcessSettings.VignetteIntensity=0;
    Lens->SetActorLocationAndRotation(FVector(0,750,174),FRotator(-7,-90,0));
    PC->bAutoManageActiveCameraTarget=false;
    PC->SetViewTarget(Lens);
    PC->bShowMouseCursor=true;
    PC->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    // Match the physical client area even when Windows is scaled above 100%.
    auto SetQuality=[](const TCHAR* Name,float Value){
        if(auto* V=IConsoleManager::Get().FindConsoleVariable(Name)) V->Set(Value,ECVF_SetByCode);
    };
    SetQuality(TEXT("r.SecondaryScreenPercentage.GameViewport"),100);
    SetQuality(TEXT("r.ScreenPercentage"),100);
    SetQuality(TEXT("r.Tonemapper.Sharpen"),.45f);
    SetQuality(TEXT("r.FXAA.Quality"),5);
    SetQuality(TEXT("r.Streaming.MipBias"),0);
    GEngine->bSmoothFrameRate=false;
    UpdateDisplay();
    Panel=SNew(SMotionPanel).Lab(this);
    GEngine->GameViewport->AddViewportWidgetContent(Panel.ToSharedRef(),100);
    Select(Test?1:0);
    Ready=true;
}

void ALabMode::Select(int Index){
    if(!Clips.IsValidIndex(Index)) return;
    if(Choice>=0 && !Paused && !Test) {From=Left->BoneSpaceTransforms; Blend=.25;}
    else Blend=0;
    Choice=Index;Time=0;
    auto* Clip=Clips[Index].Get();
    Length=Index==8?2.6:Index==5?3.65:Index==6?2.55:Clip->GetPlayLength();
    Sampler->PlayAnimation(Clip,false);
    Sampler->SetComponentTickEnabled(false);
}
void ALabMode::Seek(double Alpha) {Life.Reset=true;Paused=true;Blend=0;Time=Length*FMath::Clamp(Alpha,0.,1.);}
void ALabMode::Action(int Code) {
    double Frame=1./Clips[Choice]->GetSamplingFrameRate().AsDecimal();
    if(Code==25) {
        do { Mood=(Mood+1)%9; }
        while(Mood>=2 && (!Life.Expressions.IsValidIndex(Mood-2) || Life.Expressions[Mood-2]<0));
        return;
    }
    if(Code==26) { Physics=!Physics; Life.Reset=true;return; }
    if(Code==27 || Code==28) {
        Physics=true; Paused=false;
        if(Code==27) Life.FlickAt=Life.Clock;
        else Life.SwishAt=Life.Clock;
        return;
    }
    if(Code==29) {View=3;return;}
    if(Code>=30 && Code<=38) { Mood=Code-30;return; }
    if(Code<9) Select(Code);
    else if(Code<13) Rate=Code-9;
    else if(Code<16) View=Code-13;
    else if(Code==16) {if(Time>=Length)Time=0; Paused=!Paused;}
    else if(Code==17) Seek((Time-Frame)/Length);
    else if(Code==18) Seek((Time+Frame)/Length);
    else if(Code==19) {Time=0;Blend=0;}
    else if(Code==20) IK=!IK;
    else if(Code==21) Repeat=!Repeat;
    else if(Code==23 || Code==24) Detail=Detail==Code-22 ? 0 : Code-22;
}
void ALabMode::Evaluate(float Dt){
    const double SampleTime=Time+(Choice==5?2.68:0.);
    Sampler->SetPosition(SampleTime,false);
    Sampler->TickAnimation(0,false);
    Sampler->RefreshBoneTransforms();
    auto& Local=Left->BoneSpaceTransforms;
    Local=Sampler->GetBoneSpaceTransforms();
    if(Local.IsEmpty()) return;
    auto& Ref=Left->GetSkinnedAsset()->GetRefSkeleton();
    // Keep planar travel on the pads but restore any root rotation or
    // vertical movement stripped by the asset's root lock during sampling.
    auto AnimRoot=Clips[Choice]->ExtractRootTrackTransform(FAnimExtractContext(SampleTime),nullptr);
    // The takeoff asset keeps falling for over six metres. Blend in the
    // right-foot landing before contact, using one trajectory for both poses.
    if(Choice==4 && Time>1.02) {
        constexpr double Contact=1.29;
        Landing->SetPosition(Time-Contact+.5,false);
        Landing->TickAnimation(0,false);
        Landing->RefreshBoneTransforms();
        const auto& Recover=Landing->GetBoneSpaceTransforms();
        float Weight=FMath::SmoothStep(1.02,Contact,Time);
        if(Recover.Num()==Local.Num()) {
            for(int i=1;i<Local.Num();++i) Local[i].BlendWith(Recover[i],Weight);
        }
        AnimRoot.SetLocation(FVector(0,0,FMath::Max(0.,AnimRoot.GetLocation().Z)));
    }
    Local[0].SetRotation(AnimRoot.GetRotation());
    Local[0].SetLocation(FVector(0,0,AnimRoot.GetLocation().Z));
    if(Choice==8) {
        double A=FMath::Sin(PI*Time/Length);
        for(int I:{-1,1}){
            auto Swing=[&](FName N,double Amount){
                int B=Ref.FindBoneIndex(N);
                if(B>=0) Local[B].ConcatenateRotation(FRotator(0,Amount*A,0).Quaternion());
            };
            Swing(I>0?"upperarm_l":"upperarm_r",I*(58+12*FMath::Sin(Time*8)));
            Swing(I>0?"lowerarm_l":"lowerarm_r",I*18*FMath::Sin(Time*8+I));
            Swing(I>0?"thigh_l":"thigh_r",24*FMath::Sin(Time*7+I));
        }
        Local[0].AddToTranslation(FVector(0,0,A*32));
    }
    if(Blend>0 && From.Num()==Local.Num()){
        float T=FMath::SmoothStep(0.,.25,Blend);
        for(int i=0;i<Local.Num();++i) Local[i].BlendWith(From[i],T);
        if(!Paused) Blend=FMath::Max(0.,Blend-Dt*Speeds[Rate]);
    }
    if(!Solver->Run(Ref,Local,Right->GetSkinnedAsset()->GetRefSkeleton(),Right->BoneSpaceTransforms,Dt,IK)){
        UE_LOG(LogTemp,Error,TEXT("LAB bad pose"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    Angle=FMath::FInterpTo(Angle,View==0?0.:View==1?-32.:View==2?-90.:-180.,Dt,12.);
    auto Place=[&](UPoseableMeshComponent* C,double X){
        C->SetWorldLocationAndRotation(FVector(X,0,0),FRotator(0,Angle,0));
        C->MarkRefreshTransformDirty();
        C->RefreshBoneTransforms();
    };
    TArray<FTransform> BeforeLife;
    if(Test && !Detail && LastSample!=Choice) BeforeLife=Right->BoneSpaceTransforms;
    Life.Apply(Right,Paused?0.:Dt*Speeds[Rate],Mood,Choice,Physics,Choice==0 || Choice==5);
    Place(Left,-108);Place(Right,108);
    for(int I=0;I<2;++I) {
        bool Sit=Choice==5 || Choice==6;
        auto* Block=Benches[I].Get();
        Block->SetVisibility(Sit);
        if(Sit) {
            // Match the contact height of each skeleton.
            double Height=I?49.:43.;
            Block->SetWorldScale3D(FVector(.72,.37,Height/100));
            double Away=Choice==6 ? FMath::SmoothStep(.65,1.65,Time) : 1-FMath::SmoothStep(.3,1.4,Time);
            auto* Character=I?Right.Get():Left.Get();
            auto Hip=Character->GetSocketLocation(I?"J_Bip_C_Hips":"pelvis");
            Hip.Z=Height*.5;
            Block->SetWorldLocationAndRotation(Hip+FRotator(0,Angle,0).RotateVector(FVector(0,-10-44*Away,0)),FRotator(0,Angle,0));
        }
    }
    if(Test && !Detail && LastSample!=Choice) {
        LastSample=Choice;
        TArray<FTransform> FK;
        if(Solver->Run(Ref,Local,Right->GetSkinnedAsset()->GetRefSkeleton(),FK,Dt,false)){
            double Delta=0;
            for(int I=0;I<FK.Num();++I) Delta=FMath::Max(Delta,FK[I].GetRotation().AngularDistance(BeforeLife[I].GetRotation()));
            if(Delta>.001) ChangedClips|=(1<<Choice);
            MaxIKDelta=FMath::Max(MaxIKDelta,Delta);
            UE_LOG(LogTemp,Display,TEXT("LAB %s IK delta %.4f pelvis %.1f / %.1f root %.1f yaw %.1f"),*Names[Choice],Delta,
                Left->GetSocketLocation("pelvis").Z,Right->GetSocketLocation("J_Bip_C_Hips").Z,AnimRoot.GetLocation().Z,AnimRoot.Rotator().Yaw);
        }
    }
}
void ALabMode::UpdateDisplay() {
    double Now=FPlatformTime::Seconds();
    if(LastTickTime>0 && (Fps || Now-LastTickTime<1.)) {
        float Ms=(Now-LastTickTime)*1000.;
        FrameMs.Add(Ms);
        MeasureSeconds+=Ms*.001;
    }
    LastTickTime=Now;
    if(MeasureSeconds<2. && RefreshHz) return;
    if(auto W=GEngine->GameViewport->GetWindow()) {
        if(auto Native=W->GetNativeWindow()) {
            auto Handle=static_cast<HWND>(Native->GetOSWindowHandle());
            if(!Fps) UE_LOG(LogTemp,Display,TEXT("LAB window DPI=%u"),GetDpiForWindow(Handle));
            MONITORINFOEXW Info{};
            Info.cbSize=sizeof(Info);
            DEVMODEW Mode{};
            Mode.dmSize=sizeof(Mode);
            if(GetMonitorInfoW(MonitorFromWindow(Handle,MONITOR_DEFAULTTONEAREST),&Info) &&
               EnumDisplaySettingsW(Info.szDevice,ENUM_CURRENT_SETTINGS,&Mode) && Mode.dmDisplayFrequency>1)
                RefreshHz=Mode.dmDisplayFrequency;
        }
    }
    // BeginPlay can precede creation of the native game window. Retry next
    // frame until it exists instead of capping the first two seconds at 60.
    GEngine->SetMaxFPS(RefreshHz ? RefreshHz : 60);
    if(!RefreshHz && MeasureSeconds<2.) return;
    if(!RefreshHz) RefreshHz=60;
    if(!FrameMs.IsEmpty()) {
        FrameMs.Sort();
        Fps=FMath::RoundToInt(FrameMs.Num()/MeasureSeconds);
        FVector2D Size;
        GEngine->GameViewport->GetViewportSize(Size);
        UE_LOG(LogTemp,Display,TEXT("LAB render %.0fx%.0f fps=%d hz=%d p95=%.2fms"),Size.X,Size.Y,Fps,RefreshHz,FrameMs[(FrameMs.Num()-1)*95/100]);
        MeasureSeconds=0;
        FrameMs.Reset();
    }
}

void ALabMode::UpdateCamera(float Dt) {
    FVector2D Size;
    GEngine->GameViewport->GetViewportSize(Size);
    if(Size.Y<=1) return;
    double Ratio=Size.X/Size.Y;
    double Width=FMath::Max(575.,365.*Ratio)*(Choice==4?1.41:1.);
    FVector Position(0,750,174+(Choice==8?18.:Choice==4?55.:0.));
    if(Detail) {
        const bool Face=Detail==1;
        auto Point=Face ? Right->GetSocketLocation("J_Bip_C_Head") :
            (Right->GetSocketLocation("J_Bip_L_Foot")+Right->GetSocketLocation("J_Bip_R_Foot"))*.5;
        Width=FMath::Max(Face?95.:130.,Ratio*(Face?84.:122.));
        Position=Point+FVector(0,750,Face?91.:81.);
    }
    // During playback, ease into framing changes. Scrubbing must stay exact.
    if(!Paused && !Test && !Detail && Blend>0) {
        auto Alpha=1.-FMath::Exp(-26.*Dt);
        Position=FMath::Lerp(Lens->GetActorLocation(),Position,Alpha);
        Width=FMath::Lerp(double(Lens->GetCameraComponent()->OrthoWidth),Width,Alpha);
    }
    Lens->GetCameraComponent()->OrthoWidth=Width;
    Lens->SetActorLocation(Position);
}

void ALabMode::Tick(float Dt){
    Super::Tick(Dt);
    if(!Ready)return;
    Panel->Invalidate(EInvalidateWidgetReason::Paint);
    UpdateDisplay();
    auto* PC=GetWorld()->GetFirstPlayerController();
    if(PC->WasInputKeyJustPressed(EKeys::R)) Action(19);
    if(PC->WasInputKeyJustPressed(EKeys::I)) Action(20);
    if(PC->WasInputKeyJustPressed(EKeys::V)) Action(View==2?29:13+(View+1)%4);
    if(PC->WasInputKeyJustPressed(EKeys::Y)) Action(28);
    if(PC->WasInputKeyJustPressed(EKeys::SpaceBar)) Action(16);
    if(PC->WasInputKeyJustPressed(EKeys::Left)) Action(17);
    if(PC->WasInputKeyJustPressed(EKeys::Right)) Action(18);
    if(PC->WasInputKeyJustPressed(EKeys::Escape)) FPlatformMisc::RequestExit(false);
    if(PC->WasInputKeyJustPressed(EKeys::F)) Action(23);
    if(PC->WasInputKeyJustPressed(EKeys::B)) Action(24);
    if(PC->WasInputKeyJustPressed(EKeys::E)) Action(25);
    if(PC->WasInputKeyJustPressed(EKeys::P)) Action(26);
    if(PC->WasInputKeyJustPressed(EKeys::T)) Action(27);
    if(!Paused) {
        Time+=FMath::Min(.08f,Dt)*Speeds[Rate];
        if(Time>=Length) {
            if(Repeat) {
                const double Remaining=FMath::Fmod(Time,Length);
                // Loop the two halves of the same bench interaction together.
                if(Choice==5 || Choice==6) Select(Choice==5?6:5);
                else if(Choice!=1 && Choice!=2 && Choice!=7) {From=Left->BoneSpaceTransforms;Blend=.25;}
                Time=Remaining;
            }
            else {Paused=true;Time=Length;}
        }
    }
    if(Test) {
        if(CaptureIn>0 && --CaptureIn==0) {
            if(Shot>=12 && Shot<=14 && Life.Enabled && Life.Expressions[Mood-2]>=0) {
                int Idx=Life.Expressions[Mood-2];
                if(!Right->MorphTargetWeights.IsValidIndex(Idx) || Right->MorphTargetWeights[Idx]<.95f ||
                   Right->ActiveMorphTargets.IsEmpty()) {
                    UE_LOG(LogTemp,Error,TEXT("LAB missing facial pose"));
                    FPlatformMisc::RequestExit(false); Ready=false; return;
                }
                UE_LOG(LogTemp,Display,TEXT("LIFE face %s"),FAvatarLife::Label(Mood));
            }
            FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
                FPaths::ProjectSavedDir()/FString::Printf(TEXT("Lab%d.png"),Shot>11?Shot-1:Detail?8+Detail:Choice)),true,false);
        }
        TestClock+=FMath::Min(.05f,Dt);
        if(TestClock>4.5+Shot*.65) {
            if(Shot>=(Life.Enabled?16:11)){
                UE_LOG(LogTemp,Display,TEXT("LIFE peak angles hair=%.2f ear=%.2f tail=%.2f"),Life.Peak[0],Life.Peak[1],Life.Peak[2]);
                bool Features=Life.ToonCount==Life.ExpectedToon && Life.OutlineCount==Life.ExpectedOutline;
                for(int K=0;K<3;++K)
                    if(Life.Joints.ContainsByPredicate([K](const auto& J){return int(J.Type)==K;}))
                        Features &= Life.Peak[K]>.01;
                UE_LOG(LogTemp,Display,TEXT("LAB %s max IK delta %.3f"),ChangedClips==((1<<9)-1) && Features?TEXT("PASS"):TEXT("FAIL"),MaxIKDelta); FPlatformMisc::RequestExit(false); Ready=false;return;}
            int Order[]={1,0,2,3,4,5,6,7,8,0,1,0,0,0,0,5};
            if(Shot==9 || Shot==10){ Angle=0; View=0; Action(Shot==9?23:24); }
            if(Shot>=11 && Shot<=13){ Detail=1; Action(Shot==11?33:Shot==12?37:34); }
            if(Shot==14){ Detail=0;Angle=-180;Action(29);Action(30); }
            if(Shot==15){ Detail=0;Angle=-90;View=2; }
            Action(Order[Shot]);
            Seek(Shot==15?1.3/Length:Choice==5?2.02/Length:Choice==6?1.1/Length:.43);
            if(Choice==4) {
                Evaluate(1.f/60);
                double Sample=Time;
                bool Airborne=false;
                for(int Frame=0;Frame<=150;++Frame) {
                    Time=Frame/60.;
                    Evaluate(1.f/60);
                    double Z=Left->GetSocketLocation("pelvis").Z;
                    double AvatarZ=Right->GetSocketLocation("J_Bip_C_Hips").Z;
                    Airborne|=Z>145 && AvatarZ>145;
                    if(Z<40 || AvatarZ<40 || Z>200 || AvatarZ>200 ||
                       (Frame==150 && (Z>105 || AvatarZ>120))) {
                        UE_LOG(LogTemp,Error,TEXT("LAB Lost jump at %.2f"),Time);
                        FPlatformMisc::RequestExit(false); Ready=false;return;
                    }
                }
                if(!Airborne){FPlatformMisc::RequestExit(false);Ready=false;return;}
                UE_LOG(LogTemp,Display,TEXT("LAB checked 151 jump samples"));
                Time=Sample;
            }
            CaptureIn=4; // Let the camera catch up with the selected motion.
            ++Shot;
        }
    }
    Evaluate(Dt);
    UpdateCamera(Dt);
}
void ALabMode::EndPlay(const EEndPlayReason::Type Reason){
    if(Right) Right->SetTextureForceResidentFlag(false);
    if(Panel.IsValid() && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
    delete Solver; Solver=nullptr;
    Super::EndPlay(Reason);
}
