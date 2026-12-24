#pragma once
#include "CoreMinimal.h"

class UPoseableMeshComponent;

// Each instance owns simulation state. No global clock or shared pose data.
struct FAvatarLife {
    enum EType { Hair, Ear, Tail, Accessory };
    struct FJoint {
        int Bone, End, Depth;
        EType Type;
        double Stiffness, Drag, Radius, Side;
        bool GroundOnly=false;
        FVector Tip=FVector::ZeroVector, Velocity=FVector::ZeroVector;
    };
    struct FCollider { int Bone; FVector Offset; double Radius; };
    struct FHelper {
        int Bone, Source;
        bool Aim, Roll;
        FVector Axis;
        double Weight;
    };
    TArray<FHelper> Helpers;
    TArray<FJoint> Joints;
    TArray<FCollider> Colliders;
    TArray<int> ByBone;
    TArray<FTransform> Global;
    TArray<int> Expressions;
    TArray<float> Weights;
    TArray<FVector> SphereCenters;
    double Clock=0, BlinkAt=1.7, FlickAt=1.3, SwishAt=-10;
    double Peak[4]={};
    int ExpectedToon=0, ExpectedOutline=0;
    int ToonCount=0, OutlineCount=0;
    int Head=-1, Neck=-1, EyeL=-1, EyeR=-1;
    double PlaySmile=0;
    double SupportPlane=-DBL_MAX, TailClearance=0;
    int TalkMood=-1, Vowel=0;
    float Mouth=0;
    bool Looking=false;
    bool Enabled=false, Reset=true, Sparse=false;
    FRandomStream Random{463};
    static const TCHAR* Label(int Index);
    void Init(UPoseableMeshComponent* Mesh);
    void Apply(UPoseableMeshComponent* Mesh, double Dt, int Mood, int Motion, bool Physics, bool Idle);
    void Face(UPoseableMeshComponent* Mesh, double Dt, int Mood, int Motion);
};
