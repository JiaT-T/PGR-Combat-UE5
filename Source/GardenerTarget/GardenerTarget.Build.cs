using UnrealBuildTool;public class GardenerTarget:ModuleRules{public GardenerTarget(ReadOnlyTargetRules t):base(t){PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs;PublicDependencyModuleNames.AddRange(new[]{"Core","CoreUObject","Engine","Json","PGRGardener"});PrivateDependencyModuleNames.AddRange(new[]{"PGRCombat","InputCore","PhysicsCore"});
 RuntimeDependencies.Add("$(ProjectDir)/Content/Evidence/GardenerAfterDamage.json", StagedFileType.UFS);
}}
