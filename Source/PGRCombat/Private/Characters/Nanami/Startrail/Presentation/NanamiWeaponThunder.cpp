#include "NanamiWeaponThunder.h"
#include "ProceduralMeshComponent.h"

namespace
{
    // Atk04Xuli and Atk42Fuzi share LeiShader{02,03,04,05,07,Blue01,Blue02,Blue03}.
    // Active Head offsets in metres, including the prefab scale, mapped from Unity (z,x,y).
    // Offsets are relative to each Tail. Both prefabs disable 01 and 06.
    const FVector Heads[] = {
        {4.775001, -5.425002, 6.075003}, {-2.275, -5.325002, -5.025002},
        {-4.925001, 4.050002, -5.450002}, {1.5, 7.200003, 2.250001},
        {-5.175, -0.1500001, 7.750003}, {3.625, -1.450001, 10.75},
        {1.325, -4.225002, -5.250002}, {-6.380001, -0.7300003, 1.365}
    };

    // Both original curves use unweighted Hermite keys with clamped end values.
    float WidthOverLength(float X)
    {
        constexpr float A = 0.00560905365f, B = 0.498054922f, C = 1.009894609f;
        constexpr float Peak = 0.444099486f, Slope = 0.020868311f;
        if (X <= A || X >= C) return 0.f;
        if (X < B)
        {
            return FMath::CubicInterp(0.f, 0.992691338f * (B - A), Peak, Slope * (B - A), (X - A) / (B - A));
        }
        return FMath::CubicInterp(Peak, Slope * (C - B), 0.f, -1.00124812f * (C - B), (X - B) / (C - B));
    }

    float WidthOverFading(float X)
    {
        return FMath::CubicInterp(0.f, 2.22956657f, 1.f, 0.f, FMath::Clamp(X, 0.f, 1.f));
    }
}

FNanamiWeaponThunder::FNanamiWeaponThunder(UProceduralMeshComponent& InMesh, ESource InSource)
    : Source(InSource), Mesh(&InMesh)
{
    Stream.GenerateNewSeed();
}

void FNanamiWeaponThunder::FEmitter::Rebuild(FRandomStream& Random, const FVector& Head, const FVector& Tail)
{
    Points.Reset();
    Points.Add({Head, INDEX_NONE, 0.f, 0});
    auto Grow = [&](int32 Parent, const FVector& Target)
    {
        const int32 Start = Points.Num();
        for (int32 Depth = 0; ; ++Depth)
        {
            const FVector Remaining = Target - Points[Parent].Position;
            // RandomSphereOffset is stored in descending order. Sample the sphere by volume.
            const float Offset = Random.FRandRange(1.f, 0.1f);
            const FVector Inside = Random.VRand() * FMath::Pow(Random.FRand(), 1.f / 3.f);
            const FVector Step = Remaining.GetSafeNormal() * Offset + Inside * Random.FRandRange(0.1f, 0.7f);
            const bool bLast = Depth >= 100 || Step.SizeSquared() > Remaining.SizeSquared();
            const FVector Next = bLast ? Target : Points[Parent].Position + Step;
            const float Distance = Points[Parent].Distance + float(FVector::Distance(Next, Points[Parent].Position));
            Parent = Points.Add({Next, Parent, Distance, Random.RandHelper(2)});
            if (bLast) break;
        }
        // A branch inherits the distance already travelled along its parent.
        const float Total = Points.Last().Distance;
        for (int32 I = Start; I < Points.Num(); ++I)
        {
            Points[I].Ratio = Total > 0.f ? Points[I].Distance / Total : 0.f;
        }
    };
    Grow(0, Tail);

    // SubPathCount is the integer range [1,2). Its next level truncates to zero
    // because SubPathCountDecrement never reaches one. Exclude the terminal point.
    const int32 Split = Random.RandRange(1, FMath::Max(1, Points.Num() - 2));
    const FVector Start = Points[Split].Position;
    const FVector ToTail = (Tail - Start) * 0.45;
    const float Directional = Random.FRandRange(0.1f, 0.5f);
    Grow(Split, Start + ToTail * Directional + Random.VRand() * ((1.f - Directional) * ToTail.Size()));
}

