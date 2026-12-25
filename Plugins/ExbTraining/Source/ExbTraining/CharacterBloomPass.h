#pragma once

#include "RenderGraphFwd.h"
#include "PrimitiveComponentId.h"

class FSceneView;

namespace Exb
{
FRDGTextureRef DrawCharacterWeights(FRDGBuilder& Graph, const FSceneView& View, FRDGTextureRef SceneDepth, FPrimitiveComponentId Character);
}
