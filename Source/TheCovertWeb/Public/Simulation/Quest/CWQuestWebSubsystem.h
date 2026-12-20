// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWContentPackTypes.h"
#include "CWQuestWebSubsystem.generated.h"

class UCWWorldState;
class UCWWorldSimulation;
class UCWContentRegistrySubsystem;
class UCWSpecialStatsComponent;

/**
 * @struct FCWQuestArbiterEscalation
 * @brief 任务中枢检测到结构破损、跨任务共振或高显著越界事件时排队的仲裁请求
 * （WP-04 记录升级原因；WP-05 由 UCWQuestArbiterService 异步消费并经四维门禁回写）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestArbiterEscalation
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Escalation")
	FName QuestID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Escalation")
	FName TriggerReason = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Escalation")
	FCWWorldEvent TriggeringEvent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Escalation")
	int32 CascadeDepth = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Escalation")
	TArray<FName> ImpactedQuestIDs;
};

DECLARE_MULTICAST_DELEGATE(FOnCWQuestWebUpdatedSignature);

/**
 * @class UCWQuestWebSubsystem
 * @brief 第三层架构核心：动态任务与网状叙事中枢（UWorldSubsystem）
 *
 * 核心职责：
 * 1. 多对多反向索引（InvolvedNPCs / InvolvedFactions / KeyItemTags / KeyZones / WatchedFacts -> QuestID）；
 * 2. 确定性封闭谓词求值器（支持 FCWPredicateGroup 组内 AND / 组间 OR 析取范式）：
 *    - 命中 CompletionPredicateGroups 即 0ms 推进目标，支持 Full/Partial 抢占跳步与 Forbidden 硬阻断；
 *    - 命中 InvalidationPredicateGroups 自动标记目标失效并入队待推演升级（CascadeDepth <= 2）；
 * 3. 动态交互钩子（FCWDynamicInteractionHook）活性过滤与单写者执行，联动 SPECIAL 技能检定；
 * 4. 严格单写者纪律：所有任务账本写入一律经 UCWWorldSimulation::UpsertQuestRuntimeState / CommitQuestMutationBatch。
 */
