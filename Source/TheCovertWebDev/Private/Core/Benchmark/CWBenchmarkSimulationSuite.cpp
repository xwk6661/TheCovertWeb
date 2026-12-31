// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkSimulationSuite.h"
// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "UI/CWInventoryWidget.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Combat/CWTargetingComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWTagMatcher.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWTextAssembler.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"
#include "Core/CWSaveManager.h"
#include "Core/CWHUD.h"
#include "Inventory/CWItemActor.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerStart.h"
#include "EngineUtils.h"
#include "TheCovertWebDevModule.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"

#if !UE_BUILD_SHIPPING


bool UCWBenchmarkSimulationSuite::RunSimulationAuthority(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UCWWorldState* WorldState = Runner->GetWorldState();
	UCWWorldSimulation* WorldSimulation = Runner->GetWorldSimulation();
	UCWTagMatcher* TagMatcher = Runner->GetTagMatcher();
	UCWSaveManager* SaveManager = Runner->GetSaveManager();
	(void)Owner; (void)WorldState; (void)WorldSimulation; (void)TagMatcher; (void)SaveManager;

	UE_LOG(LogCWDev, Display, TEXT(">>> [Suite 1] Simulation Authority & ActionValidator"));

	WorldSimulation->ResetWorldState();

	FName ContainerA(TEXT("Chest_A"));
	FName ContainerB(TEXT("Chest_B"));
	FName GoldItem(TEXT("Item_Gold_Coin"));

	FCWItemStack InitialStack;
	InitialStack.ItemID = GoldItem;
	InitialStack.Count = 10;
	InitialStack.bIsStolen = false;
	InitialStack.OriginalOwnerID = ContainerA;
	WorldSimulation->AddItemStack(ContainerA, InitialStack);

	// Test 1.1: Legitimate Move
	bool bMoveSuccess = WorldSimulation->MoveItem(ContainerA, ContainerB, GoldItem, 4);
	if (!bMoveSuccess || WorldState->GetItemCount(ContainerA, GoldItem) != 6 || WorldState->GetItemCount(ContainerB, GoldItem) != 4)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 1 Fail: Legitimate MoveItem failed!"));
		return false;
	}

	// Test 1.2: Insufficient balance rejected
	bool bOverdraw = WorldSimulation->MoveItem(ContainerA, ContainerB, GoldItem, 100);
	if (bOverdraw)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 1 Fail: Overdraw MoveItem succeeded unexpectedly!"));
		return false;
	}

	// Test 1.3: Theft Detection with Witness
	FName Thief(TEXT("PlayerThief"));
	bool bTheftMove = WorldSimulation->MoveItem(ContainerA, Thief, GoldItem, 2, true, Thief);
	if (!bTheftMove || WorldState->GetBounty(Thief) != 50)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 1 Fail: Witnessed theft did not accrue bounty!"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("✔ Suite 1 PASSED: Single-Writer authority, theft witness & atomic events consistent."));
	return true;
}



