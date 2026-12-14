using UnrealBuildTool;
using System.IO;
public class PGRGardener:ModuleRules {
 public PGRGardener(ReadOnlyTargetRules T):base(T){
  PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs;
  PublicDependencyModuleNames.AddRange(new[]{"Core","CoreUObject","Engine"});
  PrivateDependencyModuleNames.AddRange(new[]{"Projects","Json","InputCore","ProceduralMeshComponent","RenderCore"});
  foreach (string Name in new[] { "GardenerEncounter", "GardenerStageEnd", "GardenerStageHold",
                                  "GardenerStagePositions", "GardenerStageFloorResolved", "RoleTarget" })
  {
   if (File.Exists(Path.Combine(PluginDirectory, "Resources", Name + ".json")))
    RuntimeDependencies.Add("$(PluginDir)/Resources/" + Name + ".json", StagedFileType.UFS);
  }
  if (Directory.Exists(Path.Combine(PluginDirectory, "Resources/HitFx")))
  RuntimeDependencies.Add("$(PluginDir)/Resources/HitFx/*.gdfx",StagedFileType.UFS);
  if (File.Exists(Path.Combine(PluginDirectory, "Resources/Charge.json")))
  RuntimeDependencies.Add("$(PluginDir)/Resources/Charge.json",StagedFileType.UFS);
  if (File.Exists(Path.Combine(PluginDirectory, "Resources/ChargeRules.json")))
  RuntimeDependencies.Add("$(PluginDir)/Resources/ChargeRules.json",StagedFileType.UFS);
  if (File.Exists(Path.Combine(PluginDirectory, "Resources/GardenerStageParalysis.json")))
  RuntimeDependencies.Add("$(PluginDir)/Resources/GardenerStageParalysis.json",StagedFileType.UFS);
  if (File.Exists(Path.Combine(PluginDirectory, "Resources/GardenerRoots.json")))
  RuntimeDependencies.Add("$(PluginDir)/Resources/GardenerRoots.json",StagedFileType.UFS);
  if (File.Exists(Path.Combine(PluginDirectory, "Resources/GardenerNodes.json")))
  RuntimeDependencies.Add("$(PluginDir)/Resources/GardenerNodes.json",StagedFileType.UFS);
 }
}
