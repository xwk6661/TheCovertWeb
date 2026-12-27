// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/CWTypes.h"
#include "AI/CWCognitiveTypes.h"
#include "CWActionValidator.generated.h"

class UCWWorldState;
class UCWActionRuleSetDataAsset;
class UCWQuestWebSubsystem;

/**
 * @class UCWActionValidator
 * @brief 交互动作与合法性谓词校验器
 *
 * 承担因果世界中物理与所有权前置规则校验：
 * 1. 容器转移合法性 (ValidateMoveItem): 源容器与目标容器不同、转移数量合法、源容器持有量充足；
 * 2. 盗窃与目击犯罪判定 (CheckTheft): 拿取非己所有的物品且现场存在目击者时，标记为盗窃罪行并生成原因。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWActionValidator : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * @brief 校验物品转移操作的合法性
	 * @param State 世界状态只读指针
	 * @param SourceContainerID 源容器 ID
	 * @param DestContainerID 目标容器 ID
	 * @param ItemID 物品 ID
	 * @param Quantity 欲转移的数量
	 * @param OutReason 若不合法，输出具体失败原因
	 * @return 若全部前置条件满足返回 true
	 */
	static bool ValidateMoveItem(
		const UCWWorldState* State,
		FName SourceContainerID,
		FName DestContainerID,
		FName ItemID,
		int32 Quantity,
		FString& OutReason);

	/**
	 * @brief 盗窃罪行与目击判定
	 * @param State 世界状态只读指针
	 * @param ActorID 拿取物品的角色 ID
	 * @param SourceContainerID 源容器/所属者 ID
	 * @param ItemID 物品 ID
	 * @param bWitnessPresent 现场是否存在有效目击者
	 * @param OutCrimeReason 若构成犯罪，输出罪行通报文本
	 * @return 若构成有目击者的盗窃罪行返回 true
	 */
	static bool CheckTheft(
		const UCWWorldState* State,
		FName ActorID,
		FName SourceContainerID,
		FName ItemID,
		bool bWitnessPresent,
		FString& OutCrimeReason);

	// -----------------------------------------------------------------------
	// v3.0+ 异步认知提案多维防护漏斗 (L1 Schema/Whitelist -> L2 Hard/Soft Gate -> L3 Sanitizer)
	// -----------------------------------------------------------------------

	/** @brief L1: 从模型原始 JSON 文本解析为 FCWCognitiveProposal（容错 Markdown 代码围栏） */
	static bool ParseCognitiveProposalJson(const FString& RawJson, FCWCognitiveProposal& OutProposal, FString& OutError);

	/** @brief L1 + L2 + L3 完整三层校验：硬门禁（职能/阈值/目标存活）+ 软门禁（防偷看真值 REJECT_EPISTEMIC_LEAK）+ 台词清洗 */
	static FCWCognitiveVerdict ValidateCognitiveProposal(
		const UCWWorldState* State,
		const FCWCognitiveSnapshot& Snapshot,
		const FString& RawJsonOrEmpty,
		const FCWCognitiveProposal* PreParsedProposal = nullptr);

	/** @brief L3: 台词安全与防出戏清洗（硬截断、过滤内部 ID 与元游戏词） */
	static bool SanitizeCognitiveLine(const FString& RawLine, int32 MaxChars, FString& OutCleanLine);
};
