// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWQuestArbiterService.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Interaction/CWActionValidator.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"

static TAutoConsoleVariable<float> CVarQuestArbiterTimeoutSeconds(
	TEXT("cw.QuestArbiter.TimeoutSeconds"),
	15.0f,
	TEXT("Pipeline A 任务仲裁官异步 LLM 超时时间 (推荐 8~12 秒)"),
	ECVF_Default);

namespace CWQuestArbiterDetail
{
	constexpr float BaseCooldownSeconds = 6.0f;
	constexpr float PenalizedCooldownSeconds = 18.0f;
	constexpr int32 PenalizeRejectThreshold = 3;
	constexpr int32 MaxInFlightConcurrent = 2;
	constexpr int32 MaxCascadeDepthAllowed = 2;
	constexpr int32 ArbiterMaxTokens = 1536;
	// [P0-1] 原 constexpr int32 SessionSoftBudget = 24 已退役：
	// 统一由 UCWNPCStrategyService::GetSessionSoftBudgetCap(World) 动态口径
	// (Max(24, 3 × 具身 NPCCount)) 提供，避免双管线闸门割裂。
	constexpr int32 CircuitFailureThreshold = 3;
	constexpr double CircuitOpenCooldownSeconds = 60.0;
	constexpr int32 MaxReplayCacheEntries = 64;

	static bool IsHighPriorityEscalation(const FCWQuestArbiterEscalation& Esc)
	{
		const FString Tag = Esc.TriggeringEvent.EventTag.ToString();
		return Esc.CascadeDepth == 0 && (
			Tag.StartsWith(TEXT("Act.Combat.Eliminated")) ||
			Tag.StartsWith(TEXT("Act.Combat.Death")) ||
			Tag.StartsWith(TEXT("Act.Item.Destroyed")));
	}

	static int32 CountDynamicObjectivesAndHooks(const FCWQuestMutationBatch& Batch, int32& OutHookCount)
	{
		int32 DynCount = 0;
		OutHookCount = 0;
		for (const FCWQuestMutationAction& Act : Batch.Actions)
		{
			if (Act.ActionType == ECWQuestMutationActionType::AddDynamicObjective)
			{
				++DynCount;
				OutHookCount += Act.NewObjective.InteractionHooks.Num();
			}
		}
		return DynCount;
	}

	static bool HasActiveSalvageObjective(const FCWQuestRuntimeState* Runtime)
	{
		if (!Runtime)
		{
			return false;
		}
		for (const FCWQuestObjectiveRecord& Obj : Runtime->Objectives)
		{
			if (Obj.bIsDynamic
				&& (Obj.State == ECWQuestObjectiveState::Active || Obj.State == ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
				&& Obj.ObjectiveID.ToString().Contains(TEXT("_DynSalvage_")))
			{
				return true;
			}
		}
		return false;
	}
}

void UCWQuestArbiterService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ResetStateForTest();
}

void UCWQuestArbiterService::Deinitialize()
{
	CancelAllInFlightForLoad();
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWQuestArbiterService::HandleWorldEventEmitted);
		BoundSimulation.Reset();
	}
	if (BoundQuestWeb.IsValid())
	{
		BoundQuestWeb->OnQuestWebUpdated.RemoveAll(this);
		BoundQuestWeb.Reset();
	}
	TelemetryHistory.Reset();
	Super::Deinitialize();
}

void UCWQuestArbiterService::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (ACWGameModeBase* GM = InWorld.GetAuthGameMode<ACWGameModeBase>())
	{
		if (GM->WorldSimulation)
		{
			BindToWorldSimulation(GM->WorldSimulation);
		}
	}
	if (UCWQuestWebSubsystem* QW = InWorld.GetSubsystem<UCWQuestWebSubsystem>())
	{
		BoundQuestWeb = QW;
		QW->OnQuestWebUpdated.RemoveAll(this);
		QW->OnQuestWebUpdated.AddUObject(this, &UCWQuestArbiterService::HandleQuestWebUpdated);
	}
}

void UCWQuestArbiterService::BindToWorldSimulation(UCWWorldSimulation* Simulation)
{
	if (!Simulation || BoundSimulation.Get() == Simulation)
	{
		return;
	}
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWQuestArbiterService::HandleWorldEventEmitted);
	}
	BoundSimulation = Simulation;
	Simulation->OnWorldEventEmitted.AddUniqueDynamic(this, &UCWQuestArbiterService::HandleWorldEventEmitted);
}

void UCWQuestArbiterService::ResetStateForTest()
{
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveNetworkFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
	TotalLLMCallsThisSession = 0;
	FallbackExecutionCount = 0;
	InFlightRequests.Empty();
	QueuedEscalations.Empty();
	LastQuestDispatchTime.Empty();
	PerQuestCorrectionRejects.Empty();
	RecordedReplayCache.Empty();
	RecordedReplayOrder.Empty();
	TelemetryHistory.Reset();
}

void UCWQuestArbiterService::ClearDispatchCooldownForTest()
{
	// [P1-3] 套件需在短时间内对同一任务连续派发多组越界事件；只清冷却，保留会话计数与遥测
	LastQuestDispatchTime.Empty();
}

bool UCWQuestArbiterService::DispatchEscalationForTest(const FCWQuestArbiterEscalation& Escalation)
{
	return DispatchEscalation(Escalation);
}

ECWCircuitBreakerState UCWQuestArbiterService::GetCircuitBreakerState() const{
	if (CircuitState == ECWCircuitBreakerState::Open)
	{
		const double NowTime = GetWorld() ? GetWorld()->GetTimeSeconds() : FPlatformTime::Seconds();
		if ((NowTime - CircuitOpenedWorldTime) >= CWQuestArbiterDetail::CircuitOpenCooldownSeconds)
		{
			return ECWCircuitBreakerState::HalfOpen;
		}
	}
	return CircuitState;
}

int32 UCWQuestArbiterService::GetCombinedSessionLLMCalls() const
{
	int32 Combined = TotalLLMCallsThisSession;
	if (const UWorld* World = GetWorld())
	{
		if (const UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>())
		{
			Combined += StrategySvc->GetTotalLLMCallsThisSession();
		}
	}
	return Combined;
}

int32 UCWQuestArbiterService::GetSessionSoftBudgetCap()
{
	// [P0-1] 静态版本无 World 上下文：优先取当前游戏世界的动态 cap，
	// 取不到时回落到 Strategy 的基线常量，避免再次出现「硬编码 24」的双口径。
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				if (const UWorld* World = Context.World())
				{
					return UCWNPCStrategyService::GetSessionSoftBudgetCap(World);
				}
			}
		}
	}
	return UCWNPCStrategyService::GetSessionSoftBudgetCap(nullptr);
}

