#include "NanamiActionAudio.h"

#include "Animation/AnimInstance.h"
#include "Components/AudioComponent.h"
#include "Audio.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Sound/SoundWaveProcedural.h"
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

// Local playback state lives for the character's lifetime. No voice, stream handle
// or loop crosses travel or possession boundaries.
struct FNanamiActionSounds
{
    TSharedPtr<FStreamableHandle> Preload;
    TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> SpinSamples;
    TWeakObjectPtr<UAudioComponent> Voice;
    TWeakObjectPtr<UAudioComponent> Spin;
    FRandomStream VoiceRandom{static_cast<int32>(FPlatformTime::Cycles())};

    ~FNanamiActionSounds()
    {
        if (Voice.IsValid()) Voice->Stop();
        if (Spin.IsValid()) Spin->Stop();
        if (Preload) Preload->CancelHandle();
    }
};

namespace
{
    FNanamiActionSounds* Bank(AActor& Actor)
    {
        const auto* Form = Actor.FindComponentByClass<UNanamiFormComponent>();
        return Form ? Form->GetActionSounds() : nullptr;
    }

    constexpr int32 SpinRate = 44100;
    constexpr int32 IntroBytes = SpinRate * sizeof(int16) / 2;
    constexpr int32 CycleBytes = SpinRate * sizeof(int16);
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
        // Zero means unconditional. Selector 4 has two children, including a silent leaf on 63/64.
        int32 Branch = 0;
    };

    // Skill request frames use the source's 20 Hz clock. Clip events use their own seconds.
    // Projectile rows below are spawn audio for identified visual/projectile emissions, not hit audio.
    #define ZH_CLIP(Name) TEXT("/Game/Characters/Nanami/Startrail/Audio/Voice/ZH/") TEXT(Name) TEXT(".") TEXT(Name)
    const FRoute Routes[] = {
        // 65117–65149. Section-bound requests are skipped when YellowHold jumps to its exit.
        {TEXT("Attack01"), TEXT("AM_EquippedAttack01"), 130801, 0.f, TEXT("Voice:OnSkill"), 254081, 82,
            ZH_CLIP("SW_v_QiShiMX_061_01"), nullptr, 0},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, 0.f, TEXT("Voice:OnSkill"), 254084, 85,
            ZH_CLIP("SW_v_QiShiMX_062_01"), nullptr, 1},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, 0.f, TEXT("Voice:OnSkill"), 254085, 86,
            ZH_CLIP("SW_v_QiShiMX_062_02"), nullptr, 2},
        {TEXT("Attack61"), TEXT("AM_EquippedAttack61"), 130853, 0.f, TEXT("Voice:OnSkill"), 254081, 82,
            ZH_CLIP("SW_v_QiShiMX_061_01"), nullptr, 0},
        {TEXT("Attack63"), TEXT("AM_EquippedAttack63"), 130855, 0.f, TEXT("Voice:OnSkill"), 254084, 85,
            ZH_CLIP("SW_v_QiShiMX_062_01"), nullptr, 1},
        {TEXT("Attack64"), TEXT("AM_EquippedAttack64"), 130856, 14.f/20.f, TEXT("Voice:OnFrame14"), 254085, 86,
            ZH_CLIP("SW_v_QiShiMX_062_02"), nullptr, 1},
        {TEXT("YellowSwordToAxe"), TEXT("AM_YellowTapSwordToAxe"), 130816, 0.f, TEXT("Voice:OnSkill"), 254066, 65,
            ZH_CLIP("SW_v_QiShiMX_052_03_02"), nullptr, 1},
        {TEXT("YellowSwordToAxe"), TEXT("AM_YellowTapSwordToAxe"), 130816, 0.f, TEXT("Voice:OnSkill"), 254068, 67,
            ZH_CLIP("SW_v_QiShiMX_052_05"), nullptr, 2},
        {TEXT("YellowAxeToSword"), TEXT("AM_YellowTapAxeToSword"), 130812, 0.f, TEXT("Voice:OnSkill"), 254065, 64,
            ZH_CLIP("SW_v_QiShiMX_052_03_01"), nullptr, 1},
        {TEXT("YellowAxeToSword"), TEXT("AM_YellowTapAxeToSword"), 130812, 0.f, TEXT("Voice:OnSkill"), 254085, 86,
            ZH_CLIP("SW_v_QiShiMX_062_02"), nullptr, 2},
        {TEXT("Attack42"), TEXT("AM_EquippedAttack42"), 130846, 0.f, TEXT("Voice:OnSkill"), 254070, 69,
            ZH_CLIP("SW_v_QiShiMX_052_07"), nullptr, 0},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130830, 0.f, TEXT("Voice:OnSkill"), 254067, 66,
            ZH_CLIP("SW_v_QiShiMX_052_04"), TEXT("Attack43"), 0},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130833, 0.f, TEXT("Voice:OnSkill"), 254067, 66,
            ZH_CLIP("SW_v_QiShiMX_052_04"), TEXT("Attack46"), 0},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130835, 0.f, TEXT("Voice:OnSkill"), 254084, 85,
            ZH_CLIP("SW_v_QiShiMX_062_01"), TEXT("Attack48"), 1},
        {TEXT("YellowHold"), TEXT("AM_EquippedYellowHold"), 130835, 0.f, TEXT("Voice:OnSkill"), 254085, 86,
            ZH_CLIP("SW_v_QiShiMX_062_02"), TEXT("Attack48"), 2},
        {TEXT("Attack01"), TEXT("AM_EquippedAttack01"), 130801, 0.f, TEXT("Spawn:13080103"), 15024001, 11},
        {TEXT("Attack02"), TEXT("AM_EquippedAttack02"), 130802, 0.f, TEXT("Spawn:13080204"), 15024002, 12},
        {TEXT("Attack03"), TEXT("AM_EquippedAttack03"), 130803, 0.f, TEXT("Spawn:13080304"), 15024003, 13},
        {TEXT("Attack03"), TEXT("AM_EquippedAttack03"), 130803, 27.f/20.f, TEXT("Spawn:13080306"), 15024054, 182},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, 0.f, TEXT("Animation:f0"), 15024005, 18},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, 0.f, TEXT("SkillEffect:f0"), 15024006, 16},
        {TEXT("Attack04"), TEXT("AM_EquippedAttack04"), 130804, .6f, TEXT("Animation:f18"), 15024007, 15},
        // Guard enters at skill frame 5 (20 Hz). Clip 6540572572246157504 has
        // its own PlaySoundByCueId on sample 8 (30 Hz), once per new instance.
        {TEXT("Attack40"), TEXT("AM_EquippedAttack40"), 130824, 5.f/20.f, TEXT("SkillEffect:f5"), 15024006, 16},
        {TEXT("Attack40"), TEXT("AM_EquippedAttack40"), 130824, 8.f/30.f, TEXT("Animation:f8"), 13088030, 33},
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
        // The regular Attack42 ground break (13084605, !1508290) sounds on spawn, even on a miss.
        {TEXT("Attack42"), TEXT("AM_EquippedAttack42"), 130846, 26.f/20.f, TEXT("ProjectileSpawn:f26"), 15024026, 60},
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

    #undef ZH_CLIP

    const FRoute EnhancedAxeAudioRoutes[] = {
        {TEXT("Attack61"), TEXT("AM_EquippedAttack61"), 130853, 0.f, TEXT("EffectSpawn:13085310"), 15024013, 24},
        {TEXT("Attack62"), TEXT("AM_EquippedAttack62"), 130854, 0.f, TEXT("EffectSpawn:13085413"), 15024014, 25},
        {TEXT("Attack63"), TEXT("AM_EquippedAttack63"), 130855, 0.f, TEXT("EffectSpawn:13085511"), 15024015, 26},
        {TEXT("Attack64"), TEXT("AM_EquippedAttack64"), 130856, 0.f, TEXT("EffectSpawn:13085611"), 15024012, 23},
    };

    FString AudioPath(const FRoute& Route)
    {
        if (Route.Voice) return Route.Voice;
        const FString Name = FString::Printf(TEXT("Cue%d_Wave%d"), Route.Cue, Route.Wave);
        return FString(SoundRoot) + Name + TEXT(".") + Name;
    }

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
        FNanamiActionSounds* Sounds = Bank(Character);
        const FString Path = AudioPath(Route);
        const FSoftObjectPath SoftPath(Path);
        USoundWave* Wave = Cast<USoundWave>(SoftPath.ResolveObject());
