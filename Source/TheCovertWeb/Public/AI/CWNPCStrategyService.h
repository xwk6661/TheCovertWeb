// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/CWCognitiveTypes.h"
#include "Core/CWTypes.h"
#include "CWNPCStrategyService.generated.h"

class UCWWorldSimulation;
class UCWWorldState;
class UCWContentRegistrySubsystem;
class ACWNPCCharacter;
class UCWNPCCognitiveComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCognitiveTelemetryUpdated, const FCWCognitiveTelemetryRecord&, LatestRecord);

/**
 * @class UCWNPCStrategyService
 * @brief v4.1 R2 管线 B：零上帝视角 NPC 社交策略与心理推演服务
 *
 * 接管并升级原 UCWCognitiveScheduler：
 * 1. 严格零 WorldTruth 边界：快照仅包含 NPC 画像、三层相关性记忆、局部关系与可见任务诉求 (VisibleQuestStakes)；
 * 2. 管线 B 参数边界：TimeoutSeconds 默认读取 LLM 配置（显式覆盖 3.5~30s）、MaxTokens = 1536、bDisableThinking = true、Per-NPC 8s 冷却、Single-Flight 与并发上限 <= 4；
 * 3. 会话软预算 (max(24, 3 * NPC数)) + 超限按优先级弃策降级至预烘焙缓存与确定性 HTN（禁止整局永久熔断）；
 * 4. 熔断器仅统计网络/Schema 失败；四维门禁拒绝计入 PerNPCCorrectionRejects（>=3 加重冷却，LiveLLM 支持至多 1 次纠偏重试）；
 * 5. 支持社会策略提交：封闭谓词局部信念更新、HTN 动机权重微调 (StrategyTaskBoosts)、流言传播策略 (Truthful/Withhold/Distort)、动态交易/结盟条款与 Two-Beat/HTN 协同。
 */