int32 UCWQuestArbiterService::GetCorrectionRejectCount(FName QuestID) const
{
	if (const int32* Found = PerQuestCorrectionRejects.Find(QuestID))
	{
		return *Found;
	}
	return 0;
}

void UCWQuestArbiterService::HandleWorldEventEmitted(const FCWWorldEvent& /*EmittedEvent*/)
{
	ProcessPendingEscalations();
}

void UCWQuestArbiterService::HandleQuestWebUpdated()
{
	ProcessPendingEscalations();
}

int32 UCWQuestArbiterService::ProcessPendingEscalations()
{
	if (bProcessingEscalations)
	{
		return 0;
	}
	UWorld* World = GetWorld();
	UCWQuestWebSubsystem* QuestWeb = BoundQuestWeb.IsValid()
		? BoundQuestWeb.Get()
		: (World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr);
	if (!QuestWeb)
	{
		return 0;
	}

	bProcessingEscalations = true;
	TArray<FCWQuestArbiterEscalation> Escalations = QuestWeb->ConsumePendingEscalations();
	// 优先派发目标失效与直接命中的任务，避免无关任务抢占并发槽位
	Escalations.Sort([this, QuestWeb](const FCWQuestArbiterEscalation& A, const FCWQuestArbiterEscalation& B)
	{
		return ScoreEscalationPriority(A, QuestWeb) > ScoreEscalationPriority(B, QuestWeb);
	});
	int32 Dispatched = 0;
	for (const FCWQuestArbiterEscalation& Esc : Escalations)
	{
		if (DispatchEscalation(Esc))
		{
			++Dispatched;
		}
	}
	bProcessingEscalations = false;
	return Dispatched;
}

int32 UCWQuestArbiterService::ScoreEscalationPriority(
	const FCWQuestArbiterEscalation& Escalation,
	const UCWQuestWebSubsystem* QuestWeb) const
{
	int32 Score = 0;
	if (Escalation.TriggerReason == FName(TEXT("Invalidated")))
	{
		Score += 100;
	}
	else if (Escalation.TriggerReason == FName(TEXT("CrossQuestResonance")))
	{
		Score += 10;
	}
	if (CWQuestArbiterDetail::IsHighPriorityEscalation(Escalation))
	{
		Score += 40;
	}
	if (QuestWeb)
	{
		if (const FCWContentQuestFrameSpec* Frame = QuestWeb->FindQuestFrameSpec(Escalation.QuestID))
		{
			const FString TargetStr = Escalation.TriggeringEvent.TargetID.ToString();
			const FString PayloadStr = Escalation.TriggeringEvent.PayloadJSON;
			for (const FName& FactKey : Frame->WatchedFacts)
			{
				const FString KeyStr = FactKey.ToString();
				if ((!TargetStr.IsEmpty() && TargetStr.Contains(KeyStr)) || (!PayloadStr.IsEmpty() && PayloadStr.Contains(KeyStr)))
				{
					Score += 60;
					break;
				}
			}
			for (const FName& ItemKey : Frame->KeyItemTags)
			{
				const FString KeyStr = ItemKey.ToString();
				if ((!TargetStr.IsEmpty() && TargetStr.Equals(KeyStr, ESearchCase::IgnoreCase)) || (!PayloadStr.IsEmpty() && PayloadStr.Contains(KeyStr)))
				{
					Score += 30;
					break;
				}
			}
		}
	}
	return Score;
}

void UCWQuestArbiterService::DrainQueuedEscalations()
{
	if (QueuedEscalations.Num() == 0 || InFlightRequests.Num() >= CWQuestArbiterDetail::MaxInFlightConcurrent)
	{
		return;
	}
	UWorld* World = GetWorld();
	const UCWQuestWebSubsystem* QuestWeb = World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr;
	QueuedEscalations.Sort([this, QuestWeb](const FCWQuestArbiterEscalation& A, const FCWQuestArbiterEscalation& B)
	{
		return ScoreEscalationPriority(A, QuestWeb) > ScoreEscalationPriority(B, QuestWeb);
	});
	while (QueuedEscalations.Num() > 0 && InFlightRequests.Num() < CWQuestArbiterDetail::MaxInFlightConcurrent)
	{
		FCWQuestArbiterEscalation NextEsc = QueuedEscalations[0];
		QueuedEscalations.RemoveAt(0);
		DispatchEscalation(NextEsc);
	}
}

