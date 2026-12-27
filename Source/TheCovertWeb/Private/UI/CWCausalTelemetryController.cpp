#include "UI/CWCausalTelemetryController.h"

#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Engine/World.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UI/CWCausalTelemetryWidget.h"

namespace
{
	constexpr int32 MaxVisibleLogRows = 10;

	FLinearColor GetVerdictColor(ECWCognitiveRejectReason VerdictCode)
	{
		switch (VerdictCode)
		{
		case ECWCognitiveRejectReason::Approved:
			return FLinearColor(0.32f, 0.92f, 0.46f, 1.0f);
		case ECWCognitiveRejectReason::StaleEpochDropped:
		case ECWCognitiveRejectReason::StaleWorldDrift:
			return FLinearColor(0.96f, 0.72f, 0.24f, 1.0f);
		case ECWCognitiveRejectReason::EpistemicLeak:
		case ECWCognitiveRejectReason::EpistemicUnanchored:
		case ECWCognitiveRejectReason::HardInvariantViolation:
		case ECWCognitiveRejectReason::ForbiddenNodeViolation:
		case ECWCognitiveRejectReason::HookUnreachable:
		case ECWCognitiveRejectReason::HardGateUnauthorized:
		case ECWCognitiveRejectReason::HardGateTargetInvalid:
		case ECWCognitiveRejectReason::WhitelistViolation:
		case ECWCognitiveRejectReason::SchemaInvalid:
			return FLinearColor(0.98f, 0.34f, 0.34f, 1.0f);
		case ECWCognitiveRejectReason::SanitizerFallback:
		case ECWCognitiveRejectReason::TimeoutFallback:
		case ECWCognitiveRejectReason::CircuitBreakerFallback:
			return FLinearColor(0.38f, 0.84f, 0.96f, 1.0f);
		default:
			return FLinearColor(0.82f, 0.84f, 0.88f, 1.0f);
		}
	}

	FString CircuitStateToString(ECWCircuitBreakerState State)
	{
		switch (State)
		{
		case ECWCircuitBreakerState::Closed: return TEXT("Closed");
		case ECWCircuitBreakerState::Open: return TEXT("Open");
		case ECWCircuitBreakerState::HalfOpen: return TEXT("HalfOpen");
		default: return TEXT("Unknown");
		}
	}

	FString TwoBeatStageToString(ECWTwoBeatStage Stage)
	{
		switch (Stage)
		{
		case ECWTwoBeatStage::Idle: return TEXT("Idle");
		case ECWTwoBeatStage::Beat1Staging: return TEXT("Beat1");
		case ECWTwoBeatStage::Beat2Resolving: return TEXT("Beat2");
		default: return TEXT("Idle");
		}
	}

	const UCWWorldState* ResolveWorldState(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		const ACWGameModeBase* GameMode = World->GetAuthGameMode<ACWGameModeBase>();
		return GameMode ? GameMode->WorldState : nullptr;
	}
}

void UCWCausalTelemetryController::Initialize(UCWCausalTelemetryWidget* InView)
{
	if (bIsEventsBound)
	{
		UnbindFromEvents();
	}
	View = InView;
	BoundWorld = View ? View->GetWorld() : nullptr;
}

void UCWCausalTelemetryController::Activate()
{
	BoundWorld = View ? View->GetWorld() : nullptr;
	BindToEvents();
	Refresh();
}

void UCWCausalTelemetryController::Deactivate()
{
	UnbindFromEvents();
}

void UCWCausalTelemetryController::Refresh()
{
	if (!View)
	{
		return;
	}
	FCWCausalTelemetryViewModel Model;
	BuildViewModel(Model);
	View->ApplyViewModel(Model);
}

