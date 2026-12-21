// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkCognitiveSuite.generated.h"

class UCWBenchmarkRunner;

/**
 * @brief v3.0 异步事件驱动认知与门禁隔离重构专项基准套件
 *
 * 覆盖三大压测模块：
 * - Suite A: 时序竞态与一致性压测 (Epoch 失效 / SeqID 增量漂移 / Single-Flight 打断)
 * - Suite B: 认识论隔离与三层门禁压测 (防上帝视角泄漏 / 越权硬拦截 / L1 钳位与 L3 台词清洗)
 * - Suite C: 熔断降级、0-Tick 遥测看板与黑盐危机动态对话闭环
 */
UCLASS()
class THECOVERTWEB_API UCWBenchmarkCognitiveSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunCognitiveSuite(UCWBenchmarkRunner* Runner);
};
