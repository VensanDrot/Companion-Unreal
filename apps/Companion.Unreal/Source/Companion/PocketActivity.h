#pragma once
#include "HandMotion.h"

// Normalized stage coordinates. X points at the viewer, Y to screen left,
// and 100 units span the orthographic capture. Use the animated face and
// shoulder line so the same gestures work seated, standing and after import.
struct FPocketActivity {
    enum Kind { Empty, Phone, Book, Coffee, Parasol, Yoyo, Count };
    static constexpr int MenuBase=40;
    static const TCHAR* Label(int Id) {
        static const TCHAR* Labels[]={TEXT("Put away"),TEXT("Phone and selfie"),TEXT("Read a book"),
            TEXT("Sip coffee"),TEXT("Twirl an umbrella"),TEXT("Play with a yo-yo")};
        return Labels[Id];
    }
    static double Ease(double A,double B,double X) { return FMath::SmoothStep(A,B,X); }
    struct FHand {
        FVector Point=FVector::ZeroVector, Aim=FVector::UpVector;
        // Aim and Across define the palm plane. Contact is the intended
        // grasp center, Point is the wrist target calibrated to the rig.
        double Weight=0, Curl=0;
        FVector Across=FVector::UpVector, Contact=FVector::ZeroVector;
        FVector Socket=FVector::ZeroVector;
        double Pointing=0,Trigger=0;
        FQuat Alignment=FQuat::Identity;
        bool Aligned=false;
    };
    int Item=Empty, Pending=Empty, Bag=0;
    bool FromExplore=false;
    double Age=0, Duration=0, Side=1, Next=10;
    static constexpr double Intro=2.78;
    bool Active() const { return Item!=Empty; }
    double End() const { return Duration+2*Intro; }
    double T() const { return FMath::Clamp(Age-Intro,0.,Duration); }
    int Pick(FRandomStream& Random) {
        const int All=(1<<Count)-2;
        if(!Bag) Bag=All;
        int Choices=Bag & ~(1<<Last);
        if(!Choices) Choices=Bag;
        int Id=Random.RandRange(1,int(Count)-1);
        while(!(Choices & (1<<Id))) Id=Id%(Count-1)+1;
        return Id;
    }
    int Last=Empty;
    void Start(int Id,double S,double Now,bool Automatic) {
        static constexpr double Times[]={0,7.6,10.,7.,6.3,6.};
        Item=Last=Id; Pending=Empty; Side=S; Age=0; Duration=Times[Id];
        FromExplore=Automatic;
        if(Automatic) Bag&=~(1<<Id);
        UE_LOG(LogTemp,Display,TEXT("POCKET start=%s auto=%d side=%.0f at=%.2f"),Label(Id),Automatic,S,Now);
    }
    double Unwind=0,Release=0;
    void Cancel() {
        if(Active()) { Unwind=Twist(); Release=.36; }
        Item=Pending=Empty;
        Age=Gate=0;
    }
    void FinishEarly() {
        if(!Active()) return;
        // Reverse a pickup at its current portal phase, preserving the pose.
        if(Age<Intro) Age=End()-Age;
        else if(Age<Intro+Duration) Duration=FMath::Min(Duration,T()+.10);
    }
    void Pack() {
        if(Active() && Age<Intro+Duration) Duration=FMath::Min(Duration,T()+.57);
    }
    void Tick(double Dt,double Now) {
        if(!Active()) return;
        Age+=Dt;
        if(Age>=End()) {
            UE_LOG(LogTemp,Display,TEXT("POCKET stored=%s at=%.2f"),Label(Item),Now);
            Item=Empty;
            Gate=0;
        }
    }

    FHand Main,Other;
    struct FContinuity {
        FQuat Value=FQuat::Identity;
        bool Valid=false;
    };
    FContinuity Arms[6];
    FVector Barrel=FVector::ForwardVector,BarrelUp=FVector::UpVector;
    double Draw=0,Help=0,Sight=0;
    FHandSample ProjectorPose;
    static constexpr double HandleBack=1.59,HandleDown=3.64;
    FVector HandleOffset() const { return (Barrel*HandleBack+BarrelUp*HandleDown)*Gun; }
    FVector TriggerTip() const { return Emitter+(Barrel*(.63-.32*Ray)-BarrelUp*2.91)*Gun; }
    double EdgeTime() const { return FMath::Min(Age,End()-Age); }
    double Twist() const {
        const double Rest=Unwind*Ease(0.,.36,Release);
        if(!Active()) return Rest;
        const double D=EdgeTime();
        double Open=Ease(.04,.76,D)*(1.-Ease(1.43,2.73,D));
        double Reading=Item==Book?0.:Item==Phone?8.+17.*Ease(3.5,4.6,T())*(1.-Ease(6.3,7.6,T()))*Ease(0.,.56,Duration-T()):12.;
        return Rest+Side*(59.*Open+Reading*Ease(1.65,2.73,D));
    }
    FVector Center{},Object{},Emitter{},Focus{};
    FQuat Orientation=FQuat::Identity;
    double Grasp=0;

