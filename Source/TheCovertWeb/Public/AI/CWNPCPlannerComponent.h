// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AI/CWHTNTypes.h"
#include "AI/CWAIPackageTypes.h"
#include "Core/CWContentPackTypes.h"
#include "CWNPCPlannerComponent.generated.h"

class UCWWorldState;
class UCWWorldSimulation;
class UCWContentRegistrySubsystem;
class UCWNPCMemoryComponent;
class ACWAIController;

/**
 * @struct FCWNPCMotiveEvalInput
 * @brief 线程安全的纯值快照（POD），供 Worker Thread 通过 ParallelFor 并行执行五维效用打分，
 *        严禁在并行块内访问任何 UObject 或 World 状态。
 */
struct THECOVERTWEB_API FCWNPCMotiveEvalInput
{
	float HealthPercent = 100.0f;
	int32 BasePackageUtilityScore = INDEX_NONE;
	bool bHasOccupationCapability = false;
	bool bIsWorkdayHours = false;
	bool bHasOrderCapability = false;
	int32 MaxDeterrenceSeverity = 0;
	int32 PlayerFactionReputation = 0;
	bool bHasHostileFactionRelation = false;
	float SemanticFactionImpression = 0.0f;
	int32 ActiveImpactedQuestCount = 0;
	int32 ActiveQuestStakeBoostSum = 0;
};

/**
 * @class UCWNPCPlannerComponent
 * @brief WP-07 确定性自主 NPC HTN 规划引擎（五维统一效用打分 + 内容包 HTN 方法分解 + 深度<=3 计划栈）
 *
 * 核心契约 (TheCovertWeb v4.1 R2):
 * 1. 五类统一动机打分演进自 ComputePackageUtilityScore / EvaluateDeterministicUtilityPlan，绝不另起炉灶；
 * 2. 方法表从 ContentPack `NPCs[*].HTNMethods` 加载，支持前置谓词组 (AND-within-OR) 求值；
 * 3. 叶任务直接映射为 FCWAIPackage 交由 ACWAIController + UCWAIPackageExecutor 执行，消费完成/失败/中止回调；
 * 4. 有界计划栈 (MaxPlanStackDepth=3)：遭遇战斗/对话打断时压栈挂起；打断结束后弹栈重验前置谓词，
 *    仍满足则从断点续行，失效则立即重规划；
 * 5. 双向闭环：QuestStakes 拉升匹配方法得分；叶任务完成后通过单写者 WorldSimulation 反向推动 QuestWeb。
 */
