#pragma once
#include "DesktopPhrase.h"

// A crossfade from a handstand to idle spins a straight body about the
// waist. Search only short, grounded exits in the shared source skeleton,
// then retarget the resulting pose with exactly the same bindings as a take.
struct FDesktopRecovery {
    using FBank=FDesktopMotionBank;
    int Id=-1;
    double Start=0, Offset=0, End=0, Blend=0, Duration=0;
    FQuat Facing=FQuat::Identity;
    bool Active(double Now) const { return Id>=0 && Now-Start<Duration; }
    void Choose(const FBank& Bank,const FQuat* Current,double Height,double Now) {
        Id=-1;
        const double Up=Current[0].GetAxisZ().Z;
        if(Up>.56 && Height>.30) return;
        double Best=DBL_MAX;
        auto Match=[&](const TCHAR* Group,const TCHAR* Title,double A,double B) {
            const int Index=Bank.Find(Group,Title);
            if(Index<0) return;
            const auto& C=Bank.Takes[Index];
            const int Limit=FMath::RoundToInt(B*(C.Frames-1));
            for(int I=FMath::RoundToInt(A*(C.Frames-1));I<Limit;I+=2) {
                double Remaining=C.Seconds*(Limit-I)/(C.Frames-1);
                if(Remaining<.24 || Remaining>1.42) continue;
                FQuat Turn=FDesktopPhrase::Heading(Current[0]*C.Key(I,0).Inverse());
                double Score=16*FMath::Square(Height-C.Lift[I])+.14*Remaining;
                for(int J:{0,2,7,8,10,11,30,31,33,34}) {
                    double Arc=Current[J].AngularDistance(Turn*C.Key(I,J));
                    Score+=FMath::Square(Arc)*(J==0?2.:J==2?1.:J==10 || J==33?.34:.12);
                }
                if(Score>=Best) continue;
                Best=Score;
                Id=Index; Start=Now; Facing=Turn;
                Offset=double(I)/(C.Frames-1); End=B;
                Blend=FMath::Clamp(.13+.056*FMath::Sqrt(Score),.14,.36);
                Duration=Blend+Remaining/1.24+.26;
            }
        };
        Match(TEXT("Traversal"),TEXT("Falling To Roll"),.21,.82);
        Match(TEXT("Breakdance"),TEXT("Breakdance Freeze Var 1"),.5,.85);
        Match(TEXT("Breakdance"),TEXT("Breakdance Freeze Var 2"),.55,.89);
        Match(TEXT("Breakdance"),TEXT("Crossleg Freeze"),.12,.92);
        Match(TEXT("Breakdance"),TEXT("Breakdance Footwork To Idle"),.57,.95);
        Match(TEXT("Magic movement"),TEXT("Crouch To Standing Idle"),0,.8);
    }
    double Sample(const FBank& Bank,double Now,FQuat* Out) const {
        const double Progress=FMath::Clamp((Now-Start-Blend)/(Duration-Blend-.26),0.,1.);
        const double Y=Bank.Takes[Id].Sample(FMath::Lerp(Offset,End,Progress),Out);
        FQuat R=FQuat::Slerp(Facing,FQuat::Identity,FMath::SmoothStep(.12,1.,Progress));
        for(int I=0;I<FBank::Count;++I) Out[I]=R*Out[I];
        return Y;
    }
};
