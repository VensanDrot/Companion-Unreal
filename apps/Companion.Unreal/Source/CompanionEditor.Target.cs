using UnrealBuildTool;
public class CompanionEditorTarget : TargetRules {
    public CompanionEditorTarget(TargetInfo target) : base(target) {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("Companion");
    }
}
