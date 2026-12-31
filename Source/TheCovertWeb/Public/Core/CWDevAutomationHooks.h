// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class ACWGameModeBase;
class UWorld;

/**
 * @struct FCWDevAutomationHooks
 * @brief Runtime -> Dev 解耦钩子表。
 *
 * TheCovertWeb（Runtime 主模块）严禁直接依赖 TheCovertWebDev（测试/探针/实机桥接模块）。
 * 非 Shipping 构建加载 TheCovertWebDev 模块时，由 FTheCovertWebDevModule::StartupModule()
 * 注册下方回调；Shipping 构建不编入 TheCovertWebDev，钩子天然为空。
 */
struct THECOVERTWEB_API FCWDevAutomationHooks
{
	static TFunction<void(ACWGameModeBase*, const FString&)> OnRunHeadlessBenchmark;
	static TFunction<void(ACWGameModeBase*)> OnRunCombatVisualProbe;
	static TFunction<void(ACWGameModeBase*)> OnRunSandboxVisualProbe;
	static TFunction<void(ACWGameModeBase*, const FString&)> OnRunScenarioVisualProbe;
	static TFunction<void(ACWGameModeBase*)> OnRunMinimalVisualProbe;
	static TFunction<bool(const UWorld*)> IsLivePlaytestBridgeActive;
};