UCLASS(ClassGroup=(TheCovertWeb), meta=(BlueprintSpawnableComponent))
class THECOVERTWEB_API UCWNPCPlannerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCWNPCPlannerComponent();

	static constexpr int32 MaxPlanStackDepth = 3;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** @brief 注册内容包 NPC 的 HTN 方法表 */
	UFUNCTION(BlueprintCallable, Category = "CW|HTN")
	void RegisterHTNMethods(const TArray<FCWContentHTNMethodSpec>& InMethods);

	/** @brief 清空计划栈并重新注册方法表 */
	void ResetPlannerState();

	/** @brief 五维统一效用打分（复用基础包评分与局部记忆/派系/QuestStakes） */
	FCWMotiveScoreBreakdown EvaluateFiveMotives(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Registry) const;

	/** @brief 在 GameThread 采集只读值快照，供 ParallelFor 批量无锁并行打分 */
	bool CaptureMotiveEvalInput(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Registry,
		FCWNPCMotiveEvalInput& OutInput) const;

	/** @brief 纯数值确定性五维效用求值（无 UObject 访问，线程安全） */
	static FCWMotiveScoreBreakdown EvaluateFiveMotivesFromInput(const FCWNPCMotiveEvalInput& Input);

	/** @brief 使用 ParallelFor 批量并行计算多个 NPC 的五维效用（按索引直写，零锁且与串行比特级一致） */
	static void EvaluateFiveMotivesBatchParallel(
		const TArray<FCWNPCMotiveEvalInput>& Inputs,
		TArray<FCWMotiveScoreBreakdown>& OutResults,
		bool bForceSerial = false);

	/** @brief 评估候选 HTN 方法、分解为子任务并压入有界计划栈（同时派发当前步叶子 FCWAIPackage） */
	UFUNCTION(BlueprintCallable, Category = "CW|HTN")
	bool EvaluateAndPlan(bool bForceReplan = false);

	/** @brief 中断压栈挂起：保留当前计划帧等待战斗/对话结束后重验续行 */
	UFUNCTION(BlueprintCallable, Category = "CW|HTN")
	void SuspendForInterrupt(const FString& Reason);

	/** @brief 中断结束后恢复：重验栈顶前置谓词，有效则续行，失效则丢弃并触发确定性重规划 */
	UFUNCTION(BlueprintCallable, Category = "CW|HTN")
	bool TryResumeOrReplanAfterInterrupt();

	/** @brief 叶子行为包完成/失败/中止回调（推进下一步或收束整个复合任务并写单写者世界效果） */
	void HandlePackageFinished(FName PackageName, FName LinkedPlanID, ECWPackageCompletionStatus Status);

	/** @brief 确定性/无头步进测试接口：推进完成当前激活叶子步骤 */
	UFUNCTION(BlueprintCallable, Category = "CW|HTN")
	bool CompleteActiveLeafStepForTest(ECWPackageCompletionStatus Status = ECWPackageCompletionStatus::Succeeded);

	/** @brief 来自 QuestWeb 的动态诉求激励（提高相关任务方法优先级并触发重评） */
	void NotifyQuestStakeSignal(FName QuestID, int32 StakeBoost = 40);

	/** @brief 来自 Pipeline B (CWNPCStrategyService) 的 HTN 长期动机权重注入 */
	void ApplyStrategyMotiveBoosts(const TMap<FName, int32>& Boosts, bool bTriggerReplan = true);

	UFUNCTION(BlueprintPure, Category = "CW|HTN")
	int32 GetPlanStackDepth() const { return PlanStack.Num(); }

	UFUNCTION(BlueprintPure, Category = "CW|HTN")
	bool HasActivePlan() const { return PlanStack.Num() > 0 && !PlanStack.Last().bSuspended; }

	UFUNCTION(BlueprintPure, Category = "CW|HTN")
	bool IsTopPlanSuspended() const { return PlanStack.Num() > 0 && PlanStack.Last().bSuspended; }

	const FCWHTNPlanFrame* GetTopPlanFrame() const { return PlanStack.Num() > 0 ? &PlanStack.Last() : nullptr; }
	const TArray<FCWContentHTNMethodSpec>& GetRegisteredMethods() const { return RegisteredMethods; }

	int32 GetCompletedPlanCount() const { return CompletedPlanCount; }
	int32 GetInvalidatedReplanCount() const { return InvalidatedReplanCount; }
	FName GetLastDispatchedLeafPackageName() const { return LastDispatchedLeafPackageName; }

private:
	void EnsureControllerBound();
	void HandleQuestWebUpdated();
	int32 ScoreMethodUtility(
		const FCWContentHTNMethodSpec& Method,
		const FCWMotiveScoreBreakdown& Motives,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Registry,
		FName& OutTargetEntity,
		FName& OutTargetZone,
		FName& OutLinkedQuest,
		ECWMotiveCategory& OutMotiveCat) const;

	bool DispatchCurrentStepLeaf(FCWHTNPlanFrame& TopFrame);
	void EmitCompoundTaskOutcome(const FCWHTNPlanFrame& CompletedFrame);
	bool CheckFramePreconditions(const FCWHTNPlanFrame& Frame, const UCWWorldState* WS, const UCWContentRegistrySubsystem* Registry) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|HTN", meta = (AllowPrivateAccess = "true"))
	TArray<FCWContentHTNMethodSpec> RegisteredMethods;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|HTN", meta = (AllowPrivateAccess = "true"))
	TArray<FCWHTNPlanFrame> PlanStack;

	TMap<FName, int32> QuestStakeBoosts;
	TMap<FName, int32> StrategyTaskBoosts;
	int32 LocalPlanSerial = 0;
	int32 CompletedPlanCount = 0;
	int32 InvalidatedReplanCount = 0;
	FName LastDispatchedLeafPackageName = NAME_None;
	TWeakObjectPtr<ACWAIController> BoundController;
	bool bBoundToController = false;
};
