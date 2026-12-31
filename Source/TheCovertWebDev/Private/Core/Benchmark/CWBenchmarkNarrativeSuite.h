// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkNarrativeSuite.generated.h"

class UCWBenchmarkRunner;

/** @brief 声明式对白 DSL、分段台词与核心容器门锁机制基准套件 (Suite 9, 11) */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkNarrativeSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunDeclarativeDialogue(UCWBenchmarkRunner* Runner);
	static bool RunCoreFrameworkMechanics(UCWBenchmarkRunner* Runner);
};
