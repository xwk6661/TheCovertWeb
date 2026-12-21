// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWBenchmarkMirehavenSuite.generated.h"

class UCWBenchmarkRunner;

/** @brief 黑盐修道院与通用 7-Slot 语义协议专项基准套件 (TC-01 ~ TC-15) */
UCLASS()
class THECOVERTWEB_API UCWBenchmarkMirehavenSuite : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static bool RunMirehavenSuite(UCWBenchmarkRunner* Runner);
};
