#include "Training/NanamiTrainingTarget.h"
#include "Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.h"
#include "Training/NanamiDefenseComponent.h"
#include "Training/GardenerOpponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/TrainingPlayerController.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Motion/CombatMotionComponent.h"
#include "Sound/SoundWave.h"

namespace
{
    FTransform GroundPose(const ACharacter& Pawn)
    {
        return FTransform(FRotator(0., Pawn.GetActorRotation().Yaw, 0.), Pawn.GetActorLocation());
    }
}

ANanamiTrainingTarget::ANanamiTrainingTarget()
{
    PrimaryActorTick.bCanEverTick = true;
    SetCanBeDamaged(true);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Anchor")));
}

FVector ANanamiTrainingTarget::HitCase() const
{
    // Npc 92210 HitCaseHeight = 1 m. RollCharHeight is a separate joint.
    return (IsValid(Gardener) ? Gardener->Feet() : GetActorLocation()) + FVector::UpVector * 100.;
}

void ANanamiTrainingTarget::Place(ACharacter& Player)
{
    if (Form.IsValid()) Form->OnHoldUnitPaid.RemoveAll(this);
    Attacker = &Player;
    Combat = Player.FindComponentByClass<UCombatComponent>();
    Motion = Player.FindComponentByClass<UCombatMotionComponent>();
    Form = Player.FindComponentByClass<UNanamiFormComponent>();
    Orbs = Player.FindComponentByClass<UNanamiOrbComponent>();
    if (!Combat.IsValid() || !Motion.IsValid() || !Form.IsValid() || !Orbs.IsValid())
    {
        Destroy();
        return;
    }
    if (!Defense.IsValid())
    {
        Defense = UNanamiDefenseComponent::Attach(Player);
        bSparring = FParse::Param(FCommandLine::Get(), TEXT("NanamiSpar"));
    }
    Profile = NanamiStrike::FTrainingProfile::FromOptions(Form->GetRank());
    Form->OnHoldUnitPaid.AddUObject(this, &ThisClass::AccumulateHeat);
    Status = {};
    FieldHits = BurnHits = 0;
    Field = {};
    if (Form->GetFieldCast())
    {
        const double Age = GetWorld()->GetTimeSeconds() - Form->GetFieldStart();
        Field.Cast = Form->GetFieldCast();
        Field.Next = FMath::Clamp(FMath::FloorToInt(Age) + 1, 0, NanamiStrike::FUltimateField::Pulses);
    }
    SetSparring(bSparring);
    // Mesh -> resource payments -> strikes -> buffered transitions.
    AddTickPrerequisiteComponent(Player.GetMesh());
    AddTickPrerequisiteComponent(Form.Get());
    Combat->AddTickPrerequisiteActor(this);
    // Keep the fixed receiver exclusively for unattended regression tests.
    // Legacy training shortcuts and manual T/Y placement always use the real opponent.
#if WITH_DEV_AUTOMATION_TESTS
    const bool bGarden = !(FParse::Param(FCommandLine::Get(), TEXT("NanamiTarget")) &&
        FParse::Param(FCommandLine::Get(), TEXT("unattended")) &&
        !FParse::Param(FCommandLine::Get(), TEXT("NanamiGardener")));
#else
    constexpr bool bGarden = true;
#endif
    if (HitSounds.IsEmpty())
    {
        // Local assets are optional in source-only checkouts. Resolve before the first strike.
        for (int32 Wave : {33, 34, 35, 36, 38, 39})
        {
            const FString Path = FString::Printf(TEXT("/Game/NanamiAudition/02_Hit/Cue%d_Wave%d"), Wave < 38 ? 15024044 : 15024046, Wave);
            auto* Sound = FPackageName::DoesPackageExist(Path) ? LoadObject<USoundWave>(nullptr, *Path) : nullptr;
            HitSounds.Add(Sound);
            // LoadObject alone leaves the first streaming chunk cold on the first hit.
            if (Sound) UGameplayStatics::PrimeSound(Sound);
        }
    }
    auto* PC = Cast<ATrainingPlayerController>(Player.GetController());
    if (Slot && PC && PC->GetOpponent(0)) Camera = PC->GetOpponent(0)->Camera;
    if (!Slot && !Camera.IsValid() && PC && PC->PlayerCameraManager)
        Camera = Cast<UNanamiImpactCamera>(PC->PlayerCameraManager->AddNewCameraModifier(UNanamiImpactCamera::StaticClass()));
    if (!Slot && Camera.IsValid()) Camera->Clear();

    // The additional two offsets belong only to the optional training setup.
    const FVector2D Local = Slot == 1 ? FVector2D(115., -216.) :
        Slot == 2 ? FVector2D(82., 325.) : FVector2D(185., bGarden ? 64. : 84.);
    FVector Position = GroundPose(Player).TransformPosition({Local.X, Local.Y, -Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()});
    if (bGarden)
    {
        // The player and the opponent share a training floor. A trace from
        // 80 cm above the feet can start inside a transient effect or a hit volume.
        // Even on a mid-air reset, never inherit the launch height of either pawn.
        const auto* Movement = Player.GetCharacterMovement();
        if (IsValid(Gardener)) Position.Z = Gardener->FloorHeight();
        else if (Movement && Movement->CurrentFloor.IsWalkableFloor())
            Position.Z = Movement->CurrentFloor.HitResult.ImpactPoint.Z + 2.;
        else
        {
            FHitResult Ground;
            const FCollisionQueryParams Query(SCENE_QUERY_STAT(GardenerGround), false, &Player);
            if (GetWorld()->LineTraceSingleByObjectType(Ground, Position + FVector::UpVector * 80.,
                Position - FVector::UpVector * 800., FCollisionObjectQueryParams(ECC_WorldStatic), Query) &&
                Ground.IsValidBlockingHit() && Ground.ImpactNormal.Z > .7)
                Position.Z = Ground.ImpactPoint.Z + 2.;
        }
    }
    SetActorLocationAndRotation(Position, (Player.GetActorLocation() - Position).GetSafeNormal2D().Rotation());
    if (bGarden && !PlaceGardener(Position))
    {
        UE_LOG(LogTemp, Error, TEXT("GARDEN supply missing; check 92210 mesh, corrected clips and plugin runtime files"));
        Destroy();
        return;
    }
    HP = MaxHP;
    FeedbackVfx = Player.FindComponentByClass<UNanamiLocalVfxComponent>();
    if (FeedbackVfx.IsValid()) FeedbackVfx->ResetFeedback(false, Slot);
    ++PlacementSerial;
    if (Defense.IsValid() && (!PC || !PC->GetOpponent(1))) Defense->Readout().Clear();
    LastDamageTime = -100.;
    MarkMagic = 0;
    MarkSource = 0;
    DetonateAt = -1.;
    Hits = 0;
    LastSound = -100.;
    ContactClock = {};
    // Repositioning during an attack must not re-award the already consumed frames.
    Instance = Combat->GetActiveInstanceId();
    Section = Combat->GetActiveActionId();
    if (Section == TEXT("YellowHold")) Section = Motion->GetCurrentActionSection();
    Track.Begin(0, GroundPose(Player));
    Lag = {};
    bCinematic = false;
    UE_LOG(LogTemp, Display, TEXT("STRIKE target hp=%d atk=%d pos=%s"), HP, FMath::RoundToInt32(Profile.Attack), *Position.ToString());
    UE_LOG(LogTemp, Display, TEXT("PROFILE hp=%.2f attack=%.2f defense=%.2f incoming=%.5f resistBP=%d reductionBP=%d weapon=%d"),
        Combat->GetMaxLife(), Profile.Attack, Profile.PlayerDefense, Profile.PhysicalScale(),
        Profile.ResistBP, Profile.ReductionBP, Form->HasWeapon512326());
}