bool UCWQuestArbiterService::DispatchEscalation(const FCWQuestArbiterEscalation& Escalation)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
	UCWQuestWebSubsystem* QuestWeb = World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr;
	if (!WS || !QuestWeb || Escalation.QuestID.IsNone())
	{
		return false;
	}

	if (Escalation.CascadeDepth > CWQuestArbiterDetail::MaxCascadeDepthAllowed)
	{
		UE_LOG(LogCW, Log, TEXT("[QuestArbiter] Quest %s 级联深度 %d > 2，拦截递归 LLM 升级"),
			*Escalation.QuestID.ToString(), Escalation.CascadeDepth);
		return false;
	}

	const double NowTime = World ? World->GetTimeSeconds() : FPlatformTime::Seconds();
	const int32 RejectCount = GetCorrectionRejectCount(Escalation.QuestID);
	const float Cooldown = (RejectCount >= CWQuestArbiterDetail::PenalizeRejectThreshold)
		? CWQuestArbiterDetail::PenalizedCooldownSeconds
		: CWQuestArbiterDetail::BaseCooldownSeconds;
	if (const double* LastTime = LastQuestDispatchTime.Find(Escalation.QuestID))
	{
		if ((NowTime - *LastTime) < Cooldown)
		{
			return false;
		}
	}

	const FCWQuestRuntimeState* Runtime = WS->FindQuestState(Escalation.QuestID);
	const int32 CapturedEpoch = Runtime ? Runtime->QuestEpoch : 1;
	const int64 CapturedSeqID = WS->GetCurrentSeqID();

	const ECWCognitiveMode Mode = UCWNPCStrategyService::GetCognitiveMode();
	if (Mode == ECWCognitiveMode::RecordedReplay)
	{
		const FString CacheKey = FString::Printf(TEXT("%s:%s"),
			*Escalation.QuestID.ToString(), *Escalation.TriggeringEvent.EventTag.ToString());
		if (const FString* Replayed = RecordedReplayCache.Find(CacheKey))
		{
			LastQuestDispatchTime.Add(Escalation.QuestID, NowTime);
			ProcessResponseInternal(Escalation, CapturedSeqID, CapturedEpoch, true, 1, *Replayed, 0, true);
			return true;
		}
	}

	UCWLLMTransportClient* Transport = (GM && GM->SemanticProvider) ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	const bool bHasApiKey = Transport && Transport->HasConfiguredApiKey();
	const bool bCircuitOpen = IsCircuitOpen(NowTime);
	// [P0-1] 与 Strategy 侧 (UCWNPCStrategyService::GetSessionSoftBudgetCap) 统一动态口径
	const int32 BudgetCap = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);
	const int32 CombinedCalls = GetCombinedSessionLLMCalls();
	const bool bBudgetTight = CombinedCalls >= BudgetCap;
	const bool bPriorityDropFallback = bBudgetTight && !CWQuestArbiterDetail::IsHighPriorityEscalation(Escalation);
	// [P0-1] 硬上限兜底：无论优先级如何，越过 2×cap 后必须停发，防止高优风暴穿透预算
	const bool bHardBudgetExhausted = CombinedCalls >= (BudgetCap * 2);
	const bool bConcurrencyCapped = (InFlightRequests.Num() >= CWQuestArbiterDetail::MaxInFlightConcurrent);

	// 并发满槽时在 LiveLLM 模式下先排队等候空槽，避免直接掉入硬编码保底分支
	if (Mode == ECWCognitiveMode::LiveLLM && !bCircuitOpen && bHasApiKey &&
		!bPriorityDropFallback && !bHardBudgetExhausted && bConcurrencyCapped)
	{
		const bool bAlreadyQueued = QueuedEscalations.ContainsByPredicate([&](const FCWQuestArbiterEscalation& Item)
		{
			return Item.QuestID == Escalation.QuestID;
		});
		if (!bAlreadyQueued && QueuedEscalations.Num() < 8)
		{
			QueuedEscalations.Add(Escalation);
			UE_LOG(LogCW, Log, TEXT("[QuestArbiter] 并发槽位已满 (%d/%d)，任务 %s 排队等待 LLM 仲裁。"),
				InFlightRequests.Num(), CWQuestArbiterDetail::MaxInFlightConcurrent, *Escalation.QuestID.ToString());
		}
		return true;
	}

	LastQuestDispatchTime.Add(Escalation.QuestID, NowTime);

	// [P0-1] 关键修复：条件中不得再出现裸 bBudgetTight——
	// 否则预算一紧就恒真短路，bPriorityDropFallback 的「仅降级非高优」语义永远不生效，
	// 高优事件会被一并拦入兜底分支，违背「预算内优先保高优」的设计意图。
	if (Mode == ECWCognitiveMode::DeterministicUtility || bCircuitOpen || !bHasApiKey ||
		bPriorityDropFallback || bHardBudgetExhausted)
	{
		FCWQuestMutationBatch CommittedBatch;
		if (Runtime && Runtime->Lifecycle == ECWQuestLifecycle::Active && !CWQuestArbiterDetail::HasActiveSalvageObjective(Runtime))
		{
			const FCWQuestMutationBatch Salvage = BuildDeterministicSalvageBatch(
				Escalation, WS, QuestWeb, UCWContentRegistrySubsystem::Get());
			FCWQuestArbiterVerdict Verdict = UCWActionValidator::ValidateQuestArbiterProposal(
				WS, QuestWeb, CapturedSeqID, TEXT(""), &Salvage);
			if (Verdict.bApproved)
			{
				CommitBatchIfValid(Verdict.ParsedBatch);
				CommittedBatch = Verdict.ParsedBatch;
			}
		}
		++FallbackExecutionCount;
		const ECWCognitiveRejectReason Code = bCircuitOpen
			? ECWCognitiveRejectReason::CircuitBreakerFallback
			: ECWCognitiveRejectReason::Approved;
		const FString Summary = bCircuitOpen
			? TEXT("PipelineA CircuitOpen -> 4D-Validated Salvage Branch")
			: (bHardBudgetExhausted
				? TEXT("PipelineA HardBudgetExhausted -> 4D-Validated Salvage Branch")
				: (bPriorityDropFallback
					? TEXT("PipelineA SessionBudget PriorityDrop -> 4D-Validated Salvage Branch")
					: TEXT("PipelineA Deterministic Salvage Branch")));
		EmitTelemetryRecord(Escalation.QuestID, CapturedEpoch, 0, Code, 0, true, CommittedBatch, Summary);
		return true;
	}

	LaunchAsyncArbiterRequest(Escalation, CapturedSeqID, CapturedEpoch, 0, FString());
	return true;
}

void UCWQuestArbiterService::LaunchAsyncArbiterRequest(
	const FCWQuestArbiterEscalation& Escalation,
	int64 CapturedSeqID,
	int32 CapturedEpoch,
	int32 RetryCount,
	const FString& CorrectionHint)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
	UCWQuestWebSubsystem* QuestWeb = World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr;
	UCWLLMTransportClient* Transport = (GM && GM->SemanticProvider) ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	if (!WS || !QuestWeb || !Transport)
	{
		return;
	}

	++TotalLLMCallsThisSession;
	const float TimeoutSec = FMath::Clamp(CVarQuestArbiterTimeoutSeconds.GetValueOnGameThread(), 8.0f, 30.0f);
	const FString SysPrompt = BuildQuestArbiterSystemPrompt();
	const FString UserPrompt = BuildQuestArbiterUserPrompt(Escalation, WS, QuestWeb, CorrectionHint);

	TWeakObjectPtr<UCWQuestArbiterService> WeakThis(this);
	TSharedRef<bool> bCallbackCompleted = MakeShared<bool>(false);
	TSharedRef<bool> bDispatchReturned = MakeShared<bool>(false);
	const FGuid ReqId = Transport->SendChatCompletionAsync(
		SysPrompt,
		UserPrompt,
		TimeoutSec,
		CWQuestArbiterDetail::ArbiterMaxTokens,
		0.2f,
		FString::Printf(TEXT("ARB-%s"), *Escalation.QuestID.ToString()),
		[WeakThis, bCallbackCompleted, bDispatchReturned, Escalation, CapturedSeqID, CapturedEpoch, RetryCount](const FGuid& CompletedId, bool bHttpOk, int32 /*HttpCode*/, int32 ElapsedMs, const FString& Content)
		{
			*bCallbackCompleted = true;
			if (!WeakThis.IsValid())
			{
				return;
			}
			FInFlightArbiterRequest ReqMeta;
			if (WeakThis->InFlightRequests.RemoveAndCopyValue(CompletedId, ReqMeta))
			{
				WeakThis->ProcessResponseInternal(
					ReqMeta.Escalation, ReqMeta.CapturedSeqID, ReqMeta.CapturedQuestEpoch,
					bHttpOk, ElapsedMs, Content, ReqMeta.RetryCount, true);
			}
			else if (!*bDispatchReturned)
			{
				WeakThis->ProcessResponseInternal(
					Escalation, CapturedSeqID, CapturedEpoch,
					bHttpOk, ElapsedMs, Content, RetryCount, true);
			}
			WeakThis->DrainQueuedEscalations();
		});
	*bDispatchReturned = true;

	if (!*bCallbackCompleted)
	{
		FInFlightArbiterRequest Meta;
		Meta.RequestId = ReqId;
		Meta.Escalation = Escalation;
		Meta.CapturedSeqID = CapturedSeqID;
		Meta.CapturedQuestEpoch = CapturedEpoch;
		Meta.RetryCount = RetryCount;
		InFlightRequests.Add(ReqId, MoveTemp(Meta));
	}
}

