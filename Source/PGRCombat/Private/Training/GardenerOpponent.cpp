#include "Training/GardenerOpponent.h"
#include "Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.h"

#include "Training/NanamiDefenseComponent.h"
#include "Training/NanamiTrainingTarget.h"
#include "GardenerContactVFX.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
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
        float Speed, MoveSeconds, Accel = 0.f;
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
    Body->SetRelativeScale3D(FVector(ModelScale));
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetCanEverAffectNavigation(false);
    SetCanBeDamaged(true);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Outline(
        TEXT("/Game/Characters/Nanami/Startrail/VFX/Feedback/M_FxJixianshanbiShader.M_FxJixianshanbiShader"));
    MatrixMaterial = Outline.Object;
}

float AGardenerOpponent::CollisionRadius() { return BodyRadius; }
FVector AGardenerOpponent::Feet() const { return GetActorLocation() - FVector::UpVector * BodyRadius; }
FName AGardenerOpponent::GetPhaseName() const { return Pose; }
bool AGardenerOpponent::IsReady() const { return !bPausedForCamera && !bDead && Phase == EPhase::Idle; }

bool AGardenerOpponent::Prepare(ACharacter& InPlayer, UNanamiDefenseComponent& InDefense)
{
    if (!Body->GetSkeletalMeshAsset() || Clips.Num() != 26) return false;
    for (const auto& Clip : Clips)
        if (!Clip.Value || Clip.Value->GetSkeleton() != Body->GetSkeletalMeshAsset()->GetSkeleton()) return false;
    if (!PrepareBrain()) return false;
    Player = &InPlayer;
    Defense = &InDefense;
    GroundZ = GetActorLocation().Z;
    const auto& Stats = CastChecked<ANanamiTrainingTarget>(GetOwner())->Profile;
    int32 OverridePower = 0;
    Power = FParse::Value(FCommandLine::Get(), TEXT("GardenAttack="), OverridePower)
        ? double(FMath::Clamp(OverridePower, 1, 1000000)) : Stats.OpponentAttack;
    // Playback, cues, active frames and movement use the same clock. Never also
    // enable the separate 30 fps branch preview in the plug-in.
    SetActorTickEnabled(false);
    Body->GlobalAnimRateScale = 0.f;
    Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Body->AddTickPrerequisiteActor(GetOwner());
    auto* Effects = NewObject<UGardenerHitFxRelay>(this);
    Effects->RegisterComponent();
    Effects->Watch(this, true);
    PlayPhase(EPhase::Idle, TEXT("Stand2"));
    UE_LOG(LogTemp, Display, TEXT("GARDEN ready power=%d clips=%d radius=%.0f height=%.1f attack01=%.3f"),
        FMath::RoundToInt32(Power), Clips.Num(), BodyRadius, Body->GetSkeletalMeshAsset()->GetBounds().BoxExtent.Z*2., Clips.FindChecked(TEXT("Attack01"))->GetPlayLength());
    return true;
}

bool AGardenerOpponent::Loops() const
{
    return Phase == EPhase::Idle || ActiveOriginalSkill == 902106 || ActiveOriginalSkill == 902109;
}

