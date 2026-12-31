// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkCombatSuite.generated.h"

class UCWBenchmarkRunner;

/** @brief 近战伤害权威与类魂精准扫掠格斗基准套件 (Suite 10, 14) */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkCombatSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunCombatDamageAuthority(UCWBenchmarkRunner* Runner);
	static bool RunSoulsCombatTrace(UCWBenchmarkRunner* Runner);
};
