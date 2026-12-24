#pragma once
#include "Widgets/SLeafWidget.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"

class SMotionPanel final : public SLeafWidget {
    TWeakObjectPtr<ALabMode> Lab;
    mutable TMap<int32,FSlateRect> Targets;
    FSlateRoundedBoxBrush Rounded{FLinearColor::White,7.f};
    FSlateRoundedBoxBrush Pill{FLinearColor::White,4.f};
    bool Scrub=false;
    FVector2f Hover{-1,-1};
public:
    SLATE_BEGIN_ARGS(SMotionPanel){} SLATE_ARGUMENT(ALabMode*,Lab) SLATE_END_ARGS()
    void Construct(const FArguments& Args){ Lab=Args._Lab; SetCanTick(false); }
    FVector2D ComputeDesiredSize(float) const override{return FVector2D(100,100);}
    FVector2f Mouse(const FGeometry& G,const FPointerEvent& E) const {
        auto P=G.AbsoluteToLocal(E.GetScreenSpacePosition());
        return FVector2f(P.X,P.Y);
    }
    FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override {
        Hover=Mouse(G,E);
        if(Scrub && Lab.IsValid()) {
            auto R=Targets.FindRef(22);
            Lab->Seek((Hover.X-R.Left)/FMath::Max(1.f,R.Right-R.Left));
        }
        Invalidate(EInvalidateWidgetReason::Paint);
        return FReply::Handled();
    }
    FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override {
        if(!Lab.IsValid() || E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
        Hover=Mouse(G,E);
        for(auto& Pair:Targets) if(Pair.Value.ContainsPoint(Hover)){
            if(Pair.Key==22){
                Scrub=true;
                Lab->Seek((Hover.X-Pair.Value.Left)/(Pair.Value.Right-Pair.Value.Left));
                return FReply::Handled().CaptureMouse(SharedThis(this));
            }
            Lab->Action(Pair.Key);
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent&) override {
        Scrub=false;
        return FReply::Handled().ReleaseMouseCapture();
    }
    void OnMouseCaptureLost(const FCaptureLostEvent&) override {Scrub=false;}
    int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool)const override{
        auto* M=Lab.Get(); if(!M || !M->Ready) return Layer;
        Targets.Reset();
        float Scale=FMath::Min(G.GetLocalSize().X/1440.f,G.GetLocalSize().Y/860.f);
        if(Scale<=0) return Layer;
        float W=G.GetLocalSize().X/Scale,H=G.GetLocalSize().Y/Scale;
        auto Geo=[&](float X,float Y,float Width,float Height){
            return G.ToPaintGeometry(FVector2f(Width,Height),FSlateLayoutTransform(Scale,FVector2f(X*Scale,Y*Scale)));
        };
        using C=FLinearColor;
        auto Color=[](const TCHAR* Hex){return C::FromSRGBColor(FColor::FromHex(Hex));};
        C Paper=Color(TEXT("12171F")),Border=Color(TEXT("2E3846")),Ink=Color(TEXT("F1F5FA")),Muted=Color(TEXT("ABB7C9"));
        C Accent=Color(TEXT("75E6BE")), Violet=Color(TEXT("B6A6FF")), Dark=Color(TEXT("0D1219")),Hot=Color(TEXT("344153"));
        auto Rect=[&](float X,float Y,float A,float B,C Tint,int R=0){
            auto* Brush=R==0?FCoreStyle::Get().GetBrush("WhiteBrush"):(R==1?&Rounded:&Pill);
            FSlateDrawElement::MakeBox(Out,++Layer,Geo(X,Y,A,B),Brush,ESlateDrawEffect::None,Tint);
        };
        auto Text=[&](float X,float Y,FString Label,float Size,C Tint,bool Bold=false,float Center=0){
            auto Font=FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);
            auto Span=FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Label,Font);
            FSlateDrawElement::MakeText(Out,++Layer,Geo(X-Center*Span.X,Y-Span.Y/2,Span.X,Span.Y),Label,Font,ESlateDrawEffect::None,Tint);
        };
        auto Hit=[&](int Id,float X,float Y,float A,float B){
            FSlateRect R(X*Scale,Y*Scale,(X+A)*Scale,(Y+B)*Scale);
            Targets.Add(Id,R);
            return R.ContainsPoint(Hover);
        };
        auto Btn=[&](int Id,float X,float Y,float A,float B,FString Label,bool On){
            bool Over=Hit(Id,X,Y,A,B);
            Rect(X,Y,A,B,On?Accent:Over?Hot:Border,1);
            Text(X+A/2,Y+B/2,Label,12,On?Dark:Ink,On,.5f);
        };
        Rect(0,0,W,80,Paper);
        Rect(0,79,W,1,Border);
        for(int I=0;I<4;++I) {float A=I==1?32:I==2?22:12;Rect(34+I*7,40-A/2,4,A,Accent,0);}
        Text(79,39,TEXT("Motion Lab"),18,Ink,true);
        Rect(236,25,1,30,Border);
        Text(255,40,M->Fps?FString::Printf(TEXT("%d FPS  /  %d Hz"),M->Fps,M->RefreshHz):TEXT("Measuring..."),10,Muted);
        Btn(23,405,20,74,40,TEXT("Face"),M->Detail==1);
        Btn(24,485,20,74,40,TEXT("Feet"),M->Detail==2);
        const TCHAR* Views[]={TEXT("Front"),TEXT("3/4"),TEXT("Side"),TEXT("Back")};
        for(int I=0;I<4;++I) Btn(I==3?29:13+I,W/2-145+I*83,20,77,40,Views[I],M->View==I);
        if(M->Life.Enabled) {
            Btn(26,W-456,20,112,40,M->Physics?TEXT("Physics on"):TEXT("Physics off"),M->Physics);
            Btn(27,W-336,20,124,40,TEXT("Ear twitch"),false);
        }
        Btn(20,W-193,20,160,40,M->IK?TEXT("IK + FK"):TEXT("FK only"),M->IK);
        if(!M->Detail) Rect(W/2,109,1,H-322,Border);
        for(int I=0;!M->Detail && I<2;++I){
            float X=W*(I?.708f:.292f);
            Text(X,119,I?TEXT("YOUR AVATAR"):TEXT("EPIC MANNEQUIN"),13,I?Accent:Violet,true,.5);
            Text(X,146,I?(M->IK?TEXT("IK Retargeter"):TEXT("Forward kinematics")):TEXT("Source animation"),11,Muted,false,.5);
        }
        float Y=H-184;
        Rect(0,Y,W,184,Paper); Rect(0,Y,W,1,Border);
        float Slot=(W-64)/9;
        for(int I=0;I<M->Names.Num();++I) Btn(I,33+Slot*I,Y+18,Slot-6,40,M->Names[I],M->Choice==I);
        float A=145,B=W-145,T=Y+93,Progress=M->Time/M->Length;
        Text(34,T,FString::Printf(TEXT("%.2f s"),M->Time),13,Ink,true);
        Text(W-36,T,FString::Printf(TEXT("%.2f s"),M->Length),13,Muted,false,1);
        Rect(A,T-2,B-A,4,Border); Rect(A,T-2,(B-A)*Progress,4,Accent);
        bool Drag=Hit(22,A,T-14,B-A,28);
        float Rad=Drag||Scrub?9:7;
        Rect(A+(B-A)*Progress-Rad,T-Rad,Rad*2,Rad*2,Accent,2);
        if(M->Life.Enabled){
            Btn(25,33,Y+122,216,40,FString(TEXT("Expression   /   "))+FAvatarLife::Label(M->Mood),true);
            Btn(28,258,Y+122,132,40,TEXT("Tail swish"),false);
        } else Text(34,Y+142,M->Detail?TEXT("Click again for full body"):M->Choice==8?TEXT("Procedural grab"):TEXT("Game Animation Sample"),12,Muted);
        Btn(19,W/2-230,Y+122,90,40,TEXT("Restart"),false);
        Btn(17,W/2-132,Y+122,66,40,TEXT("-1 f"),false);
        Btn(16,W/2-58,Y+122,116,40,M->Paused?TEXT("Play"):TEXT("Pause"),true);
        Btn(18,W/2+66,Y+122,66,40,TEXT("+1 f"),false);
        Btn(21,W/2+140,Y+122,90,40,TEXT("Loop"),M->Repeat);
        const TCHAR* Rates[]={TEXT("0.25x"),TEXT("0.5x"),TEXT("1x"),TEXT("1.5x")};
        for(int I=0;I<4;++I) Btn(9+I,W-334+I*76,Y+122,70,40,Rates[I],I==M->Rate);
        return Layer;
    }
};
