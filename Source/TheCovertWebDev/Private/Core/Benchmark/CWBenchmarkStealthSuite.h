// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkStealthSuite.generated.h"

class UCWBenchmarkRunner;

/** @brief 潜行感知、扒窃权威与通用行为树 AI 行为包基准套件 (Suite 12, 13) */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkStealthSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunStealthAndPickpocketing(UCWBenchmarkRunner* Runner);
	static bool RunBehaviorTreeFramework(UCWBenchmarkRunner* Runner);
};
