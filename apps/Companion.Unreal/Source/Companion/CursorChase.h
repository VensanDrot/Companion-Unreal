#pragma once

// Speeds and distances use overlay widths so resizing the companion preserves
// her stride relative to the pointer. Only observe input, never move the mouse.
struct FCursorChase {
    FVector2D Previous=FVector2D::ZeroVector, Velocity=FVector2D::ZeroVector;
    double Still=0, FastTime=0;
    bool Sampled=false, Ran=false, RunClip=false;
    int Gait=-1;
    FStructProperty* State=nullptr;
    FBoolProperty *WalkFlag=nullptr, *SprintFlag=nullptr;

    void SetGait(ACharacter* Driver,int Value) {
        if(Value==Gait) return;
        Gait=Value;
        if(State && WalkFlag) {
            auto* Input=State->ContainerPtrToValuePtr<void>(Driver);
            WalkFlag->SetPropertyValue_InContainer(Input,Gait==0);
            if(SprintFlag) SprintFlag->SetPropertyValue_InContainer(Input,Gait==2);
        }
    }

    void Init(ACharacter* Driver) {
        State=FindFProperty<FStructProperty>(Driver->GetClass(),TEXT("CharacterInputState"));
        if(State) for(TFieldIterator<FBoolProperty> Field(State->Struct); Field; ++Field) {
            if(Field->GetName().StartsWith(TEXT("WantsToWalk"))) WalkFlag=*Field;
            if(Field->GetName().StartsWith(TEXT("WantsToSprint"))) SprintFlag=*Field;
        }
        UE_LOG(LogTemp,Display,TEXT("CHASE gait inputs walk=%d sprint=%d"),WalkFlag!=nullptr,SprintFlag!=nullptr);
        SetGait(Driver,0);
    }

    void Sample(double X,double Y,double Size,double Dt) {
        FVector2D P(X,-Y);
        const FVector2D Delta=Sampled?(P-Previous)/Size:FVector2D::ZeroVector;
        Previous=P;
        Sampled=true;
        // Ignore teleports across monitors when predicting a near-hand target.
        if(Delta.Size()>.65) Velocity=FVector2D::ZeroVector;
        else Velocity+=((Delta/FMath::Max(.001,Dt)).GetClampedToMaxSize(6.)-Velocity)*(1.-FMath::Exp(-Dt*13.));
        Still=Delta.IsNearlyZero(.0001)?Still+Dt:0.;
    }

    void Update(ACharacter* Driver,bool Pursuing,double Gap,double Dt) {
        // Don't shift up just because the mouse flicked vertically near her face.
        const double Speed=FMath::Abs(Velocity.X);
        FastTime=Pursuing && Speed>.98 ? FMath::Min(.22,FastTime+Dt) : FMath::Max(0.,FastTime-2.*Dt);
        int Desired=0;
        if(Pursuing && Gap>.28) {
            if(Gap>1.05 || (FastTime>.07 && Gap>.43) || (Gait>0 && Gap>.55)) Desired=1;
            if(SprintFlag && (Gap>2.3 || (Gap>1.35 && Speed>2.35 && FastTime>.12) ||
                              (Gait==2 && Gap>1.65))) Desired=2;
        }
        SetGait(Driver,Desired);
        Ran|=Pursuing && Desired>0 && Driver->GetVelocity().X>260.;
    }
};
