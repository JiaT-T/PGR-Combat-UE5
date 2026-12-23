#include "UI/TrainingHUD.h"
#include "Combat/CombatComponent.h"
#include "Training/NanamiDefenseComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace NanamiScreen
{
    struct FKey { float T, V, In, Out; };
    struct FPair { float X, Y; };
    struct FLow { float R, G, Alpha; };
#include "NanamiScreenSamples.inl"

    template<typename T, int32 N>
    T Frame(const T (&Data)[N], double Age)
    {
        const double Pos = FMath::Clamp(Age * 60., 0., double(N - 1));
        const int32 I = FMath::FloorToInt(Pos);
        const T& A = Data[I];
        const T& B = Data[FMath::Min(I + 1, N - 1)];
        const float F = float(Pos - I);
        if constexpr (std::is_same_v<T, FPair>)
            return {FMath::Lerp(A.X, B.X, F), FMath::Lerp(A.Y, B.Y, F)};
        else
            return {FMath::Lerp(A.R, B.R, F), FMath::Lerp(A.G, B.G, F), FMath::Lerp(A.Alpha, B.Alpha, F)};
    }

    float Shade(float T)
    {
        if (T < 0.f) return 0.f;
        for (int32 I = 1; I < UE_ARRAY_COUNT(Scene); ++I)
        {
            const auto& A = Scene[I - 1];
            const auto& B = Scene[I];
            if (T <= B.X) return FMath::Lerp(A.Y, B.Y, (T - A.X) / (B.X - A.X));
        }
        return 0.f;
    }

    float Curve(TConstArrayView<FKey> Keys, float T)
    {
        for (int32 I = 1; I < Keys.Num(); ++I)
        {
            const auto& A = Keys[I - 1];
            const auto& B = Keys[I];
            const float Span = B.T - A.T;
            if (T <= B.T) return FMath::CubicInterp(A.V, A.Out * Span, B.V, B.In * Span, (T - A.T) / Span);
        }
        return Keys.Last().V;
    }
}

void ATrainingHUD::LoadCombatScreen()
{
    if (!FApp::CanEverRender() || !GetWorld() || CombatScreenVolume) return;
    auto* Base = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Characters/Nanami/Startrail/VFX/Feedback/M_OriginalCombatScreen.M_OriginalCombatScreen"));
    if (!Base) return;
#if WITH_EDITOR
    Base->EnsureIsComplete();
#endif
    CombatScreenVolume = GetWorld()->SpawnActor<APostProcessVolume>();
    if (!CombatScreenVolume) return;
    CombatScreenVolume->bUnbound = true;
    CombatScreenVolume->BlendWeight = 0.f;
    CombatScreenVolume->Priority = 9998.f;
    CombatScreenMaterial = UMaterialInstanceDynamic::Create(Base, this);
    CombatScreenVolume->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, CombatScreenMaterial.Get()));
}

void ATrainingHUD::UpdateCombatScreen(ACharacter* Character, const UCombatComponent* Combat, bool bCinematic)
{
    using namespace NanamiScreen;
    if (!CombatScreenVolume || !CombatScreenMaterial) return;
    const auto* Defense = Character ? Character->FindComponentByClass<UNanamiDefenseComponent>() : nullptr;
    if (Character != ScreenOwner.Get() || !Defense || !Combat || Defense->IsDefeated())
    {
        ScreenOwner = Character;
        LifeEdgeAt = -1.;
        LowOpacity = EdgeOpacity = 0.f;
        bLowLife = false;
        CombatScreenVolume->BlendWeight = 0.f;
        if (!Defense || !Combat || Defense->IsDefeated()) return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    const double MatrixTime = Defense->MatrixStartedAt() >= 0. ? Now - Defense->MatrixStartedAt() : -1.;
    const double HurtTime = Defense->LastHurtAt() >= 0. ? Now - Defense->LastHurtAt() : -1.;
    const bool bLow = Combat->GetMaxLife() > 0.f && Combat->GetCurrentLife() <= .25f * Combat->GetMaxLife();
    if (bLow != bLowLife)
    {
        bLowLife = bLow;
        LifeEdgeAt = Now;
        EdgeOpacity = LowOpacity;
    }
    FLow Tint{};
    if (LifeEdgeAt >= 0.)
    {
        const double Age = Now - LifeEdgeAt;
        if (!bLow)
        {
            Tint = Frame(NanamiScreen::Exit, Age);
            Tint.Alpha *= EdgeOpacity;
            if (Age >= 31. / 60.) LifeEdgeAt = -1.;
        }
        else if (Age < .25)
        {
            Tint = Frame(Start, Age);
            Tint.Alpha = FMath::Lerp(EdgeOpacity, 1.f, Tint.Alpha);
        }
        else Tint = Frame(Hold, FMath::Fmod(Age - .25, 1.));
    }
    LowOpacity = Tint.Alpha;
    const FPair Heat = HurtTime >= 0. && HurtTime <= 10. / 60. ? Frame(Hurt, HurtTime) : FPair{};
    const float Dark = Shade(float(MatrixTime / 3.35));
    FLinearColor Radial(0, 0, 0, 0);
    if (MatrixTime >= 0. && MatrixTime < .32)
    {
        // Same intensity conversion as the classic UE radial binder.
        const float T = float(MatrixTime / .32);
        Radial = FLinearColor(Curve(Intensity, T) * .052f, Curve(Radius, T), Curve(Gradient, T), 0);
    }
    // Let the original ultimate tracks own the cinematic, but advance all three clocks.
    const bool bVisible = !bCinematic && (Dark > 0.f || Radial.R > 0.f || Heat.X > 0.f || Heat.Y > 0.f || Tint.Alpha > 0.f);
    CombatScreenVolume->BlendWeight = bVisible ? 1.f : 0.f;
    if (!bVisible) return;
    CombatScreenMaterial->SetVectorParameterValue(TEXT("SceneKeys"), FLinearColor(Dark, Heat.X, Heat.Y, 0));
    CombatScreenMaterial->SetVectorParameterValue(TEXT("BlurKeys"), Radial);
    CombatScreenMaterial->SetVectorParameterValue(TEXT("LowKeys"), FLinearColor(Tint.R, Tint.G, Tint.Alpha, 0));
}
