#pragma once
#include "DesktopStudio.h"

// Only a bounded animation signal crosses the local pipe. Keys, provider
// requests, audio and message contents stay with the per-user worker.
struct FDesktopVoice {
    FDesktopStudio Studio;
    FProcHandle Child;
    HANDLE Pipe=INVALID_HANDLE_VALUE;
    FString Name;
    double Deadline=0,Retry=0,Last=0;
    int Command=0,Posture=-1;
    double NextStatus=0;
    uint32 Avatar=0;
    uint8 Stage=0,Seq=0,Mood=0,Gesture=0,Vowel=0,Level=0;
    bool Inviting=false;
    TOptional<uint32> CheckedProfile;
    bool Verify=FParse::Param(FCommandLine::Get(),TEXT("VoiceSmoke"));
    int Tests=0;
    void Reset() {
        if(Pipe!=INVALID_HANDLE_VALUE) CloseHandle(Pipe);
        Pipe=INVALID_HANDLE_VALUE;
        if(Child.IsValid()) FPlatformProcess::CloseProc(Child);
        Name.Empty();
        Studio.Reset();
        Posture=-1;
        Command=0;
        Stage=Seq=Mood=Gesture=Vowel=Level=0;
    }
    ~FDesktopVoice() { Reset(); }
    void Failed(FDesktopWindow& W) {
        Reset();
        W.VoiceError=true;
        UE_LOG(LogTemp,Warning,TEXT("VOICE worker unavailable. Rebuild the Companion.Core app and retry."));
    }
    void Open(FDesktopWindow& W,double Now) {
        FString Token=FGuid::NewGuid().ToString(EGuidFormats::Digits);
        Name=TEXT("\\\\.\\pipe\\Companion-Voice-")+Token;
        if(!Verify) Studio.Name=TEXT("Local\\Companion-Studio-")+Token;
#if WITH_EDITOR
        FString Exe=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("../../artifacts/voice/Companion.Core.exe"));
#else
        FString Exe=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Studio/Companion.Core.exe"));
#endif
        FPaths::CollapseRelativeDirectories(Exe);
        FString Args=FString::Printf(TEXT("%s %u %s"),*Token,FPlatformProcess::GetCurrentProcessId(),Verify?TEXT("verify"):Studio.Testing?TEXT("studio-test"):TEXT("chat"));
#if !WITH_EDITOR
        Args+=FString::Printf(TEXT(" \"%s\""),*FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Gallery")));
#endif
        if(FPaths::FileExists(Exe))
            Child=FPlatformProcess::CreateProc(*Exe,*Args,true,false,false,nullptr,0,nullptr,nullptr);
        if(!Child.IsValid()) {Failed(W);return;}
        W.VoiceError=false;
        Retry=Now; Deadline=Now+12.;
    }
    void Tick(FDesktopWindow& W,FTravel& T,double Now,uint32 Model) {
        const int Requested=W.VoiceRequest;
        W.VoiceRequest=0;
        if(Child.IsValid() && !FPlatformProcess::IsProcRunning(Child)) Failed(W);
        // Restore saved check-ins even if the user never opens Chat this session.
        // A hidden worker reads its own profile and decides whether it is enabled.
        if(!Child.IsValid() && (!CheckedProfile.IsSet() || CheckedProfile.GetValue()!=Model)) {
            CheckedProfile=Model;
            if(!Requested && !FParse::Param(FCommandLine::Get(),TEXT("CompanionSmoke"))) {
                const FString Local=FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
                const FString Folder=Local/TEXT("Companion/conversation");
                if(!Local.IsEmpty() && (FPaths::FileExists(Folder/TEXT("companion.id")) ||
                    FPaths::FileExists(Folder/FString::Printf(TEXT("%08X.json"),Model)))) Open(W,Now);
            }
        }
        if(Requested) {
            if(!Child.IsValid() && Requested!=3) Open(W,Now);
            Command=Requested;
        }
        if(!Child.IsValid()) { W.VoiceEngaged=false; return; }
        if(Pipe==INVALID_HANDLE_VALUE && Now>=Retry) {
            if(Now>Deadline) {Failed(W);return;}
            Retry=Now+.075;
            Pipe=CreateFileW(*Name,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
            if(Pipe!=INVALID_HANDLE_VALUE) {
                DWORD Mode=PIPE_READMODE_BYTE|PIPE_NOWAIT;
                if(!SetNamedPipeHandleState(Pipe,&Mode,nullptr,nullptr)) {Failed(W);return;}
                Last=Now;
                UE_LOG(LogTemp,Display,TEXT("VOICE private worker connected"));
            }
        }
        if(Pipe==INVALID_HANDLE_VALUE) return;
        int Context=(T.Air || W.Drag || T.Chasing || T.Pocket.Active() || T.Climb.Active)?2:T.Seat>.95?1:0;
        const bool NewInvite=T.Mind.InviteTime>0;
        if(NewInvite && !Inviting && !Command && W.Mode==Roam && Context!=2 && Stage==0) Command=5;
        Inviting=NewInvite;
        if(Command || Context!=Posture || Model!=Avatar) {
            uint8 Packet[8]={0x43,1,uint8(Command),uint8(Context)};
            FMemory::Memcpy(Packet+4,&Model,4);
            DWORD Sent=0;
            if(!WriteFile(Pipe,Packet,8,&Sent,nullptr) || Sent!=8) {Failed(W);return;}
            Command=0; Posture=Context;
            if(Model!=Avatar) Stage=0;
            Avatar=Model;
        }
        if(W.LibraryEvent || Now>=NextStatus) {
            uint8 State[8]={0x53,1,uint8(W.Options),uint8(W.Mode),uint8(W.Size),uint8(W.Size>>8),
                uint8(FMath::Clamp(W.FPS,0,255)),uint8(W.Import.IsValid()?1:W.PickerResult.IsValid()?2:0)};
            DWORD Sent=0;
            if(!WriteFile(Pipe,State,8,&Sent,nullptr) || Sent!=8) {Failed(W);return;}
            NextStatus=Now+.3;
            if(W.LibraryEvent) {
                uint8 Event[8]={0x45,1,uint8(W.LibraryEvent),0};
                FMemory::Memcpy(Event+4,&W.ImportedId,4);
                if(!WriteFile(Pipe,Event,8,&Sent,nullptr) || Sent!=8) {Failed(W);return;}
                W.LibraryEvent=0;
            }
        }
        DWORD N=0;
        if(!PeekNamedPipe(Pipe,nullptr,0,nullptr,&N,nullptr)) {Failed(W);return;}
        if(N>=8) {
            uint8 Data[4096];
            DWORD Got=0;
            if(!ReadFile(Pipe,Data,FMath::Min<DWORD>(N&~7u,sizeof(Data)),&Got,nullptr) || Got<8 || Got%8) {Failed(W);return;}
            for(DWORD Index=0;Index<Got;Index+=8) {
            const auto* P=Data+Index;
            if(P[0]==0x4D && P[1]==1) {
                uint32 Value;
                FMemory::Memcpy(&Value,P+4,4);
                if(Studio.Testing && P[2]==10) W.StudioResult=Value==1?1:-1;
                else W.Panel(P[2],Value);
                NextStatus=0;
                continue;
            }
            if(P[0]!=0x56 || P[1]!=1 || P[2]>3 || P[4]>6 || P[5]>9 || P[6]>4) {Failed(W);return;}
            Last=Now;
            Stage=P[2]; Seq=P[3]; Mood=P[4]; Gesture=P[5]; Vowel=P[6]; Level=P[7];
            }
        }
        if(Now-Last>.55) Stage=Level=0;
        W.VoiceEngaged=Stage!=0;
        W.VoiceTurn=Stage==3?int(Seq)+1:0;
        W.VoiceGesture=Stage==3?Gesture:0;
    }
};
