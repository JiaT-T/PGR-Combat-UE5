#pragma once

#include "CoreMinimal.h"
#include "RenderGraphFwd.h"
#include "ScreenPass.h"

namespace Exb
{
FRDGTextureRef BuildChain(FRDGBuilder& Graph, const FSceneView& View, FRDGTextureRef Scene,
    FRHITexture* Table, int32 Mode);
}
