#include "NanamiActionAudio.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Character/PGRCombatCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogNanamiAudio, Log, All);

namespace
{
    struct FCueSlot
    {
        int32 Cue;
        int32 Wave;
        const TCHAR* Language;
        // Set only after reviewing the dry master for this exact bank wave.
        const TCHAR* ReviewedSoundWave;
    };

    struct FStartRoute
    {
        FName Action;
        int32 SourceSkill;
        const TCHAR* SourceEvent;
        FCueSlot Slot;
    };

    // OnSkill and the two frame-zero clocks below are valid at a confirmed montage start.
    // Projectile birth/contact and later animation frames need their own event owners.
    constexpr FCueSlot FirstAttackVoice {254081, 82, TEXT("zh"), nullptr};
    const FStartRoute Routes[] = {
        {TEXT("Attack01"), 130801, TEXT("OnSkill"), FirstAttackVoice},
        {TEXT("Attack61"), 130853, TEXT("OnSkill"), FirstAttackVoice},
        {TEXT("Attack04"), 130804, TEXT("Animation:0s"), {15024005, 18, TEXT("sfx"), nullptr}},
        {TEXT("Attack51"), 130837, TEXT("OnSkill"), {254071, 70, TEXT("zh"), TEXT("/Game/Characters/Nanami/Startrail/Audio/Voice/ZH/SW_v_QiShiMX_053_01.SW_v_QiShiMX_053_01")}},
        {TEXT("Attack51"), 130837, TEXT("SkillEffect:f0"), {15024041, 64, TEXT("sfx"), nullptr}},
        {TEXT("Attack52"), 130836, TEXT("OnSkill"), {254072, 71, TEXT("zh"), TEXT("/Game/Characters/Nanami/Startrail/Audio/Voice/ZH/SW_v_QiShiMX_053_02.SW_v_QiShiMX_053_02")}},
        {TEXT("Attack52"), 130836, TEXT("SkillEffect:f0"), {15024042, 65, TEXT("sfx"), nullptr}},
    };
}

void NanamiActionAudio::OnStarted(AActor& Owner, FName ActionId, int64 InstanceId)
{
    static const bool bRequested = FParse::Param(FCommandLine::Get(), TEXT("audio"));
    if (!bRequested)
    {
        return;
    }

    const UWorld* World = Owner.GetWorld();
    APGRCombatCharacter* Character = Cast<APGRCombatCharacter>(&Owner);
    if (!World || World->WorldType != EWorldType::Game || World->GetNetMode() != NM_Standalone
        || !Character || !Character->IsPlayerControlled() || !IsValid(Character->GetMesh()))
    {
        return;
    }

    UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
    const UAnimMontage* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
    if (!Montage || !FMath::IsNearlyZero(Anim->Montage_GetPosition(Montage))
        || Montage->GetOutermost()->GetName() != TEXT("/Game/Characters/Nanami/Startrail/Animation/Montages/AM_Equipped") + ActionId.ToString())
    {
        return;
    }

    for (const FStartRoute& Route : Routes)
    {
        if (Route.Action != ActionId)
        {
            continue;
        }
        const FCueSlot& Slot = Route.Slot;
        const TCHAR* Status = TEXT("no-reviewed-wave");
        if (Slot.ReviewedSoundWave && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(Slot.ReviewedSoundWave))))
        {
            USoundWave* Wave = LoadObject<USoundWave>(nullptr, Slot.ReviewedSoundWave);
            const bool bSpawned = Wave && Wave->IsOneShot() && UGameplayStatics::SpawnSoundAttached(
                Wave, Character->GetMesh(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
                EAttachLocation::KeepRelativeOffset, true);
            Status = bSpawned ? TEXT("submitted") : TEXT("spawn-failed");
        }
        else if (Slot.ReviewedSoundWave)
        {
            Status = TEXT("local-wave-absent");
        }
        UE_LOG(LogNanamiAudio, Display, TEXT("Action=%s Instance=%lld Montage=%s Skill=%d Event=%s Cue=%d Wave=%d Lang=%s Result=%s"),
            *ActionId.ToString(), InstanceId, *Montage->GetName(), Route.SourceSkill, Route.SourceEvent,
            Slot.Cue, Slot.Wave, Slot.Language, Status);
    }
}
