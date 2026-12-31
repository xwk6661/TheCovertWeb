// Copyright TheCovertWeb Project. All Rights Reserved.

using UnrealBuildTool;
using System.Collections.Generic;

public class TheCovertWebEditorTarget : TargetRules
{
	public TheCovertWebEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		bUseAdaptiveUnityBuild = false;
		bUseUnityBuild = true;
		ExtraModuleNames.AddRange(new string[] { "TheCovertWeb" });
		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			ExtraModuleNames.Add("TheCovertWebDev");
		}

		// Optional local MCP plugin guard: only load EngineWire when it lives inside this project.
		bool bHasEngineWire = false;
		if (Target.ProjectFile != null)
		{
			bHasEngineWire = System.IO.Directory.Exists(
				System.IO.Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins", "EngineWire"));
		}
		if (!bHasEngineWire)
		{
			DisablePlugins.Add("EngineWire");
		}
	}
}
