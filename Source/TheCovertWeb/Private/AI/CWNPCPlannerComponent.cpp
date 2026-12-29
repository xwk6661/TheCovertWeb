// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Interaction/CWWorldActionService.h"
#include "Core/CWLog.h"
#include "Core/CWProfiling.h"
#include "Async/ParallelFor.h"
#include "HAL/IConsoleManager.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"

namespace CWPlannerParallelDetail
{
	static TAutoConsoleVariable<int32> CVarEnableParallelMotive(
		TEXT("cw.AI.EnableParallelMotive"),
		1,
		TEXT("启用 ParallelFor 并行计算 NPC 五维效用打分 (0=串行, 1=并行)"),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarParallelMotiveThreshold(
		TEXT("cw.AI.ParallelMotiveThreshold"),
		512,
		TEXT("触发 ParallelFor 的最小 NPC 批量阈值（单项计算仅约 20 次标量运算，小批量下 TaskGraph 调度开销高于收益）"),
		ECVF_Default);
}

UCWNPCPlannerComponent::UCWNPCPlannerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UCWNPCPlannerComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UWorld* World = GetWorld())
	{
		if (UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>())
		{
			QuestWeb->OnQuestWebUpdated.RemoveAll(this);
			QuestWeb->OnQuestWebUpdated.AddUObject(this, &UCWNPCPlannerComponent::HandleQuestWebUpdated);
		}
	}
}

void UCWNPCPlannerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ACWAIController* OldAI = BoundController.Get())
	{
		OldAI->OnPackageCompleted.RemoveAll(this);
	}
	BoundController.Reset();
	bBoundToController = false;
	if (UWorld* World = GetWorld())
	{
		if (UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>())
		{
			QuestWeb->OnQuestWebUpdated.RemoveAll(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UCWNPCPlannerComponent::HandleQuestWebUpdated()
{
	// 事件驱动感知任务网变更：若未挂起且已有注册方法，轻量触发重评吸收 QuestStakes
	if (RegisteredMethods.Num() > 0 && !IsTopPlanSuspended())
	{
		EvaluateAndPlan(false);
	}
}

void UCWNPCPlannerComponent::RegisterHTNMethods(const TArray<FCWContentHTNMethodSpec>& InMethods)
{
	RegisteredMethods = InMethods;
}

void UCWNPCPlannerComponent::ResetPlannerState()
{
	if (ACWAIController* OldAI = BoundController.Get())
	{
		OldAI->OnPackageCompleted.RemoveAll(this);
	}
	BoundController.Reset();
	bBoundToController = false;
	PlanStack.Reset();
	QuestStakeBoosts.Reset();
	StrategyTaskBoosts.Reset();
	CompletedPlanCount = 0;
	InvalidatedReplanCount = 0;
	LastDispatchedLeafPackageName = NAME_None;
}

void UCWNPCPlannerComponent::EnsureControllerBound()
{
	ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner());
	ACWAIController* AI = NPC ? NPC->GetCWAIController() : nullptr;
	if (AI && BoundController.Get() == AI)
	{
		return;
	}
	if (ACWAIController* OldAI = BoundController.Get())
	{
		OldAI->OnPackageCompleted.RemoveAll(this);
	}
	BoundController.Reset();
	bBoundToController = false;
	if (AI)
	{
		AI->OnPackageCompleted.RemoveAll(this);
		AI->OnPackageCompleted.AddUObject(this, &UCWNPCPlannerComponent::HandlePackageFinished);
		BoundController = AI;
		bBoundToController = true;
	}
}

namespace
{
	FName ResolveNPCFactionID(const ACWNPCCharacter* NPC, const UCWContentRegistrySubsystem* Registry)
	{
		if (!NPC)
		{
			return NAME_None;
		}
		if (NPC->SpecialStats)
		{
			if (NPC->SpecialStats->FactionTag.IsValid())
			{
				return NPC->SpecialStats->FactionTag.GetTagName();
			}
			if (!NPC->SpecialStats->RoleName.IsNone())
			{
				return NPC->SpecialStats->RoleName;
			}
		}
		if (Registry)
		{
			if (const FCWSceneNPCSpec* NPCSpec = Registry->FindNPCSpec(NPC->NPCID))
			{
				return NPCSpec->FactionTag;
			}
		}
		return NAME_None;
	}
}

bool UCWNPCPlannerComponent::CaptureMotiveEvalInput(
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Registry,
	FCWNPCMotiveEvalInput& OutInput) const
{
	OutInput = FCWNPCMotiveEvalInput();
	const ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner());
	if (!NPC)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const ACWAIController* AI = NPC->GetCWAIController();

	if (NPC->SpecialStats)
	{
		OutInput.HealthPercent = (NPC->SpecialStats->CurrentHealth / FMath::Max(1.0f, NPC->SpecialStats->GetMaxHealth())) * 100.0f;
	}
	if (AI)
	{
		const FGameplayTagContainer EvalTags = AI->BuildEvaluationTagContainer();
		OutInput.BasePackageUtilityScore = AI->ComputePackageUtilityScore(AI->GetCurrentPackage(), EvalTags);
	}

	OutInput.bHasOccupationCapability =
		NPC->Capabilities.Contains(FName(TEXT("TradeTools"))) ||
		NPC->Capabilities.Contains(FName(TEXT("AnalyzeSubstance")));
	if (const UCWWorldClockSubsystem* Clock = World ? World->GetSubsystem<UCWWorldClockSubsystem>() : nullptr)
	{
		const float Hr = Clock->GetCurrentHour();
		OutInput.bIsWorkdayHours = (Hr >= 6.0f && Hr <= 20.0f);
	}

	OutInput.bHasOrderCapability =
		NPC->Capabilities.Contains(FName(TEXT("EnforceLaw"))) ||
		NPC->Capabilities.Contains(FName(TEXT("UnlockAccess")));
	if (const UCWNPCMemoryComponent* MemComp = NPC->GetMemoryComponent())
	{
		OutInput.MaxDeterrenceSeverity = MemComp->GetMaxDeterrenceSeverity();
	}

	const FName FactionID = ResolveNPCFactionID(NPC, Registry);
	if (WS && !FactionID.IsNone())
	{
		OutInput.PlayerFactionReputation = WS->GetFactionReputation(FactionID);
		if (Registry)
		{
			for (const FCWContentFactionSpec& FSpec : Registry->GetAllFactions())
			{
				if (FSpec.FactionID != FactionID && WS->GetFactionRelation(FactionID, FSpec.FactionID) <= -20)
				{
					OutInput.bHasHostileFactionRelation = true;
					break;
				}
			}
		}
	}
	if (const UCWNPCMemoryComponent* MemComp = NPC->GetMemoryComponent())
	{
		if (!FactionID.IsNone())
		{
			OutInput.SemanticFactionImpression = MemComp->GetSemanticFactionImpression(FactionID);
		}
	}

	if (WS)
	{
		if (const UCWQuestWebSubsystem* QuestWeb = World ? World->GetSubsystem<UCWQuestWebSubsystem>() : nullptr)
		{
			const TSet<FName> Impacted = QuestWeb->GetQuestsImpactedByEntity(NPC->NPCID);
			for (const FName& QID : Impacted)
			{
				if (const FCWQuestRuntimeState* RT = WS->FindQuestState(QID))
				{
					if (RT->Lifecycle == ECWQuestLifecycle::Active || RT->Lifecycle == ECWQuestLifecycle::Latent)
					{
						++OutInput.ActiveImpactedQuestCount;
					}
				}
			}
		}
		for (const TPair<FName, int32>& BoostPair : QuestStakeBoosts)
		{
			if (const FCWQuestRuntimeState* RT = WS->FindQuestState(BoostPair.Key))
			{
				if (RT->Lifecycle == ECWQuestLifecycle::Active || RT->Lifecycle == ECWQuestLifecycle::Latent)
				{
					OutInput.ActiveQuestStakeBoostSum += BoostPair.Value;
				}
			}
		}
	}
	return true;
}

FCWMotiveScoreBreakdown UCWNPCPlannerComponent::EvaluateFiveMotivesFromInput(const FCWNPCMotiveEvalInput& Input)
{
	FCWMotiveScoreBreakdown Breakdown;

	// 1. Survival & Routine
	int32 Survival = 15;
	if (Input.HealthPercent < 35.0f)
	{
		Survival += 75;
	}
	if (Input.BasePackageUtilityScore != INDEX_NONE)
	{
		Survival = FMath::Max(Survival, Input.BasePackageUtilityScore);
	}
	Breakdown.SurvivalRoutineScore = Survival;

	// 2. Occupation & Economy
	int32 Occupation = 15;
	if (Input.bHasOccupationCapability)
	{
		Occupation += 25;
	}
	if (Input.bIsWorkdayHours)
	{
		Occupation += 15;
	}
	Breakdown.OccupationEconomyScore = Occupation;

	// 3. Territory & Order
	int32 Territory = 10;
	if (Input.bHasOrderCapability)
	{
		Territory += 30;
	}
	if (Input.MaxDeterrenceSeverity >= 70)
	{
		Territory += 40;
	}
	Breakdown.TerritoryOrderScore = Territory;

	// 4. Faction & LongTermGoal
	int32 FactionScore = 10;
	if (Input.PlayerFactionReputation <= -25)
	{
		FactionScore += 35;
	}
	if (Input.bHasHostileFactionRelation)
	{
		FactionScore += 20;
	}
	if (Input.SemanticFactionImpression <= -20.0f)
	{
		FactionScore += 25;
	}
	Breakdown.FactionLongTermScore = FactionScore;

	// 5. Dynamic QuestStakes
	Breakdown.QuestStakesScore = (Input.ActiveImpactedQuestCount * 35) + Input.ActiveQuestStakeBoostSum;

	const struct { ECWMotiveCategory Cat; int32 Val; } Pairs[] = {
		{ ECWMotiveCategory::SurvivalRoutine,     Breakdown.SurvivalRoutineScore },
		{ ECWMotiveCategory::OccupationEconomy,   Breakdown.OccupationEconomyScore },
		{ ECWMotiveCategory::TerritoryOrder,      Breakdown.TerritoryOrderScore },
		{ ECWMotiveCategory::FactionLongTermGoal, Breakdown.FactionLongTermScore },
		{ ECWMotiveCategory::QuestStakes,         Breakdown.QuestStakesScore }
	};
	ECWMotiveCategory BestCat = ECWMotiveCategory::SurvivalRoutine;
	int32 BestVal = Pairs[0].Val;
	int32 Sum = 0;
	for (const auto& P : Pairs)
	{
		Sum += P.Val;
		if (P.Val > BestVal)
		{
			BestVal = P.Val;
			BestCat = P.Cat;
		}
	}
	Breakdown.DominantMotive = BestCat;
	Breakdown.TotalScore = Sum;
	return Breakdown;
}

FCWMotiveScoreBreakdown UCWNPCPlannerComponent::EvaluateFiveMotives(
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Registry) const
{
	CW_PROFILE_SCOPE(CW_HTN_EvaluateFiveMotives);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_HTNEvaluateMotives);
	FCWNPCMotiveEvalInput Input;
	if (!CaptureMotiveEvalInput(WS, Registry, Input))
	{
		return FCWMotiveScoreBreakdown();
	}
	return EvaluateFiveMotivesFromInput(Input);
}

