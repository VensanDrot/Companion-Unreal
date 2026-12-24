using UnrealBuildTool;
public class CompanionTarget : TargetRules {
    public CompanionTarget(TargetInfo target) : base(target) {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("Companion");
    }
}
