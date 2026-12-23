#include "NanamiLocalVfxComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "ProceduralMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace NanamiFeedback
{
    struct FContact
    {
        int32 Missile;
        const TCHAR* Clip;
        float Height;
    };
    constexpr FContact Contacts[] = {
#include "NanamiHitEffects.inl"
    };

    constexpr const TCHAR* Matrix = TEXT("FxJixianshanbi");
    constexpr const TCHAR* Death = TEXT("FxMe1ArmorMd010091Death");
    constexpr const TCHAR* Armor = TEXT("FxZhiyePodun");
    constexpr const TCHAR* Resist = TEXT("FxTongyongJianfang");
    constexpr const TCHAR* Guard = TEXT("FxR5YongyechaoAtk40");
    constexpr const TCHAR* MarkClip = TEXT("FxR5YongyechaoAtk4010Warn");
    constexpr const TCHAR* Burst = TEXT("FxR5YongyechaoAtk4010Hit");
    const FName Parry(TEXT("GuardContact"));
    const FName MarkWarning(TEXT("MarkWarning"));
    const FName WorldAnchor(TEXT("FeedbackWorld"));
    const FName EnemyHit(TEXT("ReceiverHit"));
    const FName EnemyDeath(TEXT("ReceiverDeath"));
    const FName ArmorDebuff(TEXT("ArmorDebuff"));
    const FName ResistDebuff(TEXT("ResistDebuff"));
    const FName MatrixStart(TEXT("MatrixStart"));
const FName FocusMarker(TEXT("FocusMarker"));
constexpr const TCHAR* Smart = TEXT("FxSuodibiaoji");
constexpr const TCHAR* Manual = TEXT("FxSuodibiaojiRed");
constexpr const TCHAR* SmartLoop = TEXT("FxSuodibiaojiLoop");
constexpr const TCHAR* ManualLoop = TEXT("FxSuodibiaojiRedLoop");
}

void UNanamiLocalVfxComponent::PrefetchFeedback()
{
    if (!FApp::CanEverRender()) return;
    using namespace NanamiFeedback;
    TSet<FString> ClipsToLoad{Matrix, Death, Armor, Resist, Guard, MarkClip, Burst, Smart, Manual, SmartLoop, ManualLoop};
    for (const FContact& Hit : Contacts) ClipsToLoad.Add(Hit.Clip);
    for (const FString& Name : ClipsToLoad) PrefetchClip(Name);
}

bool UNanamiLocalVfxComponent::IsPlayingFeedback(const TCHAR* Clip) const
{
    return Active.ContainsByPredicate([Clip](const FPlayback& Fx)
    {
        return !Fx.bSuppressed && Fx.Cue.Clip == Clip && Fx.Layers.ContainsByPredicate([](const auto& Part) { return Part.IsValid(); });
    });
}

void UNanamiLocalVfxComponent::PlayFeedback(const TCHAR* Name, const FTransform& Pose, FName Trigger, int32 Slot)
{
    if (!FApp::CanEverRender()) return;
    FCue Cue;
    Cue.Clip = Name;
    Cue.Anchor = NanamiFeedback::WorldAnchor.ToString();
    Cue.Action = Trigger;
    const int32 Before = Active.Num();
    StartCue(Cue, INDEX_NONE, 0., &Pose);
    if (Active.Num() <= Before) return;
    Active.Last().ReceiverSlot = Slot;
    UpdateFeedback(Active.Last(), FieldSource.IsValid() && FieldSource->IsInUltimateCloseUp());
    ApplyFrame(Active.Last(), 0);
    Active.Last().LastFrame = 0;
    SetComponentTickEnabled(true);
}

void UNanamiLocalVfxComponent::StopFeedback(FName Trigger, int32 Slot)
{
    for (int32 I = Active.Num() - 1; I >= 0; --I)
    {
        if (Active[I].Cue.Action != Trigger || (Slot != INDEX_NONE && Active[I].ReceiverSlot != Slot)) continue;
        DestroyPlayback(Active[I]);
        Active.RemoveAtSwap(I);
    }
}

void UNanamiLocalVfxComponent::ResetFeedback(bool bIncludePlayer, int32 Slot)
{
    using namespace NanamiFeedback;
    StopFeedback(EnemyHit, Slot);
    StopFeedback(EnemyDeath, Slot);
    StopFeedback(ArmorDebuff, Slot);
    StopFeedback(ResistDebuff, Slot);
    StopFeedback(MarkWarning, Slot);
    StopFeedback(FocusMarker, Slot);
    if (bIncludePlayer)
    {
        StopFeedback(Parry);
        StopFeedback(MatrixStart);
    }
}

