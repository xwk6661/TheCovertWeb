// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Benchmark/CWBenchmarkSuiteBase.h"

class UCWBenchmarkRunner;

/**
 * @class FCWBenchmarkPhase2Suite
 * @brief v2 Phase 2 双通道物理隔离微树、四抽屉对话、防抖与 S/L 一致性专项回归套件
 */
class FCWBenchmarkPhase2Suite
{
public:
	static bool RunPhase2Suite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport);
};
