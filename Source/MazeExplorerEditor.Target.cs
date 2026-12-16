using UnrealBuildTool;

public class MazeExplorerEditorTarget : TargetRules
{
    public MazeExplorerEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("MazeExplorer");
        ExtraModuleNames.Add("MazeExplorerEditor");
    }
}
