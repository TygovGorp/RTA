using System.IO;
using UnrealBuildTool;

public class libmysofa : ModuleRules
{
    public libmysofa(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.External;
        PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "lib", "Win64", "mysofa.lib"));
        }

        PublicDependencyModuleNames.Add("zlib");   // Unreal's own zlib, which libmysofa was built against
    }
}