void UCWCausalTelemetryController::BindToEvents()
{
	if (bIsEventsBound || !BoundWorld)
	{
		return;
	}

	if (ACWGameModeBase* GameMode = BoundWorld->GetAuthGameMode<ACWGameModeBase>())
	{
		if (UCWWorldSimulation* Sim = GameMode->WorldSimulation)
		{
			Sim->OnWorldEventEmitted.AddDynamic(
				this, &UCWCausalTelemetryController::HandleWorldEventEmitted);
		}
	}

	if (UCWNPCStrategyService* StrategySvc = BoundWorld->GetSubsystem<UCWNPCStrategyService>())
	{
		StrategySvc->OnTelemetryUpdated.AddDynamic(
			this, &UCWCausalTelemetryController::HandleCognitiveTelemetryUpdated);
	}
	if (UCWQuestWebSubsystem* QuestWeb = BoundWorld->GetSubsystem<UCWQuestWebSubsystem>())
	{
		QuestWeb->OnQuestWebUpdated.RemoveAll(this);
		QuestWeb->OnQuestWebUpdated.AddUObject(this, &UCWCausalTelemetryController::HandleQuestWebUpdated);
	}
	if (UCWWorldClockSubsystem* Clock = BoundWorld->GetSubsystem<UCWWorldClockSubsystem>())
	{
		Clock->OnHourChanged.AddDynamic(this, &UCWCausalTelemetryController::HandleHourChanged);
		Clock->OnCrisisExpired.AddDynamic(this, &UCWCausalTelemetryController::HandleClockOrCrisisChanged);
	}

	bIsEventsBound = true;
}

void UCWCausalTelemetryController::UnbindFromEvents()
{
	if (!bIsEventsBound)
	{
		return;
	}

	if (BoundWorld)
	{
		if (ACWGameModeBase* GameMode = BoundWorld->GetAuthGameMode<ACWGameModeBase>())
		{
			if (UCWWorldSimulation* Sim = GameMode->WorldSimulation)
			{
				Sim->OnWorldEventEmitted.RemoveDynamic(
					this, &UCWCausalTelemetryController::HandleWorldEventEmitted);
			}
		}
		if (UCWNPCStrategyService* StrategySvc = BoundWorld->GetSubsystem<UCWNPCStrategyService>())
		{
			StrategySvc->OnTelemetryUpdated.RemoveDynamic(
				this, &UCWCausalTelemetryController::HandleCognitiveTelemetryUpdated);
		}
		if (UCWQuestWebSubsystem* QuestWeb = BoundWorld->GetSubsystem<UCWQuestWebSubsystem>())
		{
			QuestWeb->OnQuestWebUpdated.RemoveAll(this);
		}
		if (UCWWorldClockSubsystem* Clock = BoundWorld->GetSubsystem<UCWWorldClockSubsystem>())
		{
			Clock->OnHourChanged.RemoveDynamic(this, &UCWCausalTelemetryController::HandleHourChanged);
			Clock->OnCrisisExpired.RemoveDynamic(this, &UCWCausalTelemetryController::HandleClockOrCrisisChanged);
		}
	}

	bIsEventsBound = false;
}

void UCWCausalTelemetryController::HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent)
{
	(void)EmittedEvent;
	Refresh();
}

void UCWCausalTelemetryController::HandleCognitiveTelemetryUpdated(const FCWCognitiveTelemetryRecord& LatestRecord)
{
	(void)LatestRecord;
	Refresh();
}

void UCWCausalTelemetryController::HandleQuestWebUpdated()
{
	Refresh();
}

void UCWCausalTelemetryController::HandleClockOrCrisisChanged()
{
	Refresh();
}

void UCWCausalTelemetryController::HandleHourChanged(int32 NewHour, int32 DayIndex)
{
	(void)NewHour;
	(void)DayIndex;
	Refresh();
}

