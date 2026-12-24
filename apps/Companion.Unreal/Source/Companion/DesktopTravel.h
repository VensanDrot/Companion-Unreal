#pragma once
#include "DesktopWindow.h"
#include "CursorReach.h"
#include "CursorChase.h"
#include "CursorAttention.h"
#include "CompanionActivities.h"
#include "DesktopLadder.h"
#include "DesktopPortal.h"

struct FTravel {
    FLedge Anchor, Target;
    FCursorReach Reach;
    FCursorAttention Attention;
    FCursorChase Chase;
    int ReachChecks=0;
    double X0=0,Y0=0,Goal=0,Duration=0,Flight=0,Delay=0,ActionAt=1.5,ScanAt=0;
    double Seat=0,Hold=0,Sway=0,PrevX=0,WaveTime=0,Landing=0;
    double Direction=1, Walk=0, SeatTime=0, Facing=0;
    bool Air=false,WantSeat=false,WasHeld=false,Started=false;
    bool Crossed=false;
    int WindowTransfers=0;
    int TestStep=0, Hops=0;
    double TestAt=0;
    // Losing support is different from choosing a destination. Preserve the
    // displayed height (including the bench offset), with zero launch velocity.
    bool Dropping=false, FallPoseSeen=false, LandPoseSeen=false, Rose=false;
    double Recover=0, HipHeight=0, ReleaseHeight=0, LastHipY=0;
    // The foot-to-pelvis distance changes rapidly as bent knees extend.
    // Keep the pelvis on the ballistic path and converge to the actual sole
    // position at contact, without letting a pose change lift the character.
    double FallOffset(double Y) {
        double T=FMath::Min(Flight/Duration,1.);
        double HipY=Y-HipHeight+(HipHeight-ReleaseHeight)*(1.-T*T);
        double Next=FMath::Max(LastHipY,HipY);
        LastHipY=Next;
        return Next+HipHeight-Y;
    }
    int Falls=0;
    static constexpr double RecoveryTime=.58;
    void FallTo(FDesktopWindow& W,FLedge Floor,ACharacter* Driver) {
        ChairWanted=false;
        Driver->StopJumping();
        Target=Floor;
        X0=W.X; Goal=Floor.Clamp(W.X);
        Y0=FMath::Min(W.Y+W.Lift,Floor.Y);
        ReleaseHeight=HipHeight;
        LastHipY=Y0-ReleaseHeight;
        W.Y=Y0; W.Lift=0;
        Duration=FMath::Clamp(FMath::Sqrt(2.*(Floor.Y-Y0)/(6.*W.Size)),.16,1.35);
        Flight=Delay=Landing=Seat=SeatTime=Recover=Walk=0;
        Air=Started=Dropping=true;
        WantSeat=false;
        UE_LOG(LogTemp,Display,TEXT("TRAVEL lost support y=%.0f floor=%.0f duration=%.2f"),Y0,Floor.Y,Duration);
    }
    void JumpTo(FDesktopWindow& W,FLedge E,double X,bool Sit) {
        Recover=0; Dropping=false;
        ChairWanted=false;
        Target=E;
        X0=W.X; Y0=W.Y; Goal=E.Clamp(X);
        Duration=FMath::Clamp(.68+FVector2D(Goal-X0,E.Y-Y0).Size()/5000.,.68,1.5);
        Delay=FMath::Max(.17,PackDelay());
        WantSeat=Sit;
        Air=true; Started=false; Flight=0; Walk=0;
        if(FMath::Abs(Goal-X0)>60) Direction=Goal>X0?1:-1;
    }
    FCompanionActivities Mind;
    FDesktopLadder Climb;
    bool ChairWanted=false, Chasing=false;
    double ChairProgress=0, ChairSide=1;
    FPropPortal Portal;
    FPocketActivity Pocket;
    bool PocketTest=false;
    int PocketShots=0,PocketStarts=0,PocketGates=0,PocketReturns=0;
    bool AutoSeen=false,MotionOK=true;
    int Fired=0;
    double PeakSpeed=0, GripError=0, AimError=0;
    void UpdatePocket(FDesktopWindow& W,double Now,double Dt,bool Test,bool Held) {
        Pocket.Release=FMath::Max(0.,Pocket.Release-Dt);
        const int Id=W.Request-FPocketActivity::MenuBase;
        // Keep the automatic smoke stage independent of the real pointer.
        if(PocketTest && !PocketStarts) Mind.Still=15.;
        if((Held || W.Request) && Pocket.Active() && (Id<0 || Id>=FPocketActivity::Count))
            Pocket.Next=Now+Mind.Range(12.,22.);
        if(Pocket.FromExplore && !(W.Options&FDesktopWindow::PropsAuto)) {
            Pocket.FinishEarly();
            Pocket.FromExplore=false;
        }
        if(Held || W.Released) Pocket.Cancel();
        else if(Air || Dropping) {
            // Defer new requests through a jump or fall. Do not discard them
            // in the travel command handler below.
            if(Pocket.Active()) Pocket.Cancel();
            if(Id>=0 && Id<FPocketActivity::Count) {
                Pocket.Pending=Id;
                W.Request=0;
            }
        }
        else if(Id>=0 && Id<FPocketActivity::Count) {
            W.Request=0;
            Pocket.Pending=Id;
            if(Pocket.Active()) Pocket.FinishEarly();
            Pocket.Next=Now+6.;
            Goal=W.X;
            WaveTime=0;
            Mind.Stop(Now,4.);
        } else if(W.Request) Pocket.Cancel();

        if(Pocket.Active()) {
            Pocket.Tick(PocketTest?Dt*2.4:Dt,Now);
            if(!Pocket.Active()) {
                Pocket.Next=Now+Mind.Range(14.,30.);
                Mind.Next=Now+Mind.Range(2.,5.);
            }
        }
        const bool Ready=!Air && !Held && !W.Drag && !W.Released && !W.Request && Recover<=0 && Landing<=0 &&
            (WantSeat?Seat>=.999:(Seat==0 && ChairProgress==0));
        if(Ready && !Pocket.Active()) {
            const bool FreeTime=(W.Options&FDesktopWindow::PropsAuto) && W.Mode==Roam && !W.MotionBusy && !Mind.Playing && WaveTime<=0 && Now>=Pocket.Next &&
                !W.MenuResult.IsValid() && !W.PickerResult.IsValid() && !W.Import.IsValid() && Now>=ActionAt;
            bool Auto=(!Test || PocketTest) && FreeTime && (Mind.Still>8 || SeatTime>4 ||
                (Now>=Mind.Next && Mind.Random.FRand()<.27f));
            if(Pocket.Pending || Auto) {
                bool Random=Pocket.Pending==0;
                double Sign=W.X>W.Map.Edges[W.Map.Floor(W.X,W.Y)].Mid()?1.:-1.;
                if(PocketTest) {
                    Sign=Pocket.Pending%2?1.:-1.;
                    if(!FParse::Param(FCommandLine::Get(),TEXT("PocketSmoke"))) Sign=-Sign;
                }
                Pocket.Start(Random?Pocket.Pick(Mind.Random):Pocket.Pending,Sign,Now,Random);
                if(PocketTest) {
                    AutoSeen|=Random;
                    ++PocketStarts;
                }
                Goal=W.X;
                Mind.Stop(Now,2.);
            }
        }
        W.PocketItem=Pocket.Active()?Pocket.Item:Pocket.Pending;
    }
    int PortalChecks=0;
    double PackDelay() const { return Seat*.96+ChairProgress*FChairCue::PackTime; }
    void DrawPortal(FDesktopWindow& W,double Clock) {
        const FChairCue Cue(ChairProgress);
        if(Pocket.Active() && Pocket.Gate>.01) {
            Portal.Draw(W.Handle,W.X-Pocket.Center.Y*W.Size*.01,W.Y+W.Lift-Pocket.Center.Z*W.Size*.01,
                W.Size*.104,W.Size*.138,Pocket.Gate,Clock,-Pocket.Side);
        } else if(Cue.Gate>.01) {
            Portal.Draw(W.Handle,W.X+ChairSide*FChairCue::Center*W.Size,W.Y-FChairCue::Height*W.Size,
                .153*W.Size,.232*W.Size,Cue.Gate,Clock,ChairSide,W.Size);
        } else if(Climb.Active && Climb.Gate>.01) {
            Portal.Draw(Climb.Shown?Climb.Handle:W.Handle,Climb.X,Climb.GateY,
                .225*Climb.Size,.071*Climb.Size,Climb.Gate,Clock,Climb.Descending?-1.:1.);
        } else Portal.Hide();
    }
    int ActivityChecks=0, Climbs=0;
    bool CapturedClimb=false;