void UCWNPCPlannerComponent::EvaluateFiveMotivesBatchParallel(
	const TArray<FCWNPCMotiveEvalInput>& Inputs,
	TArray<FCWMotiveScoreBreakdown>& OutResults,
	bool bForceSerial)
{
	CW_PROFILE_SCOPE(CW_HTN_EvaluateFiveMotivesBatchParallel);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_HTNParallelBatch);

	const int32 Count = Inputs.Num();
	OutResults.SetNum(Count);
	if (Count == 0)
	{
		return;
	}

	const bool bEnableParallel = !bForceSerial
		&& CWPlannerParallelDetail::CVarEnableParallelMotive.GetValueOnAnyThread() != 0
		&& Count >= FMath::Max(1, CWPlannerParallelDetail::CVarParallelMotiveThreshold.GetValueOnAnyThread());

	ParallelFor(Count, [&Inputs, &OutResults](int32 Index)
	{
		OutResults[Index] = EvaluateFiveMotivesFromInput(Inputs[Index]);
	}, !bEnableParallel);
}

bool UCWNPCPlannerComponent::CheckFramePreconditions(
	const FCWHTNPlanFrame& Frame,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Registry) const
{
	const ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner());
	if (!NPC || NPC->IsDead() || !WS)
	{
		return false;
	}
	if (!Frame.TargetEntityID.IsNone() && WS->IsEntityDead(Frame.TargetEntityID))
	{
		return false;
	}
	if (Frame.PreconditionGroups.Num() == 0)
	{
		return true;
	}
	if (UCWQuestWebSubsystem::EvaluatePredicateGroups(Frame.PreconditionGroups, WS, NPC->NPCID, Registry))
	{
		return true;
	}

	// 若前置条件为 NPCBelief/实体状态，允许回查 NPC 自身三层情景记忆
	if (const UCWNPCMemoryComponent* MemComp = NPC->GetMemoryComponent())
	{
		for (const FCWPredicateGroup& Grp : Frame.PreconditionGroups)
		{
			bool bAllGroupTrue = Grp.Predicates.Num() > 0;
			for (const FCWStructuredPredicate& P : Grp.Predicates)
			{
				// EvaluatePredicate 已内部处理 P.bNegate，此处不可重复取反
				const bool bWorldTrue = UCWQuestWebSubsystem::EvaluatePredicate(P, WS, NPC->NPCID, Registry);
				const bool bRawMemTrue = MemComp->HasMatchingPredicateMemory(P.Op, P.SubjectID, P.TagOrKey, P.ExpectedValue, P.Threshold);
				const bool bMemTrue = P.bNegate ? !bRawMemTrue : bRawMemTrue;
				if (!(bWorldTrue || bMemTrue))
				{
					bAllGroupTrue = false;
					break;
				}
			}
			if (bAllGroupTrue)
			{
				return true;
			}
		}
	}
	return false;
}