void ANanamiTrainingTarget::EndPlay(const EEndPlayReason::Type Reason)
{
    if (FeedbackVfx.IsValid()) FeedbackVfx->ResetFeedback(false, Slot);
    if (!Slot && Defense.IsValid()) Defense->Readout().Clear(false);
    if (IsValid(Gardener)) Gardener->Destroy();
    Gardener = nullptr;
    if (Form.IsValid()) Form->OnHoldUnitPaid.RemoveAll(this);
    if (Combat.IsValid()) Combat->RemoveTickPrerequisiteActor(this);
    if (!Slot && Camera.IsValid())
    {
        Camera->Clear();
        if (auto* PC = Cast<APlayerController>(GetOwner()); PC && PC->PlayerCameraManager)
            PC->PlayerCameraManager->RemoveCameraModifier(Camera.Get());
    }
    Super::EndPlay(Reason);
}

void ANanamiTrainingTarget::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Attacker.IsValid() || !Combat.IsValid() || !Motion.IsValid() || !Orbs.IsValid() || !Form.IsValid() ||
        Attacker->GetController() != GetOwner())
    {
        Destroy();
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    if (IsValid(Gardener))
    {
        const double MatrixStart = Defense.IsValid() ? Defense->MatrixStartedAt() : -1.;
        Gardener->SyncMatrixOutline(MatrixStart >= 0. ? Now - MatrixStart : -1.);
    }
    if (Defense.IsValid() && Defense->IsDefeated())
    {
        Status = {};
        if (FeedbackVfx.IsValid()) FeedbackVfx->SyncReceiverEffects(Slot, FVector::ZeroVector, false, false, false);
        MarkMagic = 0;
        WarningLeft = 0.f;
        return;
    }
    if (HP <= 0 && !bCinematic && Now - DefeatedAt >= 2.)
    {
        // 1055210: only the last opponent's accumulator crosses a natural respawn.
        // A manual placement or player reset clears it, along with all timed debuffs.
        const auto Inherited = Status.Heat;
        Place(*Attacker.Get());
        Status.Heat = Inherited;
        return;
    }
    const bool bHadLag = Lag.IsActive();
    auto Clock = ContactClock;
    ContactClock.DiscardThrough(Now);
    if (Defense.IsValid()) Defense->ApplyReceiverTime(Clock);
    Lag.Step(Combat->GetActiveInstanceId(), Combat->GetActiveActionId(), Motion->GetActionMontagePosition(),
        Attacker->GetActorLocation(), GetActorLocation(), HitRadius, Now - DeltaSeconds, Now, Clock);
    const float ReceiverDelta = float(Clock.Seconds(Now - DeltaSeconds, Now));
    if (bHadLag != Lag.IsActive())
        UE_LOG(LogTemp, Display, TEXT("STATUS lag active=%d pos=%.4f rate=%.3f"), Lag.IsActive(), Motion->GetActionMontagePosition(), Clock.RateAt(Now));
    // The first field pulse may land on the frame that returns to gameplay.
    const bool bHide = Form->IsInUltimateCloseUp();
    if (bCinematic != bHide)
    {
        bCinematic = bHide;
        if (Gardener) Gardener->SetPresentationPaused(bHide);
        if (Camera.IsValid()) Camera->Clear();
    }
    AdvanceStatus(DeltaSeconds, Clock);
    if (MarkMagic && HP && Now >= DetonateAt) DetonateMark();
    AdvanceStrikes();
    if (Gardener) UpdateOpponent(ReceiverDelta);
    else UpdatePulses(ReceiverDelta);
    if (Gardener && FeedbackVfx.IsValid())
    {
        const bool bShow = HP > 0 && !bCinematic;
        FeedbackVfx->SyncReceiverEffects(Slot, HitCase(),
            bShow && Status.ArmorLeft > 0., bShow && (Status.ThunderLeft > 0. || Status.FireLeft > 0.), bShow && MarkMagic != 0);
    }
}

