#pragma once

#include "UObject/Interface.h"
#include "TrainingCameraCurveProvider.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UTrainingCameraCurveProvider : public UInterface
{
    GENERATED_BODY()
};

class PGRCOMBAT_API ITrainingCameraCurveProvider
{
    GENERATED_BODY()

public:
    // 返回相对于项目 Content 的镜头曲线文件，空串表示该动作沿用跟随镜头。
    virtual FString GetTrainingCameraCurveFile(FName Action) const = 0;

    // Only the visible action's subject contributes to framing, excluding trails and full-screen flashes.
    virtual TOptional<FSphere> GetTrainingCameraEffectBounds() const { return {}; }
};