FCWQuestArbiterVerdict UCWQuestArbiterService::EvaluateProposalForTest(
	const FCWQuestArbiterEscalation& Escalation,
	int64 CapturedSeqID,
	const FString& RawProposalJson,
	bool bSimulateNetworkOrTimeoutFailure,
	bool bApplyApprovedOrFallback,
	int32 SimulatedElapsedMs)
{
	const ACWGameModeBase* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const FCWQuestRuntimeState* Runtime = (GM && GM->WorldState) ? GM->WorldState->FindQuestState(Escalation.QuestID) : nullptr;
	return ProcessResponseInternal(
		Escalation,
		CapturedSeqID,
		Runtime ? Runtime->QuestEpoch : 1,
		!bSimulateNetworkOrTimeoutFailure,
		SimulatedElapsedMs,
		RawProposalJson,
		0,
		bApplyApprovedOrFallback);
}

FCWQuestArbiterVerdict UCWQuestArbiterService::ProcessResponseInternal(
	const FCWQuestArbiterEscalation& Escalation,
	int64 CapturedSeqID,
	int32 CapturedQuestEpoch,
	bool bHttpOk,
	int32 ElapsedMs,
	const FString& RawJson,
	int32 RetryCount,
	bool bAllowRetryAndFallback)
{
	FCWQuestArbiterVerdict Verdict;
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
	UCWQuestWebSubsystem* QuestWeb = World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr;
	if (!WS || !QuestWeb)
	{
		Verdict.RejectReason = ECWCognitiveRejectReason::HardGateTargetInvalid;
		return Verdict;
	}

	const double NowTime = World ? World->GetTimeSeconds() : FPlatformTime::Seconds();
	const FCWQuestRuntimeState* Runtime = WS->FindQuestState(Escalation.QuestID);
	const int32 CurrentEpoch = Runtime ? Runtime->QuestEpoch : 1;

	if (!bHttpOk)
	{
		RecordNetworkFailure(NowTime);
		Verdict.bApproved = false;
		Verdict.RejectReason = (CircuitState == ECWCircuitBreakerState::Open)
			? ECWCognitiveRejectReason::CircuitBreakerFallback
			: ECWCognitiveRejectReason::TimeoutFallback;
		Verdict.RejectDetail = TEXT("Pipeline A HTTP/超时异常，切换确定性保底分支");

		if (bAllowRetryAndFallback)
		{
			if (!Runtime || Runtime->QuestEpoch != CapturedQuestEpoch ||
				Runtime->Lifecycle != ECWQuestLifecycle::Active)
			{
				Verdict.RejectReason = ECWCognitiveRejectReason::StaleEpochDropped;
				Verdict.RejectDetail = TEXT("Pipeline A 超时保底放弃：任务纪元已变化或已非活跃");
				EmitTelemetryRecord(Escalation.QuestID, CurrentEpoch, ElapsedMs, Verdict.RejectReason, RetryCount, false, Verdict.ParsedBatch, Verdict.RejectDetail);
				return Verdict;
			}
			if (!CWQuestArbiterDetail::HasActiveSalvageObjective(Runtime))
			{
				const FCWQuestMutationBatch Salvage = BuildDeterministicSalvageBatch(
					Escalation, WS, QuestWeb, UCWContentRegistrySubsystem::Get());
				FCWQuestArbiterVerdict SalvageVerdict = UCWActionValidator::ValidateQuestArbiterProposal(
					WS, QuestWeb, CapturedSeqID, TEXT(""), &Salvage);
				if (SalvageVerdict.bApproved)
				{
					CommitBatchIfValid(SalvageVerdict.ParsedBatch);
					Verdict.ParsedBatch = SalvageVerdict.ParsedBatch;
				}
			}
			++FallbackExecutionCount;
		}
		EmitTelemetryRecord(Escalation.QuestID, CurrentEpoch, ElapsedMs, Verdict.RejectReason, RetryCount, true, Verdict.ParsedBatch, Verdict.RejectDetail);
		return Verdict;
	}

	Verdict = UCWActionValidator::ValidateQuestArbiterProposal(
		WS, QuestWeb, CapturedSeqID, RawJson, nullptr, CapturedQuestEpoch);
	if (!Verdict.bApproved)
	{
		// Schema 格式错误与 D1-D4 语义门禁拒绝均仅计入单任务纠错计数，不污染全局网络熔断器。
		int32& Count = PerQuestCorrectionRejects.FindOrAdd(Escalation.QuestID);
		++Count;

		EmitTelemetryRecord(Escalation.QuestID, CurrentEpoch, ElapsedMs, Verdict.RejectReason, RetryCount, false, Verdict.ParsedBatch, Verdict.RejectDetail);

		if (bAllowRetryAndFallback)
		{
			const bool bCanRetryLive = (RetryCount < 1) &&
				UCWNPCStrategyService::GetCognitiveMode() == ECWCognitiveMode::LiveLLM &&
				!IsCircuitOpen(NowTime) &&
				GetCombinedSessionLLMCalls() < UCWNPCStrategyService::GetSessionSoftBudgetCap(World) &&
				InFlightRequests.Num() < CWQuestArbiterDetail::MaxInFlightConcurrent &&
				GM && GM->SemanticProvider && GM->SemanticProvider->GetOrCreateTransportClient() && GM->SemanticProvider->GetOrCreateTransportClient()->HasConfiguredApiKey();

			if (bCanRetryLive &&
				Verdict.RejectReason != ECWCognitiveRejectReason::StaleEpochDropped &&
				Verdict.RejectReason != ECWCognitiveRejectReason::StaleWorldDrift)
			{
				const FString Hint = FString::Printf(
					TEXT("[%s] %s"),
					*UCWNPCCognitiveComponent::RejectReasonToCode(Verdict.RejectReason),
					*Verdict.RejectDetail);
				LaunchAsyncArbiterRequest(Escalation, WS->GetCurrentSeqID(), CurrentEpoch, RetryCount + 1, Hint);
				return Verdict;
			}

			if (Verdict.RejectReason == ECWCognitiveRejectReason::StaleEpochDropped ||
				Verdict.RejectReason == ECWCognitiveRejectReason::StaleWorldDrift ||
				!Runtime || Runtime->Lifecycle != ECWQuestLifecycle::Active ||
				CWQuestArbiterDetail::HasActiveSalvageObjective(Runtime))
			{
				return Verdict;
			}

			const FCWQuestMutationBatch Salvage = BuildDeterministicSalvageBatch(
				Escalation, WS, QuestWeb, UCWContentRegistrySubsystem::Get());
			FCWQuestArbiterVerdict SalvageVerdict = UCWActionValidator::ValidateQuestArbiterProposal(
				WS, QuestWeb, WS->GetCurrentSeqID(), TEXT(""), &Salvage);
			if (SalvageVerdict.bApproved)
			{
				CommitBatchIfValid(SalvageVerdict.ParsedBatch);
			}
			++FallbackExecutionCount;
			EmitTelemetryRecord(Escalation.QuestID, CurrentEpoch, 0, Verdict.RejectReason, RetryCount, true,
				SalvageVerdict.ParsedBatch, TEXT("4D Gate Reject -> Deterministic Salvage Fallback"));
		}
		return Verdict;
	}

	RecordNetworkSuccess();
	PerQuestCorrectionRejects.Add(Escalation.QuestID, 0);

	const FString CacheKey = FString::Printf(TEXT("%s:%s"),
		*Escalation.QuestID.ToString(), *Escalation.TriggeringEvent.EventTag.ToString());
	RecordReplayCacheEntry(CacheKey, RawJson);

	if (bAllowRetryAndFallback)
	{
		CommitBatchIfValid(Verdict.ParsedBatch);
	}
	EmitTelemetryRecord(Escalation.QuestID, CurrentEpoch, ElapsedMs, ECWCognitiveRejectReason::Approved, RetryCount, false,
		Verdict.ParsedBatch, TEXT("4D Gate Approved & Committed"));
	return Verdict;
}