FTransform ANanamiTrainingTarget::LimitAttackTravel(const FTransform& WorldMotion) const
{
    if (!HP || !Attacker.IsValid()) return WorldMotion;
    const FVector ToTarget = GetActorLocation() - Attacker->GetActorLocation();
    const double Clearance = Gardener ? AGardenerOpponent::CollisionRadius()
        + Attacker->GetCapsuleComponent()->GetScaledCapsuleRadius() : 112.;
    FTransform Result = WorldMotion;
    Result.SetTranslation(NanamiStrike::LimitTravel(WorldMotion.GetTranslation(), ToTarget, Clearance));
    return Result;
}

void ANanamiTrainingTarget::AdvanceStrikes()
{
    const int64 Active = Combat->GetActiveInstanceId();
    const FName Action = Combat->GetActiveActionId();
    const bool bHold = Action == TEXT("YellowHold");
    const FName Current = bHold ? Motion->GetCurrentActionSection() : Action;
    float Time = Active ? Motion->GetActionMontagePosition() : -1.f;
    if (Active != Instance || Current != Section)
    {
        Instance = Active;
        Section = Current;
        int32 Skill = NanamiStrike::ResolveSkill(Current, Orbs->GetCommittedPings(Active), Form->GetUltimateSkillId());
        if (Current == TEXT("Attack40") && Defense.IsValid() && Defense->EmitsGuardPulse(Active)) Skill = 130824;
        if (Current == TEXT("Attack48") && Form->IsFirstSeparation()) Skill = 130828;
        const FTransform Pose = GroundPose(*Attacker.Get());
        Track.Begin(Skill, Pose);
        if (Gardener) Gardener->BeginGather(Skill, Pose);
        // 13081003 / 13081103 at frame zero: a new opener can detonate the old mark.
        if (HP && MarkMagic && (Skill == 130810 || Skill == 130811) &&
            FVector::DistSquared2D(GetActorLocation(), Pose.TransformPosition({200.,0.,0.})) <= FMath::Square(1000.f + HitRadius))
            DetonateMark();
        // The mark's 13082404 can replace this opener synchronously.
        if (Active != Combat->GetActiveInstanceId()) return;
        if (Active) UE_LOG(LogTemp, Verbose, TEXT("STRIKE begin id=%lld action=%s section=%s skill=%d"),
            Active, *Action.ToString(), *Current.ToString(), Skill);
    }
    if (!Active || Time < 0.f || !HP) return;
    if (bHold)
    {
        float Start, End;
        if (!Motion->GetActionSectionRange(Current, Start, End) || End <= Start) return;
        Time -= Start;
        if (Current == TEXT("Attack44") || Current == TEXT("Attack47")) Time *= 1.5f / (End - Start);
    }
    if (Gardener && Gardener->AdvanceGather(Time * 20.f, GroundPose(*Attacker.Get())))
        SetActorLocation(Gardener->Feet());
    Track.Advance(Time * 20.f, GroundPose(*Attacker.Get()), GetActorLocation(), HitRadius, Form->IsEnhancedAxeAction(Active),
        [this](const NanamiStrike::FWindow& W, int32 Frame, int32 Index, const FTransform& Emitter)
        {
            if (HP && Combat->GetActiveInstanceId() == Instance) Contact(W, Frame, Index, Emitter);
        });
    if (Gardener && HP && Combat->GetActiveInstanceId() == Instance && Gardener->AdvancePull(Time * 20.f))
        SetActorLocation(Gardener->Feet());
}

