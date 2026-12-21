// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Benchmark/CWBenchmarkMirehavenSuite.h"

class UCWBenchmarkRunner;

class UCWBenchmarkStep2Dispatcher
{
public:
	static bool RunStep2Suite(UCWBenchmarkRunner* Runner)
	{
		return UCWBenchmarkMirehavenSuite::RunMirehavenSuite(Runner);
	}
};