void AGardenerOpponent::SetPose(FName Clip)
{
    // SourceToolPose was baked in mesh component space. Invert the original
    // prefab-to-component transform (HitPoseTimes / Motion20) at the body, so
    // weapons and the leader-pose outline share the hull's +X forward and +Z up.
    static const FQuat ComponentToActor = FRotationMatrix::MakeFromXZ(
        FVector(.261589673, -.910529185, .320167841),
        FVector(-.087049949, .308109623, .947359893)).ToQuat().Inverse();
    const FVector OriginInMesh(7.46658151, -26.24388092, -4.91954171);

    // Me1YuandingMd000001, measured from support-foot travel in one full
    // cycle at native scale. The two strafe clips have diagonal authored steps.
    struct FGait { FName Clip; float CycleCm, Yaw; };
    static const FGait Gaits[] = {
        {TEXT("Walk"),     157.73f,   0.f},
        {TEXT("Walkb"),    162.18f,   0.f},
        {TEXT("Walkl"),    169.51f, -34.62f},
        {TEXT("Walkr"),    173.63f,  37.89f},
        {TEXT("Run"),      247.42f,   0.f},
        {TEXT("Attack06"), 446.84f,   0.f}
    };
    const bool bBack = Clip == TEXT("Walkb");
    if (StrideCm <= 0.f || Pose == TEXT("Attack06") || Clip == TEXT("Attack06"))
        StridePhase = 0.f;
    else if ((Pose == TEXT("Walkb")) != bBack)
        StridePhase = 1.f - StridePhase; // Same planted foot on direction reversal.
    StrideCm = 0.f;
    FQuat Rotation = ComponentToActor;
    for (const FGait& Gait : Gaits)
    {
        if (Gait.Clip != Clip) continue;
        StrideCm = Gait.CycleCm * ModelScale;
        Rotation = FRotator(0., Gait.Yaw, 0.).Quaternion() * ComponentToActor;
        break;
    }
    MeshOrigin = -FVector::UpVector * BodyRadius - Rotation.RotateVector(OriginInMesh * ModelScale);
    Body->SetRelativeLocationAndRotation(MeshOrigin, Rotation);
    Pose = Clip;
}

void AGardenerOpponent::PlayPhase(EPhase Next, FName Clip, float Seconds)
{
    Phase = Next;
    SetPose(Clip);
    Age = 0.f;
    UAnimSequence* Sequence = Clips.FindChecked(Clip);
    Duration = Seconds > 0.f ? Seconds : Sequence->GetPlayLength();
    Body->PlayAnimation(Sequence, Loops());
    Body->SetPosition(0.f, false);
    UE_LOG(LogTemp, Display, TEXT("GARDEN phase=%s seconds=%.3f at=%s"), *Pose.ToString(), Duration, *Feet().ToString());
}

void AGardenerOpponent::SamplePose()
{
    const float Length = Clips.FindChecked(Pose)->GetPlayLength();
    float At = Age;
    if (StrideCm > 0.f) At = StridePhase * Length;
    else if (Loops() && Length > 0.f) At = FMath::Fmod(At, Length);
    if (ActiveOriginalSkill == 902105) At = Length * Age / Duration;
    if (ActiveOriginalSkill == 902107)
    {
        // Attack07 ends in Stand2 translated by 1.5 m. The capsule already
        // carries the brake motion. Remove this second displacement before
        // returning to the idle origin, preserving the authored lean.
        const auto& Brake = Moves[Slot];
        const float Alpha = Travel(Brake.Speed, Brake.Accel, Brake.MoveSeconds, Age) /
            Travel(Brake.Speed, Brake.Accel, Brake.MoveSeconds, Duration);
        Body->SetRelativeLocation(MeshOrigin - FVector::ForwardVector * (150.f * ModelScale * Alpha));
    }
    // Keep the authored rate on attacks. For a reaction window sample through
    // recovery so a short stun cannot jump straight from a bent pose to idle.
    if (Phase == EPhase::Stun) At *= Length / Duration;
    Body->SetPosition(FMath::Min(At, Length), false);
}

