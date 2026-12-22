#include "Training/GardenerOpponent.h"

#include "Training/NanamiDefenseComponent.h"
#include "Training/NanamiTrainingTarget.h"
#include "GardenerContactVFX.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace GardenerCombat
{
    struct FAttack
    {
        int32 Skill, WarnAt, Frames;
        float TurnRate, TurnSeconds;
        int32 MoveAt;
        float Speed, MoveSeconds;
    };

#include "Training/GardenerRules.inl"

    constexpr float Hz = 20.f;

    const FBlow* Lookup(int32 Missile)
    {
        for (const FBlow& B : Blows)
            if (B.Missile == Missile) return &B;
        return nullptr; // Additional damage rays do not restart a reaction.
    }

    float Travel(float Speed, float Accel, float Seconds, float Age)
    {
        float T = FMath::Clamp(Age, 0.f, Seconds);
        if (Accel < 0.f) T = FMath::Min(T, -Speed / Accel);
        return (Speed + .5f * Accel * T) * T;
    }
}
using namespace GardenerCombat;

AGardenerOpponent::AGardenerOpponent()
{
    Hull = CreateDefaultSubobject<UCapsuleComponent>(TEXT("BodyVolume"));
    Hull->InitCapsuleSize(BodyRadius, BodyRadius);
    Hull->SetCollisionObjectType(ECC_Pawn);
    Hull->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
    Hull->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Hull->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
    Hull->SetGenerateOverlapEvents(false);
    Hull->SetCanEverAffectNavigation(false);
    SetRootComponent(Hull);
    Body->SetupAttachment(Hull);
    Body->SetRelativeLocation(FVector(0., 0., -BodyRadius));
    Body->SetRelativeScale3D(FVector(ModelScale));
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetCanEverAffectNavigation(false);
    SetCanBeDamaged(true);
}

float AGardenerOpponent::HurtRadius() { return BodyRadius; }
FVector AGardenerOpponent::Feet() const { return GetActorLocation() - FVector::UpVector * BodyRadius; }
FName AGardenerOpponent::GetPhaseName() const { return Pose; }
bool AGardenerOpponent::IsReady() const { return !bPausedForCamera && !bDead && Phase == EPhase::Idle; }

bool AGardenerOpponent::Prepare(ACharacter& InPlayer, UNanamiDefenseComponent& InDefense)
{
    if (!Body->GetSkeletalMeshAsset() || Clips.Num() != 26) return false;
    for (const auto& Clip : Clips)
        if (!Clip.Value || Clip.Value->GetSkeleton() != Body->GetSkeletalMeshAsset()->GetSkeleton()) return false;
    Player = &InPlayer;
    Defense = &InDefense;
    GroundZ = GetActorLocation().Z;
    FParse::Value(FCommandLine::Get(), TEXT("GardenAttack="), Power);
    Power = FMath::Clamp(Power, 1, 1000000);
    // Playback, cues, active frames and movement use the same clock. Never also
    // enable the separate 30 fps branch preview in the plug-in.
    SetActorTickEnabled(false);
    Body->GlobalAnimRateScale = 0.f;
    Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Body->AddTickPrerequisiteActor(GetOwner());
    auto* Effects = NewObject<UGardenerHitFxRelay>(this);
    Effects->RegisterComponent();
    Effects->Watch(this);
    PlayPhase(EPhase::Idle, TEXT("Stand2"));
    UE_LOG(LogTemp, Display, TEXT("GARDEN ready power=%d clips=%d radius=%.0f height=%.1f attack01=%.3f"),
        Power, Clips.Num(), BodyRadius, Body->GetSkeletalMeshAsset()->GetBounds().BoxExtent.Z*2., Clips.FindChecked(TEXT("Attack01"))->GetPlayLength());
    return true;
}

