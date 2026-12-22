#include "UI/NanamiBurnEffect.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Images/SImage.h"

namespace NanamiStatusUI
{
    class SBurnEffect final : public SImage
    {
    public:
        virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&,
            FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style, bool) const override
        {
            const FSlateBrush* Sprite = GetImageAttribute().Get();
            if (Sprite && Sprite->GetResourceObject())
            {
                // Display-space samples store source RGB plus the coverage measured over
                // black and white. Additive rays have zero coverage but nonzero RGB.
                FLinearColor Tint = Style.GetColorAndOpacityTint() * GetColorAndOpacityAttribute().Get().GetColor(Style);
                Tint.R *= Tint.A;
                Tint.G *= Tint.A;
                Tint.B *= Tint.A;
                FSlateDrawElement::MakeBox(Draw, Layer, Geo.ToPaintGeometry(), Sprite,
                    ESlateDrawEffect::PreMultipliedAlpha | ESlateDrawEffect::NoGamma, Tint);
            }
            return Layer;
        }
    };
}

TSharedRef<SWidget> UNanamiBurnEffect::RebuildWidget()
{
    MyImage = SNew(NanamiStatusUI::SBurnEffect);
    return MyImage.ToSharedRef();
}

void UNanamiBurnEffect::SelectTile(int32 Tile, int32 Columns, int32 Rows)
{
    const FVector2f Extent(1.f / Columns, 1.f / Rows);
    const FVector2f Min = FVector2f(Tile % Columns, Tile / Columns) * Extent;
    const FBox2f UV(Min, Min + Extent);
    if (GetBrush().GetUVRegion() == UV) return;
    FSlateBrush Sprite = GetBrush();
    Sprite.SetUVRegion(UV);
    SetBrush(Sprite);
}
