#pragma once

#include "Engine/DataAsset.h"
#include "NanamiHudPreview.generated.h"

class UTexture2D;

// 训练场 HUD 的静态样张。库存和装饰仅供界面预览，不回写角色组件。
UCLASS()
class PGRCOMBAT_API UNanamiHudPreview : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category = "Vitals")
    FText HealthLabel;

    UPROPERTY(EditAnywhere, Category = "Core")
    FText GaugeLabel;

    UPROPERTY(EditAnywhere, Category = "Orbs", meta = (ClampMin = "0"))
    int32 RedStock = 0;

    UPROPERTY(EditAnywhere, Category = "Orbs", meta = (ClampMin = "0"))
    int32 BlueStock = 0;

    UPROPERTY(EditAnywhere, Category = "Core", meta = (ClampMin = "0", ClampMax = "2"))
    int32 Stars = 0;

    UPROPERTY(EditAnywhere, Category = "Orbs")
    TObjectPtr<UTexture2D> RedStockArc;

    UPROPERTY(EditAnywhere, Category = "Orbs")
    TObjectPtr<UTexture2D> BlueStockArc;
};
