using UnrealBuildTool;
public class SumooTactics : ModuleRules
{
    public SumooTactics(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "PhysicsCore" });
    }
}