void UNanamiLocalVfxComponent::PlayContact(int32 Slot, int32 Missile, const FVector& Feet, const FVector& Direction)
{
    using namespace NanamiFeedback;
    for (const FContact& Hit : Contacts)
    {
        if (Hit.Missile != Missile) continue;
        PlayFeedback(Hit.Clip, FTransform(Direction.Rotation(), Feet + FVector::UpVector * Hit.Height), EnemyHit, Slot);
        return;
    }
}

void UNanamiLocalVfxComponent::PlayReceiverDeath(int32 Slot, const FVector& Feet, const FQuat& Facing)
{
    // 92210 -> 90210096/97 -> missile 902199. Keep the effect independent of HideJoint(Root).
    PlayFeedback(NanamiFeedback::Death, FTransform(Facing, Feet, FVector(.8)), NanamiFeedback::EnemyDeath, Slot);
}

void UNanamiLocalVfxComponent::PlayMatrix(const FTransform& At)
{
    StopFeedback(NanamiFeedback::MatrixStart);
    PlayFeedback(NanamiFeedback::Matrix, At, NanamiFeedback::MatrixStart);
}

void UNanamiLocalVfxComponent::PlayGuard(const FTransform& At)
{
    // 130824 enters at frame 5 on a successful guard, at the original Atk40 cue.
    PlayFeedback(NanamiFeedback::Guard, At, NanamiFeedback::Parry);
}

void UNanamiLocalVfxComponent::PlayMarkBurst(int32 Slot, const FVector& HitCase)
{
    // 130818 removal -> 64269 -> 190803. The burst uses the last receiver pose.
    StopFeedback(NanamiFeedback::MarkWarning, Slot);
    PlayFeedback(NanamiFeedback::Burst, FTransform(FQuat::Identity, HitCase, FVector(.8)), NanamiFeedback::EnemyHit, Slot);
}

void UNanamiLocalVfxComponent::SyncReceiverEffects(int32 Slot, const FVector& HitCase, bool bArmor, bool bResist, bool bMarked)
{
    using namespace NanamiFeedback;
    // All three prefabs use ParticleSystemRenderSpace.View, including the meshes.
    // Undo the camera used for BakeMesh before applying the live camera rotation.
    const auto* PC = GetWorld()->GetFirstPlayerController();
    const auto* Camera = PC ? PC->PlayerCameraManager.Get() : nullptr;
    const FQuat SampleView = FVector(6.5, 0., -1.7).ToOrientationQuat();
    const FQuat View = Camera ? Camera->GetCameraRotation().Quaternion() * SampleView.Inverse() : FQuat::Identity;
    const FTransform Pose(View, HitCase, FVector(.8));
    auto Sync = [&](bool bShow, FName Trigger, const TCHAR* Name)
    {
        auto* Fx = Active.FindByPredicate([Trigger, Slot](const FPlayback& P) { return P.Cue.Action == Trigger && P.ReceiverSlot == Slot; });
        if (!bShow)
        {
            if (Fx) StopFeedback(Trigger, Slot);
            return;
        }
        if (!Fx)
        {
            PlayFeedback(Name, Pose, Trigger, Slot);
            return;
        }
        Fx->Origin = Pose;
        for (const auto& Part : Fx->Layers)
            if (Part.IsValid()) Part->SetWorldTransform(Pose);
    };
    // Buff 100087, 130823-28 and their weapon extensions. Type 202 is shared.
    Sync(bArmor, ArmorDebuff, Armor);
    Sync(bResist, ResistDebuff, Resist);
    Sync(bMarked, MarkWarning, MarkClip);
}

void UNanamiLocalVfxComponent::SyncFocusMarker(int32 Slot, const FVector& HitCase, bool bManual, bool bIntro, double Started)
{
    using namespace NanamiFeedback;
    if (!FApp::CanEverRender()) return;
    // Behavior 100041. The 1.2 s delay on 199942/3 is independent of the
    // .5 s XEffectSetting lifetime of the 199950/1 entrance.
    const double Age = GetWorld()->GetTimeSeconds() - Started;
    const bool bLoop = Age >= 1.2;
    if (Slot == INDEX_NONE || (!bLoop && (!bIntro || Age >= .5)))
    {
        StopFeedback(FocusMarker);
        return;
    }
    const auto* PC = GetWorld()->GetFirstPlayerController();
    const auto* Camera = PC ? PC->PlayerCameraManager.Get() : nullptr;
    if (!Camera) return;

    const TCHAR* Clip = bLoop ? (bManual ? ManualLoop : SmartLoop) : (bManual ? Manual : Smart);
    const FTransform Pose(Camera->GetCameraRotation().Quaternion(), HitCase, FVector(.8));
    const double Start = Started + (bLoop ? 1.2 : 0.);
    auto* Fx = Active.FindByPredicate([](const FPlayback& P) { return P.Cue.Action == FocusMarker; });
    if (Fx && Fx->ReceiverSlot == Slot && Fx->Cue.Clip == Clip && Fx->FocusStart == Start)
    {
        Fx->Origin = Pose;
        for (const auto& Part : Fx->Layers)
            if (Part.IsValid()) Part->SetWorldTransform(Pose);
        return;
    }
    StopFeedback(FocusMarker);
    const int32 Before = Active.Num();
    PlayFeedback(Clip, Pose, FocusMarker, Slot);
    if (Active.Num() > Before)
    {
        Active.Last().FocusStart = Start;
        Active.Last().bFocusLoop = bLoop;
    }
}

