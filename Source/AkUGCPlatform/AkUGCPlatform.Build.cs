using UnrealBuildTool;

public class AkUGCPlatform : ModuleRules
{
    public AkUGCPlatform(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "NetCore",
            "AkUGCCore",
            "AkUGCAssetRuntime"
        });
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Json",
            // The lobby panel is real Slate: the war3 room is a control tree that can be clicked in PIE, not
            // another immediate-mode block on the HUD canvas.
            "Slate",
            "SlateCore"
        });
    }
}