void AGardenerOpponent::PlayPhase(EPhase Next, FName Clip, float Seconds)
{
    Phase = Next;
    Pose = Clip;
    Age = 0.f;
    UAnimSequence* Sequence = Clips.FindChecked(Clip);
    Duration = Seconds > 0.f ? Seconds : Sequence->GetPlayLength();
    Body->PlayAnimation(Sequence, Next == EPhase::Idle);
    Body->SetPosition(0.f, false);
    UE_LOG(LogTemp, Display, TEXT("GARDEN phase=%s seconds=%.3f at=%s"), *Pose.ToString(), Duration, *Feet().ToString());
}

void AGardenerOpponent::SamplePose()
{
    const float Length = Clips.FindChecked(Pose)->GetPlayLength();
    float At = Age;
    if (Phase == EPhase::Idle && Length > 0.f) At = FMath::Fmod(At, Length);
    // Keep the authored rate on attacks. For a reaction window sample through
    // recovery so a short stun cannot jump straight from a bent pose to idle.
    if (Phase == EPhase::Stun) At *= Length / Duration;
    Body->SetPosition(FMath::Min(At, Length), false);
}

void AGardenerOpponent::SetPresentationPaused(bool bHide)
{
    bPausedForCamera = bHide;
    if (bHide) CancelAttack();
    SetActorHiddenInGame(bHide || (bDead && Age >= HideDelay));
}

void AGardenerOpponent::CancelAttack()
{
    if (Phase != EPhase::Attack) return;
    ReturnToStand();
    Sent.Reset();
    PlayPhase(EPhase::Idle, TEXT("Stand2"));
}

bool AGardenerOpponent::RequestAttack(int32 Index)
{
    if (!IsReady() || !Player.IsValid() || !Defense.IsValid() || Defense->IsDefeated() ||
        Index < 1 || Index > UE_ARRAY_COUNT(Moves)) return false;
    Slot = Index - 1;
    const auto& Move = Moves[Slot];
    if (!BeginConfirmedSkill(Move.Skill)) return false;
    Pose = *FString::Printf(TEXT("Attack%02d"), Index);
    Phase = EPhase::Attack;
    Age = 0.f;
    Duration = Move.Frames / Hz;
    Sent.Reset();
    UE_LOG(LogTemp, Display, TEXT("GARDEN attack skill=%d length=%.2f"), Move.Skill, Duration);
    return true;
}

float AGardenerOpponent::WarningLeft() const
{
    if (Phase != EPhase::Attack) return 0.f;
    for (const auto& W : EnemyWindows)
        if (W.Skill == ActiveOriginalSkill && !Sent.Contains(W.Missile) && W.Start > Age * Hz)
            return W.Start / Hz - Age;
    return 0.f;
}

const FBlow* AGardenerOpponent::IncomingBlow() const
{
    return Dispatch ? Lookup(Dispatch->Missile) : nullptr;
}

void AGardenerOpponent::Strike(const NanamiStrike::FWindow& W)
{
    // One receipt per projectile, including a contact that was dodged or guarded.
    Sent.Add(W.Missile);
    ++ContactsSent;
    TGuardValue<const NanamiStrike::FWindow*> Scoped(Dispatch, &W);
    bConnected = false;
    const int32 Amount = FMath::Max(1, W.Damage(Power, 0));
    UGameplayStatics::ApplyDamage(Player.Get(), Amount, GetController(), this, UDamageType::StaticClass());
    if (bConnected && IsValid(this))
    {
        DispatchConfirmedContact(W.Missile, Player.Get());
        if (auto* Session = Cast<ANanamiTrainingTarget>(GetOwner())) Session->KickCamera(W);
    }
    UE_LOG(LogTemp, Display, TEXT("GARDEN contact id=%d frame=%d ratio=%d amount=%d impact=%d"),
        W.Missile, W.Start, W.Ratio, Amount, bConnected);
}