void UCWCausalTelemetryController::BuildViewModel(FCWCausalTelemetryViewModel& OutModel) const
{
	UWorld* World = BoundWorld;
	const UCWWorldState* State = ResolveWorldState(World);
	UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr;
	UCWWorldClockSubsystem* Clock = World ? World->GetSubsystem<UCWWorldClockSubsystem>() : nullptr;

	const int64 SeqID = State ? State->GetCurrentSeqID() : 0;
	const ECWCognitiveMode CogMode = UCWNPCStrategyService::GetCognitiveMode();
	const FString ModeStr = (CogMode == ECWCognitiveMode::LiveLLM)
		? TEXT("LiveLLM")
		: (CogMode == ECWCognitiveMode::RecordedReplay
			? TEXT("RecordedReplay")
			: TEXT("DeterministicUtility"));

	const FString CircuitStr = StrategySvc
		? CircuitStateToString(StrategySvc->GetCircuitBreakerState())
		: TEXT("Unknown");
	const int32 Failures = StrategySvc ? StrategySvc->GetConsecutiveFailures() : 0;
	const int32 CogCalls = StrategySvc ? StrategySvc->GetTotalLLMCallsThisSession() : 0;
	const int32 BudgetCap = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);

	FString CrisisStr = TEXT("Inactive");
	if (Clock)
	{
		if (Clock->IsCrisisExpired())
		{
			CrisisStr = TEXT("EXPIRED (00:00)");
		}
		else if (Clock->IsCrisisActive())
		{
			const int32 RemSec = FMath::Max(0, FMath::CeilToInt(Clock->GetCrisisRemainingSeconds()));
			CrisisStr = FString::Printf(TEXT("%02d:%02d"), RemSec / 60, RemSec % 60);
		}
	}

	TArray<FString> SyncLines;
	SyncLines.Add(FString::Printf(
		TEXT("WorldSeqID:%lld | Mode:%s | Budget:%d/%d | CogBrk:%s(F:%d) | Crisis:%s"),
		SeqID, *ModeStr, CogCalls, BudgetCap,
		*CircuitStr, Failures, *CrisisStr));

	TArray<FString> EpistemicLines;
	if (State)
	{
		TArray<FString> TruthPairs;
		for (const TPair<FName, FString>& Pair : State->GetWorldTruthMap())
		{
			TruthPairs.Add(FString::Printf(TEXT("%s=%s"), *Pair.Key.ToString(), *Pair.Value));
			if (TruthPairs.Num() >= 4)
			{
				break;
			}
		}
		EpistemicLines.Add(FString::Printf(TEXT("WorldTruth (Authoritative): %s"),
			TruthPairs.Num() > 0 ? *FString::Join(TruthPairs, TEXT("; ")) : TEXT("<none>")));
	}
	else
	{
		EpistemicLines.Add(TEXT("WorldTruth (Authoritative): <unavailable>"));
	}

	TArray<FString> ExecLines;
	TArray<ACWNPCCharacter*> FoundNPCs;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		Spatial->GetAllRegisteredNPCs(FoundNPCs, false);
		FoundNPCs.Sort([](const ACWNPCCharacter& A, const ACWNPCCharacter& B)
		{
			return A.NPCID.LexicalLess(B.NPCID);
		});
	}

	for (int32 i = 0; i < FoundNPCs.Num() && i < 6; ++i)
	{
		const ACWNPCCharacter* NPC = FoundNPCs[i];
		const FName NPCID = NPC->NPCID;
		const UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();

		FString BeliefSummary = TEXT("<empty>");
		if (State)
		{
			if (const FCWBeliefSlice* Slice = State->FindNPCBeliefSlice(NPCID))
			{
				TArray<FString> EntriesStr;
				for (const TPair<FName, FCWBeliefEntry>& KV : Slice->Entries)
				{
					EntriesStr.Add(FString::Printf(
						TEXT("%s=%s(%.2f)"), *KV.Key.ToString(), *KV.Value.Value, KV.Value.Confidence));
					if (EntriesStr.Num() >= 3)
					{
						break;
					}
				}
				if (EntriesStr.Num() > 0)
				{
					BeliefSummary = FString::Join(EntriesStr, TEXT(", "));
				}
			}
		}
		EpistemicLines.Add(FString::Printf(TEXT("  %s: %s"), *NPCID.ToString(), *BeliefSummary));

		if (Cog)
		{
			SyncLines.Add(FString::Printf(
				TEXT("  %s | Epoch=%d | InFlight=%s | Dirty=%s"),
				*NPCID.ToString(),
				Cog->GetCognitiveEpoch(),
				Cog->bHasInFlightRequest ? TEXT("YES") : TEXT("NO"),
				Cog->bHasPendingDirtyBeliefs ? TEXT("YES") : TEXT("NO")));

			const FString GoalName = UCWNPCCognitiveComponent::GoalToString(Cog->ActiveGoal);
			const FString BeatStr = TwoBeatStageToString(Cog->GetTwoBeatStage());
			const FString BriefPreview = Cog->GetValidGreetingBrief();
			ExecLines.Add(FString::Printf(
				TEXT("  %s -> %s (%s) [%s]%s"),
				*NPCID.ToString(),
				*GoalName,
				*Cog->ActiveGoalTargetID.ToString(),
				*BeatStr,
				BriefPreview.IsEmpty()
					? TEXT("")
					: *FString::Printf(TEXT(" Brief:\"%s\""), *BriefPreview.Left(36))));
		}
	}

	if (ExecLines.Num() == 0)
	{
		ExecLines.Add(TEXT("  <no active NPCs with cognitive components>"));
	}

	TArray<FString> QuestLines;
	if (State)
	{
		TArray<FName> QuestIDs;
		State->GetQuestWebLedger().GetKeys(QuestIDs);
		QuestIDs.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		for (int32 qi = 0; qi < QuestIDs.Num() && qi < 4; ++qi)
		{
			const FCWQuestRuntimeState& Q = State->GetQuestWebLedger().FindChecked(QuestIDs[qi]);
			int32 DynCount = 0;
			int32 CompCount = 0;
			int32 HookCount = 0;
			for (const FCWQuestObjectiveRecord& Obj : Q.Objectives)
			{
				if (Obj.bIsDynamic) { ++DynCount; }
				if (Obj.State == ECWQuestObjectiveState::Completed
					|| Obj.State == ECWQuestObjectiveState::SkippedResolved)
				{
					++CompCount;
				}
				HookCount += Obj.InteractionHooks.Num();
			}
			const FString LifeStr = (Q.Lifecycle == ECWQuestLifecycle::Resolved)
				? TEXT("Resolved")
				: (Q.Lifecycle == ECWQuestLifecycle::Failed
					? TEXT("Failed")
					: (Q.Lifecycle == ECWQuestLifecycle::Active ? TEXT("Active") : TEXT("Latent")));
			QuestLines.Add(FString::Printf(
				TEXT("  [Quest %s E%d %s] Obj:%d/%d | Dyn:%d | Hooks:%d"),
				*Q.QuestID.ToString(), Q.QuestEpoch, *LifeStr,
				CompCount, Q.Objectives.Num(), DynCount, HookCount));
		}
	}
	OutModel.QuestWebSummary = QuestLines.Num() > 0
		? FString::Join(QuestLines, TEXT("\n"))
		: TEXT("  <no quests initialized>");

	TArray<FString> CombinedExecLines = QuestLines;
	CombinedExecLines.Append(ExecLines);
	OutModel.SyncMonitorSummary = FString::Join(SyncLines, TEXT("\n"));
	OutModel.EpistemicDiffSummary = FString::Join(EpistemicLines, TEXT("\n"));
	OutModel.ExecutionStateSummary = FString::Join(CombinedExecLines, TEXT("\n"));

	TArray<FCWCognitiveTelemetryRecord> CachedLogEntries;
	if (StrategySvc)
	{
		const TArray<FCWCognitiveTelemetryRecord>& History = StrategySvc->GetTelemetryHistory();
		const int32 StartIdx = FMath::Max(0, History.Num() - MaxVisibleLogRows);
		for (int32 i = History.Num() - 1; i >= StartIdx; --i)
		{
			CachedLogEntries.Add(History[i]);
		}
	}
	OutModel.CachedProposalCount = CachedLogEntries.Num();
	OutModel.LogRows.SetNum(MaxVisibleLogRows);

	for (int32 i = 0; i < OutModel.LogRows.Num(); ++i)
	{
		FCWCausalTelemetryLogRowViewModel& Row = OutModel.LogRows[i];
		if (CachedLogEntries.IsValidIndex(i))
		{
			const FCWCognitiveTelemetryRecord& Rec = CachedLogEntries[i];
			const FString CodeStr = UCWNPCCognitiveComponent::RejectReasonToCode(Rec.VerdictCode);
			const FString GoalStr = UCWNPCCognitiveComponent::GoalToString(Rec.Goal);
			Row.bVisible = true;
			Row.Text = FText::FromString(FString::Printf(
				TEXT("[v2 Cog #%lld E%d %dms] %s -> %s(%s) [%s] %s"),
				Rec.SeqID,
				Rec.Epoch,
				Rec.ElapsedMs,
				*Rec.NPCID.ToString(),
				*GoalStr,
				*Rec.TargetID.ToString(),
				*CodeStr,
				*Rec.Summary.Left(68)));
			Row.TextColor = GetVerdictColor(Rec.VerdictCode);
		}
		else if (i == 0 && CachedLogEntries.Num() == 0)
		{
			Row.bVisible = true;
			Row.Text = FText::FromString(TEXT("  <no v2 cognitive proposals recorded yet>"));
			Row.TextColor = FLinearColor(0.55f, 0.60f, 0.68f, 1.0f);
		}
	}
}
