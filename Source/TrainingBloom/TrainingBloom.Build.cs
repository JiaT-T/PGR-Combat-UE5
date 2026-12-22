using UnrealBuildTool;

public class TrainingBloom : ModuleRules
{
    public TrainingBloom(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "ExbTraining", "ProceduralMeshComponent", "Renderer", "RenderCore", "RHI" });
    }
}
