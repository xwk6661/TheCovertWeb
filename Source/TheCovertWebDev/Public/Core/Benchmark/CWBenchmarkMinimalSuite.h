// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkMinimalSuite
 * @brief 数据驱动最小接入示例的独立无头回归套件 (-aiwscenario=minimal_sandbox)
 *
 * 覆盖：JSON 场景定义解析 -> 通用装配器落地 -> 动作白名单 -> 上锁与钥匙判定
 *       -> 7-Slot 门禁放行/拒绝 -> 单写者原子增减 -> 每 NPC 局部认知隔离。
 */
class THECOVERTWEBDEV_API UCWBenchmarkMinimalSuite
{
public:
	static bool RunMinimalSuite(UCWBenchmarkRunner* Runner);
};
