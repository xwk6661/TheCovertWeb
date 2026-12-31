// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWVisualProbeSubsystem.generated.h"

class ACWGameModeBase;

/** @brief 视口多机位视觉校准探针子系统 */
UCLASS()
class THECOVERTWEBDEV_API UCWVisualProbeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void RunCombatVisualProbe(ACWGameModeBase* GM);
	void RunSandboxVisualProbe(ACWGameModeBase* GM);
	void RunScenarioVisualProbe(ACWGameModeBase* GM, const FString& ProbeTag);
	void RunBlackRiverVisualProbe(ACWGameModeBase* GM);

	/** @brief 数据驱动最小接入示例三机位探针 (-cwminimalprobe)：出生点 / 上锁宝箱 / 授权 NPC */
	void RunMinimalVisualProbe(ACWGameModeBase* GM);
};
