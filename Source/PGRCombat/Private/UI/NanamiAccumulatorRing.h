#pragma once

#include "Components/Image.h"
#include "NanamiAccumulatorRing.generated.h"

// A radial UV clip for the source ImgBar, in its original UMG layer below ImgLevel.
UCLASS(Transient, NotBlueprintable)
class UNanamiAccumulatorRing final : public UImage
{
    GENERATED_BODY()
public:
    void SetFraction(float Value);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};