void AGardenerOpponent::Shift(const FVector& Delta)
{
    if (Delta.IsNearlyZero()) return;
    FHitResult Contact;
    AddActorWorldOffset(Delta, true, &Contact);
    if (Contact.bBlockingHit && !Contact.bStartPenetrating)
    {
        const FVector Slide = FVector::VectorPlaneProject(Delta, Contact.Normal.GetSafeNormal2D());
        AddActorWorldOffset(Slide * (1. - Contact.Time), true);
    }
}

void AGardenerOpponent::StepAttack(float Dt)
{
    const auto& Move = Moves[Slot];
    const float Prior = Age;
    Age += Dt;
    const float Turn = FMath::Max(0.f, FMath::Min(Age, Move.TurnSeconds) - Prior);
    if (Turn > 0.f)
    {
        const float Aim = (Player->GetActorLocation() - GetActorLocation()).Rotation().Yaw;
        SetActorRotation(FRotator(0., FMath::FixedTurn(float(GetActorRotation().Yaw), Aim, Turn * Move.TurnRate), 0.));
    }
    const auto TravelAt = [&](float At) { return Move.Speed * FMath::Clamp(At - Move.MoveAt / Hz, 0.f, Move.MoveSeconds); };
    Shift(GetActorForwardVector() * (TravelAt(Age) - TravelAt(Prior)));
    const int32 Frame = FMath::FloorToInt(Age * Hz + .0001f);
    AdvanceSourceFrame(Frame);
    for (const auto& W : EnemyWindows)
    {
        if (W.Skill != ActiveOriginalSkill || Frame < W.Start || Sent.Contains(W.Missile)) continue;
        if (Frame >= W.Start + W.Life && Prior * Hz >= W.Start) continue;
        const FTransform Origin(GetActorRotation(), Feet());
        if (W.Contains(Origin, Player->GetActorLocation(), PlayerRadius)) Strike(W);
        if (Defense->IsDefeated()) break;
    }
    if (Age >= Duration || Defense->IsDefeated()) CancelAttack();
}

float AGardenerOpponent::TakeDamage(float Amount, const FDamageEvent& Event, AController* Source, AActor* Causer)
{
    auto* Session = Cast<ANanamiTrainingTarget>(GetOwner());
    if (!Session || bDead || !Player.IsValid()) return 0.f;
    const int32 Applied = Session->AcceptDamage(Amount, Source, Causer);
    if (!Applied) return 0.f;
    React(Lookup(Session->ReceivingMissile()), Session->IsDefeated());
    // Only the real pawn notifies the instigator. No second damage or resource grant on the session.
    return Super::TakeDamage(Applied, Event, Source, Causer);
}

void AGardenerOpponent::React(const FBlow* B, bool bKilled)
{
    if (bKilled)
    {
        SupplyResolvedDeath();
        Hull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Reaction = nullptr;
        PlayPhase(EPhase::Dead, TEXT("Death"));
        UE_LOG(LogTemp, Display, TEXT("GARDEN death effect=%d hide=%.2f"), bDeathEffectRequested, HideDelay);
        return;
    }
    // Damage and control are separate. Small follow-up hits still pay damage while
    // grounded, but cannot snap the body back to a standing reaction mid-fall.
    if (!B || ProtectedFor > 0.f ||
        ((Phase == EPhase::Fall || Phase == EPhase::Down) && B->Type <= 2)) return;
    const bool bAir = Phase == EPhase::Flight;
    const bool bBehind = FVector::DotProduct(GetActorForwardVector(), Player->GetActorLocation() - Feet()) < 0.;
    // BeHitCenter 3 carries the missile's own axis through the contact. Radial
    // displacement here would push an off-centre foe sideways out of a combo.
    const auto* Session = CastChecked<ANanamiTrainingTarget>(GetOwner());
    const FVector Center = B->Center == 2 ? Session->ImpactCenter : Player->GetActorLocation();
    Away = B->Center == 3 ? Session->ImpactForward : (Feet() - Center).GetSafeNormal2D();
    if (Away.IsNearlyZero()) Away = Session->ImpactForward;
    if (Phase == EPhase::Attack)
    {
        UE_LOG(LogTemp, Display, TEXT("GARDEN interrupted skill=%d at=%.3f"), ActiveOriginalSkill, Age);
        ReturnToStand();
        Sent.Reset();
    }
    Reaction = B;
    ProtectedFor = B->Protection;
    UE_LOG(LogTemp, Display, TEXT("GARDEN hit missile=%d state=%d type=%d stun=%.3f air=%d"),
        B->Missile, B->State, B->Type, B->Stun, bAir);
    if (B->Type == 4)
    {
        Height = 0.f;
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, GroundZ));
        PlayPhase(EPhase::Down, TEXT("Hitdown"));
    }
    else if (B->Type == 3 || bAir)
    {
        StartHeight = bAir && B->ResetHeight > 0.f ? B->ResetHeight : Height;
        PlayPhase(EPhase::Flight, bAir ? TEXT("Hoverhit") : TEXT("Behitfly"));
    }
    else
    {
        const int32 Variant = (B->Type == 2 ? 2 : 1) + (bBehind ? 2 : 0);
        PlayPhase(EPhase::Stun, *FString::Printf(TEXT("Hit%d"), Variant), B->Stun);
    }
}

