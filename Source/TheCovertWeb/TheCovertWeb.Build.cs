// Copyright TheCovertWeb Project. All Rights Reserved.

using UnrealBuildTool;

public class TheCovertWeb : ModuleRules
{
	public TheCovertWeb(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// 开发期关闭 Unity Build 以保证头文件自包含卫生；Shipping / Test 构建启用 Unity Build 加速全量编译
		bUseUnity = (Target.Configuration == UnrealTargetConfiguration.Shipping || Target.Configuration == UnrealTargetConfiguration.Test);

		PublicIncludePaths.AddRange(new string[]
		{
			ModuleDirectory,
			System.IO.Path.Combine(ModuleDirectory, "Public"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Core"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Character"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Inventory"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Dialogue"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Simulation"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Simulation", "Quest"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Interaction"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "AI"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "Combat"),
			System.IO.Path.Combine(ModuleDirectory, "Public", "UI")
		});

		PrivateIncludePaths.AddRange(new string[]
		{
			System.IO.Path.Combine(ModuleDirectory, "Private")
		});

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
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
			// L1 全局配置层（UCWProjectSettings : UDeveloperSettings）
			"DeveloperSettings",
			// UE 5.9 起 UParticleSystem 位于 Cascade 插件的 CascadeRuntime 模块（战斗火花粒子 TSoftObjectPtr 引用）
			"CascadeRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
		});

		// 注意：本模块为纯 Runtime 模块，禁止依赖 UnrealEd / AnimGraph / AnimGraphRuntime / BlueprintGraph。
		// 编辑器期资产修复工具已迁入独立模块 TheCovertWebEditor（Type: Editor）。
		// 架构门禁：Scripts/audit_scene_assets.py 的 [6] Runtime 编辑器资产改造门会拦截回退。
	}
}
