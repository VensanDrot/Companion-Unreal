#pragma once
#include "Windows/WindowsHWrapper.h"
#include <shellapi.h>

// Owned by the long-lived overlay HWND. Studio and Chat may both be closed.
struct FDesktopTray {
    static constexpr UINT Callback=WM_APP+0x431;
    static constexpr UINT Id=0x4341;
    NOTIFYICONDATAW Data{};
    HICON Small=nullptr, Large=nullptr;
    UINT TaskbarCreated=0;
    bool Registered=false, Modern=false;
    double Retry=0;
    void Init(HWND Owner) {
        if(!Owner) return;
        TaskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Build/Windows/Application.ico"));
        auto Load=[&](int Size) {
            return static_cast<HICON>(LoadImageW(nullptr,*Path,IMAGE_ICON,Size,Size,LR_LOADFROMFILE));
        };
        Small=Load(GetSystemMetrics(SM_CXSMICON));
        Large=Load(GetSystemMetrics(SM_CXICON));
        if(Small) SendMessageW(Owner,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(Small));
        if(Large) SendMessageW(Owner,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(Large));
        Data.cbSize=sizeof(Data);
        Data.hWnd=Owner;
        Data.uID=Id;
        Data.uFlags=NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP|NIF_ICON;
        Data.uCallbackMessage=Callback;
        Data.hIcon=Small?Small:Large?Large:LoadIconW(nullptr,IDI_APPLICATION);
        FCString::Strcpy(Data.szTip,TEXT("Companion  -  Open Studio  /  Right-click for actions"));
        Ensure();
    }
    void Ensure() {
        if(!Data.hWnd || Registered || FPlatformTime::Seconds()<Retry) return;
        Retry=FPlatformTime::Seconds()+2.;
        Registered=Shell_NotifyIconW(NIM_ADD,&Data) || Shell_NotifyIconW(NIM_MODIFY,&Data);
        if(Registered) {
            Data.uVersion=NOTIFYICON_VERSION_4;
            Modern=Shell_NotifyIconW(NIM_SETVERSION,&Data)!=0;
            UE_LOG(LogTemp,Display,TEXT("TRAY ready appIcon=%d version4=%d"),Small!=nullptr,Modern);
        }
    }
    void Restore() {
        Registered=false;
        Retry=0;
        Ensure();
    }
    void Detach() {
        if(Registered) Shell_NotifyIconW(NIM_DELETE,&Data);
        Registered=false;
        Data.hWnd=nullptr;
    }
    ~FDesktopTray() {
        Detach();
        if(Small) DestroyIcon(Small);
        if(Large) DestroyIcon(Large);
    }
};
