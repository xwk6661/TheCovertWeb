// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWNPCStrategyServicePipeline.cpp
 * @brief 管线 B 异步策略调度、LLM 请求派发、时序漂移重验与单写者审批提交实现
 *
 * 职责边界：
 * - RequestReplanForNPC / LaunchAsyncStrategyRequest：执行单 NPC 冷却、Single-Flight、并发上限（<=4）与软预算优策降级；
 * - CheckWorldDriftInvalidation / ProcessProposalResponse：在回调期执行 Epoch+SeqID 漂移检测与四维门禁（含至多 1 次纠偏重试）；
 * - CommitApprovedVerdict：经 UCWWorldSimulation 单写者原子提交信念、关系、动机权重、交易条款与两拍演出。
 */

#include "AI/CWNPCStrategyService.h"
#include "AI/CWCognitiveActionCatalogDataAsset.h"
#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWAIPackageTypes.h"
#include "Character/CWActionPresentationDataAsset.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWTwoBeatExecutionService.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"
#include "AI/CWNPCStrategyServiceInternal.h"

static TAutoConsoleVariable<float> CVarStrategyTimeoutSeconds(
	TEXT("cw.Strategy.TimeoutSeconds"),
	0.0f,
	TEXT("Pipeline B (CWNPCStrategyService) 异步策略超时秒数；0 使用 LLM 配置，显式值限制在 3.5~30.0s"),
	ECVF_Default);

