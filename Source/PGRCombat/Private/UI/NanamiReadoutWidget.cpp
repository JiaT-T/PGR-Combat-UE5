#include "UI/NanamiAbilityWidget.h"
#include "Training/NanamiDefenseComponent.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Rendering/DrawElements.h"
#include "UObject/ConstructorHelpers.h"

namespace NanamiRollUI
{
    static TAutoConsoleVariable<int32> CVarShowDamageAndCombo(
        TEXT("pgr.ShowDamageAndCombo"), 0,
        TEXT("Display incoming and outgoing damage numbers and the combo counter (0 off, 1 on)."));

    enum EImage { Thunder = 10, Fire, Combo, Total };

    struct FSample { float Digits, Icon, X; };
    static constexpr FSample Grid[] = {
#include "NanamiRollSamples.inl"
    };

    static FSample Sample(float Age)
    {
        const float Frame = FMath::Clamp(Age * 60.f, 0.f, float(UE_ARRAY_COUNT(Grid) - 1));
        const int32 I = FMath::FloorToInt(Frame);
        const auto& A = Grid[I];
        const auto& B = Grid[FMath::CeilToInt(Frame)];
        return {FMath::Lerp(A.Digits, B.Digits, Frame - I), FMath::Lerp(A.Icon, B.Icon, Frame - I), FMath::Lerp(A.X, B.X, Frame - I)};
    }
}

void UNanamiAbilityWidget::LoadFeedbackAssets()
{
    // Both the classic TxtCombo and GirdTemplate reference SpriteTextAsset (-2935698836105065025).
    // Reuse the exact same atlas entries already present in HpTopNormalTemplate.
    static constexpr const TCHAR* Names[] = {
        TEXT("Feedback/T_Roll0"), TEXT("Feedback/T_Roll1"), TEXT("Enemy/T_HpCount2"),
        TEXT("Enemy/T_HpCount3"), TEXT("Enemy/T_HpCount4"), TEXT("Enemy/T_HpCount5"),
        TEXT("Feedback/T_Roll6"), TEXT("Feedback/T_Roll7"), TEXT("Feedback/T_Roll8"), TEXT("Feedback/T_Roll9"),
        TEXT("Feedback/T_UiFightThunderTemplate"), TEXT("Feedback/T_UiFightFireTemplate"), TEXT("Feedback/T_Combo")
    };
    static_assert(UE_ARRAY_COUNT(Names) == NanamiRollUI::Total);
    for (const TCHAR* Name : Names)
    {
        const FString Path = FString(TEXT("/Game/Characters/Nanami/Startrail/UI/")) + Name;
        if (!FPackageName::DoesPackageExist(Path)) return;
        ConstructorHelpers::FObjectFinder<UTexture2D> Texture(*Path);
        if (!Texture.Succeeded()) return;
        FeedbackTextures.Add(Texture.Object);
    }
}