void ANanamiTrainingTarget::Contact(const NanamiStrike::FWindow& Original, int32 Frame, int32 Index, const FTransform& Emitter)
{
    // 190823/190824 read 13081016 on the launcher. Select the actual
    // level-18 Magic row before running modifiers, ignition or feedback.
    auto W = Original;
    if (W.Skill == 130837 && W.Magic == 130889) W.Magic = 180846;
    if (Form->HasWeapon512326() && (W.Magic == 130889 || W.Magic == 130890 || W.Magic == 180846))
    {
        W.Magic = W.Magic == 130890 ? 130897 : (W.Skill == 130837 ? 180847 : 130896);
        W.Ratio = 88889;
    }
    // The S/SS/SSS axe bonus belongs only to the additional ray, never to the normal strike.
    const bool bOrdinaryAxe = W.Skill >= 130853 && W.Skill <= 130856 && !W.IsExtra();
    const int32 BurnStacks = Status.Heat.Stacks();
    const int32 Bonus = bOrdinaryAxe || bResolvingMark ? 0 : Form->GetResourceBonusPercent(Instance, BurnStacks);
    const auto Mods = Status.BeforeDamage(W.Magic, Form->HasSSS());
    ACharacter* Player = Attacker.Get();
    AActor* Receiver = Gardener ? static_cast<AActor*>(Gardener.Get()) : this;
    TGuardValue<int32> ScopedMissile(CurrentMissile, W.Missile);
    TGuardValue<FVector> Forward(ImpactForward, Emitter.GetUnitAxis(EAxis::X));
    TGuardValue<FVector> CenterPoint(ImpactCenter, Emitter.TransformPosition(FVector(W.Offset,0.,0.)));
    const int32 Landed = FMath::RoundToInt(UGameplayStatics::ApplyDamage(Receiver, W.Damage(Profile.Attack, Bonus, Mods.Shred, Mods.Armor, Profile.ResistBP, Profile.ReductionBP),
        Player->GetController(), bResolvingMark ? Receiver : Player, UDamageType::StaticClass()));
    if (Landed <= 0) return;
    if (!bResolvingMark) Form->OnDamageLanded(Instance, W.Magic);
    // The conversion follows the hit in each missile's magic list, even on a kill.
    if (W.Magic == 130890 || W.Magic == 130897) Status.Heat.Ignite();
    if (HP && (W.Missile == 13081102 || W.Missile == 13081002))
    {
        MarkSource = Instance;
        MarkMagic = W.Skill == 130811 ? 130886 : 130888;
        DetonateAt = GetWorld()->GetTimeSeconds() + .7;
    }
    ++Hits;
    // Npc 92210 RollCharHeight 15000 is independent of the HitCase height.
    if (Defense.IsValid())
    {
        const auto Kind = NanamiStrike::IsFireDamage(W.Magic) ? NanamiStrike::ERoll::Fire : NanamiStrike::ERoll::Electric;
        Defense->Readout().Add(GetWorld()->GetTimeSeconds(), Kind, Landed, GetActorLocation() + FVector::UpVector * 150., true, !bCinematic);
    }
    if (!bCinematic)
    {
        // One attacker montage and one camera. Two simultaneous receiver
        // contacts must never multiply the same hit stop or double the sound.
        auto* PC = Cast<ATrainingPlayerController>(GetOwner());
        auto* Shared = PC && PC->GetOpponent(0) ? PC->GetOpponent(0) : this;
        Shared->PlayImpact(W);
        // Each target owns its own receiver clock. Multiple contacts on one
        // frame merge on the attacker's clock without stacking duration.
        const auto Timing = NanamiStrike::ContactTiming(W.Missile);
        if (Timing.Launcher.Frames && Defense.IsValid() && Combat->GetActiveInstanceId() == Instance)
            Defense->HitStop(Timing.Launcher.Rate, Timing.Launcher.Frames);
        if (HP && Timing.Receiver.Frames)
        {
            const double Now = GetWorld()->GetTimeSeconds();
            ContactClock.Slow(Now, Now + Timing.Receiver.Frames / 20., Timing.Receiver.Rate);
        }
        if (Timing.Launcher.Frames || Timing.Receiver.Frames)
            UE_LOG(LogTemp, Verbose, TEXT("CONTACT time missile=%d launcher=%.2fx%d receiver=%.2fx%d"),
                W.Missile, Timing.Launcher.Rate, Timing.Launcher.Frames, Timing.Receiver.Rate, Timing.Receiver.Frames);
        if (HP && Gardener && (W.Missile == 13081302 || W.Missile == 13081402 || W.Missile == 13081502))
        {
            Gardener->PullOnHit(Frame, ImpactCenter);
            SetActorLocation(Gardener->Feet());
        }
        if (Gardener && FeedbackVfx.IsValid())
            FeedbackVfx->PlayContact(Slot, W.Missile, Gardener->Feet(), ImpactForward);
    }
    UE_LOG(LogTemp, Display, TEXT("STRIKE hit id=%lld skill=%d missile=%d frame=%d n=%d magic=%d rate=%d bonus=%d damage=%d hp=%d hits=%d sp=%d shred=%d armor=%d layers=%d burning=%d"),
        bResolvingMark ? MarkSource : Instance, W.Skill, W.Missile, Frame, Index, W.Magic, W.Ratio, Bonus, Landed, HP, Hits, Combat->GetUltimateSP(),
        Mods.Shred, Mods.Armor, BurnStacks, Status.Heat.IsBurning());
}

