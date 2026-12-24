#pragma once
#include "DesktopMotionBank.h"

// The library contains lead-ins, loops and exits exported as separate takes.
// Reconstruct a complete action for a single menu request. All durations here
// are source seconds. The caller applies tempo once to the entire phrase.
struct FDesktopPhrase {
    using FBank=FDesktopMotionBank;
    struct FPart {
        const FBank::FTake* Take=nullptr;
        double Offset=0, Start=0, End=0;
        FQuat Facing=FQuat::Identity;
    };
    TArray<FPart,TInlineAllocator<6>> Parts;
    double Duration=0;
    bool Roll=false;
    FQuat View=FQuat::Identity;
    static FQuat Heading(FQuat Q) {
        // Project the delta onto the vertical axis. This also works upside
        // down, where subtracting two Euler yaws gives the wrong spin.
        return FQuat(0.,0.,Q.Z,Q.W).GetNormalized();
    }
    void Build(const FBank& Bank,int Id) {
        Parts.Reset(); Duration=0; View=FQuat::Identity;
        const auto& Take=Bank.Takes[Id];
        const auto& N=Take.Title;
        Roll=N.Contains(TEXT("React Death")) || N==TEXT("Falling To Roll");
        auto Add=[&](int I,double Offset=0.,double Gap=0.) {
            if(!Bank.Takes.IsValidIndex(I)) return;
            const auto& C=Bank.Takes[I];
            FPart P{&C,Offset,Duration+Gap,Duration+Gap+C.Seconds*(1.-Offset)};
            if(Parts.Num()) {
                const auto& Last=Parts.Last();
                const auto Hip=Last.Facing*Last.Take->Key(Last.Take->Frames-1,0);
                const int Frame=FMath::RoundToInt(Offset*(C.Frames-1));
                P.Facing=Heading(Hip*C.Key(Frame,0).Inverse());
                // Loop poses usually meet within a degree. When a step starts
                // mid-stride, give the supporting leg time to change stance.
                double Arc=0.;
                for(int K:{0,1,2,3,7,8,10,11,30,31,33,34}) {
                    auto A=Last.Facing*Last.Take->Key(Last.Take->Frames-1,K);
                    auto B=P.Facing*C.Key(Frame,K);
                    Arc=FMath::Max(Arc,A.AngularDistance(B));
                }
                if(Gap==0 && Arc>.14) {
                    double Blend=FMath::Clamp(Arc/3.5,.10,.32);
                    P.Start+=Blend;
                    P.End+=Blend;
                }
            }
            Parts.Add(P);
            Duration=P.End;
        };
        auto Link=[&](const TCHAR* Title){Add(Bank.Find(*Take.Group,Title));};
        if(Take.In(TEXT("Breakdance"))) {
            if(N.StartsWith(TEXT("Breakdance 1990"))) {
                Link(TEXT("Breakdance 1990 (3)"));
                int Spins=N.EndsWith(TEXT("(2)"))?2:N.EndsWith(TEXT("(3)"))?0:1;
                for(int J=0;J<Spins;J++) Link(TEXT("Breakdance 1990 (2)"));
                Link(TEXT("Breakdance 1990"));
            } else if(N.StartsWith(TEXT("Flair"))) {
                Link(TEXT("Flair (3)"));
                int Spins=N.EndsWith(TEXT("(2)"))?2:N.EndsWith(TEXT("(3)"))?0:1;
                for(int J=0;J<Spins;J++) Link(TEXT("Flair (2)"));
                Link(TEXT("Flair"));
            } else if(N.StartsWith(TEXT("Breakdance Footwork")) || N==TEXT("Crossleg Freeze")) {
                Link(TEXT("Breakdance Uprock To Ground"));
                if(N==TEXT("Crossleg Freeze")) Link(TEXT("Breakdance Footwork To Freeze"));
                Add(Id);
                if(N.EndsWith(TEXT("To Freeze"))) Link(TEXT("Crossleg Freeze"));
                else if(!N.Contains(TEXT("To Idle")) && N!=TEXT("Crossleg Freeze")) Link(TEXT("Breakdance Footwork To Idle"));
            } else if(N.Contains(TEXT("Uprock To Ground"))) {
                Add(Id);
                Link(TEXT("Breakdance Footwork To Idle"));
            }
        } else if(Take.In(TEXT("Magic movement"))) {
            if(N.StartsWith(TEXT("Crouch")) || N==TEXT("Standing Idle To Crouch")) {
                if(!N.StartsWith(TEXT("Standing"))) Link(TEXT("Standing Idle To Crouch"));
                Add(Id);
                if(!N.Contains(TEXT("To Standing"))) Link(TEXT("Crouch To Standing Idle"));
            } else if(N.Contains(TEXT("React Death"))) {
                Add(Id);
                // Roll from prone, or tuck directly from supine, then let
                // the captured knees and feet carry the return to standing.
                bool Prone=N.EndsWith(TEXT("Forward")) || N.EndsWith(TEXT("Right"));
                Add(Bank.Find(TEXT("Traversal"),TEXT("Falling To Roll")),Prone?.20:.46,.85);
            }
        } else if(Take.In(TEXT("Projector")) && N.Contains(TEXT("Kneel"))) {
            if(!N.Contains(TEXT("Stand To"))) Link(TEXT("Pistol Stand To Kneel"));
            Add(Id);
            if(!N.Contains(TEXT("To Stand"))) Link(TEXT("Pistol Kneel To Stand"));
        }
        if(Parts.IsEmpty()) Add(Id);
        if(!Take.Whole()) return;
        // Stage a turn around centre instead of unwinding a 150 degree hip
        // rotation in the last few frames. Carry the same view across cuts.
        auto& Last=Parts.Last();
        const FQuat A=Heading(Parts[0].Take->Key(0,0));
        const FQuat B=Heading(Last.Facing*Last.Take->Key(Last.Take->Frames-1,0));
        View=FQuat::Slerp(A,B,.5).Inverse();
        if(N.Contains(TEXT("Strafe")) || N.Contains(TEXT("Sneak")) || N.Contains(TEXT("Cover")) ||
           N.StartsWith(TEXT("Ladder")) || ((N.Contains(TEXT("Left")) || N.Contains(TEXT("Right"))) && !N.Contains(TEXT("Turn")))) View=FQuat::Identity;
        if(N.Contains(TEXT("React Death"))) {
            // A character lying flat can extend past the capture on either
            // side. Angle the entire action slightly into depth instead of
            // scaling the avatar or shifting it at impact.
            FVector Axis=(View*Take.Key(Take.Frames-1,0)).RotateVector(FVector::UpVector);
            if(Axis.Normalize() && FMath::Abs(Axis.X)>.75) {
                double Turn=FMath::RadiansToDegrees(FMath::Acos(.36))-FMath::RadiansToDegrees(FMath::Acos(FMath::Abs(Axis.X)));
                View=FRotator(0,Axis.X*Axis.Y<0?-Turn:Turn,0).Quaternion()*View;
            }
        } else if(N.Contains(TEXT("Forward")) || N==TEXT("Walking") || N==TEXT("Running") || N==TEXT("Text while walking"))
            View=FRotator(0,32,0).Quaternion()*View;
    }
    double Sample(double Seconds,FQuat* Out) const {
        int Index=0;
        while(Index+1<Parts.Num() && Seconds>=Parts[Index+1].Start) ++Index;
        const auto& P=Parts[Index];
        const double Phase=P.Offset+(Seconds-P.Start)/P.Take->Seconds;
        const double H=P.Take->Sample(Phase,Out);
        const FQuat R=View*P.Facing;
        for(int J=0;J<FBank::Count;J++) Out[J]=R*Out[J];
        if(Index+1<Parts.Num() && Seconds>P.End) {
            const auto& Next=Parts[Index+1];
            FQuat Goal[FBank::Count];
            Next.Take->Sample(Next.Offset,Goal);
            double W=FMath::SmoothStep(P.End,Next.Start,Seconds);
            // Blend local deltas down the hierarchy to avoid twisting the
            // elbow opposite the shoulder while rolling onto the side.
            FQuat Blend[FBank::Count];
            for(int J=0;J<FBank::Count;J++) {
                int K=J<6?0:(J-6)%23;
                int Parent=J<6?J-1:K==0?3:K==4?0:(K>=8 && (K-8)%3==0)?J-K+3:J-1;
                Blend[J]=Parent<0?FQuat::Slerp(Out[J],View*Next.Facing*Goal[J],W):
                    Blend[Parent]*FQuat::Slerp(Out[Parent].Inverse()*Out[J],Goal[Parent].Inverse()*Goal[J],W);
            }
            for(int J=0;J<FBank::Count;J++) Out[J]=Blend[J].GetNormalized();
        }
        return H;
    }
};