int32 UCWNPCPlannerComponent::ScoreMethodUtility(
	const FCWContentHTNMethodSpec& Method,
	const FCWMotiveScoreBreakdown& Motives,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Registry,
	FName& OutTargetEntity,
	FName& OutTargetZone,
	FName& OutLinkedQuest,
	ECWMotiveCategory& OutMotiveCat) const
{
	FCWHTNPlanFrame Temp;
	Temp.PreconditionGroups = Method.PreconditionGroups;
	Temp.CompoundTask = FCWHTNPlanFrame::ParseCompoundTask(Method.CompoundTaskID);

	OutTargetEntity = NAME_None;
	OutTargetZone = NAME_None;
	OutLinkedQuest = NAME_None;

	for (const FCWPredicateGroup& G : Method.PreconditionGroups)
	{
		for (const FCWStructuredPredicate& P : G.Predicates)
		{
			if (OutTargetZone.IsNone() && (P.Op == ECWPredicateOp::ZoneControlledBy || P.Op == ECWPredicateOp::ZoneFlagEquals))
			{
				OutTargetZone = P.SubjectID;
			}
			else if (OutTargetEntity.IsNone() && !P.SubjectID.IsNone() && P.SubjectID != FName(TEXT("Player_Inventory")))
			{
				OutTargetEntity = P.SubjectID;
			}
		}
	}
	Temp.TargetEntityID = OutTargetEntity;

	if (!CheckFramePreconditions(Temp, WS, Registry))
	{
		return INDEX_NONE;
	}

	int32 MotiveBonus = 0;
	switch (Temp.CompoundTask)
	{
	case ECWHTNCompoundTask::SeizeCaravan:
	case ECWHTNCompoundTask::ArrestOrConfront:
		OutMotiveCat = ECWMotiveCategory::QuestStakes;
		MotiveBonus = Motives.FactionLongTermScore + Motives.QuestStakesScore + Motives.TerritoryOrderScore;
		break;
	case ECWHTNCompoundTask::GuardZone:
	case ECWHTNCompoundTask::InvestigateZone:
	case ECWHTNCompoundTask::ReportToAuthority:
		OutMotiveCat = ECWMotiveCategory::TerritoryOrder;
		MotiveBonus = Motives.TerritoryOrderScore + Motives.QuestStakesScore;
		break;
	case ECWHTNCompoundTask::TradeRun:
		OutMotiveCat = ECWMotiveCategory::OccupationEconomy;
		MotiveBonus = Motives.OccupationEconomyScore + Motives.QuestStakesScore / 2;
		break;
	default:
		OutMotiveCat = ECWMotiveCategory::SurvivalRoutine;
		MotiveBonus = Motives.SurvivalRoutineScore;
		break;
	}

	return Method.BaseUtility + MotiveBonus + StrategyTaskBoosts.FindRef(Method.CompoundTaskID);
}