void AGardenerOpponent::SyncMatrixOutline(double Elapsed)
{
    if (!MatrixMaterial || !SourceOutline || !SourceOutline->GetSkeletalMeshAsset()) return;
    // 100061 runs for 0.2 s before 100068 (3 s). The latter targets the slowed
    // receiver. Its FxJixianshanbiShader animates XCharacter/Outline, not the HUD.
    const double AgeInBuff = Elapsed - .2;
    if (AgeInBuff < 0. || AgeInBuff >= 3.2 || bDead || bPausedForCamera)
    {
        if (MatrixOutline && SourceOutline->GetMaterial(0) == MatrixOutline)
            SourceOutline->SetMaterial(0, PriorOutline);
        MatrixOutline = nullptr;
        PriorOutline = nullptr;
        return;
    }
    if (!MatrixOutline)
    {
        PriorOutline = SourceOutline->GetMaterial(0);
        MatrixOutline = UMaterialInstanceDynamic::Create(MatrixMaterial, this);
        SourceOutline->SetMaterial(0, MatrixOutline);
    }
    const bool bExit = AgeInBuff >= 3.;
    const float T = float(bExit ? (AgeInBuff - 3.) / .2 : FMath::Min(1., AgeInBuff / .1));
    const float Width = .5f * FMath::SmoothStep(0.f, 1.f, bExit ? 1.f - T : T);
    const float Bright = bExit ? FMath::CubicInterp(1.f, 0.f, 0.f, -3.3384976f, T) : T;
    const FLinearColor Low(.12475202f,.13987046f,.18400003f);
    const FLinearColor High(.58039576f,.64431304f,.8308824f);
    const float Loop = (AgeInBuff < .1 || bExit) ? 0.f : float(FMath::Fmod(AgeInBuff - .1, 2.));
    const FLinearColor Color = FMath::Lerp(Low, High, 1.f - FMath::Abs(Loop - 1.f));
    MatrixOutline->SetScalarParameterValue(TEXT("XCharOutlineWidth"), Width);
    MatrixOutline->SetVectorParameterValue(TEXT("OutlineColor"), Color * Bright);
}

void AGardenerOpponent::SetPresentationPaused(bool bHide)
{
    bPausedForCamera = bHide;
    if (bHide) CancelAttack();
    SetActorHiddenInGame(bHide || (bDead && Age >= HideDelay));
}

void AGardenerOpponent::CancelAttack()
{
    if (Phase == EPhase::Idle) Locomotion(TEXT("Stand2"));
    if (Phase != EPhase::Attack) return;
    if (ActiveOriginalSkill >= 902105) ClearCharge();
    Hull->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    ReturnToStand();
    Sent.Reset();
    PlayPhase(EPhase::Idle, TEXT("Stand2"));
}

bool AGardenerOpponent::RequestAttack(int32 Index)
{
    if (!IsReady() || !Player.IsValid() || !Defense.IsValid() || Defense->IsDefeated() ||
        Index < 1 || Index > 5) return false;
    return StartMove(Index);
}

bool AGardenerOpponent::StartMove(int32 Index)
{
    if (Index < 1 || Index > UE_ARRAY_COUNT(Moves)) return false;
    const auto& Move = Moves[Index - 1];
    if (!BeginConfirmedSkill(Move.Skill)) return false;
    if (ActiveOriginalSkill != 902106) Hull->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Slot = Index - 1;
    SetPose(Index == 9 ? FName(TEXT("Stun")) : FName(*FString::Printf(TEXT("Attack%02d"), Index)));
    Phase = EPhase::Attack;
    Age = 0.f;
    Duration = Move.Frames / Hz;
    bConnected = false;
    Sent.Reset();
    PreviousPlayer = Player->GetActorLocation();
    AttackTrack.Begin(Move.Skill, FTransform(GetActorRotation(), Feet()), EnemyWindows);
    UE_LOG(LogTemp, Display, TEXT("GARDEN attack skill=%d length=%.2f"), Move.Skill, Duration);
    return true;
}

