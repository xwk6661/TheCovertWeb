// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "CWBenchmarkMemorySuite.generated.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkMemorySuite
 * @brief WP-06 三层记忆、显著性衰减防挤出、封闭谓词知识总线与无损存档往返测试套件
 */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkMemorySuite : public UObject
{
	GENERATED_BODY()

public:
	static bool RunMemorySuite(UCWBenchmarkRunner* Runner);
};