    // Yaw the object into the opening. Tip light items toward the leading
    // edge, but keep the mug level. The hand turns ahead of the return arc.
    FQuat CarryRotation(FRotator Held,double D,bool Returning) const {
        FRotator Entry=FRotator::ZeroRotator;
        switch(Item) {
        case Phone:   Entry=FRotator(-7.,Side*61.,Side*17.); break;
        case Book:    Entry=FRotator(-4.,Side*46.,Side*10.); break;
        case Coffee:  Entry=FRotator(0.,Side*55.,0.); break;
        case Parasol: Entry=FRotator(-6.,Side*32.,Side*21.); break;
        case Yoyo:    Entry=FRotator(0.,Side*41.,Side*8.); break;
        default: return Held.Quaternion();
        }
        const double GateTurn=Returning ? Ease(.04,1.33,Intro-D) : 1.-Ease(1.49,2.70,D);
        // Bank through the sweep and level out before the fingers release.
        const double Bank=FMath::Square(FMath::Sin(PI*GateTurn))*(Returning?1.:-1.);
        FQuat Sweep=FQuat::Slerp(Held.Quaternion(),Entry.Quaternion(),GateTurn);
        return FRotator(0,0,Side*Bank*(Item==Coffee?1.6:7.)).Quaternion()*Sweep;
    }
    double Gate=0,Gun=0,Ray=0,Size=0,Use=0,Look=0,Smile=0,Action=0,Flash=0;
    double Turn=0,Line=0;
    const FHand& Hand(int Sign) const { return Sign*Side>0 ? Main : Other; }
    void Pose(double Shoulder,FVector Mouth,double Depth,FVector Socket,double Span,
              bool Seated,const FHandMotion& Motion) {
        if(!Active()) return;
        const double S=Side, D=FMath::Min(Age,End()-Age), U=T();
        const double H=Shoulder;
        Mouth.X-=Depth;
        const bool Return=Age>Intro+Duration;
        const double Shot=Return ? Intro-D : Age;
        auto Pulse=[](double V,double A,double B,double C,double E) {
            return Ease(A,B,V)*(1.-Ease(C,E,V));
        };
        // Eyes lead the turn. Raise the projector from the opposite hip,
        // settle at full extension, fire, then draw the free hand through.
        // On the way back, clear the projector before the carrying hand
        // crosses the opening. Keep the beam steady through the shot.
        Draw=Pulse(Shot,.01,.43,Return?1.22:1.36,Return?1.76:1.96);
        Gun=Pulse(Shot,.16,.39,Return?1.01:1.17,Return?1.34:1.56);
        Ray=Pulse(Shot,.62,.73,.82,1.);
        Gate=Pulse(D,.70,1.12,1.67,2.08);
        Size=Ease(.94,1.29,D);
        Grasp=Ease(1.10,1.40,D);
        Use=Ease(1.43,2.77,D);
        Look=Ease(.0,.29,D);
        Action=Flash=Turn=Line=0;
        Smile=.18;
        Center=FVector(Depth+7,S*28.,H-3.6+6.4*Ease(Intro+Duration,Intro+Duration+.56,Age));
        // Fit the draw to the actual shooting shoulder. The wrist must move
        // far enough across the silhouette for the barrel and forearm to agree.
        const double Phase=FMath::Clamp(FMath::Min((Shot-.115)/.51,
                                ((Return?1.43:1.56)-Shot)/.53),0.,1.);
        ProjectorPose=Motion.Draw(Seated,Phase);
        const double Smooth=Ease(0.,1.,Phase);
        const double Raise=FMath::Lerp(Smooth,FMath::Clamp(ProjectorPose.Slide,0.,1.),.48);
        const double Reach=FMath::Lerp(Smooth,FMath::Clamp(ProjectorPose.Inward,0.,1.),.46);
        const double Kick=Pulse(Shot,.72,.80,.81,1.05);
        Sight=Pulse(Shot,.36,.62,.91,1.22);
        // Shift the depth of the beam target without moving the portal on screen.
        Center.X+=6.2*Sight;
        const double Arm=FMath::Clamp(Span,17.,29.);
        const double Extension=FMath::Min(18.0,S*Socket.Y+Arm*.927+3.65);
        const FVector Holster(Depth+11.,-S*7.,H-(Seated?13.:17.));
        FVector Grip=FMath::Lerp(Holster,FVector(Depth+9.2,S*Extension,H-5.9),Reach);
        Grip.X+=3.35*FMath::Sin(PI*Reach);
        Grip.Y-=S*Kick*.82;
        Grip.Z=FMath::Lerp(Holster.Z,H-(Return?3.15:5.9),Raise)+.54*Kick;
        // Keep the shooter in front of the prop until the barrel clears it.
        Grip.X+=(Return?3.9:1.6)*Pulse(Shot,.08,.34,.45,.66);
        Grip.X+=3.1*Pulse(Shot,.92,1.21,1.42,1.70);
        const FVector Carry=FVector(.38,S*.76,-.67+.57*Raise).GetSafeNormal();
        Barrel=Carry;
        BarrelUp=FVector::VectorPlaneProject(FVector::UpVector,Barrel).GetSafeNormal();
        for(int I=0;I<4;++I) {
            Emitter=Grip+HandleOffset();
            Barrel=FMath::Lerp(Carry,(Center-Emitter).GetSafeNormal(),Sight).GetSafeNormal();
            BarrelUp=FVector::VectorPlaneProject(FVector::UpVector,Barrel).GetSafeNormal();
        }
        Emitter=Grip+HandleOffset();
        FVector Hold(17,S*5,H-6);
        FVector GripOffset(.05,S*1.96,-1.35);
        FVector Aim(.93,-S*.38,.2);
        FVector Across=FVector::UpVector;
        FVector AssistLocal=FVector::ZeroVector,AssistAim(1,S,.5);
        double AssistW=0, Curl=.54,Pointing=0;
        FRotator Rotation=FRotator::ZeroRotator;
        // "Put away" can shorten the current activity at any point.
        const double Relax=Ease(0.,.56,Duration-U);
        const double Bob=.45*FMath::Sin(U*3.15);
        if(Item==Phone) {
            Action=Pulse(U,3.45,4.55,6.38,7.48)*Relax;
            Flash=Pulse(U,5.67,5.75,5.78,5.99)*Relax;
            Smile=.3+.65*Action;
            Hold=FMath::Lerp(FVector(16,S*3.5,H-4+Bob),FVector(11.,S*15.6,H+6.8),Action);
            Hold.Y+=S*.6*FMath::Sin(U*4);
            Rotation=FRotator(-10+21*Action,S*(9+25*Action),S*(6+6*Action+2*Bob));
            AssistW=Pulse(U,.1,.65,3.,3.7);
            double Scroll=FMath::Sin(6.*U);
            AssistLocal=FVector(-1.03,-S*.47,Scroll*1.72);
            AssistAim=FVector(.64,S,.19);
            Pointing=1.;
        } else if(Item==Book) {
            Hold=FVector(16,0,H-7+Bob);
            GripOffset=FVector(-4.93,S*8.45,-2.65);
            Aim=FVector(.94,-S*.22,.28);
            Rotation=FRotator(-10,0,2.*FMath::Sin(1.65*U));
            double Page=FMath::Fmod(U,4.4);
            Turn=Ease(2.45,3.60,Page);
            Action=Pulse(Page,2.05,2.55,3.55,4.22)*Relax;
            AssistW=1.;
            FVector Edge(-4.93,-S*8.45,-2.65);
            // Track the turning leaf from the reader's side. Lift clear of
            // the binding when crossing from the supporting edge.
            double Leaf=FMath::DegreesToRadians(29.+122.*Turn);
            FVector PageTip(-2.65-7.*FMath::Sin(Leaf),-S*7.*FMath::Cos(Leaf),2.65);
            AssistLocal=FMath::Lerp(Edge,PageTip,Action);
            AssistLocal.X-=2.7*FMath::Sin(PI*Action);
            AssistAim=FMath::Lerp(FVector(.94,S*.22,.28),FVector(.57,S,.65),Action);
            Pointing=Action;
            Curl=.48;
        } else if(Item==Coffee) {
            const double Sip=FMath::Fmod(U,3.6);
            Action=Pulse(Sip,.4,1.43,2.16,3.29)*Relax;
            double Tilt=Pulse(Sip,1.35,1.94,2.15,2.67)*Action;
            Rotation=FRotator(28.*Tilt,S*8.*(1.-Action),0.);
            // Rotate around the near lip while drinking, not the cup center.
            const FVector Rim=Rotation.RotateVector(FVector(-3.,0,3.22));
            Hold=FMath::Lerp(FVector(15,S*5,H-7+Bob),Mouth+FVector(.55,0,-.48)-Rim,Action);
            GripOffset=FVector(0,S*5.22,0);
            Aim=FVector(1,-S*.25,.18);
            Curl=.82; Smile=.18+.58*Pulse(Sip,2.3,2.98,3.12,3.55);
        } else if(Item==Parasol) {
            Action=Pulse(U,.12,.94,5.29,6.11)*Relax;
            Turn=U*86+118*Ease(2.,3.5,U);
            Hold=FVector(8,S*(14+1.45*FMath::Sin(2.3*U)),H-7+Bob+Action*6);
            GripOffset=FVector(0,0,0);
            Aim=FVector(1,S*.14,.12); Curl=.85;
            Smile=.56;
        } else if(Item==Yoyo) {
            double Beat=U*PI;
            Action=FMath::Square(FMath::Sin(Beat))*Relax;
            Line=4.25+20.75*Action;
            Turn=7*FMath::Sin(Beat*2)*Action;
            Hold=FVector(11,S*19,H-5+Bob+2.8*FMath::Sin(2*Beat+.5)*Relax);
            GripOffset=FVector::ZeroVector;
            Aim=FVector(.68,S*.55,-.58);
            Across=FVector(.65,-S*.64,.05);
            Curl=.24; Smile=.62;
        }
        Hold.X+=Depth;
        Orientation=CarryRotation(Rotation,D,Return);
        if(Return) {
            // Tuck below the projector, then reach out under the beam as it
            // fades. Stop in the opening before loosening the fingers.
            FVector Low(Depth+8.,S*(Item==Book?12.:17.),H-(Item==Parasol?16.:14.5));
            const double Place=Ease(.99,1.48,Shot);
            Object=FMath::Lerp(FMath::Lerp(Hold,Low,Ease(0.,.46,Shot)),Center,Place);
            Object.X+=.66*FMath::Sin(PI*Place);
            Object.Z+=1.65*FMath::Sin(PI*Place);
        } else {
            Object=FMath::Lerp(Center,Hold,Use);
            // Lift first, draw inward, then let the elbow settle.
            Object.Z+=3.2*FMath::Sin(PI*Ease(1.35,2.64,D));
            Object.X+=2.1*FMath::Sin(PI*Use);
        }
        if(Item==Book) {
            // Follow the moving edge as the cover opens.
            double Angle=FMath::DegreesToRadians(29.+44.*(1.-Use));
            GripOffset.X=-9.8*FMath::Sin(Angle);
            GripOffset.Y=9.8*S*FMath::Cos(Angle);
        }
        if(Item==Parasol) Action*=Use; // Keep the final spin angle as the canopy closes.
        if(Item==Yoyo) { Line=FMath::Lerp(4.25,Line,Use); Turn*=Use; }
        // Pre-shape the palm before closing. Open the fingers before
        // turning the empty hand back out of the portal.
        const double Align=Ease(.91,1.28,D);
        const FVector Palm=FMath::Lerp(FVector(.34,S,.12),Orientation.RotateVector(Aim),Align).GetSafeNormal();
        Main=FHand{};
        Main.Contact=Object+Orientation.RotateVector(GripOffset)*Size;
        Main.Aim=Palm;
        Main.Across=FMath::Lerp(FVector::UpVector,Orientation.RotateVector(Across),Align).GetSafeNormal();
        Main.Weight=Ease(.71,1.21,D);
        Main.Curl=Curl*Grasp;
        if(Item==Yoyo) Main.Pointing=Use*.88;
        Help=AssistW*Ease(2.03,2.77,D)*(1.-Ease(Duration-.57,Duration,U));
        // Draw and Help are disjoint, including during the return shot.
        Other=FHand{};
        if(Help>0) {
            Other.Contact=Object+Orientation.RotateVector(AssistLocal)*Size;
            Other.Aim=Orientation.RotateVector(AssistAim.GetSafeNormal());
            Other.Across=Orientation.RotateVector(FVector::UpVector);
            Other.Weight=Help;
            Other.Curl=.49;
            Other.Pointing=Pointing;
        } else {
            Other.Contact=Grip;
            Other.Aim=Barrel;
            Other.Across=BarrelUp;
            Other.Weight=Draw;
            Other.Curl=.84*Pulse(Shot,.12,.36,Return?1.06:1.27,Return?1.41:1.64);
            Other.Trigger=Gun;
        }
        Focus=Return?FMath::Lerp(Object,Center,Ease(0.,.4,Shot)):Object;
        if(Item==Book) Focus.Y+=Use*6.*S*FMath::Sin(U*2.);
        if(Item==Yoyo) Focus.Z-=Line*Use;
        if(Item==Parasol) Focus.Z+=Action*33.;
    }
};