void UNanamiLocalVfxComponent::FaceDeathParticles(const FTransform& Pose, TArray<FVector>& Positions) const
{
    const auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->PlayerCameraManager || Positions.Num() % 4 != 0) return;
    // XGPUParticle BILLBOARD: a particle keeps its sampled three-dimensional center
    // as the view moves. Only its four vertex offsets are in camera space.
    const FQuat ToLocal = Pose.GetRotation().Inverse() * PC->PlayerCameraManager->GetCameraRotation().Quaternion();
    for (int32 I = 0; I < Positions.Num(); I += 4)
    {
        const FVector Center = .5 * (Positions[I] + Positions[I + 2]);
        for (int32 J = I; J < I + 4; ++J)
            Positions[J] = Center + ToLocal.RotateVector(Positions[J] - Center);
    }
}

void UNanamiLocalVfxComponent::UpdateFeedback(FPlayback& Fx, bool bCinematic)
{
    if (bCinematic != Fx.bSuppressed)
    {
        Fx.bSuppressed = bCinematic;
        for (const auto& Part : Fx.Layers)
            if (Part.IsValid()) Part->SetHiddenInGame(bCinematic);
    }
    // The source XScenePointLight tracks have separate delays, offsets and Hermite keys.
    // They use non-physical local falloff. No exposure change or screen flash is involved.
    const bool bDeath = Fx.Cue.Clip == NanamiFeedback::Death;
    const bool bGuard = Fx.Cue.Clip == NanamiFeedback::Guard;
    if (!bDeath && !bGuard && !Fx.Cue.Clip.StartsWith(TEXT("FxR5YongyechaoAtkHit"))) return;
    const double Age = Fx.Age - (bGuard ? .03 : 0.);
    const double T = Age / (bGuard ? .50 : bDeath ? .15 : .20);
    if (T < 0. || T >= 1.)
    {
        if (auto* Expired = Fx.SceneLight.Get()) Expired->DestroyComponent();
        Fx.SceneLight.Reset();
        return;
    }
    if (!Fx.SceneLight.IsValid())
    {
        auto* Lamp = NewObject<UPointLightComponent>(GetOwner(), NAME_None, RF_Transient);
        Lamp->SetMobility(EComponentMobility::Movable);
        Lamp->SetCastShadows(false);
        Lamp->SetUseInverseSquaredFalloff(false);
        Lamp->SetAttenuationRadius(bGuard ? 700.f : bDeath ? 1000.f : 200.f);
        Lamp->SetLightColor(bDeath ? FLinearColor(.3451557f,.35229683f,.35294116f) :
            FLinearColor(1.f,.7750502f,.36470592f));
        const double Height = bGuard ? 152. : bDeath ? 128. : 0.;
        Lamp->SetWorldLocation(Fx.Origin.TransformPosition(FVector::UpVector * Height));
        Lamp->SetIntensity(0.f);
        GetOwner()->AddInstanceComponent(Lamp);
        Lamp->RegisterComponent();
        Fx.SceneLight = Lamp;
    }
    double Value = bDeath ? 5. * (1. - FMath::SmoothStep(0., 1., T)) : 2.5 * (1. - T);
    if (bGuard)
    {
        constexpr double Peak = .099148735;
        constexpr double Fall = 1.0041809 - Peak;
        Value = T < Peak ?
            FMath::CubicInterp(0., 28.94569 * Peak, 2.6247215, -.08068014 * Peak, T / Peak) :
            FMath::CubicInterp(2.6247215, -.08068014 * Fall, .013584137, -5.950934 * Fall, (T - Peak) / Fall);
    }
    Fx.SceneLight->SetIntensity(bCinematic ? 0.f : float(Value));
}
