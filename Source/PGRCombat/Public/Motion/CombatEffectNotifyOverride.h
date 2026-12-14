#pragma once

#include "UObject/Interface.h"
#include "CombatEffectNotifyOverride.generated.h"

class UAnimNotify;
class UAnimSequenceBase;
class USkeletalMeshComponent;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UCombatEffectNotifyOverride : public UInterface
{
    GENERATED_BODY()
};

class PGRCOMBAT_API ICombatEffectNotifyOverride
{
    GENERATED_BODY()

public:
    // 角色组件已接管本条表现时返回 true。其他情况沿用动画资产中的特效。
    virtual bool ReplacesEffectNotify(const USkeletalMeshComponent& Mesh, const UAnimSequenceBase& Animation,
        const UAnimNotify& Notify) const = 0;
};