FCWQuestMutationBatch UCWQuestArbiterService::BuildDeterministicSalvageBatch(
	const FCWQuestArbiterEscalation& Escalation,
	const UCWWorldState* State,
	const UCWQuestWebSubsystem* QuestWeb,
	const UCWContentRegistrySubsystem* Registry)
{
	FCWQuestMutationBatch Batch;
	Batch.PrimaryQuestID = Escalation.QuestID;

	const FCWQuestRuntimeState* Runtime = State ? State->FindQuestState(Escalation.QuestID) : nullptr;
	const FCWContentQuestFrameSpec* Frame = QuestWeb ? QuestWeb->FindQuestFrameSpec(Escalation.QuestID) : nullptr;
	Batch.ExpectedQuestEpoch = Runtime ? Runtime->QuestEpoch : 1;

	const int64 Seq = State ? State->GetCurrentSeqID() : 0;
	const FName SalvageObjID = FName(*FString::Printf(TEXT("%s_DynSalvage_%lld"), *Escalation.QuestID.ToString(), Seq));
	const FName SalvageFactKey = FName(*FString::Printf(TEXT("Fact.Salvage.%s.%lld"), *Escalation.QuestID.ToString(), Seq));

	// 选择当前任务关联（或同场景）首个存活实体作为保底 Hook 落点，绝不挂接死亡实体
	FName AliveHookTarget = NAME_None;
	if (Frame && State)
	{
		for (const FName& Candidate : Frame->InvolvedNPCs)
		{
			if (!Candidate.IsNone() && !State->IsEntityDead(Candidate))
			{
				AliveHookTarget = Candidate;
				break;
			}
		}
	}
	if (AliveHookTarget.IsNone() && Registry && State)
	{
		for (const TPair<FName, FCWSceneNPCSpec>& Pair : Registry->GetNPCSpecMap())
		{
			const FCWSceneNPCSpec& NPCSpec = Pair.Value;
			if (!NPCSpec.NPCID.IsNone() && !State->IsEntityDead(NPCSpec.NPCID))
			{
				AliveHookTarget = NPCSpec.NPCID;
				break;
			}
		}
	}
	if (AliveHookTarget.IsNone() && Registry)
	{
		for (const TPair<FName, FCWScenePropSpec>& Pair : Registry->GetPropSpecMap())
		{
			const FCWScenePropSpec& PropSpec = Pair.Value;
			if (!PropSpec.PropID.IsNone())
			{
				AliveHookTarget = PropSpec.PropID;
				break;
			}
		}
	}

	const FString DisplayTarget = (!AliveHookTarget.IsNone() && Registry)
		? Registry->ResolveEntityDisplayName(AliveHookTarget)
		: (AliveHookTarget.IsNone() ? TEXT("知情者") : AliveHookTarget.ToString());

	FString HumanSummary;
	if (Escalation.TriggerReason == FName(TEXT("Invalidated")))
	{
		HumanSummary = FString::Printf(TEXT("原有线索已中断，去问问%s还有没有别的门路"), *DisplayTarget);
	}
	else if (Escalation.TriggerReason == FName(TEXT("CrossQuestResonance")))
	{
		HumanSummary = FString::Printf(TEXT("局势波及多方，向%s打听各方最新动向"), *DisplayTarget);
	}
	else
	{
		HumanSummary = FString::Printf(TEXT("近来风声有变，向%s了解情况并确认下一步"), *DisplayTarget);
	}

	FCWQuestMutationAction AddDyn;
	AddDyn.ActionType = ECWQuestMutationActionType::AddDynamicObjective;
	AddDyn.QuestID = Escalation.QuestID;
	AddDyn.ObjectiveID = SalvageObjID;
	AddDyn.ReasonOrSummary = HumanSummary;
	AddDyn.NewObjective.ObjectiveID = SalvageObjID;
	AddDyn.NewObjective.bIsDynamic = true;
	AddDyn.NewObjective.JumpablePolicy = ECWJumpablePolicy::Partial;
	AddDyn.NewObjective.State = ECWQuestObjectiveState::Active;
	AddDyn.NewObjective.LogSummary = FText::FromString(AddDyn.ReasonOrSummary);

	FCWPredicateGroup CompGrp;
	FCWStructuredPredicate CompPred;
	CompPred.Op = ECWPredicateOp::GlobalFactPresent;
	CompPred.TagOrKey = SalvageFactKey;
	CompPred.ExpectedValue = TEXT("true");
	CompGrp.Predicates.Add(CompPred);
	AddDyn.NewObjective.CompletionPredicateGroups.Add(CompGrp);

	if (!AliveHookTarget.IsNone())
	{
		FCWDynamicInteractionHook Hook;
		Hook.HookID = FName(*FString::Printf(TEXT("Hook_Salvage_%s_%lld"), *Escalation.QuestID.ToString(), Seq));
		Hook.QuestID = Escalation.QuestID;
		Hook.TargetNPCOrPropID = AliveHookTarget;
		Hook.PlayerOptionLabel = FText::FromString(FString::Printf(TEXT("向%s打听刚刚的变故与后续打算"), *DisplayTarget));
		Hook.ImmediateNPCReaction = FText::FromString(TEXT("「这事我也有所耳闻……眼下局面变了，原来的路子未必走得通，你最好再多问问旁人。」"));
		Hook.OnSelectEffectPredicate = CompPred;

		FCWPredicateGroup InvGrp;
		FCWStructuredPredicate InvPred;
		InvPred.Op = ECWPredicateOp::EntityDead;
		InvPred.SubjectID = AliveHookTarget;
		InvGrp.Predicates.Add(InvPred);
		Hook.InvalidationPredicateGroups.Add(InvGrp);
		AddDyn.NewObjective.InteractionHooks.Add(MoveTemp(Hook));
	}

	Batch.Actions.Add(MoveTemp(AddDyn));
	return Batch;
}

