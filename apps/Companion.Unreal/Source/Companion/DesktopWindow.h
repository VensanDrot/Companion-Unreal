#pragma once
#include "Windows/WindowsHWrapper.h"
#include <dwmapi.h>
#include <commdlg.h>
#include "Async/Async.h"
#include "Misc/PackageName.h"
#include "PocketActivity.h"
#include "DesktopTray.h"

// DWM frame bounds are physical pixels, including on mixed-DPI desktops.
struct FPhysicalDesktop {
    DPI_AWARENESS_CONTEXT Previous=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~FPhysicalDesktop() { if(Previous) SetThreadDpiAwarenessContext(Previous); }
};

struct FLedge {
    HWND Window{};
    HMONITOR Display{};
    double Left=0, Right=0, Y=0;

    double Clamp(double X) const { return FMath::Clamp(X,Left,Right); }
    double Mid() const { return (Left+Right)*.5; }
    bool Same(const FLedge& B) const { return Window==B.Window && Display==B.Display; }
};

struct FSurfaceMap {
    TArray<FLedge> Edges;
    TArray<RECT> Work, Screens, Covers;
    int Count=0, Size=0;
    HWND TestWindow{},NextWindow{};
    bool Logged=false;
    static BOOL CALLBACK DisplayProc(HMONITOR M,HDC,LPRECT,LPARAM Param) {
        auto& Map=*reinterpret_cast<FSurfaceMap*>(Param);
        MONITORINFO Info{};
        Info.cbSize=sizeof(Info);
        if(GetMonitorInfoW(M,&Info)) {
            RECT R=Info.rcWork;
            double Pad=FMath::Min(Map.Size*.2,(R.right-R.left)*.45);
            Map.Work.Add(R);
            Map.Screens.Add(Info.rcMonitor);
            Map.Edges.Add(FLedge{nullptr,M,R.left+Pad,R.right-Pad,double(R.bottom)});
        }
        return 1;
    }
    static BOOL CALLBACK WindowProc(HWND H,LPARAM Param) {
        auto& Map=*reinterpret_cast<FSurfaceMap*>(Param);
        if(!IsWindowVisible(H) || IsIconic(H)) return 1;
        DWORD Pid=0;
        GetWindowThreadProcessId(H,&Pid);
        if(Pid==GetCurrentProcessId() && H!=Map.TestWindow && H!=Map.NextWindow) return 1;
        auto Style=GetWindowLongPtrW(H,GWL_EXSTYLE);
        if(Style&WS_EX_TRANSPARENT) return 1;
        DWORD Cloaked=0;
        DwmGetWindowAttribute(H,DWMWA_CLOAKED,&Cloaked,sizeof(Cloaked));
        if(Cloaked) return 1;
        RECT R{};
        if(FAILED(DwmGetWindowAttribute(H,DWMWA_EXTENDED_FRAME_BOUNDS,&R,sizeof(R))) && !GetWindowRect(H,&R)) return 1;
        if(!Map.Logged && H==Map.TestWindow) {
            Map.Logged=true;
            UE_LOG(LogTemp,Display,TEXT("TRAVEL normal window DWM=%ld,%ld %ld,%ld"),R.left,R.top,R.right,R.bottom);
        }
        TCHAR ClassName[100]{};
        GetClassNameW(H,ClassName,UE_ARRAY_COUNT(ClassName));
        if(H==GetShellWindow() || !FCString::Stricmp(ClassName,TEXT("WorkerW")) ||
            !FCString::Stricmp(ClassName,TEXT("Progman"))) return 1;
        if(!(Style&WS_EX_TOOLWINDOW) && R.bottom-R.top>=60 && R.right-R.left>Map.Size/4)
            Map.Expose(H,R);
        Map.Covers.Add(R);
        return 1;
    }
    // A ladder needs a shared horizontal corridor across a vertical seam.
    int VerticalNeighbor(int From,double X,bool Up) const {
        if(!Screens.IsValidIndex(From)) return -1;
        int Best=-1;
        double Distance=DBL_MAX;
        for(int I=0;I<Count;++I) {
            const int Upper=Up?I:From, Lower=Up?From:I;
            if(I==From || FMath::Abs(Screens[Upper].bottom-Screens[Lower].top)>2) continue;
            const double L=FMath::Max(Edges[From].Left,Edges[I].Left);
            const double R=FMath::Min(Edges[From].Right,Edges[I].Right);
            if(L>R || Edges[Lower].Y-Edges[Upper].Y<Size*.5) continue;
            const double D=FMath::Abs(FMath::Clamp(X,L,R)-X);
            if(D<Distance) { Best=I; Distance=D; }
        }
        return Best;
    }
    int Above(int From,double X) const { return VerticalNeighbor(From,X,true); }
    int Below(int From,double X) const { return VerticalNeighbor(From,X,false); }
    void Expose(HWND H,RECT R) {
        for(int I=0;I<Count;++I) {
            RECT W=Work[I];
            // A full-work-area window has no exposed seat on this display.
            if(R.top<=W.top+3 && R.bottom>=W.bottom-3 && R.left<=W.left+3 && R.right>=W.right-3) continue;
            if(R.top<W.top-16 || R.top>W.bottom-Size*.32) continue;
            if(R.top<W.top+Size*.54) {
                // A maximized frame on a lower display can be a seat across a vertical seam.
                bool Seam=false;
                for(auto B:Screens) if(B.bottom==Screens[I].top && B.left<=W.left && B.right>=W.right) Seam=true;
                if(!Seam) continue;
            }
            int X0=FMath::Max(W.left,R.left), X1=FMath::Min(W.right,R.right);
            // Find contiguous uncovered portions of a top edge in z order.
            int Start=X0, Pad=Size/8;
            for(int X=X0;X<=X1;X+=8) {
                bool Covered=false;
                for(auto B:Covers) if(B.left<=X && B.right>X && B.top<=R.top+2 && B.bottom>R.top-2) {Covered=true; break;}
                if(Covered || X+8>X1) {
                    if(X-Start>2*Pad) Edges.Add(FLedge{H,Edges[I].Display,double(Start+Pad),double(X-Pad),double(R.top)});
                    Start=X+8;
                }
            }
        }
    }
    void Scan(int N) {
        Size=N;
        Work.Reset(); Screens.Reset(); Covers.Reset(); Edges.Reset();
        EnumDisplayMonitors(nullptr,nullptr,DisplayProc,reinterpret_cast<LPARAM>(this));
        Count=Edges.Num();
        EnumWindows(WindowProc,reinterpret_cast<LPARAM>(this));
    }
    int Floor(double X,double Y) const {
        auto M=MonitorFromPoint(POINT{LONG(X),LONG(Y-1)},MONITOR_DEFAULTTONEAREST);
        for(int I=0;I<Count;++I) if(Edges[I].Display==M) return I;
        return 0;
    }
    int Closest(double X,double Y,bool WindowOnly=false, HWND Skip=nullptr) const {
        double Best=DBL_MAX;
        int Result=-1;
        for(int I=WindowOnly?Count:0;I<Edges.Num();++I) {
            const auto& E=Edges[I];
            if(Skip && E.Window==Skip) continue;
            double Cost=FMath::Square(E.Clamp(X)-X)+FMath::Square(E.Y-Y);
            if(Cost<Best) { Best=Cost; Result=I; }
        }
        return Result;
    }
};

