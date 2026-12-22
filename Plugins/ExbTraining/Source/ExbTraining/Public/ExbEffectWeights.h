#pragma once

#include "CoreMinimal.h"
#include "RenderGraphFwd.h"

class FSceneView;

// The texture lives only in the current render graph. R contains material
// bloom weight and G the accumulated coverage of the same ordered draws.
EXBTRAINING_API void SubmitExbEffectWeights(FRDGBuilder& Graph, const FSceneView& View,
    FRDGTextureRef Texture, const FIntRect& Rect);
