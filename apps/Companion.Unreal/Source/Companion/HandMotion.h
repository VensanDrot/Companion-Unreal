#pragma once
#include "CompanionData.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"

// Optional palm-space samples baked by tools/BakeHands.py. Keep this out
// of locomotion search. A prop interaction has a known goal and phase.
struct FHandSample {
    double Bend[12]={};
    double Slide=.56,Inward=.08,Roll=.27,Pitch=-.06;
};

struct FHandMotion {
    struct FTrack {
        TArray<float> Data;
        int Count=0,Stride=0;
        FHandSample Sample(double T,int Offset,bool Loop) const {
            const double At=Loop?FMath::Fmod(FMath::Max(0.,T)*30.,double(Count)):
                FMath::Clamp(T,0.,1.)*(Count-1);
            const int I=FMath::Min(int(At),Count-1);
            const int J=(I+1)%Count;
            auto Read=[&](int K) {
                return FMath::Lerp(double(Data[I*Stride+Offset+K]),double(Data[J*Stride+Offset+K]),At-I);
            };
            FHandSample A;
            for(int D=0;D<12;++D) A.Bend[D]=Read(D);
            A.Slide=Read(12); A.Inward=Read(13); A.Roll=Read(14); A.Pitch=Read(15);
            return A;
        }
    };
    FTrack Tracks[4];
    bool Ready=false;
    FHandMotion() {
        Ready=Load();
        UE_LOG(LogTemp,Display,TEXT("HAND motion=%s idle=%d seated=%d lift=%d holster=%d"),
               Ready?TEXT("Mixamo"):TEXT("procedural"),Tracks[0].Count,Tracks[1].Count,Tracks[2].Count,Tracks[3].Count);
    }
    bool Load() {
        TArray<uint8> Bytes;
        const FString Path=CompanionDataDir()/TEXT("HandMotion.bytes");
        if(!FPaths::FileExists(Path) || !FFileHelper::LoadFileToArray(Bytes,*Path) ||
           Bytes.Num()<20 || FMemory::Memcmp(Bytes.GetData(),"HND1",4)) return false;
        FMemoryReader Input(Bytes);
        Input.Seek(4);
        for(int I=0;I<4;++I) {
            auto& Track=Tracks[I];
            Track.Stride=I<2?32:16;
            if(Input.TotalSize()-Input.Tell()<4) return false;
            Input<<Track.Count;
            if(Track.Count<3 || Track.Count>2000) return false;
            int N=Track.Count*Track.Stride;
            if(Input.TotalSize()-Input.Tell()<N*4) return false;
            Track.Data.SetNumUninitialized(N);
            Input.Serialize(Track.Data.GetData(),N*4);
            for(float V:Track.Data) if(!FMath::IsFinite(V) || FMath::Abs(V)>180.f) return false;
        }
        return !Input.IsError() && Input.AtEnd();
    }
    FHandSample Idle(bool Sitting,int S,double Time) const {
        if(Ready) return Tracks[Sitting?1:0].Sample(Time,S>0?16:0,true);
        FHandSample A;
        for(int I=0;I<4;++I) {
            A.Bend[I*3]=Sitting?9.+I:15.+5.*I;
            A.Bend[I*3+1]=Sitting?12.:23.;
            A.Bend[I*3+2]=Sitting?5.:10.;
        }
        return A;
    }
    FHandSample Draw(bool Sitting,double Phase) const {
        if(Ready) return Tracks[Sitting?2:3].Sample(Phase,0,false);
        FHandSample A;
        A.Slide=A.Inward=FMath::SmoothStep(0.,1.,Phase);
        for(int I=0;I<4;++I) {
            A.Bend[I*3]=I?55.:8.;
            A.Bend[I*3+1]=I?77.:20.;
        }
        return A;
    }
};
