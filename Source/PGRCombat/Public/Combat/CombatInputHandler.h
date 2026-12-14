#pragma once

#include "Combat/CombatTypes.h"
#include "UObject/Interface.h"
#include "CombatInputHandler.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UCombatInputHandler : public UInterface
{
    GENERATED_BODY()
};

// 角色可挂载一个手势处理组件。返回 false 的输入继续进入 Combat->SubmitInput。
class PGRCOMBAT_API ICombatInputHandler
{
    GENERATED_BODY()

public:
    virtual bool HandleCombatInput(ECombatCommand Command, ECombatInputPhase Phase, const FVector& WorldDirection) = 0;
    virtual void CancelPendingCombatInput() = 0;
};
