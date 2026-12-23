#pragma once

#include "Components/Image.h"
#include "NanamiBurnEffect.generated.h"

// AccumulatorBurn and NpcAffix. Each tile was rendered from the original UI particle systems.
UCLASS(Transient, NotBlueprintable)
class UNanamiBurnEffect final : public UImage
{
    GENERATED_BODY()
public:
    void SelectTile(int32 Tile, int32 Columns, int32 Rows);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};

// HpTopNormalTemplate/PanelZhuangjiaDebuff's icon and its serialized XUiPolygon.
UCLASS(Transient, NotBlueprintable)
class UNanamiArmorIcon final : public UImage
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};
