using UnrealBuildTool;

public class MazeExplorer : ModuleRules
{
    public MazeExplorer(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // UE 5.9 V8 skips Tests/ by default. Keep the client suite in local review builds.
        if (Target.Configuration == UnrealTargetConfiguration.Development)
        {
            bForceIncludeTestsFolder = true;
            if (Target.Type == TargetType.Game)
            {
                RuntimeDependencies.Add("$(EngineDir)/Content/Automation/Report-Template.html", StagedFileType.UFS);
            }
        }
        PrivateIncludePaths.Add(ModuleDirectory);
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput"
        });
        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "Slate", "SlateCore", "ToolMenus" });
        }
    }
}
