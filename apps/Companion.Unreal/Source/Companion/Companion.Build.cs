using UnrealBuildTool;
public class Companion : ModuleRules {
    public Companion(ReadOnlyTargetRules target) : base(target) {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] {"Core","CoreUObject","Engine","InputCore","RHI","RenderCore","Slate","SlateCore","PoseSearch","IKRig","PBIK","ProceduralMeshComponent"});
        PublicSystemLibraries.AddRange(new[] {"user32.lib","gdi32.lib","dwmapi.lib","comdlg32.lib","shell32.lib"});
    }
}
