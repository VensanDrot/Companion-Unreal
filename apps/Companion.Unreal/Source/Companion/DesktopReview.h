#pragma once
#include "DesktopMotion.h"
#include "DesktopFrames.h"
#include "DesktopRigReview.h"
#include "HAL/PlatformFileManager.h"

// Deterministic, synchronous capture for offline review only. One BGRA stream
// per clip includes preparation, the complete take, release and the next hold.
struct FDesktopReview {
    static constexpr int Side=192;
    static constexpr int Rate=24;
    FDesktopRigReview Rig;
    FString Folder;
    int Index=0,Last=203,N=0,Start=-1,End=-1;
    bool Sent=false, HasPriorPose=false;
    double Peak=0,Edge=0,Height=0;
    TUniquePtr<IFileHandle> File;
    TArray<FColor> Input, Output;
    TArray<FQuat> Prev;
    FString PoseData;
    explicit FDesktopReview(bool Final) {
        Folder=FPaths::ProjectSavedDir()/(Final?TEXT("ReviewAfter"):TEXT("ReviewBefore"));
        IFileManager::Get().MakeDirectory(*Folder,true);
        Output.SetNumUninitialized(Side*Side);
        Prev.Init(FQuat::Identity,FDesktopMotion::Count);
        FParse::Value(FCommandLine::Get(),TEXT("FirstClip="),Index);
        FParse::Value(FCommandLine::Get(),TEXT("LastClip="),Last);
        Index=FMath::Max(0,Index);
        Last=FMath::Min(Last,203);
    }
    FString Base() const {return Folder/FString::Printf(TEXT("%03d"),Index);}
    void Before(FDesktopWindow& W,double Now) {
        if(Rig.Enabled) { Rig.Before(W,Now); return; }
        if(!Sent && Now>.6 && N>=3 && W.MotionNames.IsValidIndex(Index)) {
            W.MotionRequest=FDesktopWindow::MotionBase+Index;
            Sent=true;
        }
    }
    bool Capture(FDesktopMotion& M,UPoseableMeshComponent* Body,UTextureRenderTarget2D* Target,double Now) {
        if(Rig.Enabled) return Rig.Capture(Target);
        if(Now<.45) return true;
        if(N==0) File.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*(Base()+TEXT(".bgra"))));
        FReadSurfaceDataFlags Flags(RCM_UNorm);
        Flags.SetLinearToGamma(false);
        if(!File || !Target->GameThread_GetRenderTargetResource()->ReadPixels(Input,Flags) || Input.Num()!=Side*Side) {
            UE_LOG(LogTemp,Error,TEXT("REVIEW cannot capture %d"),Index);
            return false;
        }
        FDesktopFrames::Composite(Output.GetData(),Input.GetData(),Input.Num());
        if(!File->Write(reinterpret_cast<const uint8*>(Output.GetData()),Output.Num()*4)) return false;
        if(M.Active==Index && Start<0) Start=N;
        if(Start>=0 && M.Active!=Index && End<0) End=N;
        if((Start<0 && N>Rate*16) || N>Rate*120) {
            UE_LOG(LogTemp,Error,TEXT("REVIEW stalled %d"),Index);
            return false;
        }
        double Max=0;
        int Joint=-1;
        for(int I=0;I<FDesktopMotion::Count;I++) {
            int B=M.Map[I].Bone;
            if(B<0 || (I>=6 && (I-6)%23>=8)) continue;
            FQuat Q=Body->BoneSpaceTransforms[B].GetRotation();
            double Delta=FMath::RadiansToDegrees(Prev[I].AngularDistance(Q));
            if((HasPriorPose || N) && Delta>Max) {Max=Delta;Joint=I;}
            Prev[I]=Q;
        }
        HasPriorPose=true;
        Peak=FMath::Max(Peak,Max);
        if(Start<0 || N-Start<9 || End>=0 || (M.Active==Index && Now-M.Started>M.Span-.36))
            Edge=FMath::Max(Edge,Max);
        PoseData+=FString::Printf(TEXT("%d,%d,%.4f,%d,%.4f,%.4f\n"),N,M.Active,Max,Joint,M.Weight,M.Whole);
        ++N;
        if(End<0 || N-End<11) return true;
        File.Reset();
        FFileHelper::SaveStringToFile(PoseData,*(Base()+TEXT(".csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogTemp,Display,TEXT("REVIEW %03d frames=%d start=%d end=%d peak=%.2f edge=%.2f"),Index,N,Start,End,Peak,Edge);
        if(++Index>Last) { UE_LOG(LogTemp,Display,TEXT("DESKTOP PASS REVIEW last=%d"),Last); return false; }
        N=0;Start=End=-1;Sent=false;Peak=Edge=0;PoseData.Reset();
        return true;
    }
};
