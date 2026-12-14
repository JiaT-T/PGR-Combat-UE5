#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

// State belongs to one Atk04Xuli or Atk42Fuzi playback. Each branch is emitted into world space.
struct FNanamiWeaponThunder
{
    enum class ESource : uint8 { Sword04, Axe42 };

    FNanamiWeaponThunder(UProceduralMeshComponent& InMesh, ESource InSource);
    void Tick(const FTransform& Weapon, const FVector& Eye, double Age, float DeltaSeconds);
    void Destroy();

private:
    struct FPoint
    {
        FVector Position;
        int32 Parent;
        float Distance;
        int32 Tile;
        float Ratio = 0.f;
        float HalfWidth = 0.f;
    };

    struct FEmitter
    {
        enum class EState : uint8 { Idle, FadeIn, Lit, FadeOut };
        EState State = EState::Idle;
        float Elapsed = 0.f;
        float FadeStart = 0.f;
        float Interval = 0.f;
        TArray<FPoint> Points;

        void Rebuild(FRandomStream& Random, const FVector& Head, const FVector& Tail);
        void Advance(FRandomStream& Random, const FVector& Head, const FVector& Tail,
            bool bEmit, bool bBlue, float DeltaSeconds);
    };

    ESource Source;
    FRandomStream Stream;
    FEmitter Emitters[8];
    TWeakObjectPtr<UProceduralMeshComponent> Mesh;
    TArray<FVector> Vertices;
    TArray<FVector2D> UV, Gradient;
    TArray<int32> Triangles;
};
