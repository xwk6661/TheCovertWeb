// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/CWCognitiveTypes.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "CWQuestArbiterService.generated.h"

class UCWWorldState;
class UCWWorldSimulation;
class UCWContentRegistrySubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnQuestArbiterTelemetryUpdated, const FCWQuestArbiterTelemetryRecord&, LatestRecord);

/**
 * @class UCWQuestArbiterService
 * @brief Pipeline A 因果任务图谱仲裁官 (UWorldSubsystem)
 *
 * 架构职责与契约 (TheCovertWeb v4.1 R2):
 * 1. 纯事件驱动（0-Tick）：消费 UCWQuestWebSubsystem::ConsumePendingEscalations() 触发的图谱升级请求；
 * 2. 四维门禁 (D1 时序 / D2 物理真值 / D3 不可违背公理与认知隔离 / D4 可达性与钩子编译)；
 * 3. 单步纠错重试 (Retry<=1)、网络/Schema 独立熔断器、单局软预算（动态 Max(24, 3×NPCCount)，
 *    预算内优先保高优事件，2×cap 硬上限一视同仁降级）；
 * 4. 严禁直接修改任何 NPC 的 IsolatedNPCBeliefs，仅允许通过 FactsToCommit / VisibilityHooks / QuestMutationBatch 变更世界图谱。
 */
UCLASS()
class THECOVERTWEB_API UCWQuestArbiterService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** @brief 绑定世界模拟事件通道 */
	void BindToWorldSimulation(UCWWorldSimulation* Simulation);

	/** @brief 主动拉取并调度所有待处理 QuestWeb 升级事件 */
	UFUNCTION(BlueprintCallable, Category = "CW|QuestArbiter")
	int32 ProcessPendingEscalations();

	/**
	 * @brief 确定性/回归测试注入入口：执行完整 4D Gate 仲裁、重试记账与保底分支落库
	 */
	FCWQuestArbiterVerdict EvaluateProposalForTest(
		const FCWQuestArbiterEscalation& Escalation,
		int64 CapturedSeqID,
		const FString& RawProposalJson,
		bool bSimulateNetworkOrTimeoutFailure = false,
		bool bApplyApprovedOrFallback = true,
		int32 SimulatedElapsedMs = 380);

	/** @brief 当预算耗尽/熔断/越界或极端破局时，构造可通过 4D 门禁的可玩保底动态分支批次 */
	static FCWQuestMutationBatch BuildDeterministicSalvageBatch(
		const FCWQuestArbiterEscalation& Escalation,
		const UCWWorldState* State,
		const UCWQuestWebSubsystem* QuestWeb,
		const UCWContentRegistrySubsystem* Registry);

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	ECWCircuitBreakerState GetCircuitBreakerState() const;

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	int32 GetConsecutiveNetworkFailures() const { return ConsecutiveNetworkFailures; }

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	int32 GetInFlightRequestCount() const { return InFlightRequests.Num(); }

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	int32 GetTotalLLMCallsThisSession() const { return TotalLLMCallsThisSession; }

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	int32 GetCombinedSessionLLMCalls() const;

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	/** @brief [P0-1] 会话软预算上限（动态口径，转发 UCWNPCStrategyService::GetSessionSoftBudgetCap） */
	static int32 GetSessionSoftBudgetCap();

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	int32 GetCorrectionRejectCount(FName QuestID) const;

	UFUNCTION(BlueprintPure, Category = "CW|QuestArbiter")
	int32 GetFallbackExecutionCount() const { return FallbackExecutionCount; }

	const TArray<FCWQuestArbiterTelemetryRecord>& GetTelemetryHistory() const { return TelemetryHistory; }

	void ResetStateForTest();

	/** @brief [P1-3] 仅清空单任务派发冷却（不触碰会话计数/遥测），供套件连续派发同一任务 */
	void ClearDispatchCooldownForTest();

	/** @brief [P1-3] 公开派发入口：供基准套件走真实异步管线（内部转发 DispatchEscalation） */
	bool DispatchEscalationForTest(const FCWQuestArbiterEscalation& Escalation);

	UPROPERTY(BlueprintAssignable, Category = "CW|QuestArbiter|Telemetry")
	FOnQuestArbiterTelemetryUpdated OnArbiterTelemetryUpdated;

	/** @brief 读档时清空管线 A 在途请求与冷却表，防止旧档仲裁回调落盘到新档 */
	void CancelAllInFlightForLoad();

	/** @brief 新开局/切换场景时清空管线 A 回放缓存与在途请求 */
	void ClearReplayCacheForNewSession();

