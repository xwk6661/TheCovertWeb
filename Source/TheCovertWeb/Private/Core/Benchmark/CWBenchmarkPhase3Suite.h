// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Benchmark/CWBenchmarkSuiteBase.h"

class UCWBenchmarkRunner;

/**
 * @class FCWBenchmarkPhase3Suite
 * @brief v2 Phase 3 无头回归套件（去步骤锁收敛、通用不可达公理、锚点化任务栏自动打勾/划叉、Schema v3）
 */
class FCWBenchmarkPhase3Suite
{
public:
	static bool RunPhase3Suite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport);
};