UCLASS()
class THECOVERTWEB_API UCWNPCStrategyService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** @brief 显式绑定单写者仿真总线（幂等安全） */
	UFUNCTION(BlueprintCallable, Category = "CW|Strategy")
	void BindToWorldSimulation(UCWWorldSimulation* Simulation);

	/** @brief 评估世界事件的基础显著性分值 (0.0 ~ 1.0) */
	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	static float EvaluateEventSalience(const FCWWorldEvent& Event);

	/** @brief 玩家主动出示物证或口头指证/告知线索 -> 写入局部信念并触发高显著性策略推演 */
	UFUNCTION(BlueprintCallable, Category = "CW|Strategy")
	bool NotifyPlayerClaimOrEvidence(
		FName TargetNPCID,
		FName ClaimKey,
		const FString& ClaimValue,
		float Confidence = 0.75f,
		FName EvidenceItemID = NAME_None,
		const FString& EventDesc = TEXT(""));

	/** @brief 知识传播或目击触发器调用：为特定 NPC 请求事件驱动策略重规划 */
	UFUNCTION(BlueprintCallable, Category = "CW|Strategy")
	bool RequestReplanForNPC(
		ACWNPCCharacter* NPC,
		float SalienceScore,
		const FString& EventDesc,
		bool bEmergencyInterrupt = false);

	/** @brief 两拍搜查落地时（Beat 2）：核查目标并触发二次策略推演 */
	void NotifyTwoBeatInspectionSettled(ACWNPCCharacter* ActingNPC, FName TargetID, bool bAnomalyFound, const FString& DiscoverySummary);

	/** @brief 按管线 B 流言策略（如实 / 隐瞒 / 歪曲）向另一名在场 NPC 传递局部认知，不触碰 WorldTruth */
	UFUNCTION(BlueprintCallable, Category = "CW|Strategy")
	bool DispatchRumorWithPolicy(
		FName SpeakerNPCID,
		FName ListenerNPCID,
		FName BeliefKey,
		ECWRumorStrategy Policy,
		const FString& DistortedClaimValue = TEXT(""));

	/** @brief 构建单个 NPC 严格零 WorldTruth 隔离认知快照 */
	FCWCognitiveSnapshot BuildNPCSnapshot(const ACWNPCCharacter* NPC, const FString& TriggerReason) const;

	/** @brief 校验快照绝未泄露任何未暴露 WorldTruth 键或跨角色秘闻 */
	static bool IsSnapshotZeroWorldTruthClean(
		const FCWCognitiveSnapshot& Snapshot,
		const UCWWorldState* State,
		FString& OutLeakDetail);

	/** @brief 确定性 Utility/规则兜底策略规划器（0 AI 依赖 / 预算超限 / 熔断降级 / 离线可玩） */
	static FCWCognitiveProposal EvaluateDeterministicUtilityPlan(const FCWCognitiveSnapshot& Snapshot);

	/** @brief 规则库兜底短句（0ms 即时反应与 L3 清洗失败兜底） */
	static FString ResolveFallbackReactionLine(FName NPCID, ECWCognitiveGoal Goal, FName TargetID);

	/** @brief 供无头测试/故障注入使用的三步时序与四维门禁仲裁入口 */
	FCWCognitiveVerdict SimulateAsyncProposalResponseForTest(
		FName NPCID,
		const FGuid& RequestId,
		uint32 CapturedEpoch,
		int64 CapturedSeqID,
		const FCWCognitiveSnapshot& Snapshot,
		const FString& RawJson,
		bool bSimulateNetworkOrTimeoutFailure = false,
		int32 SimulatedElapsedMs = 450);

	/** @brief 读取当前运行时认知模式 (cw.Cognitive.Mode: 0 LiveLLM / 1 DeterministicUtility / 2 RecordedReplay) */
	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	static ECWCognitiveMode GetCognitiveMode();

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	ECWCircuitBreakerState GetCircuitBreakerState() const;

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	int32 GetConsecutiveFailures() const { return ConsecutiveFailures; }

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	int32 GetTotalLLMCallsThisSession() const { return TotalLLMCallsThisSession; }

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	int32 GetCombinedSessionLLMCalls() const;

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	static int32 GetSessionSoftBudgetCap(const UWorld* World = nullptr);

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	int32 GetInFlightRequestCount() const { return InFlightRequestMeta.Num(); }

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	int32 GetCorrectionRejectCount(FName NPCID) const { return PerNPCCorrectionRejects.FindRef(NPCID); }

	UFUNCTION(BlueprintPure, Category = "CW|Strategy")
	int32 GetPriorityDropFallbackCount() const { return PriorityDropFallbackCount; }

	const TArray<FCWCognitiveTelemetryRecord>& GetTelemetryHistory() const { return TelemetryHistory; }

	void ResetCircuitBreakerForTest();
	void ResetSessionCountersForTest();
	void RecordSyntheticLLMCallsForBudgetTest(int32 DeltaCalls);

	/** @brief 遥测更新委托（供 CWCausalTelemetryWidget 事件驱动刷新，0-Tick 轮询） */
	UPROPERTY(BlueprintAssignable, Category = "CW|Strategy|Telemetry")
	FOnCognitiveTelemetryUpdated OnTelemetryUpdated;

	/** @brief 读档时清空管线 B 在途请求表与抑制标志，防止旧档异步回调污染新世界状态 */
	void CancelAllInFlightForLoad();

	/** @brief 清空本局所有 AI 生成的台词、动态选项、回放缓存与挂起条款（新开局/切换场景/手动清缓存时调用） */
	UFUNCTION(BlueprintCallable, Category = "CW|Strategy")
	void ClearAllDialogueCaches();

	/** @brief 记录最近触发任务钩子的当事 NPC 及实际结果摘要（供同帧单向因果扩散定位第一当事方与实际结局） */
	void SetLastMilestoneActorNPC(FName NPCID, const FString& OutcomeSummary = FString())
	{
		LastMilestoneActorNPCID = NPCID;
		LastMilestoneOutcomeSummary = OutcomeSummary;
	}

	/** @brief 检查指定里程碑事件是否已完成或入队单向因果扩散（供无头测试与防重入使用） */
	bool HasProcessedCausalRipple(FName EventKey) const;

	/** @brief 单向因果扩散主入口：一级里程碑事件 -> 1 次 AI 批量推理（或离线兜底）-> 写入 1~4 名关联角色的终端状态，绝不二次递归 */
	bool ScheduleOrDispatchCausalRipple(
		FName EventKey,
		const FString& EventCategory,
		const FString& EventSummary,
		FName PrimaryNPCID,
		const TArray<FName>& HintInvolvedNPCs,
		FName RelatedQuestID = NAME_None,
		bool bImmediateSync = false,
		bool bAllowPositiveRewards = true,
		const FString& ResolutionMethod = FString(),
		const FString& CulpritVisibility = FString(),
		bool bHasEventLocation = false,
		const FVector& EventLocation = FVector::ZeroVector,
		const TArray<FString>& OutcomeFacts = TArray<FString>(),
		const FString& RelatedQuestTitle = FString());

	/** @brief 场景装配/初始化播种期暂停事件驱动 LLM 预烘焙与策略重规划（引用计数，支持嵌套） */
	void PushEventSuppression() { ++EventSuppressDepth; }
	void PopEventSuppression() { EventSuppressDepth = FMath::Max(0, EventSuppressDepth - 1); }

	/** @brief 由事件驱动在后台预烘焙 NPC 对话开场白与引导选项（不改写 LocalBeliefs、不抢占行动） */
	void PrebakeDialogueForNPC(ACWNPCCharacter* NPC, FName VisibleItemID, const FString& TriggerReason);

	/** @brief 校验玩家动态选项文案是否安全（长度、无内部英文 ID、无 Markdown 符号） */
	static bool IsSafeDynamicDialogueOption(const FString& InOption);

