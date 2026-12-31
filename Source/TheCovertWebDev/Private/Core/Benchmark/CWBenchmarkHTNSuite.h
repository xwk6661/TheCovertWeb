// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "CWBenchmarkHTNSuite.generated.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkHTNSuite
 * @brief WP-07 确定性自主 NPC 五维效用 + 内容包 HTN 分解 + 深度<=3 计划栈 + 双向闭环测试套件
 */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkHTNSuite : public UObject
{
	GENERATED_BODY()

public:
	static bool RunHTNSuite(UCWBenchmarkRunner* Runner);
};