bool UCWBenchmarkSimulationSuite::RunSpecialStatsAndMath(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UCWWorldState* WorldState = Runner->GetWorldState();
	UCWWorldSimulation* WorldSimulation = Runner->GetWorldSimulation();
	UCWTagMatcher* TagMatcher = Runner->GetTagMatcher();
	UCWSaveManager* SaveManager = Runner->GetSaveManager();
	(void)Owner; (void)WorldState; (void)WorldSimulation; (void)TagMatcher; (void)SaveManager;

	UE_LOG(LogCWDev, Display, TEXT(">>> [Suite 2] SPECIAL Stats & Math Model"));

	UCWSpecialStatsComponent* Comp = NewObject<UCWSpecialStatsComponent>(Runner);
	Comp->Charisma = 7;
	Comp->Intelligence = 6;
	Comp->Luck = 5;

	// Speech Base = 10 + (7*3) + (6*1) = 37
	int32 Speech = Comp->GetDerivedSkill(TEXT("Speech"));
	if (Speech != 37)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 2 Fail: Speech expected 37, got %d"), Speech);
		return false;
	}

	// Level up points & modifiers
	Comp->SkillLevelUpPoints.Add(TEXT("Speech"), 10);
	Comp->SkillModifiers.Add(TEXT("Speech"), 5);
	int32 ModSpeech = Comp->GetDerivedSkill(TEXT("Speech"));
	if (ModSpeech != 52)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 2 Fail: Modified Speech expected 52, got %d"), ModSpeech);
		return false;
	}

	// [P2-5] 影子结构 AnchorLedger 已退役：改经 UCWNPCMemoryComponent 权威三层记忆路径写入同等语义记忆
	UCWNPCMemoryComponent* MemComp = NewObject<UCWNPCMemoryComponent>(Runner);

	FCWMemoryEntry HighSev1;
	HighSev1.SubjectID = TEXT("TargetA");
	HighSev1.Severity = 80;
	MemComp->IngestLegacyMemoryEntry(HighSev1);

	FCWMemoryEntry HighSev2;
	HighSev2.SubjectID = TEXT("TargetB");
	HighSev2.Severity = 90;
	MemComp->IngestLegacyMemoryEntry(HighSev2);

	FCWMemoryEntry HighSev3;
	HighSev3.SubjectID = TEXT("TargetC");
	HighSev3.Severity = 95;
	MemComp->IngestLegacyMemoryEntry(HighSev3);

	// 权威账本：三条高严重度事件全部入情景记忆，且最高威慑严重度可被逐主体检索
	if (MemComp->GetEpisodicMemoryCount() != 3 ||
		MemComp->GetMaxDeterrenceSeverity(FName(TEXT("TargetC"))) != 95 ||
		MemComp->GetMaxDeterrenceSeverity(FName(TEXT("TargetA"))) != 80)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 2 Fail: authoritative memory ingest failed (episodic=%d, sevC=%d, sevA=%d)"),
			MemComp->GetEpisodicMemoryCount(),
			MemComp->GetMaxDeterrenceSeverity(FName(TEXT("TargetC"))),
			MemComp->GetMaxDeterrenceSeverity(FName(TEXT("TargetA"))));
		return false;
	}

	// Negotiation Check - Leverage Floor Protection Guard
	UCWSpecialStatsComponent* FreshComp = NewObject<UCWSpecialStatsComponent>(Runner);
	float P_Succ = 0.0f;
	int32 DeltaNorm = 0;
	bool bFloorTriggered = false;
	FreshComp->EvaluateNegotiationCheck(100, 0, 25, 0, 12345, TEXT("Node_Test"), P_Succ, DeltaNorm, bFloorTriggered);
	if (!bFloorTriggered)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 2 Fail: Leverage floor protection guard was not triggered on delta < -20!"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("✔ Suite 2 PASSED: SPECIAL derivation, AnchorLedger & floor protection verified."));
	return true;
}



bool UCWBenchmarkSimulationSuite::RunTagMatcherAndEquivalence(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UCWWorldState* WorldState = Runner->GetWorldState();
	UCWWorldSimulation* WorldSimulation = Runner->GetWorldSimulation();
	UCWTagMatcher* TagMatcher = Runner->GetTagMatcher();
	UCWSaveManager* SaveManager = Runner->GetSaveManager();
	(void)Owner; (void)WorldState; (void)WorldSimulation; (void)TagMatcher; (void)SaveManager;

	UE_LOG(LogCWDev, Display, TEXT(">>> [Suite 3] TagMatcher & Equivalence Closure"));

	FCWSemanticEntry Eyepatch;
	Eyepatch.EntryID = TEXT("Item_Bloodstained_Eyepatch");
	Eyepatch.AtomicTuple.CategoryTag = FGameplayTag::RequestGameplayTag(TEXT("Cat.Gear.Personal_Unique"));
	Eyepatch.AtomicTuple.StateOrAuthTag = FGameplayTag::RequestGameplayTag(TEXT("Mod.State_Bloodstained"));

	// Equivalence: Personal Gear + Bloodstained == Act.Combat.Eliminated
	bool bMatchesEliminated = TagMatcher->MatchesRequirement(Eyepatch, FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.Eliminated")));
	if (!bMatchesEliminated)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 3 Fail: Bloodstained gear did not match Eliminated requirement via equivalence!"));
		return false;
	}

	// Negative Overlap check
	FCWSemanticEntry Herb;
	Herb.EntryID = TEXT("Item_Healing_Herb");
	Herb.AtomicTuple.CategoryTag = FGameplayTag::RequestGameplayTag(TEXT("Consumable.Alcohol")); // non overlapping with Crime

	FGameplayTagContainer CrimeTags;
	CrimeTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Embezzle")));
	if (TagMatcher->HasOverlap(Herb, CrimeTags))
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 3 Fail: Herb falsely overlapped with Embezzle!"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("✔ Suite 3 PASSED: Equivalence closure & overlap detection passed."));
	return true;
}



