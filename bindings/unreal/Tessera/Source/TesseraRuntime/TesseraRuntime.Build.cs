using System.IO;
using UnrealBuildTool;

public class TesseraRuntime : ModuleRules
{
    public TesseraRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        string file = Target.Platform == UnrealTargetPlatform.Mac ? "libtessera.dylib" : "libtessera.so";
        string lib  = Path.Combine(PluginDirectory, "Binaries", Target.Platform.ToString(), file);
        PublicAdditionalLibraries.Add(lib);
        RuntimeDependencies.Add(lib);
    }
}
