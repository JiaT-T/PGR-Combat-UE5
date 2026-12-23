#include "UI/NanamiBurnEffect.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Images/SImage.h"
#include "Styling/CoreStyle.h"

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

namespace NanamiStatusUI
{
    class SArmorIcon final : public SImage
    {
    public:
        virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Clip,
            FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
        {
            // UiFightComponent / ImgZhuangjiaDebuff / Triangle, m_Texture = null,
            // RectPosition (-1,-1), (-1,1), (1,1), vertex indices 0,1,2. Unity Y points up.
            const FVector2f Size(Geo.GetLocalSize());
            const FVector2f Inset = Size * (.5f * (1.f - 55.f / 61.1f));
            const FVector2f Far = Size - Inset;
            const FColor Color = (Style.GetColorAndOpacityTint() *
                FLinearColor::FromSRGBColor(FColor(242,70,25,20))).ToFColorSRGB();
            TArray<FSlateVertex, FDefaultAllocator> Vertices;
            for (const FVector2f At : {FVector2f(Inset.X, Far.Y), Inset, FVector2f(Far.X, Inset.Y)})
                Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
                    Geo.GetAccumulatedRenderTransform(), At, FVector2f::ZeroVector, Color));
            static const TArray<SlateIndex> Indices = {0, 1, 2};
            const auto Handle = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))->GetRenderingResource(
                Size, Geo.GetAccumulatedLayoutTransform().GetScale());
            if (Handle.IsValid())
                FSlateDrawElement::MakeCustomVerts(Draw, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
            return SImage::OnPaint(Args, Geo, Clip, Draw, Layer + 1, Style, bEnabled);
        }
    };
}

TSharedRef<SWidget> UNanamiArmorIcon::RebuildWidget()
{
    MyImage = SNew(NanamiStatusUI::SArmorIcon);
    return MyImage.ToSharedRef();
}