FString UCWQuestArbiterService::BuildQuestArbiterSystemPrompt() const
{
	FString RoleBrief = TEXT("You are the causal quest arbiter supervising dynamic quest branches under strict HardInvariants.");
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get())
	{
		RoleBrief = Registry->GetLLMPrompt(TEXT("QuestArbiterRoleBrief"), RoleBrief);
	}

	return FString::Printf(
		TEXT("%s\n"
			"Output ONLY valid SchemaVersion=2 JSON:\n"
			"{\"SchemaVersion\":2,\"QuestID\":\"<ID>\",\"QuestEpoch\":<int>,\"SnapshotSeqID\":<int>,"
			"\"Actions\":[{\"ActionType\":\"AddDynamicObjective\",\"ObjectiveID\":\"<ID>\",\"LogSummary\":\"<简体中文目标摘要>\","
			"\"JumpablePolicy\":\"Partial\",\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.X\"}]}],"
			"\"InvalidationPredicateGroups\":[],\"InteractionHooks\":[{\"HookID\":\"<ID>\",\"QuestID\":\"<QID>\",\"TargetNPCOrPropID\":\"<AliveID>\","
			"\"PlayerOptionLabel\":\"<简体中文玩家对话选项>\",\"ImmediateNPCReaction\":\"<简体中文NPC即时回应>\",\"OnSelectEffectPredicate\":{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.X\"},"
			"\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"<AliveID>\"}]}]}]}],"
			"\"CrossQuestSignals\":[],\"VisibilityHooks\":[],\"FactsToCommit\":[]}\n"
			"Hard Rules:\n"
			"1. NEVER touch Forbidden objectives (no SkipObjective/InvalidateObjective on Forbidden).\n"
			"2. NEVER write IsolatedNPCBeliefs or Belief.* keys (use VisibilityHooks only for exposure).\n"
			"3. NEVER attach InteractionHooks to dead NPCs or non-existent props.\n"
			"4. Use ONLY the 13 closed ECWPredicateOp values and obey Quest HardInvariants.\n"
			"5. LANGUAGE RULE (STRICT): All player-facing text fields (\"LogSummary\", \"PlayerOptionLabel\", \"ImmediateNPCReaction\", \"ReasonOrSummary\") MUST be written purely in natural Simplified Chinese (简体中文). NEVER include English entity IDs, English NPC short names, or internal tags (\"NPC_*\", \"Item_*\", \"Fact.*\", \"AnomalyHighSalience\"). Always use the exact Chinese display names from NPCProfiles.\n"
			"6. KNOWLEDGE ISOLATION (STRICT): Respect \"EventVisibility\". When EventVisibility is \"PrivatePlayerAction_UnknownToNPCsUnlessTold\", NPCs do NOT know the event happened yet unless listed in their KnownBeliefs! PlayerOptionLabel MUST represent the player actively revealing/telling the NPC (or asking neutrally without assuming they know), and ImmediateNPCReaction MUST portray the NPC learning about it for the first time, staying strictly faithful to their RoleTags, Faction, StakeHint, and KnownBeliefs (e.g. someone who needs the destroyed item reacts with shock/concern and asks about alternatives, NOT as a suspect denying involvement).\n"
			"7. NO FABRICATION (STRICT): Never invent props/scenes not present at the NPC's location (no imaginary ashes, charcoal, or bloody blades). Never assign wrong titles or roles to an NPC (use exact DisplayName and Faction from NPCProfiles)."),
		*RoleBrief);
}