enum EAction { Free=0, Roam=1, Follow, Perch, Cross, Down, Hop, Wave, Upload, Quit, Stay, OtherWindow, SitEdge, SideHop, ImportWait, Chair, Ladder, Descend, Stand };
// Keep the transparent surface small even on a multi-monitor desktop.
struct FDesktopWindow {
    HWND Handle{};
    FDesktopTray Tray;
    HDC DC{};
    HBITMAP Bitmap{};
    HGDIOBJ Original{};
    void* Bits{};
    int Size=700;
    double X=0, Y=0;
    bool Drag=false, Resize=false, Released=false, Pick=false;
    int Mode=Roam, Request=0;
    bool FloorSeated=false;
    int PocketItem=0;
    double Lift=0;
    FSurfaceMap Map;
    FProcHandle Import;
    FString Pending;
    int FPS=0, Hz=0;
    double ImportStarted=0;
    bool SkipImport=false;
    FString Queued;
    int RequestedSize=0;
    double LastResize=0;
    TFuture<int> MenuResult;
    TFuture<FString> PickerResult;
    TArray<FString> Choices;
    TArray<FString> MotionNames, MotionGroups;
    enum { TalkMenu=19801, ConversationSettings, VoiceCancel };
    int VoiceRequest=0, VoiceGesture=0, VoiceTurn=0;
    bool VoiceEngaged=false,VoiceError=false;
    bool LibraryDirty=true,PreviewImport=false;
    int LibraryEvent=0;
    uint32 ImportedId=0;
    TMap<uint32,FString> Models;
    enum { PropsAuto=1, GesturesAuto=2, Gaze=4, Physics=8, ChaseAuto=16, GreetAuto=32 };
    int Options=63, StudioResult=0;
    void Settings(bool Load) {
        FString File=FPaths::ProjectSavedDir()/TEXT("DesktopOptions.txt"), Content;
        if(Load) {
            if(FFileHelper::LoadFileToString(Content,*File) && Content.IsNumeric()) Options=FCString::Atoi(*Content)&63;
        } else FFileHelper::SaveStringToFile(FString::FromInt(Options),*File);
    }
    void Panel(uint8 Op,uint32 Value) {
        if(Op!=5) UE_LOG(LogTemp,Display,TEXT("STUDIO command=%d value=%u"),int(Op),Value);
        // When several clicks arrive in one frame, the newest action wins.
        if(Op==3) MotionRequest=0;
        if(Op==6 || Op==7) Request=0;
        if(Op==1) {
            if(auto* Asset=Models.Find(Value)) {
                Pending=*Asset; SkipImport=Import.IsValid(); Queued.Reset();
            }
        } else if(Op==2 && !Import.IsValid() && !PickerResult.IsValid()) {
            Pick=true; PreviewImport=true;
        } else if(Op==3 && (Value==Roam || Value==Stay || Value==Follow || Value==Wave || Value==Hop ||
                Value==Chair || Value==Stand || Value==Cross || Value==Down || Value==Perch ||
                (Value>=FPocketActivity::MenuBase && Value<FPocketActivity::MenuBase+FPocketActivity::Count))) Request=int(Value);
        else if(Op==4 && Value<=63) {
            Options=int(Value);
            if(!FParse::Param(FCommandLine::Get(),TEXT("CompanionSmoke"))) Settings(false);
        }
        else if(Op==5 && Value>=240 && Value<=1400) RequestedSize=int(Value);
        else if(Op==6 && Value< uint32(MotionNames.Num())) MotionRequest=MotionBase+int(Value);
        else if(Op==7) MotionRequest=Value?MotionRandom:MotionStop;
        else if(Op==8 && Value==1) FPlatformMisc::RequestExit(false);
        else if(Op==9) LibraryDirty=true;
    }
    enum { MotionStop=19998, MotionRandom, MotionBase };
    int MotionRequest=0, MotionIndex=-1;
    bool MotionBusy=false;
    void MotionMenu(HMENU Popup) const {
        if(MotionNames.IsEmpty()) return;
        HMENU List=CreatePopupMenu();
        AppendMenuW(List,MF_STRING,MotionRandom,TEXT("Surprise me"));
        AppendMenuW(List,MF_STRING|(MotionBusy?0:MF_GRAYED),MotionStop,TEXT("Stop animation"));
        AppendMenuW(List,MF_SEPARATOR,0,nullptr);
        for(int I=0;I<MotionNames.Num();) {
            int End=I+1;
            while(End<MotionNames.Num() && MotionGroups[End]==MotionGroups[I]) ++End;
            for(int PageFirst=I;PageFirst<End;PageFirst+=18) {
                HMENU Page=CreatePopupMenu();
                int Until=FMath::Min(PageFirst+18,End);
                for(int K=PageFirst;K<Until;++K)
                    AppendMenuW(Page,MF_STRING|(MotionIndex==K?MF_CHECKED:0),MotionBase+K,*MotionNames[K]);
                FString Label=MotionGroups[I];
                if(End-I>18) Label+=FString::Printf(TEXT("  %d-%d"),PageFirst-I+1,Until-I);
                AppendMenuW(List,MF_POPUP,UINT_PTR(Page),*Label);
            }
            I=End;
        }
        AppendMenuW(Popup,MF_POPUP,UINT_PTR(List),*FString::Printf(TEXT("Animations (%d)"),MotionNames.Num()));
    }
    int Refresh() {
        MONITORINFOEXW Info{};
        Info.cbSize=sizeof(Info);
        auto M=MonitorFromPoint(POINT{LONG(X),LONG(Y-Size*.42)},MONITOR_DEFAULTTONEAREST);
        DEVMODEW D{};
        D.dmSize=sizeof(D);
        Hz=GetMonitorInfoW(M,&Info) && EnumDisplaySettingsW(Info.szDevice,ENUM_CURRENT_SETTINGS,&D) && D.dmDisplayFrequency>1 ?
            int(D.dmDisplayFrequency) : 0;
        return Hz;
    }
    void Menu(POINT P,bool FromTray=false) {
        if(MenuResult.IsValid() || PickerResult.IsValid()) return;
        Map.Scan(Size);
        HMENU Popup=CreatePopupMenu();
        auto Item=[&](int Id,const TCHAR* Label,bool Enabled=true) {
            AppendMenuW(Popup,MF_STRING|(Mode==Id?MF_CHECKED:0)|(Enabled?0:MF_GRAYED),Id,Label);
        };
        Item(19811,TEXT("Companion menu..."));
        Item(TalkMenu,VoiceError?TEXT("Retry conversation (check Core build)"):TEXT("Talk to me..."));
        Item(ConversationSettings,TEXT("Conversation settings..."));
        if(VoiceEngaged) Item(VoiceCancel,TEXT("Stop talking"));
        AppendMenuW(Popup,MF_SEPARATOR,0,nullptr);
        Item(Roam,TEXT("Explore desktop (automatic)"));
        Item(Follow,TEXT("Chase cursor"));
        Item(Stay,TEXT("Stay here"));
        AppendMenuW(Popup,MF_SEPARATOR,0,nullptr);
        if(Map.Edges.Num()>Map.Count) {
            Item(Perch,TEXT("Sit on nearest window"));
            Item(OtherWindow,TEXT("Jump to another window"));
        } else {
            if(!FloorSeated) Item(SitEdge,TEXT("Sit at bottom of screen (chair)"));
            Item(SideHop,TEXT("Jump across desktop"));

        }
        if(FloorSeated) Item(Stand,TEXT("Stand up"));
        else if(Map.Edges.Num()>Map.Count) Item(Chair,TEXT("Pull up a chair"));
        const int Current=Map.Floor(X,Y);
        if(Map.Above(Current,X)>=0) Item(Ladder,TEXT("Climb to screen above"));
        if(Map.Below(Current,X)>=0) Item(Descend,TEXT("Climb to screen below"));
        Item(Cross,TEXT("Jump to next monitor"),Map.Count>1);
        if(!FloorSeated) Item(Down,TEXT("Back to desktop floor"));
        Item(Hop,TEXT("Jump for joy"));
        Item(Wave,TEXT("Wave hello"));
        MotionMenu(Popup);
        HMENU Props=CreatePopupMenu();
        for(int Id=1;Id<FPocketActivity::Count;++Id)
            AppendMenuW(Props,MF_STRING|(PocketItem==Id?MF_CHECKED:0),FPocketActivity::MenuBase+Id,FPocketActivity::Label(Id));
        if(PocketItem) {
            AppendMenuW(Props,MF_SEPARATOR,0,nullptr);
            AppendMenuW(Props,MF_STRING,FPocketActivity::MenuBase,FPocketActivity::Label(0));
        }
        AppendMenuW(Popup,MF_POPUP,reinterpret_cast<UINT_PTR>(Props),TEXT("Portal props"));
        AppendMenuW(Popup,MF_SEPARATOR,0,nullptr);
#if WITH_EDITOR
        if(Import.IsValid()) Item(ImportWait,*FString::Printf(TEXT("Importing (%ds) - keep current model"),int(FPlatformTime::Seconds()-ImportStarted)));
        Item(Upload,TEXT("Load VRM or GLB..."));
        Choices.Reset();
        TArray<FString> SavedFiles;
        auto Folder=FPaths::ProjectSavedDir();
        IFileManager::Get().FindFiles(SavedFiles,*(Folder/TEXT("Model_*.label")),true,false);
        HMENU Library=CreatePopupMenu();
        auto AddChoice=[&](const FString& Label,const FString& Asset) {
            if(!Asset.StartsWith(TEXT("/Game/Private/")) || Asset.Contains(TEXT("..")) || Choices.Contains(Asset)) return;
            if(!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Asset))) return;
            int Id=100+Choices.Add(Asset);
            AppendMenuW(Library,MF_STRING,Id,*Label.Replace(TEXT("&"),TEXT("&&")));
        };
        AddChoice(TEXT("Original model"),TEXT("/Game/Private/Preview/CompanionWalk/SkeletalMeshes/CompanionWalk.CompanionWalk"));
        for(const FString& File:SavedFiles) {
            FString Label,Asset;
            if(FFileHelper::LoadFileToString(Label,*(Folder/File)) &&
               FFileHelper::LoadFileToString(Asset,*(Folder/FPaths::ChangeExtension(File,TEXT("txt")))))
                AddChoice(Label,Asset);
        }
        AppendMenuW(Popup,MF_POPUP,reinterpret_cast<UINT_PTR>(Library),TEXT("Saved models"));