int32 UNanamiAbilityWidget::PaintReadout(const FGeometry& Geometry, FSlateWindowElementList& Elements,
    int32 Layer, const FWidgetStyle& Style) const
{
    using namespace NanamiRollUI;
    using namespace NanamiStrike;
    if (!CVarShowDamageAndCombo.GetValueOnGameThread()) return Layer;

    const auto* PC = GetOwningPlayer();
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn || FeedbackTextures.Num() != Total) return Layer;
    const auto* Defense = Pawn->FindComponentByClass<UNanamiDefenseComponent>();
    if (!Defense) return Layer;
    const auto& State = Defense->Readout();
    const double Now = GetWorld()->GetTimeSeconds();
    const int32 Chain = Defense->IsDefeated() ? 0 : State.Combo(Now);
    if (!Chain && State.Numbers().IsEmpty()) return Layer;

    int32 W = 0, H = 0;
    PC->GetViewportSize(W, H);
    const FVector2D Extent(Geometry.GetLocalSize());
    const double Unit = FMath::Min(Extent.X / 1920., Extent.Y / 1080.);
    if (W <= 0 || H <= 0 || Unit <= 0.) return Layer;

    // Only native atlas sprites. No text shaping, font fallback or extra pointer surfaces.
    auto Image = [&](int32 Index, FVector2D At, FVector2D Size, FLinearColor Color)
    {
        FSlateBrush Brush;
        Brush.SetResourceObject(FeedbackTextures[Index]);
        FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(FVector2f(Size),
            FSlateLayoutTransform(FVector2f(At - Size * .5))), &Brush, ESlateDrawEffect::NoPixelSnapping,
            Color * Style.GetColorAndOpacityTint());
    };
    auto Digits = [&](int32 Number, FVector2D Pivot, double Scale, double Step, FLinearColor Color)
    {
        int32 Tail[10];
        int32 N = 0;
        do { Tail[N++] = Number % 10; Number /= 10; } while (Number);
        for (int32 I = N - 1; I >= 0; --I)
        {
            Image(Tail[I], Pivot + FVector2D(38. * Scale, 0.), FVector2D(76., 108.) * Scale, Color);
            Pivot.X += Step * Scale;
        }
    };

    // A launched target can project behind the top health segments on camera return.
    // Reserve the painted header and its active status row in the same local space as
    // the sprites. The original player row is left anchored and is independent.
    double HeaderLeft = Extent.X, HeaderRight = 0., HeaderBottom = 0.;
    auto Reserve = [&](const UWidget* Part)
    {
        if (!Part || !Part->IsVisible()) return;
        const auto* Placement = Cast<UCanvasPanelSlot>(Part->Slot);
        if (!Placement || Placement->GetAnchors().Minimum.X != .5f) return;
        const auto Bounds = Part->GetPaintSpaceGeometry().GetRenderBoundingRect();
        const FVector2D A(Geometry.AbsoluteToLocal(FVector2D(Bounds.Left, Bounds.Top)));
        const FVector2D B(Geometry.AbsoluteToLocal(FVector2D(Bounds.Right, Bounds.Bottom)));
        if (B.X <= A.X || B.Y <= A.Y) return;
        HeaderLeft = FMath::Min(HeaderLeft, A.X);
        HeaderRight = FMath::Max(HeaderRight, B.X);
        HeaderBottom = FMath::Max(HeaderBottom, B.Y);
    };
    if (!State.Numbers().IsEmpty() && DisplayedEnemy.IsValid())
    {
        for (const auto& Part : EnemyImages) Reserve(Part.Get());
        for (const auto& Part : StatusImages) Reserve(Part.Get());
        Reserve(HeatName.Get());
    }

    FRollLayout Layout;
    if (HeaderLeft < HeaderRight)
        Layout.Occupied.Add({HeaderLeft / Unit, 0., HeaderRight / Unit, HeaderBottom / Unit});
    // Classic PanelFightCombo (663,631) -> FightCombo (-16,-24) -> TxtCombo (65,19).
    // Keep its entire shake range and the 100-wide label free, even as digits animate.
    const double Height = Extent.Y / Unit;
    constexpr double ComboX = 712.;
    const double ComboY = Height - 626.;
    double ComboWidth = 0.;
    for (int32 N = Chain; N > 0; N /= 10) ComboWidth += 76.;
    if (Chain > 0)
        Layout.Occupied.Add({ComboX - ComboWidth - FReadout::ShakeRange, ComboY - 54.,
            ComboX + 100. + FReadout::ShakeRange, ComboY + 54.});

    for (const FRoll& Roll : State.Numbers())
    {
        const float Age = float(Now - Roll.Start);
        if (Age < 0.f || Age >= Roll.Lifetime()) continue;
        FVector2D Screen;
        if (!PC->ProjectWorldLocationToScreen(Roll.Origin, Screen, true)) continue;
        FVector2D Point(Screen.X * Extent.X / W, Screen.Y * Extent.Y / H);
        if (Point.X < 0 || Point.Y < 0 || Point.X >= Extent.X || Point.Y >= Extent.Y) continue;
        // FightRollChar Normal/Electric/Fire/BurnDamage and NormalMyself. Distances
        // use screen coordinates, sprites keep the source clip's 72-unit advance.
        const bool bSelf = Roll.IsIncoming();
        const float T = FMath::DegreesToRadians(Roll.Direction);
        const float Speed = bSelf ? -150.f : 120.f;
        const float Start = bSelf ? .5f : .1f;
        const float Stay = bSelf ? .15f : .4f;
        const float Travel = Age - FMath::Clamp(Age - Start, 0.f, Stay);
        Point += (FVector2D(Roll.Offset) + FVector2D(FMath::Cos(T), FMath::Sin(T)) * (Speed * Travel)) * Unit;
        const float Alpha = FMath::Lerp(bSelf ? .5f : .2f, bSelf ? .8f : .6f, FMath::Min(Age / .1f, 1.f))
            * FMath::Min(float(Roll.Lifetime() - Age) / .1f, 1.f);
        const auto Key = Sample(Age);
        const double Scale = Unit * .4;
        int32 Columns = 1;
        for (int32 Value = Roll.Amount; Value >= 10; Value /= 10) ++Columns;
        const double Width = (Columns * 72. + 4.) * Scale * Key.Digits;
        if (Roll.Offset.X < 0) Point.X -= Width;
        if (Point.X + Width > Extent.X) Point.X -= Width + 90. * Unit;
        Point.X = FMath::Max(Point.X, 40. * Unit);
        Point.Y = Layout.Place(Point.X / Unit - 40., (Point.X + Width) / Unit, Point.Y / Unit, Height) * Unit;
        ++Layer;
        if (Roll.Kind == ERoll::Electric || Roll.Kind == ERoll::Fire || Roll.Kind == ERoll::BurnDamage)
        {
            Image(Roll.Kind == ERoll::Electric ? Thunder : Fire, Point + FVector2D(Key.X, -1.) * Scale,
                FVector2D(71.9, 71.9) * (Key.Icon * Scale), FLinearColor(1.f, 1.f, 1.f, Alpha * .5f));
        }
        FLinearColor Color = FLinearColor::White;
        if (bSelf) Color = FLinearColor::FromSRGBColor(FColor(255, 74, 100));
        else if (Roll.Kind == ERoll::BurnDamage) Color = FLinearColor::FromSRGBColor(FColor(255, 170, 78));
        Color.A = Alpha;
        Digits(Roll.Amount, Point, Scale * Key.Digits, 72., Color);
    }
    if (Chain > 0)
    {
        ++Layer;
        const double Age = State.SinceStrike(Now);
        const double Shake = Age < FReadout::ShakeDuration ?
            FReadout::ShakeRange * (1. - Age / FReadout::ShakeDuration) * FMath::Sin(Age * 20. * UE_PI) : 0.;
        const FVector2D Left = FVector2D(ComboX - ComboWidth + Shake, ComboY) * Unit;
        Digits(Chain, Left, Unit, 76., FLinearColor::White);
        // TxtCombo has zero width and right alignment. Its child starts at the fixed right edge.
        Image(Combo, Left + FVector2D(ComboWidth + 50., 40.) * Unit, FVector2D(100., 28.) * Unit, FLinearColor::White);
    }
    return Layer;
}