float AGardenerOpponent::WarningLeft() const
{
    if (Phase != EPhase::Attack) return 0.f;
    if (ActiveOriginalSkill == 902105) return FMath::Max(0.f, Duration - Age);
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
    const double DefenseScale = CastChecked<ANanamiTrainingTarget>(GetOwner())->Profile.PhysicalScale();
    const int32 Amount = FMath::Max(1, W.Damage(Power * DefenseScale, 0));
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

void AGardenerOpponent::BeginGather(int32 Skill, const FTransform& Origin)
{
    Gather.Begin(Skill, Origin);
    Pull = {};
}

bool AGardenerOpponent::AdvanceGather(float Frame, const FTransform& PoseTransform)
{
    const bool bEligible = !bPausedForCamera && !bDead && Phase != EPhase::Dead && ProtectedFor <= 0.f
        && Player.IsValid() && Defense.IsValid() && !Defense->IsDefeated();
    const FVector BeforeGather = GetActorLocation();
    Gather.Advance(Frame, PoseTransform, NanamiStrike::GardenerHitRadius, bEligible,
        [this]() { return GetActorLocation(); },
        [this](const FVector& Delta, int32 Missile, int32 Pulse)
        {
            const FVector Before = GetActorLocation();
            Shift(Delta);
            UE_LOG(LogTemp, Verbose, TEXT("GATHER missile=%d pulse=%d requested=%.2f moved=%.2f"),
                Missile, Pulse, Delta.Size2D(), FVector::Dist2D(Before, GetActorLocation()));
        });
    return !GetActorLocation().Equals(BeforeGather, UE_SMALL_NUMBER);
}

void AGardenerOpponent::PullOnHit(int32 Frame, const FVector& Center)
{
    // Drain only the previous paid interval if several logic frames were
    // crossed together. The missile center stays fixed after emission.
    AdvancePull(Frame);
    if (!bPausedForCamera && !bDead && ProtectedFor <= 0.f) Pull.Begin(Frame, Center);
}

bool AGardenerOpponent::AdvancePull(float Frame)
{
    const FVector Before = GetActorLocation();
    const FVector Delta = Pull.Advance(Frame, Before);
    if (Delta.IsNearlyZero() || bPausedForCamera || bDead || ProtectedFor > 0.f) return false;
    Shift(Delta);
    UE_LOG(LogTemp, Verbose, TEXT("GATHER blue frame=%.3f requested=%.2f moved=%.2f"),
        Frame, Delta.Size2D(), FVector::Dist2D(Before, GetActorLocation()));
    return !GetActorLocation().Equals(Before, UE_SMALL_NUMBER);
}

void AGardenerOpponent::StepAttack(float Dt, const FVector& PlayerSample)
{
    const auto& Move = Moves[Slot];
    const float Prior = Age;
    Age += Dt;
    const float Turn = FMath::Max(0.f, FMath::Min(Age, Move.TurnSeconds) - Prior);
    TurnTowardPlayer(Turn * Move.TurnRate);
    const auto TravelAt = [&](float At)
    {
        return Travel(Move.Speed, Move.Accel, Move.MoveSeconds, At - Move.MoveAt / Hz);
    };
    const float Distance = TravelAt(Age) - TravelAt(Prior);
    const bool bRush = Move.Skill == 902106;
    const bool bBlocked = bRush && Rush(Distance);
    if (!bRush) Shift(GetActorForwardVector() * Distance);
    const int32 Frame = FMath::FloorToInt(Age * Hz + .0001f);
    AdvanceSourceFrame(Frame);
    // Non-bound attacks stay at their emission pose. Only the charge
    // (90210601 BindLauncher) follows the gardener after the cast.
    AttackTrack.Advance(Age * Hz, FTransform(GetActorRotation(), Feet()), PlayerSample,
        NanamiStrike::PlayerHitRadius, false,
        [this](const NanamiStrike::FWindow& W, int32, int32, const FTransform&)
        {
            if (!Defense->IsDefeated() && Phase == EPhase::Attack && ActiveOriginalSkill == W.Skill)
                Strike(W);
        });
    if (Defense->IsDefeated())
    {
        CancelAttack();
        return;
    }

    // The manifest helpers run on this same 20 Hz timeline. 06 loops visually,
    // but frame zero, its 3-second missile and the frame-60 cue only fire once.
    const bool bFinished = Frame >= Move.Frames;
    int32 Next = 0;
    if (Move.Skill == 902105 && bFinished)
        Next = ResolveCharge(730008, true, true, false, false, false, false);
    else if (bRush)
    {
        const FVector To = Player->GetActorLocation() - GetActorLocation();
        const bool bFront = FVector::DotProduct(GetActorForwardVector(), To) >= 0.;
        const bool bClose = To.SizeSquared2D() <= 500. * 500.;
        Next = ResolveCharge(bConnected ? 730010 : 730009, true, false, bFinished, bFront, bClose, bBlocked);
    }
    else if (Move.Skill == 902108 && Behaviors.Contains(730011))
        Next = ResolveCharge(730011, true, false, false, false, false, false);

    if (Next)
    {
        UE_LOG(LogTemp, Display, TEXT("GARDEN branch from=%d to=%d t=%.3f hit=%d wall=%d"),
            Move.Skill, Next, Age, bConnected, bBlocked);
        if (!StartMove(Next - 902100)) CancelAttack();
    }
    else if (bFinished) CancelAttack();
}

float AGardenerOpponent::TakeDamage(float Amount, const FDamageEvent& Event, AController* Source, AActor* Causer)
{
    auto* Session = Cast<ANanamiTrainingTarget>(GetOwner());
    if (!Session || bDead || !Player.IsValid()) return 0.f;
    const int32 Applied = Session->AcceptDamage(Amount, Source, Causer);
    if (!Applied) return 0.f;
    if (!Session->bPeriodic || Session->IsDefeated())
        React(Lookup(Session->ReceivingMissile()), Session->IsDefeated());
    // Only the real pawn notifies the instigator. No second damage or resource grant on the session.
    return Super::TakeDamage(Applied, Event, Source, Causer);
}

void AGardenerOpponent::React(const FBlow* B, bool bKilled)
{
    if (bKilled)
    {
        if (ActiveOriginalSkill >= 902105) ClearCharge();
        SupplyResolvedDeath();
        // Only the original add-missile notification requests the 902199 effect.
        if (bDeathEffectRequested && !bPausedForCamera && Player.IsValid())
        {
            if (auto* Fx = Player->FindComponentByClass<UNanamiLocalVfxComponent>())
                Fx->PlayReceiverDeath(CastChecked<ANanamiTrainingTarget>(GetOwner())->GetSlot(), Feet(), GetActorQuat());
        }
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
        CancelAttack();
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

void AGardenerOpponent::Advance(float Seconds, bool bAutomatic)
{
    // Visibility is independent of 190873. Reactions and protection continue
    // under the receiver clock even while the cinematic hides the mesh.
    if (!Player.IsValid() || !Defense.IsValid() || Seconds <= 0.f) return;
    // Subdivide hitches so a short-lived contact and the apex of a launch cannot be skipped.
    const float Total = Seconds;
    const FVector StartPlayer = Phase == EPhase::Attack ? PreviousPlayer : Player->GetActorLocation();
    const FVector EndPlayer = Player->GetActorLocation();
    while (Seconds > UE_SMALL_NUMBER)
    {
        const float Dt = FMath::Min(Seconds, 1.f / 60.f);
        ProtectedFor = FMath::Max(0.f, ProtectedFor - Dt);
        if (bAutomatic) BattleTime += Dt;
        const FVector Before = GetActorLocation();
        if (Phase == EPhase::Idle && bAutomatic && !Defense->IsDefeated()) Pursue(Dt);
        if (Phase == EPhase::Attack)
        {
            PreviousPlayer = FMath::Lerp(StartPlayer, EndPlayer, 1.f - (Seconds - Dt) / Total);
            StepAttack(Dt, PreviousPlayer);
        }
        else StepReaction(Dt);
        // Only the visual cycle follows swept displacement. The attack age,
        // cooldowns and the one-shot missile still use the 20 Hz source clock.
        if (StrideCm > 0.f)
            StridePhase = FMath::Fmod(StridePhase + float(FVector::Dist2D(Before, GetActorLocation())) / StrideCm, 1.f);
        Seconds -= Dt;
    }
    SamplePose();
}