// 130818 / 64262–64277: the mark belongs to the receiver. In particular, releasing
// a basic attack while the mark pops must not give that basic attack a free SP.
void ANanamiTrainingTarget::DetonateMark()
{
    TGuardValue<bool> Guard(bResolvingMark, true);
    const NanamiStrike::FWindow Pulse{130824, 13082405, MarkMagic, 0, 2, 0, 1, 2, 50, 0, 0, 0, 10000, 0, 30, 150, 15};
    MarkMagic = 0;
    if (Gardener && FeedbackVfx.IsValid() && !bCinematic)
        FeedbackVfx->PlayMarkBurst(Slot, HitCase());
    Contact(Pulse, 0, 1, GroundPose(*Attacker.Get()));
    const bool bInRange = FVector::DistSquared2D(Attacker->GetActorLocation(), GetActorLocation()) <=
        FMath::Square(400.f + NanamiStrike::PlayerHitRadius);
    const bool bGuarded = bInRange && Orbs->TryGuardContact(Attacker.Get(), 13082404);
    UE_LOG(LogTemp, Display, TEXT("STRIKE mark id=%lld magic=%d guard=%d"), MarkSource, Pulse.Magic, bGuarded);
}

float ANanamiTrainingTarget::TakeDamage(float Amount, const FDamageEvent& Event, AController* Source, AActor* Causer)
{
    if (Gardener) return 0.f;
    const int32 Applied = AcceptDamage(Amount, Source, Causer);
    return Applied ? Super::TakeDamage(Applied, Event, Source, Causer) : 0.f;
}

