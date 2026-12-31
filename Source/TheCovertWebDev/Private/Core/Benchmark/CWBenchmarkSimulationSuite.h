// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkSimulationSuite.generated.h"

class UCWBenchmarkRunner;

/** @brief 基础仿真、属性数学、标签闭包与声明式任务跳步基准套件 (Suite 1~4) */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkSimulationSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunSimulationAuthority(UCWBenchmarkRunner* Runner);
	static bool RunSpecialStatsAndMath(UCWBenchmarkRunner* Runner);
	static bool RunTagMatcherAndEquivalence(UCWBenchmarkRunner* Runner);
	static bool RunDeclarativeQuestJump(UCWBenchmarkRunner* Runner);
};