bool UCWNPCStrategyService::RequestReplanForNPC(
	ACWNPCCharacter* NPC,
	float SalienceScore,
	const FString& EventDesc,
	bool bEmergencyInterrupt)
{
	if (!NPC || NPC->IsDead())
	{
		return false;
	}

	UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!Cog || !World || !GM || !GM->WorldState || !GM->WorldSimulation)
	{
		return false;
	}

	Cog->PushRecentPerceivedEvent(EventDesc);
	Cog->AccumulatedSalience = FMath::Min(2.0f, Cog->AccumulatedSalience + SalienceScore);

	if (!bEmergencyInterrupt && Cog->AccumulatedSalience < CWNPCStrategyDetail::SalienceTriggerThreshold)
	{
		return false;
	}

	const double NowTime = World->GetTimeSeconds();
	// [C1] 熔断优先于 Single-Flight：熔断 Open 时必须取消在途请求并立即走确定性兜底，
	// 否则在途标记会把 0ms Utility 规划挡在门外，导致降级失效。
	const bool bCircuitOpen = IsCircuitOpenForNewRequests(NowTime);
	const bool bPreemptInFlight = bEmergencyInterrupt || bCircuitOpen;
	const int32 RejectCnt = GetCorrectionRejectCount(NPC->NPCID);
	const float Cooldown = (RejectCnt >= 3)
		? (CWNPCStrategyDetail::PerNPCCooldownSeconds * 2.0f)
		: CWNPCStrategyDetail::PerNPCCooldownSeconds;

	if (!bEmergencyInterrupt && !bCircuitOpen && (NowTime - Cog->LastPlanCompletedWorldTime) < Cooldown)
	{
		return false;
	}

	if (Cog->bHasInFlightRequest)
	{
		Cog->bHasPendingDirtyBeliefs = true;
		if (bPreemptInFlight)
		{
			Cog->IncrementEpoch(bCircuitOpen ? TEXT("CircuitOpenPreemptInFlight") : TEXT("EmergencyInterruptDuringInFlight"));
			if (GM->SemanticProvider)
			{
				GM->SemanticProvider->CancelRequest(Cog->InFlightRequestId);
			}
			InFlightRequestMeta.Remove(Cog->InFlightRequestId);
			Cog->bHasInFlightRequest = false;
		}
		else
		{
			return false;
		}
	}

	Cog->AccumulatedSalience = 0.0f;
	Cog->bHasPendingDirtyBeliefs = false;
	const uint32 CapturedEpoch = Cog->GetCognitiveEpochUnsigned();
	const int64 CapturedSeqID = GM->WorldState->GetCurrentSeqID();
	const FCWCognitiveSnapshot Snapshot = BuildNPCSnapshot(NPC, EventDesc);

	const ECWCognitiveMode Mode = GetCognitiveMode();
	const bool bHasApiKey = GM->SemanticProvider && GM->SemanticProvider->HasConfiguredApiKey();
	const int32 SoftBudgetCap = GetSessionSoftBudgetCap(World);
	const bool bBudgetTight = GetCombinedSessionLLMCalls() >= SoftBudgetCap;
	const bool bPriorityDropFallback = bBudgetTight && (SalienceScore < 0.90f);
	// [P0-1] 与 Arbiter 主闸门对称的硬上限：越过 2×cap 后一律停发真实请求
	const bool bHardBudgetExhausted = GetCombinedSessionLLMCalls() >= (SoftBudgetCap * 2);
	const bool bConcurrencyCapped = InFlightRequestMeta.Num() >= CWNPCStrategyDetail::MaxInFlightConcurrent;

	if (Mode == ECWCognitiveMode::RecordedReplay)
	{
		const FString CacheKey = FString::Printf(TEXT("%s:%s"), *NPC->NPCID.ToString(), *EventDesc);
		if (const FString* ReplayedJson = RecordedReplayCache.Find(CacheKey))
		{
			ProcessProposalResponse(NPC, FGuid::NewGuid(), CapturedEpoch, CapturedSeqID, Snapshot, true, 1, *ReplayedJson, 0, true);
			return true;
		}
	}

	if (Mode == ECWCognitiveMode::DeterministicUtility || bCircuitOpen || !bHasApiKey || bPriorityDropFallback || bHardBudgetExhausted || bConcurrencyCapped || !GM->SemanticProvider)
	{
		if (bPriorityDropFallback)
		{
			++PriorityDropFallbackCount;
		}
		const FCWCognitiveProposal FallbackProp = EvaluateDeterministicUtilityPlan(Snapshot);
		const FString FallbackJson = CWNPCStrategyDetail::ProposalToJsonString(FallbackProp);

		FCWCognitiveVerdict Verdict = UCWActionValidator::ValidateCognitiveProposal(
			GM->WorldState, Snapshot, FallbackJson, &FallbackProp);
		if (Verdict.bApproved)
		{
			CommitApprovedVerdict(NPC, Verdict);
		}
		EmitTelemetryRecord(
			NPC->NPCID, CapturedEpoch, 0,
			Verdict.Proposal.Goal, Verdict.Proposal.TargetID,
			bCircuitOpen ? ECWCognitiveRejectReason::CircuitBreakerFallback : Verdict.RejectReason,
			FallbackJson,
			bCircuitOpen ? TEXT("Circuit Open -> Deterministic Fallback")
			: (bHardBudgetExhausted ? TEXT("Hard Budget Exhausted -> Deterministic HTN")
			: (bPriorityDropFallback ? TEXT("Soft Budget Priority Drop -> Deterministic HTN")
			: TEXT("Deterministic Strategy Plan"))));
		Cog->LastPlanCompletedWorldTime = NowTime;
		return true;
	}

	return LaunchAsyncStrategyRequest(NPC, Cog, Snapshot, EventDesc, 0, FString());
}
bool UCWNPCStrategyService::LaunchAsyncStrategyRequest(
	ACWNPCCharacter* NPC,
	UCWNPCCognitiveComponent* Cog,
	const FCWCognitiveSnapshot& Snapshot,
	const FString& EventDesc,
	int32 RetryCount,
	const FString& CorrectionHint)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!NPC || !Cog || !World || !GM || !GM->SemanticProvider)
	{
		return false;
	}

	FCWCognitiveSnapshot EffectiveSnapshot = Snapshot;
	if (!CorrectionHint.IsEmpty())
	{
		EffectiveSnapshot.TriggerReason = FString::Printf(TEXT("%s | CORRECTION: %s"),
			*Snapshot.TriggerReason, *CorrectionHint);
	}

	const double NowTime = World->GetTimeSeconds();
	const uint32 CapturedEpoch = Cog->GetCognitiveEpochUnsigned();
	const int64 CapturedSeqID = EffectiveSnapshot.SnapshotSeqID;

	++TotalLLMCallsThisSession;
	Cog->bHasInFlightRequest = true;
	Cog->InFlightStartWorldTime = NowTime;
	Cog->InFlightSnapshotSeqID = CapturedSeqID;

	const float TimeoutOverride = CVarStrategyTimeoutSeconds.GetValueOnGameThread();
	const float TimeoutSec = (TimeoutOverride > 0.1f) ? FMath::Clamp(TimeoutOverride, 3.5f, 30.0f) : 0.0f;

	TWeakObjectPtr<UCWNPCStrategyService> WeakThis(this);
	TWeakObjectPtr<ACWNPCCharacter> WeakNPC(NPC);
	TWeakObjectPtr<UCWNPCCognitiveComponent> WeakCog(Cog);
	TSharedRef<bool> bCallbackCompleted = MakeShared<bool>(false);
	TSharedRef<bool> bDispatchReturned = MakeShared<bool>(false);

	const FGuid ReqId = GM->SemanticProvider->RequestCognitivePlanAsync(
		EffectiveSnapshot,
		TimeoutSec,
		[WeakThis, WeakNPC, WeakCog, bCallbackCompleted, bDispatchReturned, RetryCount, CapturedEpoch, CapturedSeqID, Snapshot, EventDesc](
			const FGuid& CompletedReqId, bool bHttpOk, int32 ElapsedMs, const FString& RawJson)
		{
			*bCallbackCompleted = true;
			if (!WeakThis.IsValid() || !WeakNPC.IsValid() || !WeakCog.IsValid())
			{
				if (WeakCog.IsValid() && WeakCog->InFlightRequestId == CompletedReqId)
				{
					WeakCog->bHasInFlightRequest = false;
				}
				return;
			}
			FInFlightStrategyRequestMeta Meta;
			const bool bHadMeta = WeakThis->InFlightRequestMeta.RemoveAndCopyValue(CompletedReqId, Meta);
			if (!bHadMeta && *bDispatchReturned)
			{
				// 异步请求已被取消/重置/超时清理，直接丢弃以免污染新请求标志或回放缓存。
				return;
			}

			ACWNPCCharacter* ResolvedNPC = WeakNPC.Get();
			UCWNPCCognitiveComponent* ResolvedCog = WeakCog.Get();
			if (bHadMeta && ResolvedCog->InFlightRequestId != CompletedReqId)
			{
				return;
			}
			ResolvedCog->bHasInFlightRequest = false;
			const int32 EffectiveRetryCount = bHadMeta ? Meta.RetryCount : RetryCount;

			const FCWCognitiveVerdict FinalVerdict = WeakThis->ProcessProposalResponse(
				ResolvedNPC, CompletedReqId, CapturedEpoch, CapturedSeqID,
				Snapshot, bHttpOk, ElapsedMs, RawJson, EffectiveRetryCount, true);

			// 仅在 Schema 与四维门禁全部校验通过后才写入回放缓存，避免污染后续回放测试
			if (bHttpOk && !RawJson.IsEmpty() && FinalVerdict.bApproved)
			{
				const FString CacheKey = FString::Printf(TEXT("%s:%s"), *ResolvedNPC->NPCID.ToString(), *EventDesc);
				if (!WeakThis->RecordedReplayCache.Contains(CacheKey))
				{
					if (WeakThis->RecordedReplayOrder.Num() >= CWNPCStrategyDetail::MaxReplayCacheEntries)
					{
						const FString EvictKey = WeakThis->RecordedReplayOrder[0];
						WeakThis->RecordedReplayOrder.RemoveAt(0);
						WeakThis->RecordedReplayCache.Remove(EvictKey);
					}
					WeakThis->RecordedReplayOrder.Add(CacheKey);
				}
				WeakThis->RecordedReplayCache.Add(CacheKey, RawJson);
			}
		});

	*bDispatchReturned = true;

	if (!*bCallbackCompleted)
	{
		FInFlightStrategyRequestMeta Meta;
		Meta.NPCID = NPC->NPCID;
		Meta.CapturedEpoch = CapturedEpoch;
		Meta.CapturedSeqID = CapturedSeqID;
		Meta.Snapshot = Snapshot;
		Meta.TriggerEventDesc = EventDesc;
		Meta.RetryCount = RetryCount;
		InFlightRequestMeta.Add(ReqId, MoveTemp(Meta));
		Cog->InFlightRequestId = ReqId;
	}
	return true;
}
FCWCognitiveVerdict UCWNPCStrategyService::SimulateAsyncProposalResponseForTest(
	FName NPCID,
	const FGuid& RequestId,
	uint32 CapturedEpoch,
	int64 CapturedSeqID,
	const FCWCognitiveSnapshot& Snapshot,
	const FString& RawJson,
	bool bSimulateNetworkOrTimeoutFailure,
	int32 SimulatedElapsedMs)
{
	ACWNPCCharacter* NPC = FindNPCByID(NPCID);
	return ProcessProposalResponse(
		NPC,
		RequestId,
		CapturedEpoch,
		CapturedSeqID,
		Snapshot,
		!bSimulateNetworkOrTimeoutFailure,
		SimulatedElapsedMs,
		RawJson,
		0,
		false);
}
bool UCWNPCStrategyService::CheckWorldDriftInvalidation(
	const UCWWorldState* State,
	const FCWCognitiveProposal& Proposal,
	int64 SnapshotSeqID,
	FString& OutDriftReason) const
{
	if (!State)
	{
		return false;
	}

	bool bWindowEvicted = false;
	const TArray<FCWWorldEvent> DeltaEvents = State->GetEventsSinceSeqID(SnapshotSeqID, bWindowEvicted);
	if (bWindowEvicted)
	{
		OutDriftReason = FString::Printf(
			TEXT("EventLog 环形缓冲已驱逐 SeqID=%lld 之后的事件窗口，拒绝陈旧快照提交"),
			SnapshotSeqID);
		return true;
	}

	for (const FCWWorldEvent& Ev : DeltaEvents)
	{
		const FString TagStr = Ev.EventTag.ToString();
		if ((TagStr.StartsWith(TEXT("Act.Combat.Eliminated")) || TagStr.StartsWith(TEXT("Act.Entity.Died"))) &&
			!Proposal.TargetID.IsNone() && Ev.TargetID == Proposal.TargetID)
		{
			OutDriftReason = FString::Printf(TEXT("窗口期内目标 %s 已阵亡 (SeqID %lld)"), *Proposal.TargetID.ToString(), Ev.EventSeqID);
			return true;
		}
		if (TagStr.StartsWith(TEXT("Act.Inspection")) &&
			(Proposal.Goal == ECWCognitiveGoal::InspectTarget || Proposal.Goal == ECWCognitiveGoal::ConfrontNPC) &&
			Ev.TargetID == Proposal.TargetID)
		{
			OutDriftReason = FString::Printf(TEXT("窗口期内目标 %s 已完成搜查/结案 (SeqID %lld)"), *Proposal.TargetID.ToString(), Ev.EventSeqID);
			return true;
		}
	}
	return false;
}
FCWCognitiveVerdict UCWNPCStrategyService::ProcessProposalResponse(
	ACWNPCCharacter* NPC,
	const FGuid& ReqId,
	uint32 CapturedEpoch,
	int64 CapturedSeqID,
	const FCWCognitiveSnapshot& Snapshot,
	bool bHttpOk,
	int32 ElapsedMs,
	const FString& RawJson,
	int32 RetryCount,
	bool bAllowFallbackOrRetry)
{
	FCWCognitiveVerdict Verdict;
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const double NowTime = World ? World->GetTimeSeconds() : FPlatformTime::Seconds();

	if (!NPC || !GM || !GM->WorldState || !GM->WorldSimulation)
	{
		Verdict.bApproved = false;
		Verdict.RejectReason = ECWCognitiveRejectReason::HardGateTargetInvalid;
		Verdict.RejectDetail = TEXT("NPC 或 WorldState 无效");
		return Verdict;
	}

	UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();
	if (!Cog)
	{
		Verdict.bApproved = false;
		Verdict.RejectReason = ECWCognitiveRejectReason::HardGateTargetInvalid;
		Verdict.RejectDetail = TEXT("NPC 缺少 CognitiveComponent");
		return Verdict;
	}

	// 网络/超时仅计入熔断器，绝不与门禁拒绝混淆
	if (!bHttpOk || RawJson.IsEmpty())
	{
		RecordLLMFailure(NowTime);
		Verdict.bApproved = false;
		Verdict.RejectReason = ECWCognitiveRejectReason::TimeoutFallback;
		Verdict.RejectDetail = TEXT("HTTP 超时或网络失败 -> 降级确定性策略");
		EmitTelemetryRecord(NPC->NPCID, CapturedEpoch, ElapsedMs, ECWCognitiveGoal::MaintainRoutine, NAME_None,
			ECWCognitiveRejectReason::TimeoutFallback, RawJson, Verdict.RejectDetail);

		if (bAllowFallbackOrRetry)
		{
			if (NPC->IsDead() || Cog->GetCognitiveEpochUnsigned() != CapturedEpoch)
			{
				Verdict.RejectReason = ECWCognitiveRejectReason::StaleEpochDropped;
				Verdict.RejectDetail = TEXT("超时回退放弃：NPC 已阵亡或认知纪元已过期");
				return Verdict;
			}
			const FCWCognitiveProposal FallbackProp = EvaluateDeterministicUtilityPlan(Snapshot);
			const FCWCognitiveVerdict FallbackVerdict = UCWActionValidator::ValidateCognitiveProposal(
				GM->WorldState, Snapshot, CWNPCStrategyDetail::ProposalToJsonString(FallbackProp), &FallbackProp);
			if (FallbackVerdict.bApproved)
			{
				CommitApprovedVerdict(NPC, FallbackVerdict);
			}
			Cog->LastPlanCompletedWorldTime = NowTime;
		}
		return Verdict;
	}

	// Step 1 (D1): Epoch 检验
	if (NPC->IsDead() || Cog->GetCognitiveEpochUnsigned() != CapturedEpoch)
	{
		Verdict.bApproved = false;
		Verdict.RejectReason = ECWCognitiveRejectReason::StaleEpochDropped;
		Verdict.RejectDetail = FString::Printf(TEXT("STALE_EPOCH_DROPPED: Captured=%u Current=%u Dead=%d"),
			CapturedEpoch, Cog->GetCognitiveEpochUnsigned(), NPC->IsDead() ? 1 : 0);
		EmitTelemetryRecord(NPC->NPCID, CapturedEpoch, ElapsedMs, ECWCognitiveGoal::MaintainRoutine, NAME_None,
			ECWCognitiveRejectReason::StaleEpochDropped, RawJson, Verdict.RejectDetail);
		return Verdict;
	}

	// Parse Schema
	FCWCognitiveProposal ParsedProposal;
	FString ParseErr;
	if (!UCWActionValidator::ParseCognitiveProposalJson(RawJson, ParsedProposal, ParseErr))
	{
		// Schema 格式错误不污染全局网络熔断器，仅走单 NPC 纠错与确定性回退。
		Verdict.bApproved = false;
		Verdict.RejectReason = ECWCognitiveRejectReason::SchemaInvalid;
		Verdict.RejectDetail = ParseErr;
		EmitTelemetryRecord(NPC->NPCID, CapturedEpoch, ElapsedMs, ECWCognitiveGoal::MaintainRoutine, NAME_None,
			ECWCognitiveRejectReason::SchemaInvalid, RawJson, Verdict.RejectDetail);
		if (bAllowFallbackOrRetry)
		{
			if (NPC->IsDead() || Cog->GetCognitiveEpochUnsigned() != CapturedEpoch)
			{
				Verdict.RejectReason = ECWCognitiveRejectReason::StaleEpochDropped;
				Verdict.RejectDetail = TEXT("超时回退放弃：NPC 已阵亡或认知纪元已过期");
				return Verdict;
			}
			const FCWCognitiveProposal FallbackProp = EvaluateDeterministicUtilityPlan(Snapshot);
			const FCWCognitiveVerdict FallbackVerdict = UCWActionValidator::ValidateCognitiveProposal(
				GM->WorldState, Snapshot, CWNPCStrategyDetail::ProposalToJsonString(FallbackProp), &FallbackProp);
			if (FallbackVerdict.bApproved)
			{
				CommitApprovedVerdict(NPC, FallbackVerdict);
			}
			Cog->LastPlanCompletedWorldTime = NowTime;
		}
		return Verdict;
	}

	// Step 2 (D1): SeqID 窗口增量漂移校验
	FString DriftReason;
	if (CheckWorldDriftInvalidation(GM->WorldState, ParsedProposal, CapturedSeqID, DriftReason))
	{
		Verdict.bApproved = false;
		Verdict.RejectReason = ECWCognitiveRejectReason::StaleWorldDrift;
		Verdict.RejectDetail = DriftReason;
		Verdict.Proposal = ParsedProposal;
		EmitTelemetryRecord(NPC->NPCID, CapturedEpoch, ElapsedMs, ParsedProposal.Goal, ParsedProposal.TargetID,
			ECWCognitiveRejectReason::StaleWorldDrift, RawJson, DriftReason);
		return Verdict;
	}

	// Step 3 (D2/D3/D4): 物理真值 + 值级认识论锚定 + HTN 可映射性 + 台词净化门禁
	RecordLLMSuccess();
	Verdict = UCWActionValidator::ValidateCognitiveProposal(GM->WorldState, Snapshot, RawJson, &ParsedProposal);
	if (!Verdict.bApproved)
	{
		// 门禁拒绝仅累加纠错计数（>=3 时惩罚 NPC 冷却，绝不触发网络熔断器）
		int32& RejectCount = PerNPCCorrectionRejects.FindOrAdd(NPC->NPCID);
		++RejectCount;

		EmitTelemetryRecord(NPC->NPCID, CapturedEpoch, ElapsedMs, Verdict.Proposal.Goal, Verdict.Proposal.TargetID,
			Verdict.RejectReason, RawJson, Verdict.RejectDetail);

		if (bAllowFallbackOrRetry)
		{
			const bool bCanRetryLive = (RetryCount < CWNPCStrategyDetail::MaxCorrectionRetries) &&
				GetCognitiveMode() == ECWCognitiveMode::LiveLLM &&
				!IsCircuitOpenForNewRequests(NowTime) &&
				GetCombinedSessionLLMCalls() < GetSessionSoftBudgetCap(World) &&
				InFlightRequestMeta.Num() < CWNPCStrategyDetail::MaxInFlightConcurrent &&
				GM->SemanticProvider && GM->SemanticProvider->HasConfiguredApiKey();

			if (bCanRetryLive)
			{
				const FString Hint = FString::Printf(TEXT("[%s] %s"),
					*UCWNPCCognitiveComponent::RejectReasonToCode(Verdict.RejectReason),
					*Verdict.RejectDetail);
				LaunchAsyncStrategyRequest(NPC, Cog, Snapshot, Snapshot.TriggerReason, RetryCount + 1, Hint);
				return Verdict;
			}

			const FCWCognitiveProposal FallbackProp = EvaluateDeterministicUtilityPlan(Snapshot);
			const FCWCognitiveVerdict FallbackVerdict = UCWActionValidator::ValidateCognitiveProposal(
				GM->WorldState, Snapshot, CWNPCStrategyDetail::ProposalToJsonString(FallbackProp), &FallbackProp);
			if (FallbackVerdict.bApproved)
			{
				CommitApprovedVerdict(NPC, FallbackVerdict);
			}
			Cog->LastPlanCompletedWorldTime = NowTime;
		}
		return Verdict;
	}

	// 校验完全通过 -> 原子提交
	PerNPCCorrectionRejects.Add(NPC->NPCID, 0);
	CommitApprovedVerdict(NPC, Verdict);
	Cog->LastPlanCompletedWorldTime = NowTime;

	EmitTelemetryRecord(
		NPC->NPCID, CapturedEpoch, ElapsedMs,
		Verdict.Proposal.Goal, Verdict.Proposal.TargetID,
		Verdict.bTextSanitizedFallback ? ECWCognitiveRejectReason::SanitizerFallback : ECWCognitiveRejectReason::Approved,
		RawJson,
		FString::Printf(TEXT("APPROVED: %s -> %s (Rumor=%s Boosts=%d)"),
			*UCWNPCCognitiveComponent::GoalToString(Verdict.Proposal.Goal),
			*Verdict.Proposal.TargetID.ToString(),
			*CWNPCStrategyDetail::RumorStrategyToString(Verdict.Proposal.RumorStrategy),
			Verdict.Proposal.MotiveBoosts.Num()));

	return Verdict;
}
void UCWNPCStrategyService::CommitApprovedVerdict(ACWNPCCharacter* NPC, const FCWCognitiveVerdict& Verdict)
{
	// 契约断言：仅允许已通过四维门禁审批的提案进入单写者提交路径
	if (!ensureMsgf(Verdict.bApproved, TEXT("[NPCStrategy] 严禁将未通过门禁的提案提交至单写者世界状态")))
	{
		return;
	}
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!NPC || !Cog || !GM || !GM->WorldSimulation || !GM->WorldState)
	{
		return;
	}

	const FCWCognitiveProposal& P = Verdict.Proposal;
	const double NowTime = World->GetTimeSeconds();
	FCWCognitiveActionDef ResolvedActionDef;
	const FName EffectiveActionID = !P.ActionID.IsNone()
		? P.ActionID
		: FName(*UCWNPCCognitiveComponent::GoalToString(P.Goal));
	const bool bActionDefResolved = UCWCognitiveActionCatalogDataAsset::ResolveAction(EffectiveActionID, ResolvedActionDef);
	const int32 NewPriority = bActionDefResolved
		? ResolvedActionDef.Priority
		: UCWNPCCognitiveComponent::GetGoalPriority(P.Goal);
	const bool bCanSwitchPlan = (NowTime >= Cog->CommitmentUntilWorldTime) ||
		(NewPriority > Cog->ActiveGoalPriority + CWNPCStrategyDetail::HysteresisMargin);

	// 1. 原子写入局部认知与关系偏移
	bSuppressEventReentrancy = true;
	for (const FCWBeliefUpdateProposal& BU : P.BeliefUpdates)
	{
		if (BU.Key.ToString().EndsWith(TEXT(".DealAgreed")))
		{
			bool bHasDealFact = false;
			if (GM->WorldState)
			{
				for (const TPair<FName, FCWSemanticEntry>& GF : GM->WorldState->GetGlobalFacts())
				{
					if (GF.Key.ToString().StartsWith(TEXT("Fact.DealCompleted.")) ||
						GF.Key.ToString().Contains(TEXT("MediationSigned")))
					{
						bHasDealFact = true;
						break;
					}
				}
			}
			if (!bHasDealFact)
			{
				continue;
			}
		}
		GM->WorldSimulation->SetIsolatedNPCBelief(
			NPC->NPCID, BU.Key, BU.Value, BU.Confidence,
			ECWBeliefSource::PhysicalInspection, NPC->NPCID);
		if (UCWNPCMemoryComponent* MemComp = NPC->GetMemoryComponent())
		{
			FCWNPCMemoryRecord StratRec;
			StratRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Strat_%s_%s"),
				*NPC->NPCID.ToString(), *BU.Key.ToString()));
			StratRec.Tier = ECWNPCMemoryTier::Episodic;
			StratRec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
			StratRec.Predicate.SubjectID = NPC->NPCID;
			StratRec.Predicate.TagOrKey = BU.Key;
			StratRec.Predicate.ExpectedValue = BU.Value;
			StratRec.Summary = BU.Value;
			StratRec.Confidence = BU.Confidence;
			StratRec.InitialSalience = 0.7f;
			StratRec.Source = ECWBeliefSource::PhysicalInspection;
			StratRec.SourceActorID = NPC->NPCID;
			MemComp->RecordEpisodicMemory(StratRec, GM->WorldSimulation);
		}
	}
	for (const FCWRelationDeltaProposal& RD : P.RelationDeltas)
	{
		GM->WorldSimulation->ModifyRelation(NPC->NPCID, RD.TargetID, RD.Delta, false);
	}
	bSuppressEventReentrancy = false;

	if (!bCanSwitchPlan)
	{
		return;
	}

	// 规则约束护栏：禁止同阵营/任务相关 NPC 反向收购应交付给另一角色的活跃任务关键物品（例如学徒花钱买师父急用的草药）
	auto ShouldStripDealProposal = [&](const FCWDealProposal& Proposal) -> bool
	{
		const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
		if (!Reg || Proposal.PlayerGives.Num() == 0)
		{
			return false;
		}
		const FCWSceneNPCSpec* MySpec = Reg->FindNPCSpec(NPC->NPCID);
		const FName MyFaction = MySpec ? MySpec->FactionTag : FName();
		for (const FCWContentInteractionEffect& Eff : Proposal.PlayerGives)
		{
			if (Eff.KeyOrItemID.IsNone()) { continue; }
			const CWDialogueHelper::FCWItemHandoffInfo Handoff =
				CWDialogueHelper::ResolveActiveItemHandoff(GM->WorldState, Reg, NPC->NPCID, MyFaction, Eff.KeyOrItemID);
			if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient &&
				(Handoff.bRecipientSameFaction || Handoff.bSpeakerInSameQuest))
			{
				UE_LOG(LogCW, Warning, TEXT("[NPCStrategy] 拦截异常交易提案：%s 不可反向收购属于 %s 的任务关键物品 %s"),
					*NPC->NPCID.ToString(), *Handoff.RecipientNPCID.ToString(), *Eff.KeyOrItemID.ToString());
				return true;
			}
		}
		return false;
	};
	const bool bStripDeal = ShouldStripDealProposal(P.DealProposal);
	const UCWContentRegistrySubsystem* CommitReg = UCWContentRegistrySubsystem::Get(World);
	const FCWSceneNPCSpec* CommitSelfSpec = CommitReg ? CommitReg->FindNPCSpec(NPC->NPCID) : nullptr;
	const uint32 CommitQuestSig = CWDialogueHelper::BuildQuestStateSignature(
		GM->WorldState, CommitReg, NPC->NPCID, CommitSelfSpec ? CommitSelfSpec->FactionTag : FName());

	// 玩家正在与该 NPC 对话时：当前打开的对话会话已做快照冻结，后台可安全缓存新台词与回馈条款供下次打开 0ms 呈现，但不打断行动切去巡查
	ACWAIController* AI = NPC->GetCWAIController();
	const bool bInActiveDialogue = (AI && AI->IsInDialogue());
	if (bInActiveDialogue)
	{
		if (P.RumorStrategy != ECWRumorStrategy::None)
		{
			Cog->ActiveRumorStrategy = P.RumorStrategy;
		}
		if (!bStripDeal && !P.DealProposalTerms.IsEmpty())
		{
			Cog->ActiveDealTerms = P.DealProposalTerms;
			Cog->ActiveDealProposal = P.DealProposal;
		}
		if (P.MotiveBoosts.Num() > 0)
		{
			if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
			{
				Planner->ApplyStrategyMotiveBoosts(P.MotiveBoosts, true);
			}
		}
		const FString DeferredBark = P.BarkLine.IsEmpty()
			? ResolveFallbackReactionLine(NPC->NPCID, P.Goal, P.TargetID)
			: P.BarkLine;
		const FString DeferredBrief = P.GreetingBrief.IsEmpty()
			? ResolveFallbackReactionLine(NPC->NPCID, P.Goal, P.TargetID)
			: P.GreetingBrief;
		Cog->CacheCognitiveLines(DeferredBark, DeferredBrief, Cog->GetCognitiveEpochUnsigned(), P.SituationComment, CommitQuestSig);
		return;
	}

	// 2. Pipeline B 社会策略状态同步 (RumorPolicy / DealTerms / HTN MotiveBoosts)
	// 确定性回退的 RumorStrategy 默认为 None，避免静默抹掉既有的 Withhold/Distort 策略
	if (P.RumorStrategy != ECWRumorStrategy::None)
	{
		Cog->ActiveRumorStrategy = P.RumorStrategy;
	}
	if (!bStripDeal)
	{
		Cog->ActiveDealTerms = P.DealProposalTerms;
		Cog->ActiveDealProposal = P.DealProposal;
	}
	else
	{
		Cog->ActiveDealTerms.Empty();
		Cog->ActiveDealProposal = FCWDealProposal();
	}
	if (P.MotiveBoosts.Num() > 0)
	{
		if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
		{
			Planner->ApplyStrategyMotiveBoosts(P.MotiveBoosts, true);
		}
	}

	// 3. 缓存预烘焙台词
	const FString EffectiveBark = P.BarkLine.IsEmpty()
		? ResolveFallbackReactionLine(NPC->NPCID, P.Goal, P.TargetID)
		: P.BarkLine;
	const FString EffectiveBrief = P.GreetingBrief.IsEmpty()
		? ResolveFallbackReactionLine(NPC->NPCID, P.Goal, P.TargetID)
		: P.GreetingBrief;

	Cog->CacheCognitiveLines(EffectiveBark, EffectiveBrief, Cog->GetCognitiveEpochUnsigned(), P.SituationComment, CommitQuestSig);

	Cog->ActiveGoal = P.Goal;
	Cog->ActiveGoalTargetID = P.TargetID;
	Cog->ActiveGoalPriority = NewPriority;
	Cog->CommitmentUntilWorldTime = NowTime + 8.0;

	if (!AI)
	{
		return;
	}

	if (!EffectiveBark.IsEmpty())
	{
		AI->EmitBark(FText::FromString(EffectiveBark));
	}

	AActor* TargetActor = nullptr;
	if (P.TargetID == FName(TEXT("Player")))
	{
		TargetActor = UGameplayStatics::GetPlayerPawn(World, 0);
	}
	else
	{
		TargetActor = FindNPCByID(P.TargetID);
	}

	// Phase 2 按动作目录绑定的正交行为原语路由，旧枚举仅作为无目录时的兼容兜底
	if (bActionDefResolved)
	{
		if (ResolvedActionDef.BehaviorPrimitive == ECWBehaviorPrimitive::ApproachAndEngageSocial)
		{
			FVector DestLoc = TargetActor ? TargetActor->GetActorLocation() : NPC->GetActorLocation();
			FCWActionPresentationRow PresentationRow;
			const bool bHasPresentation = NPC->ResolveActionPresentation(ResolvedActionDef.PresentationTag, PresentationRow);
			const float PreferredDistance = bHasPresentation ? FMath::Max(0.0f, PresentationRow.PreferredDistance) : 0.0f;
			const float HoldDuration = bHasPresentation ? FMath::Max(0.1f, PresentationRow.FallbackDuration) : 1.0f;
			Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat1Staging);
			AI->StartTwoBeatAction(
				ECWTwoBeatActionType::EngageSocial, P.TargetID, DestLoc, HoldDuration, ResolvedActionDef.PresentationTag,
				PreferredDistance, bHasPresentation ? PresentationRow.bFaceTarget : true);
			return;
		}
		if (ResolvedActionDef.BehaviorPrimitive == ECWBehaviorPrimitive::EvadeOrFlee)
		{
			NPC->PlayActionPresentationToward(ResolvedActionDef.PresentationTag, TargetActor);
			FString IgnoredLine;
			const bool bStarted = UCWTwoBeatExecutionService::StartTwoBeatActionForNPC(
				World, NPC, ECWTwoBeatActionType::EvadeFlee, P.TargetID, IgnoredLine);
			Cog->SetTwoBeatStage(bStarted ? ECWTwoBeatStage::Beat2Resolving : ECWTwoBeatStage::Idle);
			return;
		}
		if (ResolvedActionDef.BehaviorPrimitive == ECWBehaviorPrimitive::ApproachAndRelay)
		{
			ACWNPCCharacter* RelayTarget = Cast<ACWNPCCharacter>(TargetActor);
			if (!RelayTarget)
			{
				Cog->SetTwoBeatStage(ECWTwoBeatStage::Idle);
				return;
			}
			NPC->PlayActionPresentationToward(ResolvedActionDef.PresentationTag, TargetActor);
			AI->ReleaseActiveSmartObjectSlot();
			FCWAIPackage RelayPkg;
			RelayPkg.PackageName = FName(*FString::Printf(
				TEXT("Cog_Relay_%s_%s"), *NPC->NPCID.ToString(), *EffectiveActionID.ToString()));
			RelayPkg.PackageType = ECWAIPackageType::ReportEvent;
			RelayPkg.Priority = ResolvedActionDef.Priority;
			RelayPkg.MovementSpeed = 230.0f;
			RelayPkg.TargetEntityID = RelayTarget->NPCID;
			RelayPkg.AnchorLocation = RelayTarget->GetActorLocation();
			if (!P.EvidenceTag.IsNone() && P.EvidenceTag != FName(TEXT("None")))
			{
				RelayPkg.ReportBeliefKey = P.EvidenceTag;
				RelayPkg.ReportBeliefValue = TEXT("true");
				if (const UCWWorldState* WorldState = GM->WorldState)
				{
					if (const FCWBeliefSlice* Slice = WorldState->FindNPCBeliefSlice(NPC->NPCID))
					{
						if (const FCWBeliefEntry* Entry = Slice->Entries.Find(P.EvidenceTag))
						{
							RelayPkg.ReportBeliefValue = Entry->Value;
						}
					}
				}
			}
			RelayPkg.ActivationBark = FText::FromString(EffectiveActionID == FName(TEXT("ReportToAuthority"))
				? FString::Printf(TEXT("我必须立刻向%s禀报这件事。"), *RelayTarget->DisplayName.ToString())
				: FString::Printf(TEXT("我得赶紧把这件事透露给%s。"), *RelayTarget->DisplayName.ToString()));
			AI->EnqueueDynamicPackage(RelayPkg);
			Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat2Resolving);
			return;
		}
	}

	if (P.Goal == ECWCognitiveGoal::EngageHostile && TargetActor)
	{
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat2Resolving);
		AI->TriggerHostileCombat(TargetActor);
	}
	else if (P.Goal == ECWCognitiveGoal::InspectTarget || P.Goal == ECWCognitiveGoal::ConfrontNPC)
	{
		FVector DestLoc = NPC->GetActorLocation();
		if (TargetActor)
		{
			DestLoc = TargetActor->GetActorLocation();
		}
		else if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
		{
			if (const ACWInteractableActor* Prop = Spatial->FindInteractableByID(P.TargetID))
			{
				DestLoc = Prop->GetActorLocation();
			}
		}
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat1Staging);
		AI->StartTwoBeatAction(ECWTwoBeatActionType::InspectTarget, P.TargetID, DestLoc, 1.0f);
	}
	else if (P.Goal == ECWCognitiveGoal::ReportToAuthority)
	{
		if (ACWNPCCharacter* AuthNPC = FindNPCByID(P.TargetID))
		{
			AI->ReleaseActiveSmartObjectSlot();
			FCWAIPackage ReportPkg;
			ReportPkg.PackageName = FName(*FString::Printf(TEXT("Cog_Report_%s"), *NPC->NPCID.ToString()));
			ReportPkg.PackageType = ECWAIPackageType::ReportEvent;
			ReportPkg.Priority = 75;
			ReportPkg.MovementSpeed = 230.0f;
			ReportPkg.TargetEntityID = AuthNPC->NPCID;
			ReportPkg.AnchorLocation = AuthNPC->GetActorLocation();
			ReportPkg.ReportBeliefKey = P.EvidenceTag;
			ReportPkg.ReportBeliefValue = TEXT("true");
			AI->EnqueueDynamicPackage(ReportPkg);
		}
	}
	else if (P.Goal == ECWCognitiveGoal::RevokeTrustAndAlert)
	{
		AI->SetAlertLevel(ECWAlertLevel::Suspicious);
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Idle);
	}
	else if (P.Goal == ECWCognitiveGoal::LockOrGuardZone)
	{
		AI->ReleaseActiveSmartObjectSlot();
		FCWAIPackage GuardPkg;
		GuardPkg.PackageName = FName(*FString::Printf(TEXT("Cog_GuardZone_%s"), *NPC->NPCID.ToString()));
		GuardPkg.PackageType = ECWAIPackageType::GuardZone;
		GuardPkg.bEscalateZoneAlert = true;
		GuardPkg.Priority = 78;
		GuardPkg.TargetZoneID = P.TargetID;
		GuardPkg.TargetEntityID = P.TargetID;
		GuardPkg.AnchorLocation = NPC->GetActorLocation();
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get())
		{
			if (const FCWContentZoneSpec* ZoneSpec = Registry->FindZoneSpec(P.TargetID))
			{
				GuardPkg.AnchorLocation = ZoneSpec->Center;
			}
		}
		AI->EnqueueDynamicPackage(GuardPkg);
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat2Resolving);
	}
	else if (P.Goal == ECWCognitiveGoal::MaintainRoutine)
	{
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Idle);
	}
}