FString UCWQuestArbiterService::BuildQuestArbiterUserPrompt(
	const FCWQuestArbiterEscalation& Escalation,
	const UCWWorldState* State,
	const UCWQuestWebSubsystem* QuestWeb,
	const FString& CorrectionHint) const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("QuestID"), Escalation.QuestID.ToString());
	Root->SetStringField(TEXT("TriggerReason"), Escalation.TriggerReason.ToString());
	Root->SetNumberField(TEXT("CascadeDepth"), Escalation.CascadeDepth);

	if (const FCWQuestRuntimeState* RT = State ? State->FindQuestState(Escalation.QuestID) : nullptr)
	{
		Root->SetNumberField(TEXT("QuestEpoch"), RT->QuestEpoch);
		const FString LifecycleStr = (RT->Lifecycle == ECWQuestLifecycle::Resolved) ? TEXT("Resolved")
			: ((RT->Lifecycle == ECWQuestLifecycle::Failed) ? TEXT("Failed")
			: ((RT->Lifecycle == ECWQuestLifecycle::Active) ? TEXT("Active") : TEXT("Latent")));
		Root->SetStringField(TEXT("QuestLifecycle"), LifecycleStr);

		TArray<TSharedPtr<FJsonValue>> ObjArr;
		for (const FCWQuestObjectiveRecord& Obj : RT->Objectives)
		{
			TSharedRef<FJsonObject> OObj = MakeShared<FJsonObject>();
			OObj->SetStringField(TEXT("ObjectiveID"), Obj.ObjectiveID.ToString());
			const FString StateStr = (Obj.State == ECWQuestObjectiveState::Completed) ? TEXT("Completed")
				: ((Obj.State == ECWQuestObjectiveState::Invalidated) ? TEXT("Invalidated")
				: ((Obj.State == ECWQuestObjectiveState::SkippedResolved) ? TEXT("SkippedResolved") : TEXT("Active")));
			OObj->SetStringField(TEXT("State"), StateStr);
			OObj->SetStringField(TEXT("JumpablePolicy"),
				Obj.JumpablePolicy == ECWJumpablePolicy::Forbidden ? TEXT("Forbidden") :
				(Obj.JumpablePolicy == ECWJumpablePolicy::Partial ? TEXT("Partial") : TEXT("Full")));
			ObjArr.Add(MakeShared<FJsonValueObject>(OObj));
		}
		Root->SetArrayField(TEXT("Objectives"), ObjArr);
	}
	Root->SetNumberField(TEXT("SnapshotSeqID"), State ? static_cast<double>(State->GetCurrentSeqID()) : 0.0);

	if (const FCWContentQuestFrameSpec* Frame = QuestWeb ? QuestWeb->FindQuestFrameSpec(Escalation.QuestID) : nullptr)
	{
		const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get();
		Root->SetStringField(TEXT("QuestTitle"), Frame->Title);
		const FString EvTagStr = Escalation.TriggeringEvent.EventTag.ToString();
		Root->SetStringField(TEXT("TriggerEventTag"), EvTagStr);
		if (!Escalation.TriggeringEvent.TargetID.IsNone())
		{
			const FString TargetDisplay = Reg
				? Reg->ResolveEntityDisplayName(Escalation.TriggeringEvent.TargetID)
				: Escalation.TriggeringEvent.TargetID.ToString();
			const FString InstigatorDisplay = Escalation.TriggeringEvent.InstigatorID.IsNone()
				? TEXT("未知")
				: (Reg ? Reg->ResolveEntityDisplayName(Escalation.TriggeringEvent.InstigatorID) : Escalation.TriggeringEvent.InstigatorID.ToString());
			Root->SetStringField(TEXT("TriggerEventSummary"), FString::Printf(TEXT("行为方：%s | 对象：%s (%s)"),
				*InstigatorDisplay, *TargetDisplay, *Escalation.TriggeringEvent.TargetID.ToString()));
		}

		// 检查是否有参与本任务的存活 NPC 实际目击了本次事件；若无人目击，则显式标为玩家私下行为
		const FString WitnessSuffix = FString::Printf(TEXT("Witnessed_%s"), *EvTagStr.Replace(TEXT("."), TEXT("_")));
		bool bAnyNPCWitnessed = false;
		TArray<TSharedPtr<FJsonValue>> NPCProfiles;
		TArray<TSharedPtr<FJsonValue>> AliveNpcArr;
		TSharedRef<FJsonObject> NpcDisplayNames = MakeShared<FJsonObject>();
		for (const FName& NpcId : Frame->InvolvedNPCs)
		{
			if (!State || !State->IsEntityDead(NpcId))
			{
				AliveNpcArr.Add(MakeShared<FJsonValueString>(NpcId.ToString()));
				const FString DisplayName = Reg ? Reg->ResolveEntityDisplayName(NpcId) : NpcId.ToString();
				NpcDisplayNames->SetStringField(NpcId.ToString(), DisplayName);

				TSharedRef<FJsonObject> Prof = MakeShared<FJsonObject>();
				Prof->SetStringField(TEXT("ID"), NpcId.ToString());
				Prof->SetStringField(TEXT("DisplayName"), DisplayName);

				if (const FCWSceneNPCSpec* NSpec = Reg ? Reg->FindNPCSpec(NpcId) : nullptr)
				{
					Prof->SetStringField(TEXT("Faction"), NSpec->FactionTag.ToString());
					TArray<TSharedPtr<FJsonValue>> RoleArr;
					for (const FName& RTag : NSpec->RoleTags)
					{
						RoleArr.Add(MakeShared<FJsonValueString>(RTag.ToString()));
					}
					Prof->SetArrayField(TEXT("RoleTags"), RoleArr);
					if (const FString* DirectStake = Frame->NPCStakeHints.Find(NpcId))
					{
						Prof->SetStringField(TEXT("StakeHint"), *DirectStake);
					}
					else if (const FString* FacStake = Frame->NPCStakeHints.Find(NSpec->FactionTag))
					{
						Prof->SetStringField(TEXT("StakeHint"), *FacStake);
					}
					if (NSpec->RelationNotes.Num() > 0)
					{
						TSharedRef<FJsonObject> RelNotesObj = MakeShared<FJsonObject>();
						for (const TPair<FName, FString>& NP : NSpec->RelationNotes)
						{
							const FString PeerName = Reg ? Reg->ResolveEntityDisplayName(NP.Key) : NP.Key.ToString();
							RelNotesObj->SetStringField(PeerName, NP.Value);
						}
						Prof->SetObjectField(TEXT("RelationNotes"), RelNotesObj);
					}
				}
				else if (const FString* DirectStake = Frame->NPCStakeHints.Find(NpcId))
				{
					Prof->SetStringField(TEXT("StakeHint"), *DirectStake);
				}

				TArray<TSharedPtr<FJsonValue>> BeliefsArr;
				if (State)
				{
					if (const FCWBeliefSlice* Slice = State->FindNPCBeliefSlice(NpcId))
					{
						for (const TPair<FName, FCWBeliefEntry>& BP : Slice->Entries)
						{
							if (BP.Key.ToString().Contains(WitnessSuffix) &&
								BP.Value.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase))
							{
								bAnyNPCWitnessed = true;
							}
							if (BeliefsArr.Num() < 6)
							{
								BeliefsArr.Add(MakeShared<FJsonValueString>(
									FString::Printf(TEXT("%s=%s"), *BP.Key.ToString(), *BP.Value.Value)));
							}
						}
					}
				}
				Prof->SetArrayField(TEXT("KnownBeliefs"), BeliefsArr);
				NPCProfiles.Add(MakeShared<FJsonValueObject>(Prof));
			}
		}

		const bool bIsPrivatePlayerAction =
			!bAnyNPCWitnessed &&
			Escalation.TriggeringEvent.InstigatorID == FName(TEXT("Player")) &&
			(EvTagStr.StartsWith(TEXT("Act.Item.Destroyed")) || EvTagStr.StartsWith(TEXT("Act.Item.Planted")) ||
			 EvTagStr.StartsWith(TEXT("Act.Item.Transferred")));
		Root->SetStringField(TEXT("EventVisibility"),
			bIsPrivatePlayerAction
				? TEXT("PrivatePlayerAction_UnknownToNPCsUnlessTold")
				: (bAnyNPCWitnessed ? TEXT("WitnessedBySomeNPC") : TEXT("UnknownToNPCsUnlessTold")));

		TArray<TSharedPtr<FJsonValue>> InvArr;
		for (const FString& Inv : Frame->HardInvariants)
		{
			InvArr.Add(MakeShared<FJsonValueString>(Inv));
		}
		Root->SetArrayField(TEXT("HardInvariants"), InvArr);
		Root->SetArrayField(TEXT("AliveInvolvedNPCs"), AliveNpcArr);
		Root->SetObjectField(TEXT("NPCDisplayNames"), NpcDisplayNames);
		Root->SetArrayField(TEXT("NPCProfiles"), NPCProfiles);
	}

	if (!CorrectionHint.IsEmpty())
	{
		Root->SetStringField(TEXT("PreviousRejectCorrectionHint"), CorrectionHint);
	}

	FString OutStr;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutStr);
	FJsonSerializer::Serialize(Root, Writer);
	return OutStr;
}