protected:
	UFUNCTION()
	void HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent);

private:
	struct FInFlightStrategyRequestMeta
	{
		FName NPCID = NAME_None;
		uint32 CapturedEpoch = 1;
		int64 CapturedSeqID = 0;
		FCWCognitiveSnapshot Snapshot;
		FString TriggerEventDesc;
		int32 RetryCount = 0;
	};

	UPROPERTY()
	TWeakObjectPtr<UCWWorldSimulation> BoundSimulation;

	/** 全局熔断器状态（严格只计网络/超时/Schema解析失败） */
	ECWCircuitBreakerState CircuitState = ECWCircuitBreakerState::Closed;
	int32 ConsecutiveFailures = 0;
	double CircuitOpenedWorldTime = -1000.0;
	int32 TotalLLMCallsThisSession = 0;
	int32 PriorityDropFallbackCount = 0;

	/** 当前在途并发请求表 (MaxInFlightConcurrent = 4) */
	TMap<FGuid, FInFlightStrategyRequestMeta> InFlightRequestMeta;

	/** 当前在途的对话预烘焙去重键 (NPCID:ItemID:Epoch) */
	TSet<FString> InFlightDialoguePrebakes;

	/** 录制回放缓存：NPCID:TriggerKey -> RawJSON (上限 64 条 FIFO 环) */
	TMap<FString, FString> RecordedReplayCache;
	TArray<FString> RecordedReplayOrder;

	/** Per-NPC 门禁纠错拒绝计数（>=3 触发冷却加倍，不误触全局网络熔断器） */
	TMap<FName, int32> PerNPCCorrectionRejects;

	/** 遥测流水记录（保留最近 64 条） */
	TArray<FCWCognitiveTelemetryRecord> TelemetryHistory;

	struct FPendingCausalRipple
	{
		FName EventKey = NAME_None;
		FString EventCategory;
		FString EventSummary;
		FName PrimaryNPCID = NAME_None;
		TArray<FName> HintInvolvedNPCs;
		FName RelatedQuestID = NAME_None;
		bool bAllowPositiveRewards = true;
		FString ResolutionMethod;
		FString CulpritVisibility;
		bool bHasEventLocation = false;
		FVector EventLocation = FVector::ZeroVector;
		TArray<FString> OutcomeFacts;
		FString RelatedQuestTitle;
	};

	struct FCWRippleTarget
	{
		FName NPCID = NAME_None;
		bool bIsDirect = false;
		FName HeardFromNPCID = NAME_None;
		FString RelationNote;
	};

	/** 防止策略原子提交发射事件造成重入死循环 */
	bool bSuppressEventReentrancy = false;

	/** 场景初始化播种期事件抑制计数（防止 RelatedQuests 尚未装配时发出无效 LLM 预烘焙请求） */
	int32 EventSuppressDepth = 0;

	/** 最近一次在对话钩子中直接交互的 NPC 及实际结果摘要（用于精准定位因果涟漪当事方与实际结局） */
	FName LastMilestoneActorNPCID = NAME_None;
	FString LastMilestoneOutcomeSummary;

	/** 已处理/已入队的里程碑因果涟漪去重键（单向防重入） */
	TSet<FName> ProcessedRippleKeys;

	/** 待下一帧合并派发的一级因果涟漪队列（等待同帧 RemoveItem / Belief 写完后再拍快照） */
	TArray<FPendingCausalRipple> PendingCausalRipples;
	bool bCausalRippleFlushScheduled = false;

	void FlushPendingCausalRipples();
	void ExecuteCausalRippleNow(const FPendingCausalRipple& Ripple, bool bForceDeterministic);
	void CollectRippleAudience(
		const FPendingCausalRipple& Ripple,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		TArray<FCWRippleTarget>& OutTargets) const;
	bool ApplyCausalRippleJson(
		const FPendingCausalRipple& Ripple,
		const TArray<FCWRippleTarget>& Targets,
		const TMap<FName, uint32>& CapturedEpochs,
		const FString& RawContent,
		int32 ElapsedMs);
	void ApplyDeterministicCausalRipple(
		const FPendingCausalRipple& Ripple,
		const TArray<FCWRippleTarget>& Targets,
		const FString& FallbackReason);

	/** 异步发起管线 B 请求（含可选纠偏提示词） */
	bool LaunchAsyncStrategyRequest(
		ACWNPCCharacter* NPC,
		UCWNPCCognitiveComponent* Cog,
		const FCWCognitiveSnapshot& Snapshot,
		const FString& EventDesc,
		int32 RetryCount,
		const FString& CorrectionHint);

	/** 三步时序仲裁 + 四维门禁校验 + 至多 1 次纠偏重试 + 原子提交 */
	FCWCognitiveVerdict ProcessProposalResponse(
		ACWNPCCharacter* NPC,
		const FGuid& ReqId,
		uint32 CapturedEpoch,
		int64 CapturedSeqID,
		const FCWCognitiveSnapshot& Snapshot,
		bool bHttpOk,
		int32 ElapsedMs,
		const FString& RawJson,
		int32 RetryCount,
		bool bAllowFallbackOrRetry);

	/** 检查 (SnapshotSeqID, CurrentSeqID] 区间事件是否令提案失效 (STALE_WORLD_DRIFT) */
	bool CheckWorldDriftInvalidation(
		const UCWWorldState* State,
		const FCWCognitiveProposal& Proposal,
		int64 SnapshotSeqID,
		FString& OutDriftReason) const;

	/** 将通过校验的策略提案原子提交至 WorldSimulation / NPCCognitiveComponent / NpcPlanner / AIController */
	void CommitApprovedVerdict(ACWNPCCharacter* NPC, const FCWCognitiveVerdict& Verdict);

	void RecordLLMSuccess();
	void RecordLLMFailure(double NowTime);
	bool IsCircuitOpenForNewRequests(double NowTime);

	void EmitTelemetryRecord(
		FName NPCID,
		int32 Epoch,
		int32 ElapsedMs,
		ECWCognitiveGoal Goal,
		FName TargetID,
		ECWCognitiveRejectReason VerdictCode,
		const FString& RawJson,
		const FString& Summary);

	ACWNPCCharacter* FindNPCByID(FName TargetNPCID) const;
};