#endif
        Item(0,*FString::Printf(TEXT("%d FPS  /  %d Hz"),FPS,Hz),false);
        Item(Quit,TEXT("Exit Companion"));
        // TrackPopupMenu runs a nested message loop. Use a separate owner so
        // it cannot block Unreal ticks, model completion or frame delivery.
        // Anchor to the clearer side and exclude the torso and face even when
        // Windows needs to flip the popup at a work-area edge.
        const RECT Work=Map.Work[Current];
        const LONG Pad=LONG(Size*.22)+12;
        const LONG Mid=LONG(X);
        RECT Avoid{Mid-Pad,LONG(Y+Lift-.94*Size),Mid+Pad,LONG(Y+Lift)};
        bool OnRight=Work.right-Mid>=Mid-Work.left;
        if(FromTray) {
            // The notification area may be on a different monitor to the avatar.
            Avoid={P.x-1,P.y-1,P.x+1,P.y+1};
            OnRight=false;
        } else {
            P.x=FMath::Clamp(OnRight?Avoid.right:Avoid.left,Work.left+1,Work.right-1);
            P.y=FMath::Clamp(P.y,Work.top+1,Work.bottom-1);
        }
        MenuResult=Async(EAsyncExecution::Thread,[Popup,P,Avoid,OnRight](){
            FPhysicalDesktop Context;
            HWND Owner=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,L"STATIC",L"",WS_POPUP, P.x,P.y,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            SetForegroundWindow(Owner);
            if(FParse::Param(FCommandLine::Get(),TEXT("CompanionSmoke")))
            {
                SetWindowLongPtrW(Owner,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(Popup));
                SetTimer(Owner,1,850,[](HWND H,UINT,UINT_PTR,DWORD){
                    RECT R{};
                    auto M=reinterpret_cast<HMENU>(GetWindowLongPtrW(H,GWLP_USERDATA));
                    if(GetMenuItemRect(nullptr,M,0,&R))
                        UE_LOG(LogTemp,Display,TEXT("MENU bounds x=%ld..%ld"),R.left,R.right);
                    EndMenu();
                });
                UE_LOG(LogTemp,Display,TEXT("MENU protected x=%ld..%ld"),Avoid.left,Avoid.right);
            }
            TPMPARAMS Params{sizeof(TPMPARAMS),Avoid};
            UINT Flags=TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|TPM_VCENTERALIGN|
                (OnRight?TPM_LEFTALIGN:TPM_RIGHTALIGN);
            int Id=TrackPopupMenuEx(Popup,Flags,P.x,P.y,Owner,&Params);
            DestroyMenu(Popup);
            DestroyWindow(Owner);
            return Id;
        });
    }
    void PollImport() {
        Tray.Ensure();
        if(MenuResult.IsValid() && MenuResult.IsReady()) {
            int Id=MenuResult.Get();
            UE_LOG(LogTemp,Display,TEXT("OVERLAY menu closed id=%d"),Id);
            MenuResult=TFuture<int>();
            if(Id==19811) VoiceRequest=6;
            else if(Id>=TalkMenu && Id<=VoiceCancel) VoiceRequest=Id-TalkMenu+1;
            else if(Id==MotionStop || Id==MotionRandom || MotionNames.IsValidIndex(Id-MotionBase)) MotionRequest=Id;
            else if(Choices.IsValidIndex(Id-100)) {
                Queued.Reset();
                SkipImport=Import.IsValid();
                Pending=Choices[Id-100];
            } else if(Id==Quit) FPlatformMisc::RequestExit(false);
            else if(Id==ImportWait && Import.IsValid()) { Queued.Reset(); SkipImport=true; }
            else if(Id==Upload) { Pick=true; PreviewImport=false; }
            else if(Id) Request=Id;
        }
        if(Pick && !PickerResult.IsValid()) {
            Pick=false;
            PickerResult=Async(EAsyncExecution::Thread,[](){
                FPhysicalDesktop Context;
                TCHAR File[4096]={};
                OPENFILENAMEW Dialog{};
                Dialog.lStructSize=sizeof(Dialog);
                Dialog.lpstrFilter=TEXT("Humanoid avatars (*.vrm, *.glb)\0*.vrm;*.glb\0");
                Dialog.lpstrFile=File;
                Dialog.nMaxFile=UE_ARRAY_COUNT(File);
                Dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
                return GetOpenFileNameW(&Dialog)?FString(File):FString();
            });
        }
        if(PickerResult.IsValid() && PickerResult.IsReady()) {
            auto File=PickerResult.Get();
            PickerResult=TFuture<FString>();
            if(File.IsEmpty()) { PreviewImport=false; LibraryEvent=3; }
            else {
                if(Import.IsValid()) { SkipImport=true; Queued=File; }
                else StartImport(File);
            }
        }
        if(Import.IsValid() && !FPlatformProcess::IsProcRunning(Import)) {
            int Code=-1;
            FPlatformProcess::GetProcReturnCode(Import,&Code);
            FPlatformProcess::CloseProc(Import);
            Import.Reset();
            LibraryDirty=true;
            if(SkipImport) {
                PreviewImport=false;
                SkipImport=false;
                if(!Queued.IsEmpty()) { StartImport(Queued); Queued.Reset(); }
                return;
            }
            FString Result;
            FFileHelper::LoadFileToString(Result,*(FPaths::ProjectSavedDir()/TEXT("ImportResult.txt")));
            bool Preview=PreviewImport;
            PreviewImport=false;
            if(Code==0 && (Result.StartsWith(TEXT("/Game/Private/Models/")) || Result.StartsWith(TEXT("/Game/Private/Life/")))) {
                ImportedId=FCrc::StrCrc32(*Result);
                LibraryEvent=1;
                if(!Preview) Pending=Result;
                else UE_LOG(LogTemp,Display,TEXT("GALLERY imported preview %08X"),ImportedId);
            }
            else if(Preview) LibraryEvent=2;
            else if(FParse::Param(FCommandLine::Get(),TEXT("CompanionSmoke"))) { UE_LOG(LogTemp,Error,TEXT("TRAVEL importer failed code %d %s"),Code,*Result); }
            else MessageBoxW(Handle,Result.StartsWith(TEXT("Error:"))?*Result:TEXT("Import failed. See Saved/AvatarImport.log."),TEXT("Companion"),MB_OK|MB_ICONWARNING);
        }
    }
    void StartImport(const FString& Path) {
#if WITH_EDITOR
        if(FParse::Param(FCommandLine::Get(),TEXT("StudioImportTest"))) PreviewImport=true;
        ImportStarted=FPlatformTime::Seconds();
        FString Saved=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
        FString Script=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("../../tools/ImportAvatar.py"));
        FPaths::CollapseRelativeDirectories(Script);
        FString Args=FString::Printf(TEXT("\"%s\" -run=pythonscript -script=\"%s\" -AllowCommandletRendering -DisablePlugins=ModelContextProtocol -unattended -nosplash -nosound -nop4 -ini:Engine:[ConsoleVariables]:Editor.AsyncSkinnedAssetCompilation=0 -abslog=\"%s\""),
            *FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()),*Script,*(Saved/TEXT("AvatarImport.log")));
        if(FFileHelper::SaveStringToFile(Path,*(Saved/TEXT("ImportRequest.txt")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
           FFileHelper::SaveStringToFile(TEXT(""),*(Saved/TEXT("ImportResult.txt")))) {
            FString Exe=FPaths::ConvertRelativePathToFull(FPaths::EngineDir()/TEXT("Binaries/Win64/UnrealEditor-Cmd.exe"));
            Import=FPlatformProcess::CreateProc(*Exe,*Args,true,true,true,nullptr,0,nullptr,nullptr);
        }
        if(!Import.IsValid()) {
            if(PreviewImport) { PreviewImport=false; LibraryEvent=2; }
            else MessageBoxW(Handle,TEXT("Could not start Unreal importer."),TEXT("Companion"),MB_OK);
        }
#else
        PreviewImport=false;
        LibraryEvent=2;
#endif
    }
    POINT Start{};
    int Initial=0;
    RECT Area{};
    void Monitor(POINT Pt) {
        MONITORINFO Info{};
        Info.cbSize=sizeof(Info);
        GetMonitorInfoW(MonitorFromPoint(Pt,MONITOR_DEFAULTTONEAREST),&Info);
        Area=Info.rcWork;
    }
    static LRESULT CALLBACK Proc(HWND H, UINT Msg, WPARAM W, LPARAM L) {
        auto* Self=reinterpret_cast<FDesktopWindow*>(GetWindowLongPtrW(H,GWLP_USERDATA));
        if(Self) {
            POINT P{};
            GetCursorPos(&P);
            if(Self->Tray.TaskbarCreated && Msg==Self->Tray.TaskbarCreated) {
                Self->Tray.Restore();
                return 0;
            }
            switch(Msg) {
            case FDesktopTray::Callback: {
                const bool V4=Self->Tray.Modern;
                if(!Self->Tray.Registered || (V4?HIWORD(L):W)!=FDesktopTray::Id) return 0;
                const UINT Event=LOWORD(L);
                if(V4) P={short(LOWORD(W)),short(HIWORD(W))};
                if(Event==NIN_SELECT || Event==NIN_KEYSELECT || (!V4 && Event==WM_LBUTTONUP)) {
                    UE_LOG(LogTemp,Display,TEXT("TRAY open Studio"));
                    Self->VoiceRequest=6;
                } else if(Event==WM_CONTEXTMENU || (!V4 && Event==WM_RBUTTONUP)) {
                    UE_LOG(LogTemp,Display,TEXT("TRAY actions"));
                    Self->Menu(P,true);
                }
                return 0;
            }
            case WM_LBUTTONDOWN:
                Self->Drag=true;
                Self->Released=false;
                Self->Resize=(W&MK_SHIFT)!=0;
                Self->Initial=Self->Size;
                Self->Start=P;
                SetCapture(H);
                return 0;
            case WM_MOUSEMOVE:
                if(Self->Drag) {
                    if(Self->Resize) Self->RequestedSize=FMath::Clamp(int(Self->Initial+Self->Start.y-P.y),240,1400);
                    else {
                        Self->X+=P.x-Self->Start.x;
                        Self->Y+=P.y-Self->Start.y;
                        Self->Start=P;
                        Self->Monitor(P);
                    }
                }
                return 0;
            case WM_LBUTTONUP:
            case WM_CAPTURECHANGED:
                if(Self->Drag) Self->Released=!Self->Resize;
                Self->Drag=false;
                if(Msg==WM_LBUTTONUP) ReleaseCapture();
                return 0;
            case WM_RBUTTONUP:
                if((W&MK_SHIFT) || Self->VoiceError) Self->Menu(P);
                else Self->VoiceRequest=6;
                return 0;
            case WM_MBUTTONUP:
            case WM_CLOSE: FPlatformMisc::RequestExit(false); return 0;
            }
        }
        return DefWindowProcW(H,Msg,W,L);
    }
    void Allocate(int N) {
        if (Bitmap && Size==N) return;
        if (Bitmap) { SelectObject(DC,Original); DeleteObject(Bitmap); }
        Size=N;
        BITMAPINFO BI{};
        BI.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        BI.bmiHeader.biWidth=N;
        BI.bmiHeader.biHeight=-N;
        BI.bmiHeader.biPlanes=1;
        BI.bmiHeader.biBitCount=32;
        Bitmap=CreateDIBSection(DC,&BI,DIB_RGB_COLORS,&Bits,nullptr,0);
        Original=SelectObject(DC,Bitmap);
    }
    FDesktopWindow() {
        WNDCLASSW C{};
        C.lpfnWndProc=Proc;
        C.hInstance=GetModuleHandleW(nullptr);
        C.lpszClassName=L"CompanionDesktopUE";
        RegisterClassW(&C);
        POINT P{};
        GetCursorPos(&P);
        int StartX=0,StartY=0,StartSize=0;
        const auto* Args=FCommandLine::Get();
        const bool Seated=!FParse::Param(Args,TEXT("CompanionSmoke")) && FParse::Param(Args,TEXT("StartSeated"));
        if(Seated && FParse::Value(Args,TEXT("SeatX="),StartX) && FParse::Value(Args,TEXT("SeatY="),StartY)) P={StartX,StartY};
        if(Seated && FParse::Value(Args,TEXT("SeatSize="),StartSize)) Size=FMath::Clamp(StartSize,240,1400);
        Monitor(P);
        X=(Area.left+Area.right)*.5;
        if(Seated) {
            double Margin=FMath::Min(Size*.2,(Area.right-Area.left)*.45);
            X=FMath::Clamp(double(P.x),Area.left+Margin,Area.right-Margin);
            Request=FParse::Param(Args,TEXT("StartExploring"))?Chair:SitEdge;
        }
        Y=Area.bottom;
        DC=CreateCompatibleDC(nullptr);
        Allocate(Size);
        // The scripted test sends its own drag, release and menu events.
        const DWORD TestStyle=FParse::Param(Args,TEXT("CompanionSmoke"))?WS_EX_TRANSPARENT:0;
        Handle=CreateWindowExW(TestStyle|WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TOOLWINDOW,C.lpszClassName,L"Companion",WS_POPUP,0,0,Size,Size,nullptr,nullptr,C.hInstance,nullptr);
        SetWindowLongPtrW(Handle,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
        if(!TestStyle) Tray.Init(Handle);
    }
    double FrameFoot=.965;
    bool Present() {
        if (!Bits || !Handle) return false;
        POINT Dest{LONG(X-Size*.5),LONG(Y+Lift-Size*FrameFoot)}, Src{};
        SIZE Dims{Size,Size};
        BLENDFUNCTION Blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if (!UpdateLayeredWindow(Handle,nullptr,&Dest,&Dims,DC,&Src,0,&Blend,ULW_ALPHA)) return false;
        if(!IsWindowVisible(Handle)) ShowWindow(Handle,SW_SHOWNOACTIVATE);
        return true;
    }
    ~FDesktopWindow() {
        if(Import.IsValid()) FPlatformProcess::CloseProc(Import);
        if(Map.NextWindow) DestroyWindow(Map.NextWindow);
        if(Map.TestWindow) DestroyWindow(Map.TestWindow);
        Tray.Detach();
        DestroyWindow(Handle);
        SelectObject(DC,Original);
        DeleteObject(Bitmap);
        DeleteDC(DC);
        UnregisterClassW(L"CompanionDesktopUE",GetModuleHandleW(nullptr));
    }
};