bool UCWNPCPlannerComponent::EvaluateAndPlan(bool bForceReplan)
{
	CW_PROFILE_SCOPE(CW_HTN_EvaluateAndPlan);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_HTNEvaluateAndPlan);
	EnsureControllerBound();
	ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner());
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this);
	if (!NPC || NPC->IsDead() || !WS)
	{
		return false;
	}

	if (RegisteredMethods.Num() == 0 && Registry)
	{
		if (const FCWSceneNPCSpec* Spec = Registry->FindNPCSpec(NPC->NPCID))
		{
			if (Spec->HTNMethods.Num() > 0)
			{
				RegisteredMethods = Spec->HTNMethods;
			}
		}
	}
	if (RegisteredMethods.Num() == 0)
	{
		return false;
	}

	const FCWMotiveScoreBreakdown Motives = EvaluateFiveMotives(WS, Registry);

	int32 BestIdx = INDEX_NONE;
	int32 BestScore = MIN_int32;
	FName BestTargetEnt = NAME_None;
	FName BestTargetZone = NAME_None;
	FName BestQuest = NAME_None;
	ECWMotiveCategory BestMotiveCat = ECWMotiveCategory::SurvivalRoutine;

	for (int32 i = 0; i < RegisteredMethods.Num(); ++i)
	{
		FName CandEnt, CandZone, CandQuest;
		ECWMotiveCategory CandCat = ECWMotiveCategory::SurvivalRoutine;
		const int32 Score = ScoreMethodUtility(RegisteredMethods[i], Motives, WS, Registry, CandEnt, CandZone, CandQuest, CandCat);
		if (Score != INDEX_NONE && Score > BestScore)
		{
			BestScore = Score;
			BestIdx = i;
			BestTargetEnt = CandEnt;
			BestTargetZone = CandZone;
			BestQuest = CandQuest;
			BestMotiveCat = CandCat;
		}
	}

	if (BestIdx == INDEX_NONE)
	{
		return false;
	}

	const FCWContentHTNMethodSpec& Chosen = RegisteredMethods[BestIdx];
	if (PlanStack.Num() > 0 && !PlanStack.Last().bSuspended && PlanStack.Last().MethodID == Chosen.MethodID)
	{
		if (BestScore > PlanStack.Last().UtilityScore)
		{
			PlanStack.Last().UtilityScore = BestScore;
		}
		if (!bForceReplan)
		{
			return true;
		}
	}

	if (PlanStack.Num() > 0)
	{
		if (!PlanStack.Last().bSuspended)
		{
			PlanStack.Last().bSuspended = true;
			PlanStack.Last().SuspendReason = TEXT("PreemptedByHigherHTNPlan");
		}
		if (PlanStack.Num() >= MaxPlanStackDepth)
		{
			PlanStack.RemoveAt(0);
		}
	}

	++LocalPlanSerial;
	FCWHTNPlanFrame NewFrame;
	NewFrame.PlanID = FName(*FString::Printf(TEXT("Plan_%s_%d"), *NPC->NPCID.ToString(), LocalPlanSerial));
	NewFrame.MethodID = Chosen.MethodID;
	NewFrame.CompoundTaskID = Chosen.CompoundTaskID;
	NewFrame.CompoundTask = FCWHTNPlanFrame::ParseCompoundTask(Chosen.CompoundTaskID);
	NewFrame.MotiveCategory = BestMotiveCat;
	NewFrame.UtilityScore = BestScore;
	NewFrame.PreconditionGroups = Chosen.PreconditionGroups;
	NewFrame.SubTasks = Chosen.SubTasks;
	NewFrame.TargetEntityID = BestTargetEnt;
	NewFrame.TargetZoneID = BestTargetZone;
	NewFrame.LinkedQuestID = BestQuest;
	NewFrame.CurrentStepIndex = 0;
	NewFrame.OnCompleteEffects = Chosen.OnCompleteEffects;

	if (NewFrame.SubTasks.Num() == 0)
	{
		NewFrame.SubTasks.Add(Chosen.CompoundTaskID);
	}

	PlanStack.Add(MoveTemp(NewFrame));
	return DispatchCurrentStepLeaf(PlanStack.Last());
}