int32 ANanamiTrainingTarget::AcceptDamage(float Amount, AController* Source, AActor* Causer)
{
    const AActor* Receiver = Gardener ? static_cast<AActor*>(Gardener.Get()) : this;
    if (!Attacker.IsValid() || ((bResolvingMark || bPeriodic) ? Causer != Receiver : Causer != Attacker.Get()) || Source != Attacker->GetController() ||
        !FMath::IsFinite(Amount) || Amount <= 0.f || HP <= 0) return 0;
    const int32 Applied = FMath::RoundToInt(FMath::Min(Amount, float(HP)));
    if (!Applied) return 0;
    HP -= Applied;
    LastDamageTime = GetWorld()->GetTimeSeconds();
    if (!HP)
    {
        DefeatedAt = LastDamageTime;
        if (auto* PC = Cast<ATrainingPlayerController>(GetOwner())) PC->OnOpponentDefeated(Slot);
        MarkMagic = 0;
        WarningLeft = 0.f;
    }
    return Applied;
}

void ANanamiTrainingTarget::AccumulateHeat()
{
    if (!HP || !Attacker.IsValid() || !Form.IsValid() || (Defense.IsValid() && Defense->IsDefeated())) return;
    // 13083103 -> 190825 -> 130829 / 130831. A miss spends star energy but gives no stacks.
    static constexpr NanamiStrike::FWindow Gauge{0, 13083103, 0, 0, 2, 0, 1, 2, 500, 0, 200, 1, 0, 0, 0, 0, 0};
    const bool bInside = Gauge.Contains(GroundPose(*Attacker.Get()), GetActorLocation(), HitRadius);
    if (bInside) Status.Heat.Add(Form->HasSSS());
    UE_LOG(LogTemp, Display, TEXT("STATUS heat unit=%d inside=%d layers=%d burning=%d"),
        Form->GetHoldUnits(), bInside, Status.Heat.Stacks(), Status.Heat.IsBurning());
}

