#pragma once
#include "DesktopMotion.h"

// A frame is only the avatar capture already composited for the overlay.
// The controller creates a session-specific section, enabled on live tabs.
// Each completed frame has an even serial. Never stall the render loop.
struct FDesktopStudio {
    static constexpr int Side=640;
    FString Name;
    HANDLE Mapping=nullptr;
    volatile int32* Header=nullptr;
    double Next=0, StatusAt=0;
    int LastState=-1, LastId=-1;
    bool Testing=FParse::Param(FCommandLine::Get(),TEXT("CompanionSmoke")) &&
                 FParse::Param(FCommandLine::Get(),TEXT("StudioSmoke"));

    void Reset() {
        if(Header) UnmapViewOfFile(const_cast<int32*>(Header));
        if(Mapping) CloseHandle(Mapping);
        Header=nullptr; Mapping=nullptr; Name.Empty();
        Next=StatusAt=0; LastState=LastId=-1;
    }
    ~FDesktopStudio() { Reset(); }
    void Capture(const FColor* Source,int Size,uint32 Avatar,double Now) {
        if(Name.IsEmpty() || Now<Next || Size<1) return;
        if(!Header) {
            Next=Now+.5;
            Mapping=OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,false,*Name);
            if(!Mapping) return;
            Header=static_cast<volatile int32*>(MapViewOfFile(Mapping,FILE_MAP_READ|FILE_MAP_WRITE,0,0,16+Side*Side*4));
            if(!Header) { CloseHandle(Mapping); Mapping=nullptr; return; }
        }
        if(!Header[0]) {Next=Now+.08; return;}
        Next=Now+1./30.;
        FPlatformAtomics::InterlockedIncrement(Header+1);
        Header[2]=int32(Avatar);
        auto* Dest=reinterpret_cast<FColor*>(const_cast<int32*>(Header+4));
        int At[Side];
        for(int X=0;X<Side;X++) At[X]=((2*X+1)*Size)/(2*Side);
        for(int Y=0;Y<Side;Y++) {
            const FColor* Row=Source+At[Y]*Size;
            for(int X=0;X<Side;X++) *Dest++=Row[At[X]];
        }
        FPlatformAtomics::InterlockedIncrement(Header+1);
    }
    // Send actual post-pose state, including the time spent changing posture.
    bool Report(HANDLE Pipe,const FDesktopMotion& M,const FTravel& T,double Now) {
        if(Pipe==INVALID_HANDLE_VALUE) return true;
        const auto& P=T.Pocket;
        int State=0, Id=M.Active>=0?M.Active:M.Pending;
        double Fraction=0;
        if(M.Active>=0) {
            State=2; Fraction=(Now-M.Started)/M.Span;
        } else if(M.Pending>=0) {
            State=P.Active()?3:T.Air?4:1;
        } else if(P.Active()) {
            State=P.Age<P.Intro?5:P.Age>=P.Intro+P.Duration?7:6;
            Fraction=P.Age/P.End();
        } else if(P.Pending) State=5;
        if(Now<StatusAt && Id==LastId && State==LastState) return true;
        if(Id!=LastId || State!=LastState) {
            UE_LOG(LogTemp,Display,TEXT("STUDIO stage=%d motion=%d prop=%d queued=%d"),State,Id,P.Item,P.Pending);
        }
        LastId=Id; LastState=State; StatusAt=Now+(State?.10:.35);
        uint16 Key=uint16(Id+1);
        uint8 Packet[8]={0x50,1,uint8(State),uint8(FMath::Clamp(Fraction,0.,1.)*100),
            uint8(Key),uint8(Key>>8),uint8(P.Item),uint8(P.Pending)};
        DWORD Sent=0;
        return WriteFile(Pipe,Packet,8,&Sent,nullptr) && Sent==8;
    }
};
