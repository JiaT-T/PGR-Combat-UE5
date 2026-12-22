#include "NanamiActionAudio.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Character/PGRCombatCharacter.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogNanamiAudio, Log, All);

namespace
{
    constexpr TCHAR MontageRoot[] = TEXT("/Game/Characters/Nanami/Startrail/Animation/Montages/");
    constexpr TCHAR SoundRoot[] = TEXT("/Game/NanamiAudition/01_Action/");

    struct FRoute
    {
        const TCHAR* Action;
        const TCHAR* Montage;
        int32 SourceSkill;
        float Seconds;
        const TCHAR* SourceEvent;
        int32 Cue;
        int32 Wave;
        const TCHAR* Voice = nullptr;
        const TCHAR* Section = nullptr;
    };

    // Skill request frames use the source's 20 Hz clock. Clip events use their own seconds.
    // Projectile rows below are spawn audio for identified visual/projectile emissions, not hit audio.
    const FRoute Routes[] = {
        {TEXT("Attack01"), TEXT("AM_EquippedAttack01"), 130801, 0.f, TEXT("Spawn:13080103"), 15024001, 11},
        {TEXT("Attack02"), TEXT("AM_EquippedAttack02"), 130802, 0.f, TEXT("Spawn:13080204"), 15024002, 12},
        {TEXT("Attack03"), TEXT("AM_EquippedAttack03"), 130803, 0.f, TEXT("Spawn:13080304"), 15024003, 13},
        {TEXT("Attack03"), TEXT("AM_EquippedAttack03"), 130803, 27.f/20.f, TEXT("Spawn:13080306"), 15024054, 182},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, 0.f, TEXT("Animation:f0"), 15024005, 18},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, 0.f, TEXT("SkillEffect:f0"), 15024006, 16},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, .6f, TEXT("Animation:f18"), 15024007, 15},
        {TEXT("Attack11"), TEXT("AM_EquippedAttack11"), 130811, 3.f/20.f, TEXT("ProjectileSpawn:f3"), 15024017, 48},
        {TEXT("Attack11"), TEXT("AM_EquippedAttack11"), 130811, 5.f/20.f, TEXT("SkillEffect:f5"), 15024018, 47},
        {TEXT("Attack12"), TEXT("AM_EquippedAttack12"), 130807, 0.f, TEXT("SkillEffect:f0"), 15024019, 51},
        {TEXT("Attack12"), TEXT("AM_EquippedAttack12"), 130807, 0.f, TEXT("ProjectileSpawn:f0"), 15024020, 50},
        {TEXT("Attack12"), TEXT("AM_EquippedAttack12"), 130807, 11.f/20.f, TEXT("ProjectileSpawn:f11"), 15024032, 58},
        {TEXT("Attack21"), TEXT("AM_EquippedAttack21"), 130810, 2.f/20.f, TEXT("SkillEffect:f2"), 15024022, 42},
        {TEXT("Attack22"), TEXT("AM_EquippedAttack22"), 130813, 0.f, TEXT("ProjectileSpawn:f0"), 15024023, 43},
        {TEXT("YellowSwordToAxe"), TEXT("AM_YellowTapSwordToAxe"), 130816, 0.f, TEXT("Attack31:Animation:f0"), 15024034, 62},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130830, 3.f/20.f, TEXT("Attack43:ProjectileSpawn:f3"), 15024027, 52, nullptr, TEXT("Attack43")},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130832, 0.f, TEXT("Attack45:Animation:f0"), 15024029, 54, nullptr, TEXT("Attack45")},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130833, 8.f/20.f, TEXT("Spawn:13083307"), 15024030, 55, nullptr, TEXT("Attack46")},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130835, 0.f, TEXT("Attack48:ProjectileSpawn:f0"), 15024032, 58, nullptr, TEXT("Attack48")},
        {TEXT("DodgeTravel"), TEXT("AM_SwordDodgeTravel"), 130817, 0.f, TEXT("Move1:ProjectileSpawn:f0"), 15024036, 1},
        {TEXT("DodgeBack"), TEXT("AM_SwordDodgeBack"), 130818, 0.f, TEXT("Move2:ProjectileSpawn:f0"), 15024037, 2},
        {TEXT("DodgeTravel"), TEXT("AM_AxeDodgeTravel"), 130843, 0.f, TEXT("Move1:ProjectileSpawn:f0"), 15024036, 1},
        {TEXT("DodgeBack"), TEXT("AM_AxeDodgeBack"), 130844, 0.f, TEXT("Move2:ProjectileSpawn:f0"), 15024037, 2},
        // 130846 Key[3] requests Atk42Fuzi on WeaponCase3. Attack64 requests the same effect at frame zero.
        {TEXT("Attack42"), TEXT("AM_EquippedAttack42"), 130846, 4.f/20.f, TEXT("SkillEffect:f4"), 15024025, 61},
        {TEXT("Attack51"), TEXT("AM_EquippedAttack51"), 130837, 0.f, TEXT("OnSkill"), 254071, 70, TEXT("/Game/Characters/Nanami/Startrail/Audio/Voice/ZH/SW_v_QiShiMX_053_01.SW_v_QiShiMX_053_01")},
        {TEXT("Attack51"), TEXT("AM_EquippedAttack51"), 130837, 0.f, TEXT("SkillEffect:f0"), 15024041, 64},
        {TEXT("Attack52"), TEXT("AM_EquippedAttack52"), 130836, 0.f, TEXT("OnSkill"), 254072, 71, TEXT("/Game/Characters/Nanami/Startrail/Audio/Voice/ZH/SW_v_QiShiMX_053_02.SW_v_QiShiMX_053_02")},
        {TEXT("Attack52"), TEXT("AM_EquippedAttack52"), 130836, 0.f, TEXT("SkillEffect:f0"), 15024042, 65},
        {TEXT("Attack61"), TEXT("AM_EquippedAttack61"), 130853, 4.f/20.f, TEXT("ProjectileSpawn:f4"), 15024009, 20},
        {TEXT("Attack62"), TEXT("AM_EquippedAttack62"), 130854, 5.f/20.f, TEXT("ProjectileSpawn:f5"), 15024010, 21},
        {TEXT("Attack63"), TEXT("AM_EquippedAttack63"), 130855, 0.f, TEXT("ProjectileSpawn:f0"), 15024011, 22},
        {TEXT("Attack64"), TEXT("AM_EquippedAttack64"), 130856, 0.f, TEXT("SkillEffect:f0"), 15024025, 61},
        {TEXT("Attack64"), TEXT("AM_EquippedAttack64"), 130856, 16.f/20.f, TEXT("Spawn:13085610"), 15024016, 27},
    };

    APGRCombatCharacter* GetAudioPlayer(AActor& Owner)
    {
        static const bool bRequested = FParse::Param(FCommandLine::Get(), TEXT("audio"));
        UWorld* World = Owner.GetWorld();
        APGRCombatCharacter* Character = Cast<APGRCombatCharacter>(&Owner);
        return bRequested && World && World->IsGameWorld() && World->GetNetMode() == NM_Standalone
            && Character && Character->IsPlayerControlled() && Character->GetMesh() ? Character : nullptr;
    }

    void Play(APGRCombatCharacter& Character, const FRoute& Route, int64 InstanceId, float Position)
    {
        const FString Name = FString::Printf(TEXT("Cue%d_Wave%d"), Route.Cue, Route.Wave);
        const FString Path = Route.Voice ? FString(Route.Voice) : FString(SoundRoot) + Name + TEXT(".") + Name;
        USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path);
        const bool bSpawned = Wave && Wave->IsOneShot() && UGameplayStatics::SpawnSoundAttached(
            Wave, Character.GetMesh(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
            EAttachLocation::KeepRelativeOffset, true);
        UE_LOG(LogNanamiAudio, Display, TEXT("Action=%s Instance=%lld Skill=%d Event=%s Cue=%d Wave=%d At=%.3f Position=%.3f Result=%s"),
            Route.Action, InstanceId, Route.SourceSkill, Route.SourceEvent, Route.Cue, Route.Wave, Route.Seconds, Position,
            bSpawned ? TEXT("submitted") : TEXT("spawn-failed"));
    }

    struct FTimedRoute
    {
        const FRoute* Route;
        float Position;
        FName Section;
        FName NaturalNext = NAME_None;
    };

    struct FPending
    {
        TWeakObjectPtr<APGRCombatCharacter> Character;
        TWeakObjectPtr<UCombatComponent> Combat;
        TWeakObjectPtr<UAnimInstance> Anim;
        int64 CombatId = 0;
        int32 MontageId = INDEX_NONE;
        float LastPosition = 0.f;
        TArray<FTimedRoute, TInlineAllocator<4>> Routes;
    };

    void Advance(const TSharedRef<FPending>& State)
    {
        APGRCombatCharacter* Character = State->Character.Get();
        UCombatComponent* Combat = State->Combat.Get();
        UAnimInstance* Anim = State->Anim.Get();
        if (!Character || !Character->IsPlayerControlled() || !Combat
            || Combat->GetActiveInstanceId() != State->CombatId || !Anim || !Character->GetWorld())
        {
            return;
        }
        const FAnimMontageInstance* Playback = Anim->GetMontageInstanceForID(State->MontageId);
        if (!Playback || !Playback->IsActive())
        {
            return;
        }
        const float Position = Playback->GetPosition();
        if (Position < State->LastPosition)
        {
            return;
        }
        while (!State->Routes.IsEmpty() && State->Routes[0].Position <= Position)
        {
            const FTimedRoute Timed = State->Routes[0];
            State->Routes.RemoveAt(0);
            const FName CurrentSection = Playback->GetCurrentSection();
            const bool bNaturalBoundary = !Timed.NaturalNext.IsNone() && CurrentSection == Timed.NaturalNext
                && State->LastPosition < Timed.Position && Position - State->LastPosition <= .1f;
            if (Timed.Section.IsNone() || CurrentSection == Timed.Section || bNaturalBoundary)
            {
                Play(*Character, *Timed.Route, State->CombatId, Position);
            }
        }
        State->LastPosition = Position;
        if (!State->Routes.IsEmpty())
        {
            Character->GetWorld()->GetTimerManager().SetTimerForNextTick(
                FTimerDelegate::CreateWeakLambda(Character, [State] { Advance(State); }));
        }
    }
}