bool UCWBenchmarkSimulationSuite::RunDeclarativeQuestJump(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	UWorld* World = Runner->GetWorld();
	UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	if (!QuestWeb)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 4 Fail: UCWQuestWebSubsystem is null!"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT(">>> [Suite 4] QuestWeb JumpablePolicy & OR-of-ANDs Skip Evaluation"));

	UCWWorldState* TestWS = NewObject<UCWWorldState>(Runner);
	UCWWorldSimulation* TestSim = NewObject<UCWWorldSimulation>(Runner);
	TestSim->Initialize(TestWS);

	FCWQuestRuntimeState QState;
	QState.QuestID = FName(TEXT("Q_BenchJump"));
	QState.Lifecycle = ECWQuestLifecycle::Active;

	FCWQuestObjectiveRecord ObjFetch;
	ObjFetch.ObjectiveID = FName(TEXT("Obj_FetchWood"));
	ObjFetch.State = ECWQuestObjectiveState::Active;
	ObjFetch.JumpablePolicy = ECWJumpablePolicy::Full;

	FCWQuestObjectiveRecord ObjAudience;
	ObjAudience.ObjectiveID = FName(TEXT("Obj_Audience"));
	ObjAudience.State = ECWQuestObjectiveState::Active;
	ObjAudience.JumpablePolicy = ECWJumpablePolicy::Partial;

	FCWQuestObjectiveRecord ObjForbidden;
	ObjForbidden.ObjectiveID = FName(TEXT("Obj_ForbiddenBoss"));
	ObjForbidden.State = ECWQuestObjectiveState::Active;
	ObjForbidden.JumpablePolicy = ECWJumpablePolicy::Forbidden;

	QState.Objectives = { ObjFetch, ObjAudience, ObjForbidden };
	TestSim->UpsertQuestRuntimeState(QState);
	QuestWeb->RebuildIndexFromWorldState(TestWS, nullptr, TestSim);

	if (QuestWeb->TryForceSkipObjective(QState.QuestID, ObjForbidden.ObjectiveID, TEXT("AttemptSkipForbidden"), TestSim))
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 4 Fail: Forbidden objective was allowed to skip!"));
		return false;
	}

	if (!QuestWeb->TryForceSkipObjective(QState.QuestID, ObjFetch.ObjectiveID, TEXT("FullSkip"), TestSim))
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 4 Fail: Full objective failed to skip!"));
		return false;
	}

	if (!QuestWeb->TryForceSkipObjective(QState.QuestID, ObjAudience.ObjectiveID, TEXT("PartialCatchupReason"), TestSim))
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 4 Fail: Partial objective failed to skip!"));
		return false;
	}

	const FCWQuestRuntimeState* SavedQ = TestWS->FindQuestState(QState.QuestID);
	if (!SavedQ || SavedQ->Objectives.Num() != 3 ||
		SavedQ->Objectives[0].State != ECWQuestObjectiveState::SkippedResolved ||
		SavedQ->Objectives[1].State != ECWQuestObjectiveState::SkippedResolved ||
		SavedQ->Objectives[2].State != ECWQuestObjectiveState::Active)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 4 Fail: Skipped states mismatch (Obj0=%d Obj1=%d Obj2=%d)!"),
			SavedQ && SavedQ->Objectives.Num() > 0 ? static_cast<int32>(SavedQ->Objectives[0].State) : -1,
			SavedQ && SavedQ->Objectives.Num() > 1 ? static_cast<int32>(SavedQ->Objectives[1].State) : -1,
			SavedQ && SavedQ->Objectives.Num() > 2 ? static_cast<int32>(SavedQ->Objectives[2].State) : -1);
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("✔ Suite 4 PASSED: QuestWeb JumpablePolicy (Forbidden guard & Partial catchup) verified."));
	return true;
}



#endif // !UE_BUILD_SHIPPING
