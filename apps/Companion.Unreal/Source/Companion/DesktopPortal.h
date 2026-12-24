#pragma once
#include "Windows/WindowsHWrapper.h"

// Reversible timeline shared by the prop, the hand, the gaze and the portal.
// All positions are fractions of the orthographic camera width above the floor.
struct FChairCue {
    static constexpr double PackTime=1.28, Center=.305, Height=.275;
    double Pull, Reveal, Across, Reach, Grip, Look, Gate;
    explicit FChairCue(double P) {
        Pull=FMath::SmoothStep(.33,.90,P);
        Reveal=FMath::SmoothStep(.235,.62,P);
        Across=Center*(1.-Pull);
        Reach=FMath::SmoothStep(.025,.26,P)*(1.-FMath::SmoothStep(.68,.94,P));
        Grip=FMath::SmoothStep(.265,.405,P)*(1.-FMath::SmoothStep(.68,.83,P));
        Look=FMath::SmoothStep(.0,.13,P)*(1.-FMath::SmoothStep(.66,.89,P));
        Gate=FMath::SmoothStep(.065,.255,P)*(1.-FMath::SmoothStep(.55,.795,P));
    }
};

// A small, click-through layer sits behind the rendered prop. Its bounds can
// cross the avatar capture square without clipping sparks or blocking clicks.
struct FPropPortal {
    HWND Handle{};
    HDC DC{};
    HBITMAP Bitmap{};
    HGDIOBJ Old{};
    FColor* Bits=nullptr;
    int W=0,H=0;
    POINT Origin{};
    bool Visible=false;
    static constexpr int N=768;
    TArray<FColor> Swirl;
    ~FPropPortal() {
        if(Handle) DestroyWindow(Handle);
        if(Old) SelectObject(DC,Old);
        if(Bitmap) DeleteObject(Bitmap);
        if(DC) DeleteDC(DC);
    }
    void Hide() {
        if(Visible) ShowWindow(Handle,SW_HIDE);
        Visible=false;
    }
    // Bake one premultiplied, seamless spiral. Sampling rotates it continuously
    // without doing polar conversions or trigonometry per desktop pixel.
    void Bake() {
        Swirl.SetNumZeroed(N*N);
        for(int J=0;J<N;++J) for(int I=0;I<N;++I) {
            float X=(I+.5f-N*.5f)/300.f, Y=(J+.5f-N*.5f)/300.f;
            float R=FMath::Sqrt(X*X+Y*Y);
            if(R>1.26f) continue;
            float A=FMath::Atan2(Y,X);
            float T=A+R*3.6f+.16f*FMath::Sin(3*A+8*R);
            float Ridge=.5f+.5f*FMath::Cos(4*T);
            float Threads=.5f+.5f*FMath::Cos(11*T+3*R);
            float Foam=.5f+.5f*FMath::Sin(9*A-12*R);
            float D=R-1+.020f*FMath::Cos(5*A)+.013f*FMath::Sin(8*A)+.006f*FMath::Sin(19*A);
            auto Fall=[](float V){return FMath::Max(0.f,1.f-FMath::Abs(V));};
            float Halo=FMath::Square(Fall(D/.225f));
            float Core=FMath::SmoothStep(.012f,.023f,.04f-FMath::Abs(D));
            float Inner=Fall((D+.105f-.04f*Foam)*106.f);
            float Trace=Fall((D-.062f-.02f*Threads)*82.f);
            float Lit=Core+.64f*Inner+.84f*Trace*Foam;
            float Flow=R*(.46f*Ridge+.54f*FMath::Square(Ridge*Ridge)+.18f*Threads*Threads);
            float Fill=FMath::Clamp(.5f-D*30,0.f,1.f);
            float Alpha=FMath::Min(1.f,Fill*.94f+Halo*.89f+Lit);
            float Mint=FMath::Min(1.f,Flow*.79f*Fill+Halo+Lit);
            auto Byte=[Alpha](float V){return uint8(255.f*Alpha*FMath::Clamp(V,0.f,1.f));};
            Swirl[J*N+I]=FColor(Byte(.045f+.13f*Mint+.73f*Lit),Byte(.052f+.91f*Mint+.09f*Lit),
                Byte(.19f+.49f*Mint+.25f*Lit+Flow*.19f*Fill),uint8(255*Alpha));
        }
    }
    bool Allocate(int Width,int Height) {
        if(!Handle) {
            Handle=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT|WS_EX_TOPMOST|WS_EX_NOACTIVATE,
                L"STATIC",L"Companion portal",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            if(!Handle) return false;
        }
        if(!DC) DC=CreateCompatibleDC(nullptr);
        if(!DC) return false;
        if(W==Width && H==Height && Bits) return true;
        BITMAPINFO Info{};
        auto& Header=Info.bmiHeader;
        Header.biSize=sizeof(Header); Header.biWidth=Width; Header.biHeight=-Height;
        Header.biPlanes=1; Header.biBitCount=32;
        void* Memory=nullptr;
        auto Dib=CreateDIBSection(DC,&Info,DIB_RGB_COLORS,&Memory,nullptr,0);
        if(!Dib) return false;
        auto Last=SelectObject(DC,Dib);
        if(!Last || Last==HGDI_ERROR) { DeleteObject(Dib); return false; }
        if(!Old) Old=Last;
        if(Bitmap) DeleteObject(Bitmap);
        Bitmap=Dib; Bits=static_cast<FColor*>(Memory); W=Width; H=Height;
        return true;
    }
    // A four-point glint with a soft, premultiplied fringe.
    void Flare(double X,double Y,double Radius,double Bright,FColor Tint) {
        if(Radius<.5 || Bright<.01) return;
        int L=FMath::Max(0,FMath::FloorToInt(X-Radius)), R=FMath::Min(W,FMath::CeilToInt(X+Radius));
        int T=FMath::Max(0,FMath::FloorToInt(Y-Radius)), B=FMath::Min(H,FMath::CeilToInt(Y+Radius));
        for(int J=T;J<B;++J) for(int I=L;I<R;++I) {
            double U=FMath::Abs(I+.5-X)/Radius, V=FMath::Abs(J+.5-Y)/Radius;
            double A=FMath::Max(0.,1.-U-V-12*U*V);
            double Glow=FMath::Max(0.,1.-(U*U+V*V)*2);
            A=Bright*FMath::Min(1.,A*1.8+Glow*Glow*.24);
            auto& P=Bits[J*W+I];
            auto Mix=[A](int Src,int Dst){return uint8(Dst+(Src-Dst)*A);};
            P=FColor(Mix(Tint.R,P.R),Mix(Tint.G,P.G),Mix(Tint.B,P.B),Mix(255,P.A));
        }
    }
    // Attach the spell to the moving fingertip and the top of the chair.
    // Both endpoints are projected into this layer, behind the hand and prop.
    FVector2D Finger=FVector2D::ZeroVector,Back=FVector2D::ZeroVector;
    double Spell=0;
    void Thread(double Clock,double Scale) {
        if(Spell<=.01) return;
        const FVector2D Start=FVector2D(W*.5,H*.5)+Finger*Scale;
        const FVector2D D=(Back-Finger)*Scale;
        const double Length=D.Size();
        if(Length<1 || Length>Scale*.5) return;
        FVector2D Side(-D.Y/Length,D.X/Length);
        const int Samples=FMath::CeilToInt(Length);
        for(int Strand=0;Strand<2;++Strand) {
            FColor Tint=Strand?FColor(255,230,143):FColor(158,255,231);
            for(int I=0;I<=Samples;++I) {
                double T=I/Length;
                double Twist=FMath::Sin(PI*T)*FMath::Sin(T*8.-Clock*9.)*(Strand?-1.:1.);
                FVector2D P=Start+D*T+Side*Twist*FMath::Min(Length*.175,.014*Scale);
                Flare(P.X,P.Y,FMath::Max(1.25,Scale*(Strand?.0035:.006)),Spell*(Strand?.43:.67),Tint);
                if(I==int(Samples*FMath::Frac(Clock*2.6+Strand*.5)))
                    Flare(P.X,P.Y,Scale*.017,Spell,FColor(255,253,193));
            }
        }
        Flare(Start.X,Start.Y,Scale*.034,Spell,FColor(242,255,208));
    }
    bool Draw(HWND InFront,double X,double Y,double RX,double RY,double Open,double Clock,double Spin,double ThreadScale=0) {
        if(Open<.012 || !InFront) { Hide(); return false; }
        if(!Allocate(FMath::CeilToInt(RX*3.18),FMath::CeilToInt(RY*3.18))) { Hide(); return false; }
        FMemory::Memzero(Bits,W*H*sizeof(FColor));
        const double Angle=Spin*Clock*2.6;
        double C=FMath::Cos(Angle), S=FMath::Sin(Angle);
        double A=RX*Open*(1+.026*FMath::Sin(Clock*15)), B=RY*Open*(1+.026*FMath::Cos(Clock*15));
        int DX=FMath::RoundToInt(300*C/A*65536.), DY=FMath::RoundToInt(-300*S/A*65536.);
        for(int J=0;J<H;++J) {
            double V=(J+.5-H*.5)/B;
            if(FMath::Abs(V)>1.26) continue;
            double Half=A*FMath::Sqrt(1.26*1.26-V*V);
            int L=FMath::CeilToInt(W*.5-Half-.5), R=FMath::FloorToInt(W*.5+Half-.5);
            double U=(L+.5-W*.5)/A;
            int TX=FMath::RoundToInt((N*.5+300*(U*C+V*S))*65536.);
            int TY=FMath::RoundToInt((N*.5+300*(V*C-U*S))*65536.);
            auto* Out=Bits+J*W;
            const auto* Tex=Swirl.GetData();
            for(int I=L;I<=R;++I,TX+=DX,TY+=DY) Out[I]=Tex[(TY>>16)*N+(TX>>16)];
        }
        // Orbiting lights and an expanding shower of gold and mint stars.
        double Unit=FMath::Max(RX,RY);
        for(int I=0;I<32;++I) {
            double Life=FMath::Frac(Clock*(1.15+.17*(I%4))+I*.618034);
            bool Rim=I<8;
            double Arm=I*2.4+Angle*(Rim?1.38:.44);
            double R=Rim?1.:1.03+Life*.38;
            double Power=FMath::Sin(Life*PI)*FMath::SmoothStep(.04,.55,Open);
            Flare(W*.5+FMath::Cos(Arm)*A*R,H*.5+FMath::Sin(Arm)*B*R,
                Unit*(Rim?.122:.048+.012*(I%5))*Power,Power,I%3?FColor(218,255,241):FColor(255,211,91));
        }
        double Flash=4.*Open*(1.-Open);
        Flare(W*.5,H*.5,Unit*.49*Flash,Flash,FColor(246,255,198));
        if(ThreadScale>0) Thread(Clock,ThreadScale);
        Origin={LONG(FMath::RoundToInt(X-W*.5)),LONG(FMath::RoundToInt(Y-H*.5))};
        POINT Src{}; SIZE Extent{W,H};
        BLENDFUNCTION Alpha{AC_SRC_OVER,0,BYTE(FMath::Min(255.,Open*1450.)),AC_SRC_ALPHA};
        if(!UpdateLayeredWindow(Handle,nullptr,&Origin,&Extent,DC,&Src,0,&Alpha,ULW_ALPHA)) { Hide(); return false; }
        if(!Visible) Visible=SetWindowPos(Handle,InFront,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW)!=0;
        return Visible;
    }
};
