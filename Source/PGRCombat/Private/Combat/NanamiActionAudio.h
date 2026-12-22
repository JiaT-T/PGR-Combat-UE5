#pragma once

#include "CoreMinimal.h"

class AActor;
struct FNanamiActionSounds;

namespace NanamiActionAudio
{
    TSharedPtr<FNanamiActionSounds> Prepare(AActor& Owner);
    void OnStarted(AActor& Owner, FName ActionId, int64 InstanceId);
    void OnEnhancedAxeEffect(AActor& Owner, FName ActionId, const FString& Clip, int32 MontageId);
}
