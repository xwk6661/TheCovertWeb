// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "CWBenchmarkQuestWebSuite.generated.h"

class UCWBenchmarkRunner;

/**
 * @class UCWBenchmarkQuestWebSuite
 * @brief WP-05 v2 任务收敛、通用不可达公理、锚点线索同步、值级认知门禁与 F8 遥测测试套件
 */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkQuestWebSuite : public UObject
{
	GENERATED_BODY()

public:
	static bool RunQuestWebSuite(UCWBenchmarkRunner* Runner);
};
