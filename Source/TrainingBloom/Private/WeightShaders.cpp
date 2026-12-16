#include "WeightShaders.h"

IMPLEMENT_MATERIAL_SHADER_TYPE(, FTrainingWeightVS, TEXT("/TrainingBloom/Weight.usf"), TEXT("WeightVS"), SF_Vertex);
IMPLEMENT_MATERIAL_SHADER_TYPE(, FTrainingWeightPS, TEXT("/TrainingBloom/Weight.usf"), TEXT("WeightPS"), SF_Pixel);