void NanamiActionAudio::OnEnhancedAxeEffect(AActor& Owner, FName ActionId, const FString& Clip, int32 MontageId)
{
    // 1015607 → 13085511.Effect → Atk63Ex。只跟随强化刀光生成，不订阅普攻起手或伤害。
    static const FRoute Extra = {TEXT("Attack63"), TEXT("AM_EquippedAttack63"), 130855, 0.f,
        TEXT("EffectSpawn:13085511"), 15024015, 26};
    if (ActionId != Extra.Action || Clip != TEXT("Attack63_Ex")) return;
    APGRCombatCharacter* Character = GetAudioPlayer(Owner);
    if (!Character) return;
    UCombatComponent* Combat = Owner.FindComponentByClass<UCombatComponent>();
    UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
    const FAnimMontageInstance* Playback = Anim ? Anim->GetMontageInstanceForID(MontageId) : nullptr;
    if (!Combat || Combat->GetActiveActionId() != ActionId || !Playback || !Playback->IsActive()
        || !Playback->Montage || Playback->Montage->GetOutermost()->GetName() != FString(MontageRoot) + Extra.Montage)
    {
        return;
    }
    Play(*Character, Extra, Combat->GetActiveInstanceId(), Playback->GetPosition());
}

void NanamiActionAudio::OnStarted(AActor& Owner, FName ActionId, int64 InstanceId)
{
    APGRCombatCharacter* Character = GetAudioPlayer(Owner);
    if (!Character)
    {
        return;
    }
    UCombatComponent* Combat = Character->FindComponentByClass<UCombatComponent>();
    UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
    const UAnimMontage* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
    const FAnimMontageInstance* Playback = Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    if (!Combat || !Playback || !FMath::IsNearlyZero(Playback->GetPosition()))
    {
        return;
    }

    TSharedPtr<FPending> Pending;
    const FString Package = Montage->GetOutermost()->GetName();
    for (const FRoute& Route : Routes)
    {
        if (ActionId != Route.Action || Package != FString(MontageRoot) + Route.Montage)
        {
            continue;
        }
        float Position = Route.Seconds;
        const FName Section = Route.Section ? FName(Route.Section) : NAME_None;
        FName NaturalNext = NAME_None;
        if (!Section.IsNone())
        {
            const int32 Index = Montage->GetSectionIndex(Section);
            if (Index == INDEX_NONE)
            {
                continue;
            }
            Position += Montage->GetAnimCompositeSection(Index).GetTime();
            // Attack46's last source frame can coincide with natural entry to Attack47.
            if (Route.SourceSkill == 130833 && Montage->GetSectionIndex(TEXT("Attack47")) != INDEX_NONE)
            {
                const float NextStart = Montage->GetAnimCompositeSection(Montage->GetSectionIndex(TEXT("Attack47"))).GetTime();
                if (FMath::IsNearlyEqual(Position, NextStart, 0.002f))
                {
                    Position = NextStart;
                    NaturalNext = TEXT("Attack47");
                }
            }
        }
        if (Position == 0.f)
        {
            // 两种剑盾必杀共用 Attack51 和起手音源，记录实际分流的源技能。
            FRoute Opening = Route;
            if (Opening.SourceSkill == 130837)
            {
                const auto* Form = Character->FindComponentByClass<UNanamiFormComponent>();
                if (Form && Form->HasBlazingEmblem()) Opening.SourceSkill = 130839;
            }
            Play(*Character, Opening, InstanceId, 0.f);
        }
        else
        {
            if (!Pending)
            {
                Pending = MakeShared<FPending>();
                Pending->Character = Character;
                Pending->Combat = Combat;
                Pending->Anim = Anim;
                Pending->CombatId = InstanceId;
                Pending->MontageId = Playback->GetInstanceID();
            }
            Pending->Routes.Add({&Route, Position, Section, NaturalNext});
        }
    }
    if (Pending)
    {
        Pending->Routes.Sort([](const FTimedRoute& A, const FTimedRoute& B) { return A.Position < B.Position; });
        Character->GetWorld()->GetTimerManager().SetTimerForNextTick(
            FTimerDelegate::CreateWeakLambda(Character, [State = Pending.ToSharedRef()] { Advance(State); }));
    }
}