void AGardenerOpponent::Land()
{
    Height = 0.f;
    SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, GroundZ));
    PlayPhase(EPhase::Fall, TEXT("Falldown"));
}

void AGardenerOpponent::StepReaction(float Dt)
{
    const float Previous = Age;
    Age += Dt;
    if (Phase == EPhase::Flight)
    {
        const auto& B = *Reaction;
        const float Rise = Pose == TEXT("Hoverhit") ? B.Rise * AirDamping : B.Rise;
        const float ToTop = (Rise - FMath::Sqrt(FMath::Max(0.f,
            Rise * Rise - 2.f * RiseGravity * (HeightLimit - StartHeight)))) / RiseGravity;
        const float Up = FMath::Min(Age, ToTop);
        const float Down = FMath::Max(0.f, Age - ToTop - B.Hover);
        Height = StartHeight + (Rise - .5f * RiseGravity * Up) * Up - (B.Fall + .5f * FallGravity * Down) * Down;
        const float Forward = Travel(B.AirSpeed, B.AirAccel, Age, Age) - Travel(B.AirSpeed, B.AirAccel, Age, Previous);
        Shift(Away * Forward);
        if (Height <= 0.f && Down > 0.f) Land();
        else SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, GroundZ + Height));
    }
    else if (Phase == EPhase::Stun)
    {
        const auto& B = *Reaction;
        Shift(Away * (Travel(B.Speed, B.Accel, B.MoveSeconds, Age) - Travel(B.Speed, B.Accel, B.MoveSeconds, Previous)));
        if (Age >= Duration) PlayPhase(EPhase::Idle, TEXT("Stand2"));
    }
    else if ((Phase == EPhase::Fall || Phase == EPhase::Down) && Age >= Duration)
    {
        ProtectedFor = FMath::Max(ProtectedFor, WakeProtection);
        PlayPhase(EPhase::Rise, TEXT("Standup"));
    }
    else if (Phase == EPhase::Rise && Age >= Duration) PlayPhase(EPhase::Idle, TEXT("Stand2"));
    else if (Phase == EPhase::Dead && Age >= HideDelay && !IsHidden()) SetActorHiddenInGame(true);
}

void AGardenerOpponent::Advance(float Seconds)
{
    if (bPausedForCamera || !Player.IsValid() || !Defense.IsValid() || Seconds <= 0.f) return;
    // Subdivide hitches so a short-lived contact and the apex of a launch cannot be skipped.
    while (Seconds > UE_SMALL_NUMBER)
    {
        const float Dt = FMath::Min(Seconds, 1.f / 60.f);
        ProtectedFor = FMath::Max(0.f, ProtectedFor - Dt);
        if (Phase == EPhase::Attack) StepAttack(Dt);
        else StepReaction(Dt);
        Seconds -= Dt;
    }
    SamplePose();
}
