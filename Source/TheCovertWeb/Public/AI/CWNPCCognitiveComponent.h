// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AI/CWCognitiveTypes.h"
#include "Dialogue/CWDialogueMicroTreeTypes.h"
#include "CWNPCCognitiveComponent.generated.h"

/**
 * @class UCWNPCCognitiveComponent
 * @brief NPC 认知纪元锁、Single-Flight 在途态、计划承诺期与预烘焙台词缓存组件
 */
UCLASS(ClassGroup=(TheCovertWeb), meta=(BlueprintSpawnableComponent))
class THECOVERTWEB_API UCWNPCCognitiveComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCWNPCCognitiveComponent();

	/** @brief 递增认知纪元（打断级状态变化：死亡、进入战斗、当面出示新物证等） */
	UFUNCTION(BlueprintCallable, Category = "CW|Cognitive")
	int32 IncrementEpoch(const FString& Reason = TEXT(""));

	UFUNCTION(BlueprintPure, Category = "CW|Cognitive")
	int32 GetCognitiveEpoch() const { return static_cast<int32>(CognitiveEpoch); }

	uint32 GetCognitiveEpochUnsigned() const { return CognitiveEpoch; }

	/** @brief 记录一条近期高显著性感知事件（滑动保留最近 3 条） */
	void PushRecentPerceivedEvent(const FString& EventDesc);

	const TArray<FString>& GetRecentPerceivedEvents() const { return RecentPerceivedEvents; }

	/** @brief 缓存与本次批准计划同包返回的预烘焙 Bark、GreetingBrief 与 SituationComment */
	void CacheCognitiveLines(
		const FString& InBarkLine,
		const FString& InGreetingBrief,
		uint32 ForEpoch,
		const FString& InSituationComment = FString(),
		uint32 InQuestSignature = 0);

	/** @brief 缓存由世界事件异步预烘焙的对话开场白与推荐选项（不污染 LocalBeliefs） */
	void CacheDynamicDialogue(
		const FString& InGreeting,
		const TArray<FString>& InOptions,
		uint32 ForEpoch,
		FName ForVisibleItemID = NAME_None,
		const FString& InSituationComment = FString(),
		uint32 InQuestSignature = 0,
		bool bIsHighPriorityEvent = false);

	/** @brief 预烘焙开场白是否来自高危因果事件（NPCKilled/QuestFailed/KeyItemDestroyed），优先于普通物品引导 */
	bool IsHighPriorityEventGreeting() const { return bCachedBriefIsHighPriorityEvent && bHasValidGreetingBrief && static_cast<uint32>(CachedBriefEpoch) == CognitiveEpoch; }

	/** @brief 0ms 获取未过期的预烘焙动态选项 */
	TArray<FString> GetValidDynamicOptions() const;

	/** @brief 0ms 获取与当前任务状态签名匹配的预烘焙动态选项（0 表示跳过签名校验） */
	TArray<FString> GetValidDynamicOptionsForState(uint32 CurrentQuestSignature) const;

	/** @brief 0ms 获取玩家随身携带任务关键物品时的预烘焙开场白与引导选项 */
	bool GetValidVisibleItemDialogue(FName ItemID, FString& OutGreeting, TArray<FString>& OutOptions) const;

	/** @brief 0ms 获取未过期的预烘焙开场白（若 Epoch 已变更则返回空，触发规则库兜底） */
	UFUNCTION(BlueprintPure, Category = "CW|Cognitive")
	FString GetValidGreetingBrief() const;

	/** @brief 0ms 获取与当前任务状态签名匹配的预烘焙开场白（0 表示跳过签名校验） */
	FString GetValidGreetingBriefForState(uint32 CurrentQuestSignature) const;

	/** @brief 0ms 获取未过期的预烘焙局势评论（若 Epoch 已变更或未生成则返回空） */
	UFUNCTION(BlueprintPure, Category = "CW|Cognitive")
	FString GetValidSituationComment() const;

	/** @brief 0ms 获取与当前任务状态签名匹配的预烘焙局势评论（0 表示跳过签名校验） */
	FString GetValidSituationCommentForState(uint32 CurrentQuestSignature) const;

	void InvalidateCachedBrief();

	/** @brief 读档时清空在途请求、显著性累积、缓存台词与挂起交易提案，并推进认知纪元阻断旧回调 */
	void ResetRuntimeStateForLoad();

	/** @brief [v2] 对话微树缓存持久化快照读写（与 Payload.DialogueMicroTrees 对接） */
	const FString& GetSerializedMicroTreeJson() const { return SerializedDialogueMicroTreeJson; }
	void SetSerializedMicroTreeJson(const FString& InJson);
	void ClearSerializedMicroTreeJson();

	/** @brief [v2] 双通道微树缓存读写、惰性标脏与节点访问状态维护 */
	const FCWDialogueMicroTree& GetCachedMicroTree() const { return CachedMicroTree; }
	FCWDialogueMicroTree& GetMutableCachedMicroTree() { return CachedMicroTree; }
	bool HasValidMicroTree() const { return CachedMicroTree.HasValidOpening() || CachedMicroTree.HasNodes(); }
	void SetCachedMicroTreeOpening(
		FName NPCID,
		const FString& OpeningLine,
		ECWEmotion OpeningMood,
		uint32 OpeningBeliefHash,
		uint32 SnapshotEpoch,
		double WorldTime);
	void SetCachedMicroTree(const FCWDialogueMicroTree& InTree);
	void MarkDialogueDirty() { bDialogueDirty = true; }
	void ClearDialogueDirty() { bDialogueDirty = false; }
	bool IsDialogueDirty() const { return bDialogueDirty; }
	void MarkMicroTreeNodeVisited(FName NodeID);
	void MarkMicroTreeNodeConsumed(FName NodeID);

	/** @brief 获取当前两拍演出阶段 */
	UFUNCTION(BlueprintPure, Category = "CW|Cognitive")
	ECWTwoBeatStage GetTwoBeatStage() const { return TwoBeatStage; }

	void SetTwoBeatStage(ECWTwoBeatStage NewStage) { TwoBeatStage = NewStage; }

	/** @brief 动作原语对应的承诺期基准优先级 */
	static int32 GetGoalPriority(ECWCognitiveGoal Goal);

	/** @brief 将原语转为简短字符串（Telemetry 与 Prompt 共用） */
	static FString GoalToString(ECWCognitiveGoal Goal);
	static bool ParseGoalFromString(const FString& Str, ECWCognitiveGoal& OutGoal);
	static FString RejectReasonToCode(ECWCognitiveRejectReason Reason);

	// -----------------------------------------------------------------------
	// Single-Flight、冷却与承诺期状态
	// -----------------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	FGuid InFlightRequestId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	bool bHasInFlightRequest = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	double InFlightStartWorldTime = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	int64 InFlightSnapshotSeqID = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	bool bHasPendingDirtyBeliefs = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	double LastPlanCompletedWorldTime = -100.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Sync")
	float AccumulatedSalience = 0.0f;

	// -----------------------------------------------------------------------
	// 当前采纳的认知计划与承诺期
	// -----------------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Plan")
	ECWCognitiveGoal ActiveGoal = ECWCognitiveGoal::MaintainRoutine;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Plan")
	FName ActiveGoalTargetID = FName(TEXT("None"));

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Plan")
	int32 ActiveGoalPriority = 10;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Plan")
	double CommitmentUntilWorldTime = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Plan")
	ECWTwoBeatStage TwoBeatStage = ECWTwoBeatStage::Idle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Plan")
	FString CoreObjective;

	// -----------------------------------------------------------------------
	// 预烘焙台词缓存 (0ms GreetingBrief + BarkLine)
	// -----------------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FString CachedBarkLine;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FString CachedGreetingBrief;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FString CachedSituationComment;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	int32 CachedBriefEpoch = 0;

	uint32 CachedQuestStateSignature = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	bool bHasValidGreetingBrief = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	bool bCachedBriefIsHighPriorityEvent = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	TArray<FString> CachedDynamicOptions;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FName CachedVisibleItemID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FString CachedVisibleItemGreeting;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	TArray<FString> CachedVisibleItemOptions;

	uint32 CachedVisibleItemEpoch = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Strategy")
	ECWRumorStrategy ActiveRumorStrategy = ECWRumorStrategy::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Strategy")
	FString ActiveDealTerms;

	/** Phase 3 挂起的结构化动态交易提案（玩家确认后原子执行并清空） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cognitive|Strategy")
	FCWDealProposal ActiveDealProposal;

	/** [v2] 持久化于 Payload.DialogueMicroTrees 的微树序列化快照（S/L 选项一致） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FString SerializedDialogueMicroTreeJson;

	/** [v2] 运行时已编译的双通道微树缓存（通道 1 开场白 + 通道 2 增量选项） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	FCWDialogueMicroTree CachedMicroTree;

	/** [v2] 惰性标脏位：物品拿放或认知变化仅置脏，绝不立即触发 HTTP 请求风暴 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	bool bDialogueDirty = true;

	/** [v2] 单 NPC 双通道微树刷新冷却时间戳（8s 冷静期） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive|Dialogue")
	double LastMicroTreeRequestWorldTime = -100.0;

	bool HasActiveDealProposal() const { return ActiveDealProposal.IsValidProposal(); }

private:
	uint32 CognitiveEpoch = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive", meta = (AllowPrivateAccess = "true"))
	TArray<FString> RecentPerceivedEvents;
};
