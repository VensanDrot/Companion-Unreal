#pragma once
#include "CompanionData.h"
#include "Serialization/MemoryReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// Shared immutable bank. Each stream contains bind-relative component
// rotations, so changing characters never requires a second FBX import.
struct FDesktopMotionBank {
    static constexpr int Count=52;
    struct FTake {
        FString Group, Title;
        int Frames=0, Digits=0;
        float Seconds=0;
        TArray<int16> Keys;
        TArray<float> Lift;
        bool In(const TCHAR* Name) const { return Group==Name; }
        bool Sitting() const { return In(TEXT("Seated")) || Title==TEXT("Seated drink"); }
        bool Transition() const { return Title==TEXT("Sit down") || Title==TEXT("Stand up") || Title==TEXT("Startled chair exit"); }
        bool FootPlay() const { return Title==TEXT("Swing legs") || Title==TEXT("Fidget feet"); }
        bool Whole() const {
            return Title==TEXT("Weight Shift") || Title==TEXT("Shift weight") ||
                Title==TEXT("Text while walking") || Title==TEXT("Pick up object") ||
                In(TEXT("Breakdance")) || In(TEXT("Dances")) || In(TEXT("Magic movement")) ||
                In(TEXT("Gait")) || In(TEXT("Traversal")) || In(TEXT("Magic")) || In(TEXT("Projector"));
        }
        FQuat Key(int Frame,int Joint) const {
            const int16* P=Keys.GetData()+(Frame*Count+Joint)*4;
            return FQuat(P[0],P[1],P[2],P[3]).GetNormalized();
        }
        double Sample(double Phase,FQuat* Out) const {
            const double Frame=FMath::Clamp(Phase,0.,1.)*(Frames-1);
            const int A=FMath::Min(Frames-2,int(Frame));
            for(int I=0;I<Count;++I) Out[I]=FQuat::FastLerp(Key(A,I),Key(A+1,I),Frame-A).GetNormalized();
            return FMath::Lerp(double(Lift[A]),double(Lift[A+1]),Frame-A);
        }
    };
    FString Joint[Count];
    FVector Rest[Count];
    TArray<FTake> Takes;
    int Find(const TCHAR* Group,const TCHAR* Title) const {
        return Takes.IndexOfByPredicate([&](const FTake& C){ return C.In(Group) && C.Title==Title; });
    }
    bool Load() {
        TArray<uint8> Data;
        if(!FFileHelper::LoadFileToArray(Data,*(CompanionDataDir()/TEXT("DesktopMotions.bytes"))) ||
           Data.Num()<12 || FMemory::Memcmp(Data.GetData(),"CMA2",4)) return false;
        FMemoryReader S(Data);
        S.Seek(4);
        int Bones=0,Total=0;
        S<<Bones<<Total;
        if(Bones!=Count || Total<1 || Total>2048) return false;
        auto Label=[&](FString& Dest) {
            uint8 Len=0;
            S<<Len;
            if(!Len || Len>127 || S.IsError()) return false;
            ANSICHAR Buffer[128]={};
            S.Serialize(Buffer,Len);
            Dest=ANSI_TO_TCHAR(Buffer);
            return !S.IsError() && Dest.Len()==Len;
        };
        for(int I=0;I<Count;++I) {
            if(!Label(Joint[I])) return false;
            float X=0,Y=0,Z=0;
            S<<X<<Y<<Z;
            if(S.IsError() || !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z)) return false;
            Rest[I]=FVector(X,Y,Z);
        }
        Takes.Reserve(Total);
        for(int I=0;I<Total;++I) {
            FTake& C=Takes.AddDefaulted_GetRef();
            if(!Label(C.Group) || !Label(C.Title)) return false;
            S<<C.Frames<<C.Seconds<<C.Digits;
            if(S.IsError() || C.Frames<2 || C.Frames>36000 || !(C.Seconds>0 && C.Seconds<600) ||
               C.Frames*(Count*8+4)>S.TotalSize()-S.Tell()) return false;
            C.Keys.SetNumUninitialized(C.Frames*Count*4);
            C.Lift.SetNumUninitialized(C.Frames);
            S.Serialize(C.Keys.GetData(),C.Keys.Num()*sizeof(int16));
            S.Serialize(C.Lift.GetData(),C.Frames*sizeof(float));
            for(float H:C.Lift) if(!FMath::IsFinite(H) || FMath::Abs(H)>10) return false;
        }
        return S.AtEnd() && !S.IsError();
    }
    FDesktopMotionBank() {
        if(!Load()) {
            Takes.Empty();
            UE_LOG(LogTemp,Warning,TEXT("MIXAMO no compatible bank, retaining native motion"));
        } else UE_LOG(LogTemp,Display,TEXT("MIXAMO clips=%d bones=%d"),Takes.Num(),Count);
    }
    static const FDesktopMotionBank& Get() {
        static const FDesktopMotionBank Bank;
        return Bank;
    }
};
