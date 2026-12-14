#pragma once

#include "CoreMinimal.h"

class AActor;

namespace NanamiActionAudio
{
    void OnStarted(AActor& Owner, FName ActionId, int64 InstanceId);
}
