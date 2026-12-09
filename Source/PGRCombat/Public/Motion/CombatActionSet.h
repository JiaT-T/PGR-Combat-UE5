#pragma once

#include "Engine/DataAsset.h"
#include "CombatActionSet.generated.h"

class UCombatMontageAbility;

USTRUCT(BlueprintType)
struct PGRCOMBAT_API FCombatFormActionOverrides
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Actions")
    TMap<FName, TSubclassOf<UCombatMontageAbility>> Abilities;
};

UCLASS(BlueprintType)
class PGRCOMBAT_API UCombatActionSet : public UDataAsset
{
    GENERATED_BODY()

public:
    // 默认形态和形态共用的动作。每条 Ability 配置完整的播放与窗口数据。
    UPROPERTY(EditAnywhere, Category = "Actions")
    TMap<FName, TSubclassOf<UCombatMontageAbility>> Abilities;

    // 每个形态只填写需要替换的动作，键与本角色形态组件返回的名称一致。
    UPROPERTY(EditAnywhere, Category = "Actions")
    TMap<FName, FCombatFormActionOverrides> FormOverrides;

    UFUNCTION(BlueprintPure, Category = "Actions")
    TSubclassOf<UCombatMontageAbility> FindAbilityClass(FName ActionId, FName FormKey) const;
};