bool UCWNPCPlannerComponent::DispatchCurrentStepLeaf(FCWHTNPlanFrame& TopFrame)
{
	ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner());
	ACWAIController* AI = NPC ? NPC->GetCWAIController() : nullptr;
	if (!NPC || !AI || !TopFrame.SubTasks.IsValidIndex(TopFrame.CurrentStepIndex))
	{
		return false;
	}

	const FName StepName = TopFrame.SubTasks[TopFrame.CurrentStepIndex];
	const FString StepStr = StepName.ToString();

	FCWAIPackage LeafPkg;
	LeafPkg.PackageName = FName(*FString::Printf(TEXT("HTN_%s_%s"), *TopFrame.PlanID.ToString(), *StepStr));
	LeafPkg.LinkedHTNPlanID = TopFrame.PlanID;
	LeafPkg.Priority = 76;
	LeafPkg.bAutoCompleteAfterDwell = true;
	LeafPkg.DwellTimeMin = 0.6f;
	LeafPkg.DwellTimeMax = 1.0f;
	LeafPkg.TargetEntityID = TopFrame.TargetEntityID;
	LeafPkg.TargetZoneID = TopFrame.TargetZoneID;
	LeafPkg.AnchorLocation = NPC->GetActorLocation();

	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		if (!TopFrame.TargetZoneID.IsNone())
		{
			if (const FCWContentZoneSpec* ZoneSpec = Registry->FindZoneSpec(TopFrame.TargetZoneID))
			{
				LeafPkg.AnchorLocation = ZoneSpec->Center;
			}
		}
	}

	if (StepStr.Contains(TEXT("Guard"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Lock"), ESearchCase::IgnoreCase) ||
		StepStr.Contains(TEXT("Arrest"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Seize"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::GuardZone;
		LeafPkg.WorkGestureOverride = (StepStr.Contains(TEXT("Arrest"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Seize"), ESearchCase::IgnoreCase))
			? FName(TEXT("Standing_Arguing"))
			: FName(TEXT("Looking_Around"));
	}
	else if (StepStr.Contains(TEXT("Confront"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::GuardZone;
		LeafPkg.WorkGestureOverride = FName(TEXT("Standing_Arguing"));
	}
	else if (StepStr.Contains(TEXT("Negotiate"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::WorkStation;
		LeafPkg.WorkGestureOverride = FName(TEXT("Talking"));
	}
	else if (StepStr.Contains(TEXT("Investigate"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Inspect"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::Investigate;
		LeafPkg.WorkGestureOverride = FName(TEXT("Kneeling_Inspecting"));
	}
	else if (StepStr.Contains(TEXT("Report"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::ReportEvent;
		LeafPkg.WorkGestureOverride = FName(TEXT("Talking"));
	}
	else if (StepStr.Contains(TEXT("Work"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Trade"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Deliver"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::WorkStation;
		LeafPkg.WorkGestureOverride = (StepStr.Contains(TEXT("Trade"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Deliver"), ESearchCase::IgnoreCase))
			? FName(TEXT("Tender_Placement"))
			: FName(TEXT("Working_On_Device"));
	}
	else if (StepStr.Contains(TEXT("Patrol"), ESearchCase::IgnoreCase) || StepStr.Contains(TEXT("Move"), ESearchCase::IgnoreCase))
	{
		LeafPkg.PackageType = ECWAIPackageType::Patrol;
		LeafPkg.PatrolWaypoints.Add(LeafPkg.AnchorLocation);
		LeafPkg.WorkGestureOverride = FName(TEXT("Looking_Around"));
	}
	else
	{
		LeafPkg.PackageType = ECWAIPackageType::Wander;
		LeafPkg.WanderRadius = 150.0f;
		LeafPkg.WorkGestureOverride = FName(TEXT("Thinking"));
	}

	if (LeafPkg.PackageType == ECWAIPackageType::WorkStation)
	{
		LeafPkg.DwellTimeMin = 15.0f;
		LeafPkg.DwellTimeMax = 25.0f;
	}
	else if (LeafPkg.PackageType == ECWAIPackageType::GuardZone)
	{
		LeafPkg.DwellTimeMin = 12.0f;
		LeafPkg.DwellTimeMax = 20.0f;
	}

	LastDispatchedLeafPackageName = LeafPkg.PackageName;
	AI->EnqueueDynamicPackage(LeafPkg);
	return true;
}

void UCWNPCPlannerComponent::SuspendForInterrupt(const FString& Reason)
{
	if (PlanStack.Num() == 0)
	{
		return;
	}
	FCWHTNPlanFrame& Top = PlanStack.Last();
	Top.bSuspended = true;
	Top.SuspendReason = Reason;
}

bool UCWNPCPlannerComponent::TryResumeOrReplanAfterInterrupt()
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this);
	if (!WS)
	{
		return false;
	}

	while (PlanStack.Num() > 0)
	{
		FCWHTNPlanFrame& Top = PlanStack.Last();
		if (CheckFramePreconditions(Top, WS, Registry))
		{
			Top.bSuspended = false;
			Top.SuspendReason.Empty();
			return DispatchCurrentStepLeaf(Top);
		}
		++InvalidatedReplanCount;
		PlanStack.Pop();
	}

	return EvaluateAndPlan(true);
}

void UCWNPCPlannerComponent::HandlePackageFinished(FName PackageName, FName LinkedPlanID, ECWPackageCompletionStatus Status)
{
	if (PlanStack.Num() == 0)
	{
		return;
	}
	FCWHTNPlanFrame& Top = PlanStack.Last();
	// 严格要求 PlanID 匹配（空 PlanID 不得作为通配符劫持当前 HTN 计划）
	if (LinkedPlanID.IsNone() || Top.PlanID != LinkedPlanID)
	{
		return;
	}
	if (Top.bSuspended)
	{
		return;
	}

	if (Status == ECWPackageCompletionStatus::Failed)
	{
		++InvalidatedReplanCount;
		PlanStack.Pop();
		EvaluateAndPlan(true);
		return;
	}
	if (Status == ECWPackageCompletionStatus::Aborted)
	{
		SuspendForInterrupt(FString::Printf(TEXT("Aborted:%s"), *PackageName.ToString()));
		return;
	}

	++Top.CurrentStepIndex;
	if (Top.CurrentStepIndex < Top.SubTasks.Num())
	{
		DispatchCurrentStepLeaf(Top);
		return;
	}

	const FCWHTNPlanFrame CompletedFrame = Top;
	PlanStack.Pop();
	++CompletedPlanCount;
	const bool bHasSuspendedBelow = (PlanStack.Num() > 0 && PlanStack.Last().bSuspended);
	EmitCompoundTaskOutcome(CompletedFrame);

	if (bHasSuspendedBelow && PlanStack.Num() > 0 && PlanStack.Last().bSuspended)
	{
		TryResumeOrReplanAfterInterrupt();
	}
}

bool UCWNPCPlannerComponent::CompleteActiveLeafStepForTest(ECWPackageCompletionStatus Status)
{
	if (PlanStack.Num() == 0)
	{
		return false;
	}
	const FCWHTNPlanFrame& Top = PlanStack.Last();
	if (Top.bSuspended || !Top.SubTasks.IsValidIndex(Top.CurrentStepIndex))
	{
		return false;
	}
	const FName StepPkgName = !LastDispatchedLeafPackageName.IsNone()
		? LastDispatchedLeafPackageName
		: FName(*FString::Printf(TEXT("HTN_%s_%s"), *Top.PlanID.ToString(), *Top.SubTasks[Top.CurrentStepIndex].ToString()));

	if (ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner()))
	{
		if (ACWAIController* AI = NPC->GetCWAIController())
		{
			AI->NotifyPackageFinished(StepPkgName, Status);
			return true;
		}
	}
	HandlePackageFinished(StepPkgName, Top.PlanID, Status);
	return true;
}

void UCWNPCPlannerComponent::EmitCompoundTaskOutcome(const FCWHTNPlanFrame& CompletedFrame)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner());
	if (!GM || !GM->WorldSimulation || !NPC)
	{
		return;
	}

	UCWWorldSimulation* Sim = GM->WorldSimulation;
	const UCWContentRegistrySubsystem* Registry = World ? World->GetSubsystem<UCWContentRegistrySubsystem>() : nullptr;
	const FName FactionID = ResolveNPCFactionID(NPC, Registry);

	// Phase 1 数据驱动回写优先：若方法配置了 OnCompleteEffects，统一交由 UCWWorldActionService 提交单写者
	if (CompletedFrame.OnCompleteEffects.Num() > 0)
	{
		FString FailReason;
		UCWWorldActionService::ExecuteInteractionEffects(
			World,
			CompletedFrame.OnCompleteEffects,
			NPC,
			CompletedFrame.TargetEntityID,
			CompletedFrame.TargetZoneID,
			FactionID,
			0,
			FailReason);
		return;
	}

	// 历史兼容回退（未配置 OnCompleteEffects 的旧方法表项）
	switch (CompletedFrame.CompoundTask)
	{
	case ECWHTNCompoundTask::SeizeCaravan:
	{
		if (!CompletedFrame.TargetZoneID.IsNone() && !FactionID.IsNone())
		{
			Sim->SetZoneControl(CompletedFrame.TargetZoneID, FactionID);
		}
		if (!CompletedFrame.TargetEntityID.IsNone())
		{
			Sim->SetEntityStateFlag(CompletedFrame.TargetEntityID, FName(TEXT("Arrested")), TEXT("true"));
		}
		break;
	}
	case ECWHTNCompoundTask::GuardZone:
	{
		if (!CompletedFrame.TargetZoneID.IsNone())
		{
			Sim->SetZoneFlag(CompletedFrame.TargetZoneID, FName(TEXT("GateAccess")), TEXT("Locked"));
			Sim->SetZoneAlertState(CompletedFrame.TargetZoneID, FName(TEXT("Zone.Guarded")));
		}
		break;
	}
	case ECWHTNCompoundTask::ArrestOrConfront:
	{
		if (!CompletedFrame.TargetEntityID.IsNone())
		{
			Sim->SetEntityStateFlag(CompletedFrame.TargetEntityID, FName(TEXT("Confronted")), TEXT("true"));
		}
		break;
	}
	case ECWHTNCompoundTask::TradeRun:
	{
		FCWSemanticEntry TradeFact;
		TradeFact.EntryID = FName(*FString::Printf(TEXT("Fact.HTN.TradeCompleted.%s"), *NPC->NPCID.ToString()));
		TradeFact.PayloadType = ECWPayloadType::WorldFact;
		TradeFact.DisplayName = FText::FromString(TEXT("Autonomous HTN Trade Run Completed"));
		Sim->AddGlobalFact(TradeFact);
		break;
	}
	default:
	{
		FCWSemanticEntry RoutineFact;
		RoutineFact.EntryID = FName(*FString::Printf(TEXT("Fact.HTN.Completed.%s"), *CompletedFrame.CompoundTaskID.ToString()));
		RoutineFact.PayloadType = ECWPayloadType::WorldFact;
		RoutineFact.DisplayName = FText::FromString(TEXT("HTN Task Completed"));
		Sim->AddGlobalFact(RoutineFact);
		break;
	}
	}
}

void UCWNPCPlannerComponent::NotifyQuestStakeSignal(FName QuestID, int32 StakeBoost)
{
	if (!QuestID.IsNone())
	{
		QuestStakeBoosts.Add(QuestID, FMath::Clamp(StakeBoost, -100, 100));
	}
	EvaluateAndPlan(false);
}

void UCWNPCPlannerComponent::ApplyStrategyMotiveBoosts(const TMap<FName, int32>& Boosts, bool bTriggerReplan)
{
	for (const TPair<FName, int32>& Pair : Boosts)
	{
		if (!Pair.Key.IsNone())
		{
			StrategyTaskBoosts.Add(Pair.Key, FMath::Clamp(Pair.Value, -50, 50));
		}
	}
	if (bTriggerReplan)
	{
		EvaluateAndPlan(false);
	}
}
