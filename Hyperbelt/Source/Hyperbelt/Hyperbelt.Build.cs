using UnrealBuildTool;

public class Hyperbelt : ModuleRules
{
    public Hyperbelt(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        // Same list as Teleport Logistics: FactoryGame's public headers pull these in.
        PublicDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "FactoryGame", "SML", "DummyHeaders",
            "InputCore", "Slate", "SlateCore", "UMG", "NetCore", "PhysicsCore",
            "DeveloperSettings", "GeometryCollectionEngine", "AnimGraphRuntime", "AssetRegistry",
            "NavigationSystem", "AIModule", "GameplayTasks", "RenderCore", "CinematicCamera",
            "Foliage", "GameplayTags", "AbstractInstance"
        });
    }
}
