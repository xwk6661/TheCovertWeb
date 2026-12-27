// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/CWTypes.h"
#include "CWWorldStateSerializer.generated.h"

class UCWWorldState;

/**
 * @class UCWWorldStateSerializer
 * @brief 世界增量状态独立序列化器（从 UCWWorldSimulation 剥离）
 *
 * 架构契约：
 * 1. 作为 UCWWorldState 的受控友元序列化器，负责全部世界账本（Containers / GlobalFacts /
 *    WorldTruth / IsolatedNPCBeliefs / RelationMatrix / FactionLedger / ZoneStateLedger /
 *    EntityStateFlags / SkillCheckResults / QuestWebLedger / NextEventSeqID）的无损导出与事务性导入；
 * 2. ImportDeltaSave 严格采用"临时局部变量解析 -> 全部成功后再原子替换"，且恢复 NextEventSeqID 与
 *    EarliestRetainedSeqID，保障读档后事件序号连续一致。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWWorldStateSerializer : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSchemaVersion = 3;

	static bool ExportDeltaSave(const UCWWorldState* State, FString& OutJsonString);
	static bool ImportDeltaSave(UCWWorldState* State, const FString& InJsonString);
};
