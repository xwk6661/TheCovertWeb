// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWUIProbeSubsystem.generated.h"

class UWorld;

/**
 * @class UCWUIProbeSubsystem
 * @brief 非 Shipping 开发期 UI 自动化验收探针子系统（从 UCWUIManagerSubsystem 彻底剥离至 TheCovertWebDev）。
 *
 * 承载 Stage 2 混合对话/Bark 探针、Stage 3 全键位输入探针及各模态面板 WBP 验收探针的
 * 命令行自启动与控制台触发入口。
 */
UCLASS()
class THECOVERTWEBDEV_API UCWUIProbeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** @brief Run Stage 2 hybrid Dialogue & Bark live probe */
	static void RunStage2UIProbe(UWorld* World, bool bExitOnComplete);

	/** @brief Run Stage 3 Enhanced Input full-keyplate live probe */
	static void RunStage3InputProbe(UWorld* World, bool bExitOnComplete);
};
