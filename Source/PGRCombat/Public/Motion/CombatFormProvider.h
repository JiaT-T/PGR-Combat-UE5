#pragma once

#include "UObject/Interface.h"
#include "CombatFormProvider.generated.h"

UINTERFACE(MinimalAPI, Blueprintable)
class UCombatFormProvider : public UInterface
{
    GENERATED_BODY()
};

// 一个角色可在一个组件上提供当前形态。返回 None 时使用默认动作表。
class PGRCOMBAT_API ICombatFormProvider
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Combat|Motion")
    FName GetCombatFormKey() const;
};
