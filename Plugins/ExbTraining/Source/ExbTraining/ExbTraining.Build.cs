using UnrealBuildTool;

public class ExbTraining : ModuleRules
{
    public ExbTraining(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Renderer", "RenderCore", "RHI" });
    }
}
