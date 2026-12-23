#include "Camera/TrainingPlayerController.h"

#include "Camera/CameraTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Training/NanamiTrainingTarget.h"

namespace
{
    // Training 30100110, Camera.tab 9, converted from metres.
    constexpr double FocusMin = 400.;
    constexpr double FocusMax = 800.;
    constexpr double FocusHeight = 100.;
    constexpr double FocusMovement = 6.;
    constexpr double ToFocus = .6;
    constexpr double ToNormal = 1.5;
    constexpr double RotationSpeed = 6.;

    struct FExtent
    {
        double Min, Max;
        FExtent(double Delta, double PlayerRadius, double EnemyRadius)
            : Min(FMath::Min(-PlayerRadius, Delta - EnemyRadius)),
              Max(FMath::Max(PlayerRadius, Delta + EnemyRadius)) {}
        double Size() const { return Max - Min; }
        double Center() const { return (Min + Max) * .5; }
    };
}

void ATrainingPlayerController::Recenter()
{
    bRecenter = true;
    ViewOverrideUntil = -1.;
}

void ATrainingPlayerController::UpdateFocusCamera(float DeltaTime)
{
    const auto* Fighter = GetCharacter();
    if (!Fighter) return;
    const auto* Locked = GetFocusTarget();
    const FVector Delta = Locked ? Locked->GetActorLocation() - Fighter->GetActorLocation() : FVector::ZeroVector;

    // FocusMinAngle=0 and FocusMaxAngle=180 allow the player to orbit
    // the pair. Recentering is an explicit camera operation (139).
    if (bRecenter && GetWorld()->GetTimeSeconds() > ViewOverrideUntil)
    {
        const double Desired = Locked && !Delta.GetSafeNormal2D().IsNearlyZero() ?
            Delta.Rotation().Yaw : Fighter->GetActorRotation().Yaw;
        const double Diff = FMath::FindDeltaAngleDegrees(GetControlRotation().Yaw, Desired);
        RotationInput.Yaw += Diff * (1. - FMath::Exp(-RotationSpeed * DeltaTime));
        if (FMath::Abs(Diff) < .1) bRecenter = false;
    }
    FocusAlpha = FMath::Clamp(FocusAlpha + DeltaTime / (Locked ? ToFocus : -ToNormal), 0., 1.);
    if (!Locked)
    {
        if (FocusAlpha <= 0.) bHasFraming = false;
        return;
    }

    // Track the pair in local space, so the regular spring arm, mouse and
    // zoom stay live during the blend. CameraCollideRadius is .3 / .8.
    const FRotator Yaw(0., GetControlRotation().Yaw, 0.);
    const FVector Offset = Yaw.UnrotateVector(Delta);
    const FExtent Depth(Offset.X, 30., 80.);
    const FExtent Width(Offset.Y, 30., 80.);
    const double Height = FMath::Max(0., Offset.Z) + FocusHeight - Fighter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Anchor = Yaw.RotateVector(FVector(Depth.Center(), Width.Center(), Height));
    const double Step = bHasFraming ? 1. - FMath::Exp(-FocusMovement * DeltaTime) : 1.;
    CachedAnchor = FMath::Lerp(CachedAnchor, Anchor, Step);
    CachedSpan = FMath::Lerp(CachedSpan, FVector(Depth.Size(), Width.Size(), FMath::Abs(Offset.Z)), Step);
    bHasFraming = true;
}

void ATrainingPlayerController::ApplyFocusView(FMinimalViewInfo& View) const
{
    if (!bHasFraming || FocusAlpha <= 0. || !GetCharacter()) return;
    // Horizontal and vertical fit use the live UE projection. Keep native
    // skill FOV and transforms as the final overrides.
    int32 Width = 0, Height = 0;
    GetViewportSize(Width, Height);
    const double Aspect = Width > 0 && Height > 0 ? double(Width) / Height : double(View.AspectRatio);
    const double TanHalf = FMath::Max(.001, FMath::Tan(FMath::DegreesToRadians(.5 * View.FOV)));
    const double Extent = FMath::Max(2. * CachedSpan.Y, 1.2 * CachedSpan.Z * Aspect);
    const double Distance = FMath::Clamp(Extent / (2. * TanHalf), FocusMin, FocusMax) + .5 * CachedSpan.X;
    const FVector Center = GetCharacter()->GetActorLocation() + CachedAnchor;
    const FVector Position = Center - View.Rotation.Vector() * Distance;
    View.Location = FMath::Lerp(View.Location, Position, FMath::SmoothStep(0., 1., FocusAlpha));
}