    bool StartClimb(FDesktopWindow& W,int From,int To,double Now) {
        if(To<0) return false;
        const bool Descending=W.Map.Below(From,W.X)==To;
        if(!Descending && W.Map.Above(From,W.X)!=To) return false;
        const FLedge& E=W.Map.Edges[To];
        if(!Climb.Open(W,Descending?E:Anchor,Descending?Anchor:E,PackDelay(),Descending)) return false;
        ChairWanted=WantSeat=false;
        Target=E;
        X0=Goal=W.X;
        Air=Started=true;
        Dropping=false;
        Walk=WaveTime=Landing=0;
        Mind.Stop(Now,4.);
        return true;
    }
    void RestHere(FDesktopWindow& W,int Floor,bool UseChair,double Now) {
        auto E=W.Map.Edges[Floor];
        Goal=W.X;
        if(UseChair) WaveTime=0;
        if(Anchor.Window && UseChair) JumpTo(W,E,W.X,true);
        else WantSeat=true;
        ChairWanted=UseChair;
        ChairSide=W.X>E.Mid()?-1.:1.;
        if(UseChair) UE_LOG(LogTemp,Display,TEXT("EXPLORE pull up chair"));
        ActionAt=Now+3;
    }
    void Explore(FDesktopWindow& W,int Floor,double Now,bool Test) {
        using MindType=FCompanionActivities;
        auto& Map=W.Map;
        if(W.Mode!=Roam || Mind.Playing || Now<Mind.Next || Now<ActionAt ||
           W.MenuResult.IsValid() || W.PickerResult.IsValid() || Landing>0) return;
        if(WantSeat || Seat>0 || ChairProgress>0) {
            WantSeat=ChairWanted=false;
            Mind.Next=Now+2.4;
            return;
        }
        double Roll=Mind.Random.FRand();
        if(Test) {
            if(TestStep==7) Roll=.46;
            if(TestStep==8) Roll=.1;
            if(TestStep==9) Roll=.68;
        }
        auto Choice=Mind.Choose(Now,Roll,Map.Count>1,Mind.Still<1.5,Anchor.Window!=nullptr);
        if((Choice==MindType::Play && !(W.Options&FDesktopWindow::ChaseAuto)) ||
           (Choice==MindType::Invite && !(W.Options&FDesktopWindow::GreetAuto))) Choice=MindType::Stroll;
        Mind.Begin(Choice,Now,Reach.Hits);
        Goal=W.X;
        switch(Choice) {
        case MindType::Play:
            ActionAt=Now+.4;
            break;
        case MindType::Invite:
            WaveTime=2.2;
            break;
        case MindType::Rest: {
            // Prefer an exposed top on this screen. A window across the room
            // is not a useful seat when the current screen is covered.
            const FLedge* Best=nullptr;
            double Cost=DBL_MAX;
            for(const auto& E:Map.Edges) {
                if(!E.Window || E.Display!=Anchor.Display || E.Y<Map.Work[Floor].top+W.Size*.60) continue;
                double D=FMath::Abs(E.Clamp(W.X)-W.X)+.2*FMath::Abs(E.Y-W.Y);
                if(D<Cost) { Best=&E; Cost=D; }
            }
            if(Anchor.Window) RestHere(W,Floor,false,Now);
            else if(Best) JumpTo(W,*Best,Best->Clamp(W.X),true);
            else RestHere(W,Floor,true,Now);
            break;
        }
        case MindType::Travel: {
            int Above=Map.Above(Floor,W.X);
            if(!StartClimb(W,Floor,Above,Now)) {
                auto E=Map.Edges[(Floor+1)%Map.Count];
                JumpTo(W,E,E.Mid(),false);
            }
            break;
        }
        case MindType::Stroll:
            if(Anchor.Window) JumpTo(W,Map.Edges[Floor],W.X,false);
            else Goal=Anchor.Clamp(W.X+(W.X>Anchor.Mid()?-1:1)*W.Size*Mind.Range(.65,2.2));
            break;
        }
    }
    // Extra smoke stages only drive the existing test windows and simulated pointer.
    void ActivityTest(FDesktopWindow& W,POINT& Mouse,double Now) {
        if(TestStep==6 && Now>23.45) {
            TestStep=7;
            W.Mode=Roam;
            Mind=FCompanionActivities();
            Mind.Next=ActionAt=Now;
            if(W.Map.TestWindow) { DestroyWindow(W.Map.TestWindow); W.Map.TestWindow=nullptr; }
            ScanAt=0;
        }
        if(TestStep<7 || TestStep>=20) return;
        if(TestStep==7 && Mind.InviteTime>0) {
            ActivityChecks|=1; TestStep=8; Mind.Next=Now+2.4;
        }
        if(TestStep==8 || TestStep==9) {
            Mouse={LONG(W.X+W.Size*(.19+.03*FMath::Sin(Now*4))),LONG(W.Y-.58*W.Size)};
            if(TestStep==8 && Mind.Playing) {
                Mind.Until=Now+1.2; TestStep=9;
            }
            if(TestStep==9 && Chasing && Reach.Active>=0) ActivityChecks|=2;
            if(TestStep==9 && !Mind.Playing && !ChairWanted) {
                Mind.Still=30;
                Mind.Next=ActionAt=Now;
                // Simulate a covered screen without changing the user's windows.
                W.Map.Edges.SetNum(W.Map.Count);
            }
        }
        if(TestStep==9 && ChairWanted) { TestStep=10; TestAt=Now; }
        if(TestStep==10 && ChairProgress>=1 && Seat>.99) {
            ActivityChecks|=4;
            if(Now-TestAt>3.2) { Mind.Next=Now; TestStep=11; }
        }
        if(TestStep==11 && ChairProgress<=0 && Seat<=0) {
            W.Mode=Stay;
            TestStep=12;
            for(int I=0;I<W.Map.Count;++I) {
                if(W.Map.Above(I,W.Map.Edges[I].Mid())<0) continue;
                Anchor=W.Map.Edges[I];
                W.X=Goal=Anchor.Mid();
                W.Y=Anchor.Y;
                W.Request=Ladder;
                break;
            }
        }
        if(TestStep==12 && !W.Request && (Climbs || !Air)) {
            if(Climbs) ActivityChecks|=8;
            TestStep=13;
            W.Request=SitEdge;
        } else if(TestStep==13 && Seat>=.99 && W.FloorSeated && ChairProgress>=1.) {
            TestStep=14; TestAt=Now;
            UE_LOG(LogTemp,Display,TEXT("SEAT manual floor chair visible at y=%.0f"),W.Y);
            W.Menu(POINT{LONG(W.X),LONG(W.Y-W.Size*.6)});
        } else if(TestStep==14 && Now-TestAt>1.15) {
            TestStep=15; W.Request=Stand;
        } else if(TestStep==15 && Seat<=0 && ChairProgress<=0) {
            TestStep=16;
            if(Climbs>0) W.Request=Descend;
        } else if(TestStep==16 && !W.Request && !Air) {
            TestStep=17;
        }
    }
    void Update(FDesktopWindow& W,ACharacter* Driver,double Now,double Dt,double Width,bool Test) {
        auto& Map=W.Map;
        POINT Mouse{};
        GetCursorPos(&Mouse);
        if(Now>=ScanAt || W.Request || W.Released ||
           (Anchor.Window && (!Air || !Started) && !IsWindow(Anchor.Window))) {
            Map.Scan(W.Size);
            ScanAt=Now+.17;
            if(!Map.Count) return;
            if(!Anchor.Display) {
                Anchor=Map.Edges[Map.Floor(W.X,W.Y)];
                Goal=Anchor.Clamp(W.X+W.Size*1.4);
                ActionAt=Now+3;
                PrevX=W.X;
                UE_LOG(LogTemp,Display,TEXT("TRAVEL displays=%d ledges=%d"),Map.Count,Map.Edges.Num()-Map.Count);
            }
            if(Climb.Active && (!Map.Edges.ContainsByPredicate([&](const FLedge& E){return E.Same(Anchor) && E.Y==Anchor.Y;}) ||
                !Map.Edges.ContainsByPredicate([&](const FLedge& E){return E.Same(Target) && E.Y==Target.Y;}))) {
                Climb.Close();
                FallTo(W,Map.Edges[Map.Floor(W.X,W.Y)],Driver);
            }
            if(Air && Target.Window) {
                const FLedge* Live=Map.Edges.FindByPredicate([&](auto& E){return E.Same(Target);});
                if(Live) {
                    Goal=Live->Clamp(Goal+Live->Mid()-Target.Mid());
                    Target=*Live;
                } else {
                    Target=Map.Edges[Map.Floor(W.X,W.Y)];
                    Goal=Target.Clamp(W.X);
                    WantSeat=false;
                    if(Started) FallTo(W,Target,Driver);
                }
            }
            if((!Air || (Anchor.Window && !Started)) && !W.Drag && !W.Released) {
                const FLedge* Found=nullptr;
                for(auto& E:Map.Edges) if(E.Same(Anchor) && (!Found || FMath::Abs(E.Clamp(W.X)-W.X)<FMath::Abs(Found->Clamp(W.X)-W.X))) Found=&E;
                if(Found) {
                    W.X=Found->Clamp(W.X+Found->Mid()-Anchor.Mid());
                    W.Y=Found->Y;
                    Anchor=*Found;
                } else {
                    auto E=Map.Edges[Map.Floor(W.X,W.Y)];
                    FallTo(W,E,Driver);
                }
            }
        }
        if(!Map.Count) return;
        bool Held=W.Drag && !W.Resize;
        double Factor=1-FMath::Exp(-Dt*9.);
        Hold+=((Held?1.:0.)-Hold)*Factor;
        double Speed=FMath::Clamp((W.X-PrevX)/FMath::Max(.001,Dt)/1200.,-1.,1.);
        Sway+=((Held?Speed:0.)-Sway)*Factor;
        PrevX=W.X;
        Walk=0;
        Recover=FMath::Max(0.,Recover-Dt);
        Landing=FMath::Max(0.,Landing-Dt);
        WaveTime=FMath::Max(0.,WaveTime-Dt);
        if(Test) {
            if(TestStep==0 && Now>2) { W.Request=Perch; ++TestStep; }
            else if(TestStep==1 && Seat>.99) { TestAt=Now; ++TestStep; }
            else if(TestStep==2 && Now-TestAt>1.1) { W.Request=OtherWindow; TestStep=20; }
            else if(TestStep==20 && WindowTransfers && Seat>.99 && Map.NextWindow && Anchor.Window==Map.NextWindow) {
                // Close only the second HWND created by the smoke fixture.
                if(DestroyWindow(Map.NextWindow)) { Map.NextWindow=nullptr; TestStep=21; }
            }
            else if(TestStep==21 && Falls && Recover<=0) { W.Request=Cross; TestStep=3; }
            else if(TestStep==3 && !Air && !Anchor.Window) { W.Request=Follow; TestAt=Now; ++TestStep; }
            else if(TestStep==4 && Now-TestAt>1.8) { W.Mode=Stay; TestAt=Now; ++TestStep; }
            if(TestStep==4) {
                // Pull away fast, then hold still to check braking.
                const double T=FMath::Clamp((Now-TestAt)/.64,0.,1.);
                Mouse={LONG(Anchor.Clamp(Anchor.Mid()+W.Size*(.4+1.8*T))),LONG(Anchor.Y-.55*W.Size)};
            }
            if(TestStep==6 && Now>=16 && Now<=23.45 && !Air) {
                W.Mode=Follow;
                ActionAt=Now+3;
                // Exercise both sides, then return to neutral without moving the OS mouse.
                const double X=Now<17.5?-.22:Now<19.5?.22:0.;
                Mouse={LONG(W.X+W.Size*X),LONG(W.Y-W.Size*(Now<17.5?.63:.47))};
                if(Now>=22.5) Mouse={LONG(W.X-.16*W.Size),LONG(W.Y-.99*W.Size)};
                if(Now>=21 && Now<22.5) {
                    // Force a miss by dodging vertically after the hand commits.
                    Mouse={LONG(W.X+.21*W.Size),LONG(W.Y-W.Size*(Now<21.315?.63:.39))};
                }
            }
            if(TestStep==5) {
                if(Now-TestAt<1.2) { Held=true; Hold=FMath::Min(1.,(Now-TestAt)*6); }
                else { W.Released=true; ++TestStep; }
            }
        }
        if(Test) ActivityTest(W,Mouse,Now);
        Chase.Sample(Mouse.x,Mouse.y,W.Size,Dt);
        Mind.Tick(Now,Dt,FVector2D(Mouse.x,Mouse.y),W.Size,Seat>.9,Reach.Hits);
        if(Mind.Playing && !(W.Options&FDesktopWindow::ChaseAuto)) {
            Mind.Stop(Now,5.);
            if(!Air) Goal=W.X;
        }
        if(Mind.InviteTime>0 && !(W.Options&FDesktopWindow::GreetAuto)) {
            Mind.Stop(Now,5.);
            WaveTime=0;
        }
        if(W.Mode!=Roam || W.Request || W.Drag || Held) {
            Mind.Stop(Now,6.);
            if(Held || W.Request==Stay || W.Request==Follow) WaveTime=0;
        }
        UpdatePocket(W,Now,Dt,Test,Held);
        if(Climb.Active && (W.Drag || W.Request==Stay || W.Request==Follow || W.Request==Roam)) {
            Climb.Close();
            if(!Held) FallTo(W,Map.Edges[Map.Floor(W.X,W.Y)],Driver);
        }
        int Floor=Map.Floor(W.X,W.Y);
        if(Held) {
            Air=Dropping=false; Recover=0; ChairWanted=WantSeat=false; ChairProgress=0;
            if(!WasHeld) UE_LOG(LogTemp,Display,TEXT("TRAVEL grabbed"));
            WasHeld=true;
        } else if(W.Released) {
            W.Released=false; WasHeld=false;
            int I=Map.Closest(W.X,W.Y-W.Lift);
            auto E=Map.Edges[I];
            if(FMath::Abs(E.Y-W.Y)>W.Size*.65 && W.Y<Map.Work[Floor].top+W.Size*.75) E=Map.Edges[Floor];
            JumpTo(W,E,W.X,E.Window!=nullptr);
            Delay=0; ActionAt=Now+6;
        } else if(!Air && !W.Drag && Recover<=0) {
            int Cmd=W.Request; W.Request=0;
            if(Cmd==Stay || Cmd==Roam || Cmd==Follow) {
                W.Mode=Cmd;
                Goal=W.X;
                ActionAt=Now+.5;
                if(Cmd!=Stay) WantSeat=ChairWanted=false;
                if(Cmd==Roam) Mind.Next=Now+1.5;
            }
            if((Cmd==Perch || Cmd==OtherWindow || Cmd==Cross || Cmd==Down) && W.Mode==Follow) W.Mode=Stay;
            if(Cmd==Stand) {
                WantSeat=ChairWanted=false;
                Goal=W.X;
                Mind.Next=Now+6.;
            }
            if(Cmd==Chair || Cmd==SitEdge) {
                if(Cmd==SitEdge || W.Mode==Follow) W.Mode=Stay;
                Mind.Next=Now+Mind.Range(13.,22.);
                RestHere(W,Floor,true,Now);
            }
            if(Cmd==Ladder || Cmd==Descend) {
                if(W.Mode==Follow) W.Mode=Stay;
                int Other=Cmd==Ladder?Map.Above(Floor,W.X):Map.Below(Floor,W.X);
                if(Other>=0 && !StartClimb(W,Floor,Other,Now)) JumpTo(W,Map.Edges[Other],W.X,false);
            }
            if(Cmd==SideHop) {
                W.Mode=Stay;
                auto E=Map.Edges[Floor];
                JumpTo(W,E,W.X>E.Mid()?E.Left:E.Right,false);
            }
            if(Cmd==Wave) WaveTime=2.2;
            if(!W.PocketItem && !W.MotionBusy && !Cmd && (!Test || (TestStep>=7 && TestStep<13))) Explore(W,Floor,Now,Test);
            if(Cmd==Perch || Cmd==OtherWindow) {
                int I=Map.Closest(Mouse.x,Mouse.y,true,Cmd==OtherWindow?Anchor.Window:nullptr);
                if(Test) {
                    I=Map.Edges.IndexOfByPredicate([&](auto& E){return E.Window==(Cmd==OtherWindow?Map.NextWindow:Map.TestWindow);});
                    UE_LOG(LogTemp,Display,TEXT("TRAVEL ledge index=%d"),I);
                }
                if(I>=0) {
                    auto E=Map.Edges[I];
                    JumpTo(W,E,E.Mid(),true);
                } else if(Anchor.Window) {
                    // A single exposed window still offers a second landing point.
                    JumpTo(W,Anchor,W.X>Anchor.Mid()?Anchor.Left:Anchor.Right,true);
                } else if(Cmd==Perch) RestHere(W,Floor,true,Now);
                ActionAt=Now+8;
            }
            if(Cmd==Down || Cmd==Cross || Cmd==Hop) {
                auto E=Cmd==Hop?Anchor:Map.Edges[Cmd==Cross?(Floor+1)%Map.Count:Floor];
                JumpTo(W,E,Cmd==Cross?E.Mid():W.X,false);
                ActionAt=Now+5;
            }
            if(!Air && !W.PocketItem && (W.Mode==Follow || Mind.Playing)) {
                int I=Map.Closest(Mouse.x,Mouse.y+W.Size*.55);
                auto E=Map.Edges[I];
                double Offset=Mouse.x>W.X?-1:1;
                double Dest=E.Clamp(Mouse.x+Offset*W.Size*.18);
                if(!Test && E.Same(Anchor) && FMath::Abs(Mouse.x-W.X)<W.Size*.32 && Mouse.y<W.Y-W.Size*.84 && Now>ActionAt) {
                    JumpTo(W,Anchor,W.X,false);
                    ActionAt=Now+2.8;
                } else if(Now>=ActionAt && !E.Same(Anchor)) {
                    if(E.Window || !StartClimb(W,Floor,I,Now)) JumpTo(W,E,Dest,false);
                    ActionAt=Now+2.2;
                } else Goal=FMath::Abs(W.X-Mouse.x)<W.Size*.25?W.X:Anchor.Clamp(Dest);
            }
            if(!Air && !W.MotionBusy && !W.PocketItem && W.Mode!=Stay && !WantSeat && Seat<.02 && ChairProgress==0) {
                double Dist=Goal-W.X;
                double V=Driver->GetVelocity().X;
                if(FMath::Abs(Dist)>W.Size*.04+V*.07*W.Size/Width) {
                    if(V<12 || Dist*Direction>0) {
                        Direction=Dist>0?1:-1;
                        Walk=1;
                    }
                }
                W.X=Anchor.Clamp(W.X+Direction*V*Dt*W.Size/Width);
            }
        }
        if(Climb.Active) {
            if(Climb.Step(W,Dt)) {
                const bool Success=Climb.Shown>0 && FMath::Abs(W.Y-Target.Y)<1.;
                Climb.Close();
                if(Success) {
                    Anchor=Target;
                    Goal=W.X;
                    Crossed=true;
                    Air=Started=false;
                    ActionAt=Now+2.;
                    Mind.Next=Now+Mind.Range(4.,8.);
                    ++Climbs;
                    UE_LOG(LogTemp,Display,TEXT("LADDER arrived"));
                } else JumpTo(W,Target,Goal,false);
            }
        } else if(Dropping) {
            Flight+=Dt;
            double T=FMath::Min(Flight/Duration,1.);
            double Prior=W.Y;
            W.Y=FMath::Lerp(Y0,Target.Y,T*T);
            W.X=FMath::Lerp(X0,Goal,T*T*(3.-2.*T));
            Rose |= W.Y<Prior-.01;
            if(T>=1.) {
                ++Falls;
                Anchor=Target;
                Air=Started=Dropping=false;
                Recover=RecoveryTime;
                ActionAt=Now+2.;
                UE_LOG(LogTemp,Display,TEXT("TRAVEL fall landed y=%.0f"),W.Y);
            }
        } else if(Air) {
            Delay-=Dt;
            if(Delay<=0 && !Started) {
                Started=true;
                auto* Move=Driver->GetCharacterMovement();
                Move->JumpZVelocity=FMath::Abs(Move->GetGravityZ())*Duration*.5;
                Driver->Jump();
                UE_LOG(LogTemp,Display,TEXT("TRAVEL jump duration=%.2f"),Duration);
            } else if(Started) {
                Flight+=Dt;
                Driver->StopJumping();
                double T=FMath::Min(Flight/Duration,1.);
                double Arc=4*T*(1-T);
                W.X=FMath::Lerp(X0,Goal,T*T*(3-2*T));
                W.Y=FMath::Lerp(Y0,Target.Y,T)-Arc*W.Size*.36;
                if(T>=1) {
                    ++Hops;
                    if(Anchor.Window && Target.Window && Target.Window!=Anchor.Window) ++WindowTransfers;
                    if(Anchor.Display!=Target.Display) Crossed=true;
                    Anchor=Target;
                    Air=false;
                    Landing=.38;
                    UE_LOG(LogTemp,Display,TEXT("TRAVEL landed window=%d x=%.0f y=%.0f"),Anchor.Window!=nullptr,W.X,W.Y);
                }
            }
        }
        Chasing=!W.PocketItem && (W.Mode==Follow || Mind.Playing);
        bool CanSit=WantSeat && !Air && Landing<=0 && !Held;
        // Only an actual window can support the bench pose without furniture.
        W.FloorSeated=CanSit && !Anchor.Window;
        if(W.FloorSeated && !ChairWanted) {
            ChairWanted=true;
            ChairSide=W.X>Anchor.Mid()?-1.:1.;
        }
        if(CanSit && ChairWanted) ChairProgress=FMath::Min(1.,ChairProgress+Dt/1.84);
        else if(Seat<=.04 || Dropping) ChairProgress=FMath::Max(0.,ChairProgress-Dt/FChairCue::PackTime);
        bool Sitting=CanSit && (!ChairWanted || ChairProgress>.93);
        Seat=FMath::Clamp(Seat+(Sitting?Dt/1.15:-Dt/.92),0.,1.);
        SeatTime=Sitting?SeatTime+Dt:0;
        double Look=(W.X-Mouse.x)/W.Size;
        Reach.Pointer=FVector2D(-Look,(W.Y+W.Lift-Mouse.y)/W.Size-.43);
        Reach.Velocity=Chase.Velocity;
        Chase.Update(Driver,Walk>0 && Chasing && !Air && !Held,FMath::Abs(Look),Dt);
        Reach.Tracking=Chasing && ChairProgress==0 && !Air && !Held && !W.Drag && Recover<=0 && WaveTime<=0 && Seat<.1 &&
            FMath::Abs(Look)<.36 && FMath::Abs(Reach.Pointer.Y-.15)<.33;
        double Heading=Air?FMath::Clamp((X0-Goal)*.2,-77.,77.):FMath::Clamp(-Direction*Driver->GetVelocity().X*.45,-87.,87.);
        Facing+=((Held?0.:Heading)-Facing)*(1-FMath::Exp(-Dt*8));
        Driver->AddMovementInput(FVector::ForwardVector,Walk,true);
    }
};
