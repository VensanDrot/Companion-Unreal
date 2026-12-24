#pragma once
#include "DesktopMotion.h"
#include "DesktopFrames.h"
#include "HAL/PlatformFileManager.h"

// Exercise actual desktop commands, including all chair / stand waits. First
// take every clip to completion. Then permute the bank, switching directly at
// each midpoint (73 is coprime to 204), and verify the final replacement too.
struct FDesktopRigReview {
    static constexpr int Total=204;
    FString Id, Folder, Rows;
    TUniquePtr<IFileHandle> Frames;
    TArray<FColor> Input,Output;
    FQuat Last[FDesktopMotion::Count];
    FVector LastHip=FVector::ZeroVector;
    int N=0, Order=-1, Wanted=-1, Started=-1, LastEnd=-1, RequestFrame=-1;
    int LastSource=-1, Cuts=0, Full=0, Photos=0;
    double Duration=0, Begin=0, Peak=0, Edge=0, Jump=0;
    bool Enabled=false, Save=false, Failed=false;
    FDesktopRigReview() {
        Enabled=FParse::Value(FCommandLine::Get(),TEXT("ReviewAvatar="),Id);
        if(!Enabled) return;
        Id.ToUpperInline();
        Failed=Id.Len()!=8;
        for(TCHAR C:Id) if(!FChar::IsHexDigit(C)) Failed=true;
        if(Failed) return;
        Folder=FPaths::ProjectSavedDir()/TEXT("RigReview")/Id;
        IFileManager::Get().MakeDirectory(*Folder,true);
        Frames.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*(Folder/TEXT("samples.bgra"))));
        Failed=!Frames;
        Rows=TEXT("frame,order,wanted,active,elapsed,span,request_age,from,step,joint,digits,hips,weight,whole,image\n");
    }
    void Before(FDesktopWindow& W,double Now) {
        if(Failed || Now<1.45 || Order==Total*2 || W.MotionNames.Num()!=Total) return;
        if(Order<0 || (Order<Total && LastEnd>=0 && N-LastEnd>=11) ||
           (Order>=Total && Started>=0 && Now-Begin>=.5*Duration)) {
            LastSource=Order>=Total?Wanted:-1;
            if(LastSource>=0) ++Cuts;
            ++Order;
            Wanted=Order<Total?Order:(Order-Total)*73%Total;
            W.MotionRequest=FDesktopWindow::MotionBase+Wanted;
            Started=LastEnd=-1;
            RequestFrame=N;
        }
    }
    bool Finish(bool Ok) {
        Frames.Reset();
        if(!Folder.IsEmpty() && !FFileHelper::SaveStringToFile(Rows,*(Folder/TEXT("poses.csv")),
           FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) Ok=false;
        UE_LOG(LogTemp,Display,TEXT("RIG %s avatar=%s complete=%d cuts=%d frames=%d images=%d order=%d wanted=%d peak=%.2f edge=%.2f hip=%.4f"),
            Ok?TEXT("PASS"):TEXT("FAIL"),*Id,Full,Cuts,N,Photos,Order,Wanted,Peak,Edge,Jump);
        return false;
    }
    bool Step(FDesktopMotion& M,UPoseableMeshComponent* Body,double Now,double Width) {
        if(Failed || (Started<0 && N-RequestFrame>480) || (Started>=0 && N-Started>2880)) return Finish(false);
        if(Order>=0 && M.Active==Wanted && Started<0) {
            Started=N; Begin=M.Started; Duration=M.Span;
            if(Order%25==0) UE_LOG(LogTemp,Display,TEXT("RIG %s order=%d frame=%d peak=%.2f"),*Id,Order,N,Peak);
        }
        if(Started>=0 && M.Active!=Wanted && LastEnd<0) {
            if(Order>=Total || Now-Begin+.001<Duration) return Finish(false);
            LastEnd=N;
            ++Full;
        }
        if(Order==Total*2 && Started>=0 && N-Started>=17) return Finish(Full==Total && Cuts==Total);
        double Max=0,Digits=0,Move=0;
        int Joint=-1;
        for(const auto& X:Body->BoneSpaceTransforms)
            if(X.ContainsNaN() || !X.IsRotationNormalized()) return Finish(false);
        if(M.Map[0].Bone<0) return Finish(false);
        for(int I=0;I<FDesktopMotion::Count;++I) {
            int B=M.Map[I].Bone;
            if(B<0) continue;
            const FQuat Q=Body->BoneSpaceTransforms[B].GetRotation();
            if(N>0) {
                double D=FMath::RadiansToDegrees(Last[I].AngularDistance(Q));
                if(I>=6 && (I-6)%23>=8) Digits=FMath::Max(Digits,D);
                else if(D>Max) { Max=D; Joint=I; }
            }
            Last[I]=Q;
        }
        FVector Hip=Body->GetBoneLocation(Body->GetBoneName(M.Map[0].Bone));
        if(N>0) Move=FVector::Distance(LastHip,Hip)/Width;
        LastHip=Hip;
        int Age=N-RequestFrame;
        const double At=Started<0?-1.:Now-Begin;
        if(Order>=0) {
            Peak=FMath::Max(Peak,Max);
            Jump=FMath::Max(Jump,Move);
            if(LastSource>=0 && (Started<0 || N-Started<=12)) Edge=FMath::Max(Edge,Max);
        }
        Save=(Order<0 && N%4==1) || (Order>=0 && ((LastSource>=0 && (Age==0 || Age==3 || Age==6 || Age==10 || Age==15 || Age==20 || Age==25 || Age==30)) ||
            (Started>=0 && (N-Started==5 || (Order<Total && LastEnd<0 &&
             (FMath::Abs(At-Duration*.2)<.02084 || FMath::Abs(At-Duration*.8)<.02084)) ||
             (At<.5*Duration && At+1./24.>=.5*Duration))) || (LastEnd>=0 && N==LastEnd+4) || (Order==19 && At>=5.05 && At<=6.2)));
        Rows+=FString::Printf(TEXT("%d,%d,%d,%d,%.4f,%.4f,%d,%d,%.4f,%d,%.4f,%.6f,%.4f,%.4f,%d\n"),
            N,Order,Wanted,M.Active,At,Duration,Age,LastSource,Max,Joint,Digits,Move,M.Weight,M.Whole,Save?Photos:-1);
        ++N;
        return true;
    }
    bool Capture(UTextureRenderTarget2D* Target) {
        FReadSurfaceDataFlags Flags(RCM_UNorm);
        Flags.SetLinearToGamma(false);
        if(!Target->GameThread_GetRenderTargetResource()->ReadPixels(Input,Flags) ||
           Input.Num()!=Target->SizeX*Target->SizeY) return Finish(false);
        Output.SetNumUninitialized(Input.Num());
        FDesktopFrames::Composite(Output.GetData(),Input.GetData(),Input.Num());
        if(!Frames->Write(reinterpret_cast<const uint8*>(Output.GetData()),Output.Num()*4)) return Finish(false);
        ++Photos;
        return true;
    }
};
