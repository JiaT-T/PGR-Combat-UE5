#include "Combat/NanamiReadout.h"

double NanamiStrike::FRollLayout::Place(double Left, double Right, double Y, double Height)
{
    // 108 px high sprite, 0.4 display scale, max timeline scale 1.2.
    constexpr double Half = 26., Pad = 6., Margin = Half + Pad;
    const double Start = FMath::Clamp(Y, Margin, Height - Margin);
    double Above = Start, Below = Start;
    // Walk past contiguous blockers in each direction, including a prior
    // number pushed down from the header. A pass always clears at least one.
    for (int32 Pass = 0; Pass < Occupied.Num(); ++Pass)
    {
        const double OldAbove = Above, OldBelow = Below;
        for (const FBounds& Box : Occupied)
        {
            if (Right <= Box.Left || Left >= Box.Right) continue;
            const double A = Box.Top - Margin, B = Box.Bottom + Margin;
            if (Above > A && Above < B) Above = A;
            if (Below > A && Below < B) Below = B;
        }
        if (Above == OldAbove && Below == OldBelow) break;
    }
    const double Resolved = Above >= Margin ? Above : (Below <= Height - Margin ? Below : Start);
    Occupied.Add({Left, Resolved - Half, Right, Resolved + Half});
    return Resolved;
}

void NanamiStrike::FReadout::Expire(double Now)
{
    Active.RemoveAll([Now](const FRoll& Roll) { return Now - Roll.Start >= Roll.Lifetime(); });
}

void NanamiStrike::FReadout::Clear(bool bIncludePlayer)
{
    if (bIncludePlayer) Active.Reset();
    else Active.RemoveAll([](const FRoll& Roll) { return !Roll.IsIncoming(); });
    Count = 0;
    LastStrike = -ComboDuration;
    Scatter.Reset();
}

void NanamiStrike::FReadout::Add(double Now, ERoll Kind, int32 Damage, const FVector& Origin, bool bStrike, bool bShow)
{
    if (Damage <= 0) return;
    if (bStrike)
    {
        Count = Combo(Now) + 1;
        LastStrike = Now;
    }
    if (!bShow) return;
    // FightRollChar.tab, UiTemplate GirdTemplate. Fixed-point units / 10000.
    const bool bSelf = Kind == ERoll::NormalMyself;
    const FVector2f Base = bSelf ? FVector2f(-30.f, 20.f) : FVector2f(20.f, -65.f);
    const FVector2f Range = bSelf ? FVector2f(40.f, 20.f) : FVector2f(50.f, 55.f);
    FVector2f Offset = Base + Range * FVector2f(Scatter.FRandRange(-1.f, 1.f), Scatter.FRandRange(-1.f, 1.f));
    // Reserve the peak bounds of the 0.35 s clip once, so a newer row does
    // not jump when a previous contact expires. Opposite sides share a row.
    int32 Right = 0, Left = 0;
    for (const FRoll& Other : Active)
        if (Other.IsIncoming() == bSelf && Now - Other.Start < Other.Lifetime())
            (Other.Offset.X > 0 ? Right : Left)++;
    const bool bLeft = bSelf || Right > Left;
    Offset.X = (bLeft ? -1.f : 1.f) * (36.f + FMath::Abs(Offset.X));
    for (int32 Pass = 0; Pass < Active.Num(); ++Pass)
    {
        const float OriginalY = Offset.Y;
        for (const FRoll& Other : Active)
            if (Other.IsIncoming() == bSelf && Other.Offset.X * Offset.X > 0.f &&
                Now - Other.Start < Other.Lifetime() && FMath::Abs(Offset.Y - Other.Offset.Y) < 58.f)
                Offset.Y = Other.Offset.Y - 58.f;
        if (OriginalY == Offset.Y) break;
    }
    const float Angle = bSelf ? Scatter.FRandRange(35.f, 40.f) : Scatter.FRandRange(-25.f, -20.f);
    Active.Add(FRoll{Origin, Offset, Now, Damage, Kind, Angle});
}