void FNanamiWeaponThunder::FEmitter::Advance(FRandomStream& Random, const FVector& Head,
    const FVector& Tail, bool bEmit, bool bBlue, float DeltaSeconds)
{
    const float FadeIn = bBlue ? 0.03f : 0.04f;
    const float FadeOut = bBlue ? 0.03f : 0.02f;
    auto Begin = [&]()
    {
        Interval = Random.FRandRange(0.f, 0.04f);
        Elapsed = 0.f;
        State = EState::FadeIn;
    };
    auto End = [&]()
    {
        FadeStart = Elapsed;
        State = EState::FadeOut;
    };

    // The native emitter first arms its timer. New geometry is sampled only
    // when the previous pulse finishes, including the initial empty cycle.
    if (bEmit && State == EState::Idle && Points.IsEmpty()) Begin();
    if (!bEmit && State == EState::Lit) End();
    if (State == EState::FadeIn && Elapsed >= FadeIn)
    {
        if (bEmit) State = EState::Lit;
        else End();
    }
    else if (State == EState::FadeOut && Elapsed - FadeStart >= FadeOut)
    {
        State = EState::Idle;
    }
    if (State != EState::Idle) Elapsed += DeltaSeconds;
    if (bEmit && Elapsed >= Interval)
    {
        if (State == EState::Lit) End();
        else if (State == EState::Idle)
        {
            Rebuild(Random, Head, Tail);
            Begin();
        }
    }
    if (State != EState::FadeIn && State != EState::FadeOut) return;

    constexpr float FadeLength = 0.1f;
    constexpr float Travel = 1.f / (1.f + 2.f * FadeLength) + FadeLength;
    const bool bIn = State == EState::FadeIn;
    const float T = bIn ? Elapsed / (FadeIn + 0.0001f) : (Elapsed - FadeStart) / (FadeOut + 0.0001f);
    for (FPoint& Point : Points)
    {
        const float X = (Point.Ratio * Travel - T) / (FadeLength + 0.0001f);
        Point.HalfWidth = 0.5f * WidthOverLength(Point.Ratio) * WidthOverFading(bIn ? 1.f - X : X);
    }
}

void FNanamiWeaponThunder::Tick(const FTransform& Weapon, const FVector& Eye, double Age, float DeltaSeconds)
{
    UProceduralMeshComponent* Part = Mesh.Get();
    if (!Part) return;

    // Both original clips key Emit on at f1 (30 Hz). Atk42Xuli keys it off at
    // f35 and its LeiShader transforms are at local Z -1.088 m in WeaponCase3.
    const bool bAxe = Source == ESource::Axe42;
    const int32 Frame = FMath::FloorToInt(Age * 30.0 + 1.e-5);
    const bool bEmit = Frame >= 1 && Frame < (bAxe ? 35 : 12);
    const FVector Tail = Weapon.TransformPosition(FVector(bAxe ? -108.8 : 0.0, 0, 0)) * 0.01;
    const FVector Origin = Part->GetComponentLocation();
    Vertices.Reset();
    Triangles.Reset();
    UV.Reset();
    Gradient.Reset();
    static_assert(UE_ARRAY_COUNT(Emitters) == UE_ARRAY_COUNT(Heads));
    for (int32 I = 0; I < UE_ARRAY_COUNT(Heads); ++I)
    {
        FEmitter& Arc = Emitters[I];
        const bool bBlue = I >= 5;
        Arc.Advance(Stream, Tail + Weapon.TransformVector(Heads[I]), Tail, bEmit, bBlue, DeltaSeconds);
        if (Arc.State == FEmitter::EState::Idle) continue;

        // The gradient is constant along each arc. The original fade-out gradient is black.
        const FVector2D ColorKey(bBlue ? 1.0 : 0.0, Arc.State == FEmitter::EState::FadeOut ? 0.0 : 1.0);
        auto Pair = [&](int32 PointIndex, float U, float V)
        {
            const FPoint& Point = Arc.Points[PointIndex];
            const FVector ToParent = Arc.Points[Point.Parent].Position - Point.Position;
            const FVector Side = FVector::CrossProduct(Eye * 0.01 - Point.Position, ToParent).GetSafeNormal();
            const FVector Center = Point.Position * 100.0 - Origin;
            const FVector Offset = Side * (100.0 * Point.HalfWidth);
            Vertices.Add(Center + Offset);
            Vertices.Add(Center - Offset);
            UV.Emplace(U, V);
            UV.Emplace(U + 0.5f, V);
            Gradient.Add(ColorKey);
            Gradient.Add(ColorKey);
        };

        // Head is the direction reference. Only generated nodes enter the mesh list.
        for (int32 N = 1; N < Arc.Points.Num(); ++N)
        {
            const FPoint& P = Arc.Points[N];
            if (P.Parent == 0) continue;
            const int32 Base = Vertices.Num();
            Pair(P.Parent, P.Tile * 0.5f, 0.f);
            Pair(N, P.Tile * 0.5f, 1.f);
            Triangles.Append({Base, Base + 1, Base + 3, Base, Base + 3, Base + 2});
        }
    }

    Part->SetVisibility(!Triangles.IsEmpty());
    if (!Triangles.IsEmpty())
    {
        Part->CreateMeshSection_LinearColor(0, Vertices, Triangles, {}, UV, Gradient, {}, {}, {}, {}, false, false);
    }
}

void FNanamiWeaponThunder::Destroy()
{
    if (Mesh.IsValid()) Mesh->DestroyComponent();
}
