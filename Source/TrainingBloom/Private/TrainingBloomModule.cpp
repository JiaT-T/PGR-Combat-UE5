#include "Modules/ModuleManager.h"
#include "Misc/Paths.h"
#include "ShaderCore.h"

class FTrainingBloomModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        AddShaderSourceDirectoryMapping(TEXT("/TrainingBloom"), FPaths::ProjectDir() / TEXT("Shaders/TrainingBloom"));
    }
};

IMPLEMENT_MODULE(FTrainingBloomModule, TrainingBloom)