void UCWQuestArbiterService::RecordReplayCacheEntry(const FString& Key, const FString& RawJson)
{
	if (Key.IsEmpty() || RawJson.IsEmpty())
	{
		return;
	}
	if (!RecordedReplayCache.Contains(Key))
	{
		if (RecordedReplayOrder.Num() >= CWQuestArbiterDetail::MaxReplayCacheEntries)
		{
			const FString OldestKey = RecordedReplayOrder[0];
			RecordedReplayOrder.RemoveAt(0);
			RecordedReplayCache.Remove(OldestKey);
		}
		RecordedReplayOrder.Add(Key);
	}
	RecordedReplayCache.Add(Key, RawJson);
}

void UCWQuestArbiterService::RecordNetworkSuccess()
{
	ConsecutiveNetworkFailures = 0;
	CircuitState = ECWCircuitBreakerState::Closed;
}

void UCWQuestArbiterService::RecordNetworkFailure(double NowTime)
{
	++ConsecutiveNetworkFailures;
	if (CircuitState == ECWCircuitBreakerState::HalfOpen ||
		ConsecutiveNetworkFailures >= CWQuestArbiterDetail::CircuitFailureThreshold)
	{
		CircuitState = ECWCircuitBreakerState::Open;
		CircuitOpenedWorldTime = NowTime;
		UE_LOG(LogCW, Warning, TEXT("[QuestArbiter] 连续 %d 次网络/Schema 失败，熔断器开启 (Open 60s)，切换确定性保底分支。"),
			ConsecutiveNetworkFailures);
	}
}

bool UCWQuestArbiterService::IsCircuitOpen(double NowTime)
{
	if (CircuitState == ECWCircuitBreakerState::Open)
	{
		if ((NowTime - CircuitOpenedWorldTime) >= CWQuestArbiterDetail::CircuitOpenCooldownSeconds)
		{
			CircuitState = ECWCircuitBreakerState::HalfOpen;
			return false;
		}
		return true;
	}
	return false;
}

void UCWQuestArbiterService::CommitBatchIfValid(const FCWQuestMutationBatch& Batch)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWWorldSimulation* Sim = BoundSimulation.IsValid()
		? BoundSimulation.Get()
		: (GM ? GM->WorldSimulation : nullptr);
	UCWQuestWebSubsystem* QuestWeb = World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr;
	if (Sim && Sim->CommitQuestMutationBatch(Batch))
	{
		if (QuestWeb)
		{
			QuestWeb->RebuildIndexFromWorldState(Sim->AuthoritativeState, UCWContentRegistrySubsystem::Get(), Sim);
		}
	}
}

void UCWQuestArbiterService::EmitTelemetryRecord(
	FName QuestID,
	int32 QuestEpoch,
	int32 ElapsedMs,
	ECWCognitiveRejectReason VerdictCode,
	int32 RetryCount,
	bool bUsedFallback,
	const FCWQuestMutationBatch& Batch,
	const FString& Summary)
{
	FCWQuestArbiterTelemetryRecord Rec;
	if (BoundSimulation.IsValid() && BoundSimulation->AuthoritativeState)
	{
		Rec.SeqID = BoundSimulation->AuthoritativeState->GetCurrentSeqID();
	}
	Rec.QuestID = QuestID;
	Rec.QuestEpoch = QuestEpoch;
	Rec.ElapsedMs = ElapsedMs;
	Rec.VerdictCode = VerdictCode;
	Rec.RetryCount = RetryCount;
	Rec.bUsedFallback = bUsedFallback;
	int32 HookCount = 0;
	Rec.DynamicObjectiveCount = CWQuestArbiterDetail::CountDynamicObjectivesAndHooks(Batch, HookCount);
	Rec.HookCount = HookCount;
	Rec.Summary = Summary;

	if (TelemetryHistory.Num() >= 64)
	{
		TelemetryHistory.RemoveAt(0);
	}
	TelemetryHistory.Add(Rec);

	if (OnArbiterTelemetryUpdated.IsBound())
	{
		OnArbiterTelemetryUpdated.Broadcast(Rec);
	}
}

void UCWQuestArbiterService::CancelAllInFlightForLoad()
{
	TArray<FGuid> ReqIds;
	InFlightRequests.GetKeys(ReqIds);
	if (UWorld* World = GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->SemanticProvider && ReqIds.Num() > 0)
			{
				for (const FGuid& ReqId : ReqIds)
				{
					GM->SemanticProvider->CancelRequest(ReqId);
				}
			}
		}
	}
	InFlightRequests.Empty();
	QueuedEscalations.Empty();
	LastQuestDispatchTime.Empty();
	bProcessingEscalations = false;
}

void UCWQuestArbiterService::ClearReplayCacheForNewSession()
{
	CancelAllInFlightForLoad();
	RecordedReplayCache.Empty();
	RecordedReplayOrder.Empty();
}
