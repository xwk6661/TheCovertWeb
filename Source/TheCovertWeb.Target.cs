// Copyright TheCovertWeb Project. All Rights Reserved.

using UnrealBuildTool;
using System.Collections.Generic;

public class TheCovertWebTarget : TargetRules
{
	public TheCovertWebTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		bUseAdaptiveUnityBuild = false;
		bUseUnityBuild = true;
		ExtraModuleNames.AddRange(new string[] { "TheCovertWeb" });
		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			ExtraModuleNames.Add("TheCovertWebDev");
		}
	}
}
