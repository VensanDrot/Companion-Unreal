#pragma once

// Explore is a persistent setting. Temporary activities never change a menu check.
struct FCompanionActivities {
    enum EChoice { Stroll, Invite, Play, Rest, Travel };
    FRandomStream Random;
    double Next=3., Until=0, PlayAfter=0, InviteAfter=0, TripAfter=0, RestAfter=0;
    double Energy=.85, InviteTime=0, Still=0;
    FVector2D Last=FVector2D::ZeroVector;
    int FirstHit=0;
    bool Playing=false;
    FCompanionActivities() { Random.GenerateNewSeed(); }
    double Range(double A,double B) { return Random.FRandRange(A,B); }
    void Stop(double Now,double Wait) {
        Playing=false;
        InviteTime=0;
        Next=Now+Wait;
    }
    void Tick(double Now,double Dt,FVector2D P,double Size,bool Sitting,int Hits) {
        // Ignore tiny pointer tremors. No keyboard hook or desktop capture.
        if((P-Last).Size()>FMath::Max(4.,Size*.012)) { Last=P; Still=0; }
        else Still+=Dt;
        Energy=FMath::Clamp(Energy+Dt*(Sitting?.065:Playing?-.051:-.006),0.,1.);
        InviteTime=FMath::Max(0.,InviteTime-Dt);
        if(Playing && (Now>=Until || Hits>=FirstHit+2 || Still>4.5 || Energy<.12)) {
            Playing=false;
            Next=Now+Range(1.4,3.);
        }
    }
    EChoice Choose(double Now,double Roll,bool CanTravel,bool Moving,bool OnWindow) const {
        if(Now>=RestAfter && (Energy<.29 || Still>21.)) return Rest;
        if(Moving && Now>=PlayAfter && Energy>.32 && Roll<.40) return Play;
        if(Now>=InviteAfter && Roll<.57) return Invite;
        if(Now>=RestAfter && (Roll<.75 || OnWindow)) return Rest;
        if(CanTravel && Now>=TripAfter && Roll>.81) return Travel;
        return Stroll;
    }
    void Begin(EChoice Choice,double Now,int Hits) {
        Next=Now+Range(5.,10.);
        switch(Choice) {
        case Play:
            Playing=true;
            FirstHit=Hits;
            Until=Now+Range(6.,11.);
            PlayAfter=Until+Range(15.,31.);
            UE_LOG(LogTemp,Display,TEXT("EXPLORE playful pursuit"));
            break;
        case Invite:
            InviteTime=2.25;
            InviteAfter=Now+Range(34.,65.);
            UE_LOG(LogTemp,Display,TEXT("EXPLORE greeting"));
            break;
        case Rest:
            Next=Now+Range(12.,23.);
            RestAfter=Next+Range(14.,28.);
            UE_LOG(LogTemp,Display,TEXT("EXPLORE rest"));
            break;
        case Travel:
            TripAfter=Now+Range(22.,42.);
            break;
        default: break;
        }
    }
};
