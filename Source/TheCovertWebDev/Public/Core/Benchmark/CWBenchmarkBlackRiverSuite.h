// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCWBenchmarkRunner;
struct FCWBenchmarkSuiteReport;

class THECOVERTWEBDEV_API UCWBenchmarkBlackRiverSuite
{
public:
	static bool RunBlackRiverSuite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport);
};
