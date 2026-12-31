// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWDevAutomationHooks.h"

TFunction<void(ACWGameModeBase*, const FString&)> FCWDevAutomationHooks::OnRunHeadlessBenchmark;
TFunction<void(ACWGameModeBase*)> FCWDevAutomationHooks::OnRunCombatVisualProbe;
TFunction<void(ACWGameModeBase*)> FCWDevAutomationHooks::OnRunSandboxVisualProbe;
TFunction<void(ACWGameModeBase*, const FString&)> FCWDevAutomationHooks::OnRunScenarioVisualProbe;
TFunction<void(ACWGameModeBase*)> FCWDevAutomationHooks::OnRunMinimalVisualProbe;
TFunction<bool(const UWorld*)> FCWDevAutomationHooks::IsLivePlaytestBridgeActive;
