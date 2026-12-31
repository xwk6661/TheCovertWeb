// Copyright TheCovertWeb Project. All Rights Reserved.

#include "TheCovertWebDevModule.h"

DEFINE_LOG_CATEGORY(LogCWDev);

#include "Core/CWBenchmarkRunner.h"
#include "Core/CWDevAutomationHooks.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLivePlaytestSubsystem.h"
#include "Core/Scene/CWVisualProbeSubsystem.h"
#include "Engine/World.h"

void FTheCovertWebDevModule::StartupModule()
{
#if !UE_BUILD_SHIPPING
	FCWDevAutomationHooks::OnRunHeadlessBenchmark = [](ACWGameModeBase* GM, const FString& Scenario)
	{
		if (!GM)
		{
			return;
		}
		UCWBenchmarkRunner* Runner = NewObject<UCWBenchmarkRunner>(GM, TEXT("CWBenchmarkRunner"));
		if (Runner)
		{
			Runner->Initialize(GM);
			Runner->RunHeadlessBenchmark(Scenario);
		}
	};

	FCWDevAutomationHooks::OnRunCombatVisualProbe = [](ACWGameModeBase* GM)
	{
		if (UWorld* W = GM ? GM->GetWorld() : nullptr)
		{
			if (UCWVisualProbeSubsystem* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>())
			{
				Sub->RunCombatVisualProbe(GM);
			}
		}
	};

	FCWDevAutomationHooks::OnRunSandboxVisualProbe = [](ACWGameModeBase* GM)
	{
		if (UWorld* W = GM ? GM->GetWorld() : nullptr)
		{
			if (UCWVisualProbeSubsystem* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>())
			{
				Sub->RunSandboxVisualProbe(GM);
			}
		}
	};

	FCWDevAutomationHooks::OnRunScenarioVisualProbe = [](ACWGameModeBase* GM, const FString& ProbeTag)
	{
		if (UWorld* W = GM ? GM->GetWorld() : nullptr)
		{
			if (UCWVisualProbeSubsystem* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>())
			{
				Sub->RunScenarioVisualProbe(GM, ProbeTag);
			}
		}
	};

	FCWDevAutomationHooks::OnRunMinimalVisualProbe = [](ACWGameModeBase* GM)
	{
		if (UWorld* W = GM ? GM->GetWorld() : nullptr)
		{
			if (UCWVisualProbeSubsystem* Sub = W->GetSubsystem<UCWVisualProbeSubsystem>())
			{
				Sub->RunMinimalVisualProbe(GM);
			}
		}
	};

	FCWDevAutomationHooks::IsLivePlaytestBridgeActive = [](const UWorld* W) -> bool
	{
		if (!W)
		{
			return false;
		}
		const UCWLivePlaytestSubsystem* Bridge = W->GetSubsystem<UCWLivePlaytestSubsystem>();
		return Bridge && Bridge->IsBridgeActive();
	};
#endif
}

void FTheCovertWebDevModule::ShutdownModule()
{
	FCWDevAutomationHooks::OnRunHeadlessBenchmark = nullptr;
	FCWDevAutomationHooks::OnRunCombatVisualProbe = nullptr;
	FCWDevAutomationHooks::OnRunSandboxVisualProbe = nullptr;
	FCWDevAutomationHooks::OnRunScenarioVisualProbe = nullptr;
	FCWDevAutomationHooks::OnRunMinimalVisualProbe = nullptr;
	FCWDevAutomationHooks::IsLivePlaytestBridgeActive = nullptr;
}

IMPLEMENT_MODULE(FTheCovertWebDevModule, TheCovertWebDev)
