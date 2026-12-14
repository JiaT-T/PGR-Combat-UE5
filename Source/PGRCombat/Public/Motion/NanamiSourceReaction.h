#pragma once
#include "Kismet/BlueprintFunctionLibrary.h"
#include "NanamiSourceReaction.generated.h"
class ACharacter;
class UAnimMontage;
class UAnimSequence;
UCLASS()
class PGRCOMBAT_API UNanamiSourceReaction : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Nanami|Source Reaction", meta=(DisplayName="Play Already Resolved Nanami Hit (Idle Only)"))
    static UAnimMontage* TryPlayResolvedHit(ACharacter* Character, int32 OriginalAnimatorActionId);
    static UAnimSequence* FindResolvedSequence(int32 OriginalAnimatorActionId, bool bAxe);
};
