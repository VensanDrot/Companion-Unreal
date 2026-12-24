#pragma once

// The fixed ladder spans the desktop seam. A narrow click-through DIB keeps
// the character's high-frequency 3D capture at its normal dimensions.
struct FDesktopLadder {
    HWND Handle{};
    HDC DC{};
    HBITMAP Bitmap{};
    HGDIOBJ Old{};
    FColor* Bits=nullptr;
    int Width=0,Height=0,Shown=0,Steps=0,Size=0;
    double X=0,Bottom=0,Pitch=0,Elapsed=0,Phase=0,Blend=0,Mount=0;
    double Gate=0,GateY=0;
    HMONITOR From{},To{};
    bool Active=false, Descending=false;
    ~FDesktopLadder() { Close(); }
    void Close() {
        if(Handle) DestroyWindow(Handle);
        if(DC) {
            if(Old) SelectObject(DC,Old);
            if(Bitmap) DeleteObject(Bitmap);
            DeleteDC(DC);
        }
        Handle=nullptr; DC=nullptr; Bitmap=nullptr; Old=nullptr; Bits=nullptr;
        Active=false; Blend=Gate=0; Shown=0;
    }
    void Bar(double CX,double CY,double W,double H,FColor Base,bool Vertical) {
        const double Radius=FMath::Min(W,H)*.45;
        const int X0=FMath::Max(0,FMath::FloorToInt(CX-W*.5-1));
        const int Y0=FMath::Max(0,FMath::FloorToInt(CY-H*.5-1));
        const int X1=FMath::Min(Width,FMath::CeilToInt(CX+W*.5+1));
        const int Y1=FMath::Min(Height,FMath::CeilToInt(CY+H*.5+1));
        for(int J=Y0;J<Y1;++J) for(int I=X0;I<X1;++I) {
            double Dx=I+.5-CX,Dy=J+.5-CY;
            double A=FMath::Max(0.,FMath::Abs(Dx)-W*.5+Radius);
            double B=FMath::Max(0.,FMath::Abs(Dy)-H*.5+Radius);
            double Edge=Radius-FMath::Sqrt(A*A+B*B);
            if(Edge<-.5) continue;
            double Alpha=FMath::Clamp(Edge+.5,0.,1.);
            double T=(Vertical?Dx/W:Dy/H)+.5;
            double Light=(.99-.35*T+.25*FMath::Exp(-80*FMath::Square(T-.28)))*
                         FMath::Lerp(.45,1.,FMath::Clamp(Edge/1.5,0.,1.));
            auto& D=Bits[J*Width+I];
            auto Channel=[&](uint8 C,uint8 Prior){
                return uint8(FMath::Min(255.,C*Light)*Alpha+Prior*(1.-Alpha));
            };
            D=FColor(Channel(Base.R,D.R),Channel(Base.G,D.G),Channel(Base.B,D.B),uint8(255*Alpha+D.A*(1.-Alpha)));
        }
    }
    bool Open(FDesktopWindow& W,const FLedge& A,const FLedge& B,double Delay,bool Downward) {
        Close();
        double L=FMath::Max(A.Left,B.Left), R=FMath::Min(A.Right,B.Right);
        if(L>R || W.X<L || W.X>R || A.Y-B.Y<W.Size*.48) return false;
        Size=W.Size; Bottom=A.Y; X=W.X;
        From=A.Display; To=B.Display;
        Steps=FMath::Max(4,FMath::RoundToInt((A.Y-B.Y)/(.135*Size)));
        Pitch=(A.Y-B.Y)/Steps;
        // Keep the upper portal above the ears even on short climbs.
        Height=FMath::CeilToInt(Steps*Pitch+.96*Size);
        const int LastRung=FMath::FloorToInt((Height-.07*Size)/Pitch);
        Width=FMath::CeilToInt(Size*.315);
        if(Height>16000 || Width<2) return false;
        BITMAPINFO BI{};
        BI.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        BI.bmiHeader.biWidth=Width; BI.bmiHeader.biHeight=-Height;
        BI.bmiHeader.biPlanes=1; BI.bmiHeader.biBitCount=32;
        DC=CreateCompatibleDC(nullptr);
        Bitmap=CreateDIBSection(DC,&BI,DIB_RGB_COLORS,reinterpret_cast<void**>(&Bits),nullptr,0);
        if(!Bitmap || !DC || !Bits) { Close(); return false; }
        Old=SelectObject(DC,Bitmap);
        FMemory::Memzero(Bits,Width*Height*sizeof(FColor));
        double Rail=.025*Size;
        for(int I=0;I<=LastRung;++I) {
            double Y=Height-.023*Size-I*Pitch;
            Bar(Width*.5,Y,Width*.90,Rail*.78,FColor(234,167,91),false);
        }
        for(double Side:{-.426,.426}) {
            double U=Width*(.5+Side);
            Bar(U,Height*.5,Rail,Height,FColor(54,146,148),true);
            for(double End:{Rail*.9,Height-Rail*.9})
                Bar(U,End,Rail*1.14,Rail*1.72,FColor(245,184,98),true);
            for(int I=0;I<=LastRung;++I)
                Bar(U,Height-.023*Size-I*Pitch,Rail*.39,Rail*.39,FColor(255,214,151),false);
        }
        Handle=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
            L"STATIC",L"Companion ladder",WS_POPUP,0,0,Width,Height,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!Handle) { Close(); return false; }
        Descending=Downward;
        Mount=Delay+1.12; Elapsed=0; Phase=Descending?Steps:0; Active=true;
        UE_LOG(LogTemp,Display,TEXT("LADDER deployed steps=%d pitch=%.1f"),Steps,Pitch);
        return true;
    }
    bool Step(FDesktopWindow& W,double Dt) {
        Elapsed+=Dt;
        double End=Mount+Steps*.235;
        Phase=FMath::Clamp((Elapsed-Mount)/.235,0.,double(Steps));
        if(Descending) Phase=Steps-Phase;
        Blend=FMath::SmoothStep(Mount-.5,Mount,Elapsed)*(1.-FMath::SmoothStep(End,End+.55,Elapsed));
        W.X=X; W.Y=Bottom-Phase*Pitch;
        // Extend from the origin, then fold into the destination portal.
        // Switch the clipping anchor while all rungs are visible.
        const bool Packing=Elapsed>=End;
        const bool AtTop=Descending!=Packing;
        const double T=Packing?Elapsed-End-.1:Elapsed-Mount+1.12;
        Gate=FMath::SmoothStep(0.,.255,T)*(1.-FMath::SmoothStep(.82,1.12,T));
        GateY=AtTop?Bottom-Height+.044*Size:Bottom-.044*Size;
        const double Extension=FMath::SmoothStep(.205,.915,T);
        const double OpenAmount=Packing?1.-Extension:Extension;
        int Rows=FMath::RoundToInt(Height*OpenAmount);
        if(Rows!=Shown && Rows>0) {
            const int Offset=AtTop?0:Height-Rows;
            POINT Dest{LONG(X-Width*.5),LONG(Bottom-Height+Offset)},SrcPt{0,Offset};
            SIZE Dims{Width,Rows};
            BLENDFUNCTION Alpha{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            if(!UpdateLayeredWindow(Handle,nullptr,&Dest,&Dims,DC,&SrcPt,0,&Alpha,ULW_ALPHA)) return true;
            if(!Shown) SetWindowPos(Handle,W.Handle,0,0,0,0,SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE);
            Shown=Rows;
        }
        if(Rows==0 && Shown && IsWindowVisible(Handle)) ShowWindow(Handle,SW_HIDE);
        return Elapsed>=End+1.22;
    }
    // Each supporting foot stays on its rung until the opposite foot plants.
    // Opposite hands advance with the swinging leg.
    double Lift(double Sign,bool Arm,double& Swing) const {
        double T=FMath::Fmod(Phase+((Sign>0)!=Arm?1.:0.),2.);
        Swing=T<1?FMath::Square(FMath::Sin(PI*T)):0.;
        return (2.*FMath::SmoothStep(0.,1.,T)-T+(Arm?4.:0.))*Pitch/Size;
    }
};
