using UnrealBuildTool;

public class MazeExplorerEditor : ModuleRules
{
    public MazeExplorerEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bForceIncludeTestsFolder = Target.Configuration == UnrealTargetConfiguration.Development;
        PrivateIncludePaths.Add(ModuleDirectory);
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "InputCore", "MazeExplorer",
            "Slate", "SlateCore", "ToolMenus", "UnrealEd", "EngineSettings"
        });
    }
}
