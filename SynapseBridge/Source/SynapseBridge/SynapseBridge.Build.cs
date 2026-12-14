// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

using UnrealBuildTool;

public class SynapseBridge : ModuleRules
{
	public SynapseBridge(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"EditorSubsystem",
				"Json",
				"JsonUtilities"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"UnrealEd",
				"HTTPServer",
				"HTTP",
				"AssetRegistry",
				"AssetTools",
				"BlueprintGraph",
				"Kismet",
				"KismetCompiler",
				"AnimGraph",
				"AnimGraphRuntime",
				"AnimationModifiers",
				"PhysicsCore",
				"Projects",
				"Slate",
				"SlateCore",
				"LevelEditor"
			}
		);
	}
}
