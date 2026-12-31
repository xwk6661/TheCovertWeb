// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkStrategyABSuite
 * @brief WP-08 无头基准测试：Pipeline B (CWNPCStrategyService) 零上帝视角负例 + 流言/动机/交易闭环 + A/B 对照基准
 */
class UCWBenchmarkStrategyABSuite
{
public:
	static bool RunStrategyAndABSuite(UCWBenchmarkRunner* Runner);
};