protected:
	UFUNCTION()
	void HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent);

	UFUNCTION()
	void HandleQuestWebUpdated();

private:
	struct FInFlightArbiterRequest
	{
		FGuid RequestId;
		FCWQuestArbiterEscalation Escalation;
		int64 CapturedSeqID = 0;
		int32 CapturedQuestEpoch = 1;
		int32 RetryCount = 0;
	};

	bool DispatchEscalation(const FCWQuestArbiterEscalation& Escalation);
	void DrainQueuedEscalations();
	int32 ScoreEscalationPriority(const FCWQuestArbiterEscalation& Escalation, const UCWQuestWebSubsystem* QuestWeb) const;
	void LaunchAsyncArbiterRequest(
		const FCWQuestArbiterEscalation& Escalation,
		int64 CapturedSeqID,
		int32 CapturedEpoch,
		int32 RetryCount,
		const FString& CorrectionHint);

	FCWQuestArbiterVerdict ProcessResponseInternal(
		const FCWQuestArbiterEscalation& Escalation,
		int64 CapturedSeqID,
		int32 CapturedQuestEpoch,
		bool bHttpOk,
		int32 ElapsedMs,
		const FString& RawJson,
		int32 RetryCount,
		bool bAllowRetryAndFallback);

	FString BuildQuestArbiterSystemPrompt() const;
	FString BuildQuestArbiterUserPrompt(
		const FCWQuestArbiterEscalation& Escalation,
		const UCWWorldState* State,
		const UCWQuestWebSubsystem* QuestWeb,
		const FString& CorrectionHint) const;

	void RecordReplayCacheEntry(const FString& Key, const FString& RawJson);
	void RecordNetworkSuccess();
	void RecordNetworkFailure(double NowTime);
	bool IsCircuitOpen(double NowTime);

	void CommitBatchIfValid(const FCWQuestMutationBatch& Batch);
	void EmitTelemetryRecord(
		FName QuestID,
		int32 QuestEpoch,
		int32 ElapsedMs,
		ECWCognitiveRejectReason VerdictCode,
		int32 RetryCount,
		bool bUsedFallback,
		const FCWQuestMutationBatch& Batch,
		const FString& Summary);

	TWeakObjectPtr<UCWWorldSimulation> BoundSimulation;
	TWeakObjectPtr<UCWQuestWebSubsystem> BoundQuestWeb;

	ECWCircuitBreakerState CircuitState = ECWCircuitBreakerState::Closed;
	int32 ConsecutiveNetworkFailures = 0;
	double CircuitOpenedWorldTime = -1000.0;
	int32 TotalLLMCallsThisSession = 0;
	int32 FallbackExecutionCount = 0;
	bool bProcessingEscalations = false;

	TMap<FGuid, FInFlightArbiterRequest> InFlightRequests;
	TArray<FCWQuestArbiterEscalation> QueuedEscalations;
	TMap<FName, double> LastQuestDispatchTime;
	TMap<FName, int32> PerQuestCorrectionRejects;

	TMap<FString, FString> RecordedReplayCache;
	TArray<FString> RecordedReplayOrder;
	TArray<FCWQuestArbiterTelemetryRecord> TelemetryHistory;
};
