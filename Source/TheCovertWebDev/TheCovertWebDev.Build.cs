// Copyright TheCovertWeb Project. All Rights Reserved.

using UnrealBuildTool;

/**
 * TheCovertWebDev: 非 Shipping 开发期自动化测试、无头 Benchmark、视觉探针与实机试玩桥接模块。
 * 在 Shipping 构建中被 .uproject TargetConfigurationDenyList 与 Target.cs 双重排除，
 * 彻底避免测试/探针代码污染 Runtime 主模块或泄漏至发布包。
 */
public class TheCovertWebDev : ModuleRules
{
	public TheCovertWebDev(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = (Target.Configuration == UnrealTargetConfiguration.Shipping || Target.Configuration == UnrealTargetConfiguration.Test);

		PublicIncludePaths.AddRange(new string[]
		{
			ModuleDirectory,
			System.IO.Path.Combine(ModuleDirectory, "Public"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Core"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Core", "Benchmark"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Core", "Scene"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "UI")
		});

		PrivateIncludePaths.AddRange(new string[]
		{
			System.IO.Path.Combine(ModuleDirectory, "Private")
		});

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"TheCovertWeb",
			"InputCore",
			"EnhancedInput",
			"GameplayTags",
			"AIModule",
			"NavigationSystem",
			"GameplayTasks",
			"HTTP",
			"Json",
			"JsonUtilities",
			"Slate",
			"SlateCore",
			"UMG",
			"DeveloperSettings"
		});
	}
}
