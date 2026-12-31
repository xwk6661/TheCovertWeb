// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkWorldSuite.generated.h"

class UCWBenchmarkRunner;

/** @brief 正典集成、沉浸机制、三通道交涉与背包增量存档基准套件 (Suite 5~8) */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkWorldSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunCanonicalIntegrationCases(UCWBenchmarkRunner* Runner);
	static bool RunImmersionMechanics(UCWBenchmarkRunner* Runner);
	static bool RunThreeChannelNegotiation(UCWBenchmarkRunner* Runner);
	static bool RunRPGInventoryAndDeltaSave(UCWBenchmarkRunner* Runner);
};