#if !UE_BUILD_SHIPPING
        static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("PGRAuditSwitch"));
        if (bTrace && !Wave) UE_LOG(LogNanamiAudio, Verbose, TEXT("PGR_AUDIO_READ cue=%d"), Route.Cue);
#endif
        if (!Wave && FPackageName::DoesPackageExist(SoftPath.GetLongPackageName()))
            Wave = LoadObject<USoundWave>(nullptr, *Path);
        // The fast axe chain stacks base and enhanced tails. Sword 4 and red orbs can layer several events on a single beat.
        // Give those effects headroom without attenuating speech, the loop or the master bus.
        float Volume = 1.f;
        if (!Route.Voice && Route.SourceSkill >= 130853 && Route.SourceSkill <= 130856) Volume = .38f;
        if (!Route.Voice && Route.SourceSkill == 130804) Volume = .62f;
        if (!Route.Voice && (Route.SourceSkill == 130811 || Route.SourceSkill == 130807)) Volume = .57f;
        // The impact overlaps the wheel tail and the voice on both heavy-attack routes.
        if (Route.Cue == 15024026) Volume = .5f;
        UAudioComponent* Playing = Wave && Wave->IsOneShot() ? UGameplayStatics::SpawnSoundAttached(
            Wave, Character.GetMesh(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
            EAttachLocation::KeepRelativeOffset, true, Volume) : nullptr;
        const bool bSpawned = Playing != nullptr;
        if (bSpawned && Route.Voice && Sounds)
        {
            // Prevent a second branch or the next skill from talking over the previous line.
            if (Sounds->Voice.IsValid()) Sounds->Voice->FadeOut(.025f, 0.f);
            Sounds->Voice = Playing;
        }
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

    struct FSpinWindow
    {
        FName Section;
        float Begin;
        float End;
        int32 Skill;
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
        TArray<FSpinWindow, TInlineAllocator<2>> Windows;
        TWeakObjectPtr<UAudioComponent> Loop;
        int32 LoopSkill = 0;

        void StopSpin(float Position)
        {
            if (LoopSkill == 0) return;
            if (Loop.IsValid()) Loop->FadeOut(.015f, 0.f);
            UE_LOG(LogNanamiAudio, Display, TEXT("PGR_SPIN Stop id=%lld skill=%d pos=%.4f"), CombatId, LoopSkill, Position);
            Loop.Reset();
            LoopSkill = 0;
        }

        void UpdateSpin(APGRCombatCharacter& Player, const FAnimMontageInstance& Playback)
        {
            const float Position = Playback.GetPosition();
            const FName Section = Playback.GetCurrentSection();
            Windows.RemoveAll([Position](const FSpinWindow& W){ return Position >= W.End; });
            const FSpinWindow* Current = Windows.FindByPredicate([Position, Section](const FSpinWindow& W)
            {
                return Position >= W.Begin && (W.Section.IsNone() || W.Section == Section);
            });
            if (!Current || Current->Skill != LoopSkill) StopSpin(Position);
            if (!Current || LoopSkill) return;
            auto* Sounds = Bank(Player);
            if (!Sounds || !Sounds->SpinSamples) return;
            const auto Data = Sounds->SpinSamples;
            auto* Wave = NewObject<USoundWaveProcedural>();
            Wave->SetSampleRate(SpinRate);
            Wave->NumChannels = 1;
            Wave->Duration = INDEFINITELY_LOOPING_DURATION;
            // Play the 0.5 s lead-in once. Only the 0.5–1.5 s interval repeats.
            Wave->QueueAudio(Data->GetData(), Data->Num());
            Wave->OnSoundWaveProceduralUnderflow.BindLambda([Data](USoundWaveProcedural* Source, int32)
            {
                Source->QueueAudio(Data->GetData() + IntroBytes, CycleBytes);
            });
            if (Sounds->Spin.IsValid() && Sounds->Spin->IsPlaying()) Sounds->Spin->Stop();
            Loop = UGameplayStatics::SpawnSoundAttached(Wave, Player.GetMesh(), TEXT("WeaponCase3"),
                FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
            LoopSkill = Current->Skill;
            Sounds->Spin = Loop;
            UE_LOG(LogNanamiAudio, Display, TEXT("PGR_SPIN Start id=%lld skill=%d pos=%.4f begin=%.4f end=%.4f Wave=28 Result=%s"),
                CombatId, LoopSkill, Position, Current->Begin, Current->End,
                Loop.IsValid() ? TEXT("submitted") : TEXT("spawn-failed"));
        }
    };

    void Advance(const TSharedRef<FPending>& State)
    {
        APGRCombatCharacter* Character = State->Character.Get();
        UCombatComponent* Combat = State->Combat.Get();
        UAnimInstance* Anim = State->Anim.Get();
        const FAnimMontageInstance* Playback = Anim ? Anim->GetMontageInstanceForID(State->MontageId) : nullptr;
        if (!Character || !Character->IsPlayerControlled() || !Combat || !Character->GetWorld() ||
            Combat->GetActiveInstanceId() != State->CombatId || !Playback || !Playback->IsActive() ||
            Playback->GetPosition() < State->LastPosition)
        {
            State->StopSpin(State->LastPosition);
            return;
        }
        const float Position = Playback->GetPosition();
        if (State->LoopSkill || !State->Windows.IsEmpty()) State->UpdateSpin(*Character, *Playback);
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
        if (!State->Routes.IsEmpty() || !State->Windows.IsEmpty())
        {
            Character->GetWorld()->GetTimerManager().SetTimerForNextTick(
                FTimerDelegate::CreateWeakLambda(Character, [State] { Advance(State); }));
        }
    }
}

TSharedPtr<FNanamiActionSounds> NanamiActionAudio::Prepare(AActor& Owner)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("audio")) || !Owner.GetWorld() ||
        Owner.GetWorld()->GetNetMode() != NM_Standalone || !Owner.IsA<APGRCombatCharacter>()) return {};
    auto Sounds = MakeShared<FNanamiActionSounds>();
    const FString File = FPaths::ProjectContentDir() / TEXT("NanamiAudition/Spinning/Cue15024051_Wave28.wav");
    TArray<uint8> Bytes;
    FWaveModInfo Info;
    if (FFileHelper::LoadFileToArray(Bytes, *File) && Info.ReadWaveInfo(Bytes.GetData(), Bytes.Num()) &&
        *Info.pChannels == 1 && *Info.pBitsPerSample == 16 && *Info.pSamplesPerSec == SpinRate &&
        Info.SampleDataSize == IntroBytes + CycleBytes)
    {
        Sounds->SpinSamples = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>();
        Sounds->SpinSamples->Append(Info.SampleDataStart, Info.SampleDataSize);
    }
    TArray<FSoftObjectPath> Paths;
    const auto Reserve = [&Paths](const FRoute& Route)
    {
        FSoftObjectPath Path(AudioPath(Route));
        if (FPackageName::DoesPackageExist(Path.GetLongPackageName())) Paths.AddUnique(MoveTemp(Path));
    };
    for (const FRoute& Route : Routes) Reserve(Route);
    for (const FRoute& Route : EnhancedAxeAudioRoutes) Reserve(Route);
    if (!Paths.IsEmpty())
    {
        // Holding the UObject alone still leaves a cold streaming chunk on the first play.
        auto Prime = FStreamableDelegateWithHandle::CreateLambda([](TSharedPtr<FStreamableHandle> Loaded)
        {
            if (!Loaded || Loaded->WasCanceled()) return;
#if !UE_BUILD_SHIPPING
            if (FParse::Param(FCommandLine::Get(), TEXT("PGRSkipSoundPrime"))) return;
#endif
            Loaded->ForEachLoadedAsset([](UObject* Object)
            {
                if (USoundWave* Wave = Cast<USoundWave>(Object)) UGameplayStatics::PrimeSound(Wave);
            });
        });
        Sounds->Preload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths), MoveTemp(Prime));
    }
    return Sounds;
}

