// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkStressSuite
 * @brief WP-09 无头压力与空间分区回归测试：36 NPC 多区域 72 游戏小时连续模拟 + 距离 Tick 降频 + 有界缓冲与软预算优先弃策
 */
class UCWBenchmarkStressSuite
{
public:
	static bool RunStressSuite(UCWBenchmarkRunner* Runner);
};