UCLASS()
class THECOVERTWEB_API UCWQuestWebSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxCascadeDepth = 2;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** @brief 获取当前世界任务中枢（WorldContext 为空时回退最近激活的活动实例） */
	static UCWQuestWebSubsystem* Get(const UObject* WorldContext = nullptr);

	/** @brief 从 ContentRegistry 加载全部任务框架种子写入 WorldState::QuestWebLedger 并构建反向索引 */
	UFUNCTION(BlueprintCallable, Category = "QuestWeb")
	void InitializeFromContentRegistry(const UCWContentRegistrySubsystem* Registry, UCWWorldSimulation* Sim);

	/** @brief 读档恢复 WorldState 后基于现有 QuestWebLedger + ContentRegistry 重建反向索引与绑定 */
	UFUNCTION(BlueprintCallable, Category = "QuestWeb")
	void RebuildIndexFromWorldState(const UCWWorldState* WS, const UCWContentRegistrySubsystem* Registry, UCWWorldSimulation* Sim = nullptr);

	/** @brief 绑定单写者世界事件广播 */
	void BindToWorldSimulation(UCWWorldSimulation* Sim);

	/** @brief 世界事件冲击入口（O(1) 查反向索引 -> 确定性求值 -> 异常/跨任务共振入队） */
	UFUNCTION()
	void HandleWorldEvent(const FCWWorldEvent& EmittedEvent);

	/** @brief 单条封闭结构化谓词确定性求值 */
	static bool EvaluatePredicate(
		const FCWStructuredPredicate& Pred,
		const UCWWorldState* WS,
		FName OwnerContextID = NAME_None,
		const UCWContentRegistrySubsystem* Registry = nullptr);

	/** @brief 析取范式谓词组求值（任一非空 Group 内全部 Predicates 为真则返回 true） */
	static bool EvaluatePredicateGroups(
		const TArray<FCWPredicateGroup>& Groups,
		const UCWWorldState* WS,
		FName OwnerContextID = NAME_None,
		const UCWContentRegistrySubsystem* Registry = nullptr);

	/** @brief 扫描受影响任务列表：0ms 推进可达成目标、标记失效目标、执行跳步收束 */
	void EvaluateImpactedQuests(
		const TSet<FName>& QuestIDs,
		int32 CascadeDepth = 0,
		const FCWWorldEvent* TriggeringEvent = nullptr);

	/** @brief 扫描并评估当前全部活跃/潜伏任务 */
	UFUNCTION(BlueprintCallable, Category = "QuestWeb")
	void EvaluateAllActiveQuests();

	/** @brief 收集指定 NPC 或场景交互物上当前可点击的活性动态交互钩子（自动剔除死亡/离场/失效条件命中项） */
	TArray<FCWDynamicInteractionHook> CollectActiveHooksForTarget(
		FName TargetNPCOrPropID,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Registry = nullptr) const;

	/** @brief 执行动态交互钩子：含 SPECIAL 技能检定、单写者状态落地、ConsumeHook 批提交与 0ms 重估 */
	bool ExecuteHookSelection(
		FName HookID,
		FName InstigatorID,
		UCWWorldSimulation* Sim,
		UCWSpecialStatsComponent* InstigatorStats,
		FString& OutReactionText,
		bool& bOutSkillCheckPassed);

	/** @brief 受策略约束的主动跳步/补述收束（Forbidden 返回 false；Partial 写 PendingNarrativeCatchup） */
	bool TryForceSkipObjective(FName QuestID, FName ObjectiveID, const FString& Reason, UCWWorldSimulation* Sim);

	/** @brief 获取当前世界状态下的只读任务快照 */
	TArray<FCWQuestRuntimeState> GetAllQuestsSnapshot(const UCWWorldState* WS = nullptr) const;
	TArray<FCWQuestRuntimeState> GetActiveQuestsSnapshot(const UCWWorldState* WS = nullptr) const;

	/** @brief 查询指定任务框架配置与展示文案 */
	const FCWContentQuestFrameSpec* FindQuestFrameSpec(FName QuestID) const;
	FString GetQuestTitle(FName QuestID) const;
	FString GetQuestSummary(FName QuestID) const;

	/** @brief 查询反向索引受影响的关联任务集合 */
	TSet<FName> GetQuestsImpactedByEntity(FName EntityID) const;
	const TMap<FName, TSet<FName>>& GetEntityToQuestIndex() const { return EntityToQuestIndex; }

	static ECWQuestLifecycle ParseLifecycle(FName LifecycleName);
	static ECWJumpablePolicy ParseJumpablePolicy(FName PolicyName);

	/** @brief 读取/消费待异步仲裁升级队列（供 WP-05 UCWQuestArbiterService 消费） */
	const TArray<FCWQuestArbiterEscalation>& GetPendingEscalations() const { return PendingEscalations; }
	TArray<FCWQuestArbiterEscalation> ConsumePendingEscalations();

	/** @brief 任务图谱更新通知（供 CWHUDQuestLogOverlay 与遥测面板刷新） */
	FOnCWQuestWebUpdatedSignature OnQuestWebUpdated;

private:
	static TWeakObjectPtr<UCWQuestWebSubsystem> ActiveQuestWebWeak;

	/** 多对多反向索引：实体/派系/物品标签/区域/观察事实 -> QuestIDs */
	TMap<FName, TSet<FName>> EntityToQuestIndex;

	/** 当前内容包任务框架定义缓存（提供 Title / Summary / HardInvariants / ResolutionPredicateGroups） */
	TMap<FName, FCWContentQuestFrameSpec> QuestFramesByID;

	/** 缓存最近绑定的单写者与只读世界状态 */
	TWeakObjectPtr<UCWWorldSimulation> BoundSimulation;
	TWeakObjectPtr<const UCWContentRegistrySubsystem> BoundRegistry;

	/** 异常冲击与跨任务共振升级队列 */
	TArray<FCWQuestArbiterEscalation> PendingEscalations;

	bool bIsEvaluatingImpact = false;
	bool bIsDrainingDeferredEvents = false;

	/** 重入期间暂存的世界事件，在当前求值结束后按有界轮次继续消费 */
	TArray<FCWWorldEvent> DeferredReentrancyEvents;

	void IndexQuestFrame(const FCWContentQuestFrameSpec& Frame);
	void IndexQuestRuntime(const FCWQuestRuntimeState& State);
	void AddIndexEntry(FName Key, FName QuestID);
	const UCWWorldState* ResolveWorldState(const UCWWorldState* ExplicitWS = nullptr) const;
	const UCWContentRegistrySubsystem* ResolveRegistry(const UCWContentRegistrySubsystem* ExplicitReg = nullptr) const;
	static bool IsHighSalienceBoundaryEvent(const FCWWorldEvent& Event);
};