void NanamiActionAudio::OnEnhancedAxeEffect(AActor& Owner, FName ActionId, const FString& Clip, int32 MontageId)
{
    // The fourth hit's conditional clip is Attack64. Attack64_Ex belongs to the normal attack.
    const int32 Index = ActionId == TEXT("Attack61") ? 0 : ActionId == TEXT("Attack62") ? 1 :
        ActionId == TEXT("Attack63") ? 2 : ActionId == TEXT("Attack64") ? 3 : INDEX_NONE;
    if (Index == INDEX_NONE || Clip != (Index == 3 ? FString(TEXT("Attack64")) : ActionId.ToString() + TEXT("_Ex"))) return;
    const FRoute& Extra = EnhancedAxeAudioRoutes[Index];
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
    const auto* Form = Owner.FindComponentByClass<UNanamiFormComponent>();
    if (Form && Form->IsEnhancedAxeAction(Combat->GetActiveInstanceId()))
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
    float Entry = ActionId == TEXT("Attack40") ? 5.f / 20.f : 0.f;
    if (Playback && ActionId == TEXT("YellowHold") && Playback->GetPosition() > 0.f)
    {
        const int32 Start = Montage->GetSectionIndex(TEXT("Attack46"));
        if (Start == INDEX_NONE) return;
        Entry = Montage->GetAnimCompositeSection(Start).GetTime();
    }
    if (!Combat || !Playback || !FMath::IsNearlyEqual(Playback->GetPosition(), Entry))
    {
        return;
    }

    TSharedPtr<FPending> Pending;
    const FString Package = Montage->GetOutermost()->GetName();
    const auto EnsurePending = [&]() -> FPending&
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
        return *Pending;
    };
    // 190849 lifetime in the active montage. Skipped sections never start a loop.
    const auto Window = [&](int32 Skill, int32 Start, int32 End, FName Section = NAME_None)
    {
        float Origin = 0.f;
        float Limit = Montage->GetPlayLength();
        if (!Section.IsNone())
        {
            const int32 SectionIndex = Montage->GetSectionIndex(Section);
            if (SectionIndex == INDEX_NONE) return;
            Montage->GetSectionStartAndEndTime(SectionIndex, Origin, Limit);
        }
        EnsurePending().Windows.Add({Section, Origin + Start / 20.f, FMath::Min(Origin + End / 20.f, Limit), Skill});
    };
    if (ActionId == TEXT("YellowHold") && Package == FString(MontageRoot) + TEXT("AM_EquippedYellowHold"))
    {
        Window(130831, 0, 30, TEXT("Attack44"));
        Window(130834, 0, 20, TEXT("Attack47"));
    }
    else if (ActionId == TEXT("YellowSwordToAxe") && Package == FString(MontageRoot) + TEXT("AM_YellowTapSwordToAxe"))
        Window(130816, 11, 26);
    else if (Package == FString(MontageRoot) + TEXT("AM_Equipped") + ActionId.ToString())
    {
        if (ActionId == TEXT("Attack61")) Window(130853, 0, 15);
        if (ActionId == TEXT("Attack62")) Window(130854, 0, 30);
        if (ActionId == TEXT("Attack63")) Window(130855, 0, 40);
    }

    FNanamiActionSounds* Sounds = Bank(Owner);
    int32 Choice = 0;
    for (const FRoute& Route : Routes)
    {
        if (ActionId != Route.Action || Package != FString(MontageRoot) + Route.Montage)
        {
            continue;
        }
        if (Route.Branch)
        {
            if (Choice == 0 && Sounds)
            {
                // The table lists two leaves without weights. Keep this roll independent of orbs.
                Choice = Sounds->VoiceRandom.RandRange(1, 2);
#if !UE_BUILD_SHIPPING
                int32 Override = 0;
                if (FParse::Value(FCommandLine::Get(), TEXT("NanamiVoiceBranch="), Override) &&
                    (Override == 1 || Override == 2)) Choice = Override;
#endif
                UE_LOG(LogNanamiAudio, Verbose, TEXT("PGR_VOICE action=%s id=%lld branch=%d"), *ActionId.ToString(), InstanceId, Choice);
            }
            if (Route.Branch != Choice) continue;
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
        if (!Section.IsNone() && Position < Entry) continue;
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
            EnsurePending().Routes.Add({&Route, Position, Section, NaturalNext});
        }
    }
    if (Pending)
    {
        Pending->Routes.Sort([](const FTimedRoute& A, const FTimedRoute& B) { return A.Position < B.Position; });
        Advance(Pending.ToSharedRef());
    }
}