void ANanamiTrainingTarget::AdvanceStatus(float DeltaSeconds, const NanamiStrike::FReceiverClock& Clock)
{
    // 190846 -> 190873 slows the receiver to 1% during time lag. Weapon lifetime
    // is world time, independent of either pawn's animation and hit-stop.
    const double Start = GetWorld()->GetTimeSeconds() - DeltaSeconds;
    double Cursor = 0.;
    auto AdvanceTo = [&](double At)
    {
        const double Step = Clock.Seconds(Start + Cursor, Start + At);
        Cursor = At;
        if (!HP || Step <= 0.) return;
        Status.Advance(Step, [this](int32 BurnStacks)
        {
            if (HP) ApplyPeriodic(200213, BurnStacks * 3000, ++BurnHits);
        });
    };
    const double Age = GetWorld()->GetTimeSeconds() - Form->GetFieldStart();
    Field.Advance(Form->GetFieldCast(), Age, [&](int32 Pulse)
    {
        // Interleave the two clocks. A late field tick cannot grant armor
        // retroactively to a burn earlier in the same rendered frame.
        AdvanceTo(FMath::Clamp(DeltaSeconds - (Age - Pulse), Cursor, double(DeltaSeconds)));
        if (!HP || FVector::DistSquared2D(GetActorLocation(), Form->GetFieldCenter()) > FMath::Square(9900.f + HitRadius)) return;
        ++FieldHits;
        ApplyPeriodic(Form->IsFieldFire() ? 130893 : 130894, 5000, Pulse + 1);
    });
    AdvanceTo(DeltaSeconds);
}

void ANanamiTrainingTarget::ApplyPeriodic(int32 Magic, int32 Ratio, int32 Ordinal)
{
    const auto Mods = Status.BeforeDamage(Magic, Form->HasSSS(), Form->HasWeapon512326());
    NanamiStrike::FWindow Pulse{};
    Pulse.Ratio = Ratio;
    const int32 Amount = Pulse.Damage(Profile.Attack, 0, Mods.Shred, Mods.Armor, Profile.ResistBP, Profile.ReductionBP);
    // Route through the same HP/death path. A periodic effect is not a player
    // strike and cannot grant SP, ping, interrupt, shake, freeze or replay sound.
    AActor* Receiver = Gardener ? static_cast<AActor*>(Gardener.Get()) : this;
    TGuardValue<bool> Guard(bPeriodic, true);
    const int32 Landed = FMath::RoundToInt(UGameplayStatics::ApplyDamage(Receiver, Amount,
        Attacker->GetController(), Receiver, UDamageType::StaticClass()));
    if (Defense.IsValid())
    {
        using NanamiStrike::ERoll;
        const ERoll Kind = Magic == 200213 ? ERoll::BurnDamage : (NanamiStrike::IsFireDamage(Magic) ? ERoll::Fire : ERoll::Electric);
        Defense->Readout().Add(GetWorld()->GetTimeSeconds(), Kind, Landed, GetActorLocation() + FVector::UpVector * 150., false, !bCinematic);
    }
    if (Landed > 0 && Magic != 200213 && Gardener && FeedbackVfx.IsValid() && !bCinematic)
        FeedbackVfx->PlayContact(Slot, Form->IsFieldFire() ? 13083815 : 13083615, Gardener->Feet(), Attacker->GetActorForwardVector());
    UE_LOG(LogTemp, Display, TEXT("STATUS tick magic=%d n=%d rate=%d shred=%d armor=%d damage=%d hp=%d hits=%d sp=%d"),
        Magic, Ordinal, Ratio, Mods.Shred, Mods.Armor, Landed, HP, Hits, Combat->GetUltimateSP());
}
