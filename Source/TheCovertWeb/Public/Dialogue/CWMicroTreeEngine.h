// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dialogue/CWDialogueMicroTreeTypes.h"

class ACWNPCCharacter;
class UCWWorldState;
class UCWWorldSimulation;
class UCWContentRegistrySubsystem;
struct FCWPlayerKnowledgeEntry;

/**
 * @struct FCWMicroTreeDynamicAllowlist
 * @brief 通道 2 动态注入 json_schema 的当次合法对象枚举集合（跨关卡完全通用）
 */
struct THECOVERTWEB_API FCWMicroTreeDynamicAllowlist
{
	FName NPCID = NAME_None;
	TArray<FName> RelevantPlayerItems;
	TArray<FName> NPCAuthorizedGrants;
	TArray<FName> NPCAuthorizedGates;
	TArray<FName> RoutineRetailItems;
	TArray<FName> BoughtRetailFromSpeakerItems;

	/** 玩家当前是否持有具要挟/实证性质的筹码（允许黑吃黑/封口费等合法单边银币妥协，上限受引擎约束） */
	bool bPlayerHasBlackmailLeverage = false;
	TArray<FName> AllowedTargetIDs;
	TArray<FName> AllowedItemOrKeyIDs;
	TArray<FName> AllowedAnchorIDs;
	TArray<FName> AllowedTopicQuestIDs;
	TArray<FString> ConcealedSecretNames;
	TArray<FString> UnmetSecretNames;
	int32 PlayerCoins = 0;
};

/**
 * @struct FCWMicroTreeVerifyResult
 * @brief 通用安检门（4 关校验 + 局部坏叶降级）输出报告
 */
struct THECOVERTWEB_API FCWMicroTreeVerifyResult
{
	bool bAccepted = false;
	int32 AcceptedNodeCount = 0;
	int32 DegradedBadLeafCount = 0;
	TArray<FString> RejectReasons;
	FCWDialogueMicroTree CompiledTree;
};

/**
 * @class FCWMicroTreeEngine
 * @brief v2 物理隔离双通道微树生成器、动态枚举 Schema 构造器、通用安检门与原子原语执行器
 *
 * 核心不变量：
 * 1. 通道 1（BuildChannel1OpeningPrompt）物理隔离：入参绝不接触玩家隐蔽道具与未公开 PlayerKnowledge；
 * 2. 通道 2（BuildChannel2MicroTreePromptAndSchema）仅传 1~4 件相关性道具子集，并向 json_schema 注入当次合法 ID 枚举；
 * 3. 状态指纹防抖（ComputeChannel1OpeningHash / ComputeChannel2RelevantStateHash）保障原地反复拿放道具发出 0 请求；
 * 4. 通用安检门实现 4 关确定性校验 + 局部坏叶降级；
 * 5. 原语执行严格经 UCWWorldSimulation 单写者原子落盘。
 */
class THECOVERTWEB_API FCWMicroTreeEngine
{
public:
	static constexpr int32 MaxPlayerTextChars = 26;
	static constexpr int32 MaxRelevantPlayerItems = 4;
	static constexpr int32 MaxTrustDeltaPerEffect = 20;
	static constexpr int32 MaxRecoveryOptionsPerNode = 2;
	static constexpr int32 MaxNodesPerTree = 5;

	// ---- 状态指纹计算（防抖 & 零浪费）----
	static uint32 ComputeChannel1OpeningHash(
		const ACWNPCCharacter* NPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg);

	static uint32 ComputeChannel2RelevantStateHash(
		uint32 OpeningBeliefHash,
		const ACWNPCCharacter* NPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg);

	// ---- 相关性筹码过滤（大背包 80 件杂物 -> 仅 1~4 件相关物）----
	static TArray<FName> CollectRelevantPlayerItems(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName NPCID,
		FName FactionTag,
		int32 MaxItems = MaxRelevantPlayerItems);

	static TArray<FCWPlayerKnowledgeEntry> CollectRelevantPlayerKnowledge(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName NPCID,
		FName FactionTag,
		int32 MaxEntries = 6);

	static FCWMicroTreeDynamicAllowlist BuildDynamicAllowlist(
		const ACWNPCCharacter* NPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg);

	// ---- 通道 1：纯 NPC 视角开场白（物理禁止注入隐蔽物与 PlayerKnowledge）----
	static bool BuildChannel1OpeningRequest(
		const ACWNPCCharacter* NPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FString& OutSystemPrompt,
		FString& OutUserPrompt,
		TSharedPtr<FJsonObject>& OutJsonSchema);

	static bool HasActivePublicBlockade(const UCWWorldState* WS, const UCWContentRegistrySubsystem* Reg);
	static bool ContainsBlockadeContradiction(const FString& Text, bool bBlockadeActive);

	static bool VerifyChannel1OpeningResponse(
		const FString& RawJson,
		const TArray<FString>& ConcealedItemDisplayNames,
		FString& OutOpeningLine,
		ECWEmotion& OutOpeningMood,
		FString& OutRejectReason,
		bool bBlockadeActive = false);

	// ---- 通道 2：玩家视角增量微树 + 动态 json_schema 枚举 ----
	static bool BuildChannel2MicroTreeRequest(
		const ACWNPCCharacter* NPC,
		const FString& FrozenOpeningLine,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FCWMicroTreeDynamicAllowlist& OutAllowlist,
		FString& OutSystemPrompt,
		FString& OutUserPrompt,
		TSharedPtr<FJsonObject>& OutJsonSchema);

	// ---- 通用安检门（4 关校验 + 局部坏叶降级）----
	static FCWMicroTreeVerifyResult VerifyAndCompileMicroTree(
		const FString& RawJson,
		const FString& FrozenOpeningLine,
		ECWEmotion FrozenOpeningMood,
		uint32 OpeningBeliefHash,
		uint32 ExpectedStateHash,
		uint32 CurrentStateHash,
		uint32 ExpectedEpoch,
		uint32 CurrentEpoch,
		double WorldTime,
		const FCWMicroTreeDynamicAllowlist& Allowlist,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg);

	// ---- 五类原子世界状态原语执行器（严格单写者，返回可读结算回执）----
	static bool ExecuteMicroTreeEffects(
		UWorld* World,
		ACWNPCCharacter* NPC,
		const TArray<FCWMicroTreeEffect>& Effects,
		const FCWMicroTreeJournalLead& JournalLead,
		FString& OutFailReason,
		FString* OutSettlementSummary = nullptr);

	// ---- 台词安全、空心套话与未来空头支票拦截 ----
	static bool ContainsForbiddenFuturePromise(const FString& Text);
	static bool ContainsHollowMetaReply(const FString& Text);
	static FString ClampPlayerOptionText(const FString& InText);

	// ---- 枚举字符串转换 ----
	static FString PrimitiveOpToString(ECWMicroTreePrimitiveOp Op);
	static ECWMicroTreePrimitiveOp ParsePrimitiveOp(const FString& Str);
	static FString EmotionToString(ECWEmotion Mood);
	static ECWEmotion ParseEmotion(const FString& Str);

	// ---- Payload.DialogueMicroTrees 无损 JSON 编解码 ----
	static FString SerializeMicroTreeToJson(const FCWDialogueMicroTree& Tree);
	static bool DeserializeMicroTreeFromJson(const FString& JsonStr, FCWDialogueMicroTree& OutTree);
};
