using UnrealBuildTool;

public class ExbTraining : ModuleRules
{
    public ExbTraining(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Private"));
        PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Internal"));
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Renderer", "RenderCore", "RHI" });
    }
}
