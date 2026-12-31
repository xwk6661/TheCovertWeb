// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Benchmark/CWBenchmarkSuiteBase.h"

class UCWBenchmarkRunner;

/**
 * @class FCWBenchmarkPhase1Suite
 * @brief v2 Phase 1 传输层、权威账本与存读档三连坑专项回归测试套件
 */
class FCWBenchmarkPhase1Suite
{
public:
	static bool RunPhase1Suite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport);
};
