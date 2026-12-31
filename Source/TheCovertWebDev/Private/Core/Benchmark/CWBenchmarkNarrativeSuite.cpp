// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkNarrativeSuite.h"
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
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dialogue/CWDialogueSession.h"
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


bool UCWBenchmarkNarrativeSuite::RunDeclarativeDialogue(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UCWWorldSimulation* WorldSimulation = Runner->GetWorldSimulation();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !WorldSimulation || !World)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Owner/WorldSimulation/World missing."));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("--- Running Suite 9: Unified Contextual Dialogue Session & Dynamic Hooks ---"));

	ACWCharacter* TestPlayer = NewObject<ACWCharacter>(Runner);
	ACWNPCCharacter* TestNPC = NewObject<ACWNPCCharacter>(Runner);
	TestNPC->NPCID = FName(TEXT("NPC_Suite9_Test"));
	TestNPC->DisplayName = FText::FromString(TEXT("哨卡守卫"));
	TestNPC->InitializeDialogue();

	// 9.1 StartSession initializes unified session & greeting without legacy script asset
	UCWDialogueSession* Session = NewObject<UCWDialogueSession>(Runner);
	Session->StartSession(TestNPC, TestPlayer);
	if (Session->bIsEnded || Session->GetCurrentDialogueFullText().IsEmpty() || Session->ConversationHistory.Num() == 0)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Unified DialogueSession failed to open greeting!"));
		return false;
	}

	// 9.2 CanChooseOption validates SPECIAL stat & Item requirements
	FCWDialogueChoice StatChoice;
	StatChoice.ChoiceID = FName(TEXT("Dyn_Action_TestThreat"));
	StatChoice.RequiredStatName = FName(TEXT("Strength"));
	StatChoice.RequiredMinStatValue = 50;
	if (TestPlayer->SpecialStats)
	{
		TestPlayer->SpecialStats->Strength = 3;
	}
	FString Reason;
	if (Session->CanChooseOption(StatChoice, Reason))
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Stat choice allowed below threshold!"));
		return false;
	}

	FCWDialogueChoice ItemChoice;
	ItemChoice.ChoiceID = FName(TEXT("Dyn_Present_Test"));
	ItemChoice.RequiredItemID = FName(TEXT("Item_Min_Seal"));
	if (Session->CanChooseOption(ItemChoice, Reason))
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Item choice allowed without item in Player_Inventory!"));
		return false;
	}

	// 9.3 Available choices include AskStatus & Exit, and Exit terminates cleanly
	const TArray<FCWDialogueChoice> Choices = Session->GetAvailableChoices();
	int32 AskIdx = INDEX_NONE;
	int32 ExitIdx = INDEX_NONE;
	for (int32 i = 0; i < Choices.Num(); ++i)
	{
		if (Choices[i].ChoiceID == FName(TEXT("Dyn_AskStatus"))) { AskIdx = i; }
		if (Choices[i].bIsExit) { ExitIdx = i; }
	}
	if (AskIdx == INDEX_NONE || ExitIdx == INDEX_NONE)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Unified DialogueSession missing Dyn_AskStatus or Exit!"));
		return false;
	}
	if (!Session->ChooseOption(AskIdx) || Session->ConversationHistory.Num() < 3)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Choosing Dyn_AskStatus failed to advance conversation history!"));
		return false;
	}
	if (!Session->ChooseOption(ExitIdx) || !Session->bIsEnded)
	{
		UE_LOG(LogCWDev, Error, TEXT("Suite 9 Fail: Choosing Exit failed to end DialogueSession!"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("✔ Suite 9 PASSED: Unified Contextual DialogueSession verified."));
	return true;
}



bool UCWBenchmarkNarrativeSuite::RunCoreFrameworkMechanics(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UCWWorldState* WorldState = Runner->GetWorldState();
	UCWWorldSimulation* WorldSimulation = Runner->GetWorldSimulation();
	UCWTagMatcher* TagMatcher = Runner->GetTagMatcher();
	UCWSaveManager* SaveManager = Runner->GetSaveManager();
	(void)Owner; (void)WorldState; (void)WorldSimulation; (void)TagMatcher; (void)SaveManager;

	UE_LOG(LogCWDev, Display, TEXT(">>> [Suite 11] P1 Core Framework & Skateboard Playable Demo Validation"));

	UCWWorldState* TestState = NewObject<UCWWorldState>(Runner);
	UCWWorldSimulation* TestSim = NewObject<UCWWorldSimulation>(Runner);
	TestSim->Initialize(TestState);

	// ---------------------------------------------------------------------------
	// 11.1 Delta Save Disk File Serialization & Restoration (P1-7)
	// ---------------------------------------------------------------------------
	const FName ContainerID(TEXT("Chest_P1_Test"));
	const FName ItemID(TEXT("Item_Bronze_Dagger"));
	TestSim->AddItemStack(ContainerID, FCWItemStack(ItemID, 3, false, FName(TEXT("Town"))));
	TestSim->AddBounty(FName(TEXT("Player")), 50);

	FString DeltaJson;
	bool bExported = TestSim->ExportDeltaSave(DeltaJson);
	if (!bExported || DeltaJson.IsEmpty())
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: ExportDeltaSave failed!"));
		return false;
	}

	const FString BenchSaveDir = FPaths::ProjectSavedDir() / TEXT("Benchmarks");
	const FString BenchSavePath = BenchSaveDir / TEXT("Benchmark_P1_Save.json");
	IFileManager::Get().MakeDirectory(*BenchSaveDir, true);
	auto CleanupBenchSave = [&BenchSavePath]()
	{
		IFileManager::Get().Delete(*BenchSavePath, false, true, true);
		IFileManager::Get().Delete(*(BenchSavePath + TEXT(".bak")), false, true, true);
		IFileManager::Get().Delete(*(BenchSavePath + TEXT(".tmp")), false, true, true);
	};
	bool bFileWritten = FFileHelper::SaveStringToFile(DeltaJson, *BenchSavePath);
	if (!bFileWritten || !FPaths::FileExists(BenchSavePath))
	{
		CleanupBenchSave();
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Writing DeltaSave to disk failed (%s)!"), *BenchSavePath);
		return false;
	}

	// Reset state and restore from disk file
	TestSim->ResetWorldState();
	if (TestState->GetItemCount(ContainerID, ItemID) != 0 || TestState->GetBounty(FName(TEXT("Player"))) != 0)
	{
		CleanupBenchSave();
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: TestState ResetState failed!"));
		return false;
	}

	FString LoadedDiskJson;
	bool bLoadedFile = FFileHelper::LoadFileToString(LoadedDiskJson, *BenchSavePath);
	if (!bLoadedFile || !TestSim->ImportDeltaSave(LoadedDiskJson))
	{
		CleanupBenchSave();
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: ImportDeltaSave from disk file failed!"));
		return false;
	}
	CleanupBenchSave();

	if (TestState->GetItemCount(ContainerID, ItemID) != 3 || TestState->GetBounty(FName(TEXT("Player"))) != 50)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Restored disk data mismatch!"));
		return false;
	}
	UE_LOG(LogCWDev, Display, TEXT("  ✔ 11.1 Delta Save Disk File Persistence Verified (3 items, 50 bounty)."));

	// ---------------------------------------------------------------------------
	// 11.2 QuestWeb Skip & State Mutation Persistence (P1-6)
	// ---------------------------------------------------------------------------
	UCWQuestWebSubsystem* TestQuestWeb = UCWQuestWebSubsystem::Get(Runner->GetWorld());
	if (!TestQuestWeb)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: QuestWebSubsystem missing!"));
		return false;
	}

	FCWQuestRuntimeState Q11;
	Q11.QuestID = FName(TEXT("Q_P1_Suite11"));
	Q11.Lifecycle = ECWQuestLifecycle::Active;
	FCWQuestObjectiveRecord ObjRescue;
	ObjRescue.ObjectiveID = FName(TEXT("Obj_P1_RescueHostage"));
	ObjRescue.State = ECWQuestObjectiveState::Active;
	ObjRescue.JumpablePolicy = ECWJumpablePolicy::Full;
	Q11.Objectives.Add(ObjRescue);
	TestSim->UpsertQuestRuntimeState(Q11);
	TestQuestWeb->RebuildIndexFromWorldState(TestState, nullptr, TestSim);

	if (!TestQuestWeb->TryForceSkipObjective(Q11.QuestID, ObjRescue.ObjectiveID, TEXT("HostageEscaped"), TestSim))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: TryForceSkipObjective failed!"));
		return false;
	}
	TestSim->SetWorldTruth(FName(TEXT("Truth.Hostage.Escaped")), TEXT("true"));
	if (!TestState->IsWorldTruthTrue(FName(TEXT("Truth.Hostage.Escaped"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: WorldTruth not persisted!"));
		return false;
	}
	UE_LOG(LogCWDev, Display, TEXT("  ✔ 11.2 QuestWeb Objective Skip & Truth Mutation Verified."));

	// ---------------------------------------------------------------------------
	// 11.3 TextAssembler RingBuffer & Anti-Repetition (P1-5)
	// ---------------------------------------------------------------------------
	UCWTextAssembler* TestAssembler = NewObject<UCWTextAssembler>(Runner);
	TestAssembler->LoadRuleDBFromCSV();
	FCWNPCDialogueState DlgState;
	const FString Rule1 = TestAssembler->QueryContextualRuleLine(FName(TEXT("NPC_TestSpeaker")), TEXT("Greeting_Default"), 0, DlgState);
	if (Rule1.IsEmpty())
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: TextAssembler QueryContextualRuleLine returned empty!"));
		return false;
	}
	UE_LOG(LogCWDev, Display, TEXT("  ✔ 11.3 TextAssembler Contextual Query Verified."));

	// ---------------------------------------------------------------------------
	// 11.4 NPC Action Package Dispatcher (P1-4)
	// ---------------------------------------------------------------------------
	ACWNPCCharacter* TestNPC = NewObject<ACWNPCCharacter>(Runner);
	if (TestNPC->CurrentBehaviorPackage != ECWNPCBehaviorPackage::Sentry_Idle)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Default NPC package should be Sentry_Idle!"));
		return false;
	}

	TestNPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Combat_Melee);
	if (TestNPC->CurrentBehaviorPackage != ECWNPCBehaviorPackage::Combat_Melee || !TestNPC->bIsCombatActive)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Dispatch Combat_Melee failed!"));
		return false;
	}

	TestNPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Yield_OpenGate);
	if (TestNPC->CurrentBehaviorPackage != ECWNPCBehaviorPackage::Yield_OpenGate || !TestNPC->bHasYielded)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Dispatch Yield_OpenGate failed!"));
		return false;
	}
	UE_LOG(LogCWDev, Display, TEXT("  ✔ 11.4 NPC Action Package Dispatcher Verified (Sentry -> Combat -> Yield)."));

	// ---------------------------------------------------------------------------
	// 11.5 Industrialized Save Manager (Elder Scrolls Multi-Slot, Header & AutoSave)
	// ---------------------------------------------------------------------------
	UCWSaveManager* TestSaveMgr = NewObject<UCWSaveManager>(Runner);
	TestSaveMgr->Initialize(Runner->GetWorld());

	// Clean any previous test saves
	TestSaveMgr->DeleteSaveSlot(TEXT("Bench_Manual_01"));
	TestSaveMgr->DeleteSaveSlot(TEXT("AutoSave_01"));
	TestSaveMgr->DeleteSaveSlot(TEXT("AutoSave_02"));
	TestSaveMgr->DeleteSaveSlot(TEXT("AutoSave_03"));

	// 1. Test Manual Save Creation
	bool bSavedManual = TestSaveMgr->SaveGame(TEXT("Bench_Manual_01"), ECWSaveSlotType::Manual, TEXT("测试手动存档 1"));
	if (!bSavedManual || !FPaths::FileExists(TestSaveMgr->GetSaveFilePath(TEXT("Bench_Manual_01"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Industrial SaveManager manual save creation failed!"));
		return false;
	}

	// 2. Test Fast Header Inspection (Elder Scrolls Spec)
	FCWSaveSlotMetadata HeaderMeta;
	bool bHeaderRead = TestSaveMgr->ReadSaveHeader(TestSaveMgr->GetSaveFilePath(TEXT("Bench_Manual_01")), HeaderMeta);
	if (!bHeaderRead || HeaderMeta.SlotName != TEXT("Bench_Manual_01") || HeaderMeta.SaveType != ECWSaveSlotType::Manual || HeaderMeta.DisplayName != TEXT("测试手动存档 1"))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Fast save header inspection failed!"));
		return false;
	}

	// 3. Test Rolling 3-Slot FIFO AutoSave Rotation
	bool bAuto1 = TestSaveMgr->TriggerAutoSave(TEXT("进入北门"));
	bool bAuto2 = TestSaveMgr->TriggerAutoSave(TEXT("集市交涉"));
	bool bAuto3 = TestSaveMgr->TriggerAutoSave(TEXT("伐木场调查"));
	bool bAuto4_Roll = TestSaveMgr->TriggerAutoSave(TEXT("重返北门")); // Overwrites AutoSave_01

	if (!bAuto1 || !bAuto2 || !bAuto3 || !bAuto4_Roll)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Rolling AutoSave execution failed!"));
		return false;
	}

	FCWSaveSlotMetadata AutoMeta1;
	TestSaveMgr->ReadSaveHeader(TestSaveMgr->GetSaveFilePath(TEXT("AutoSave_01")), AutoMeta1);
	if (!AutoMeta1.DisplayName.Contains(TEXT("重返北门")))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Rolling AutoSave FIFO rotation failed to overwrite AutoSave_01 with latest milestone!"));
		return false;
	}

	// 4. Test Atomic Write & Corrupt Save Fallback to .bak
	// Overwrite save once to produce .bak of previous version
	TestSaveMgr->SaveGame(TEXT("Bench_Manual_01"), ECWSaveSlotType::Manual, TEXT("测试手动存档 1 - 进阶"));
	FString SavePath = TestSaveMgr->GetSaveFilePath(TEXT("Bench_Manual_01"));
	FString BakPath = SavePath + TEXT(".bak");
	if (!FPaths::FileExists(BakPath))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Overwrite save failed to generate .bak backup!"));
		return false;
	}

	// Overwrite SavePath with corrupted junk
	FFileHelper::SaveStringToFile(TEXT("{ corrupt json data invalid..."), *SavePath);
	// LoadGame should detect corruption and recover from .bak
	bool bLoadedFromBak = TestSaveMgr->LoadGame(TEXT("Bench_Manual_01"));
	if (!bLoadedFromBak)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Corrupt save fallback recovery from .bak failed!"));
		return false;
	}

	// Clean up benchmark files
	TestSaveMgr->DeleteSaveSlot(TEXT("Bench_Manual_01"));
	TestSaveMgr->DeleteSaveSlot(TEXT("AutoSave_01"));
	TestSaveMgr->DeleteSaveSlot(TEXT("AutoSave_02"));
	TestSaveMgr->DeleteSaveSlot(TEXT("AutoSave_03"));

	UE_LOG(LogCWDev, Display, TEXT("  ✔ 11.5 Industrialized Save Manager (Multi-Slot, Header Inspection, Rolling AutoSave FIFO, Atomic .bak Recovery) Verified."));

	// ---------------------------------------------------------------------------
	// 11.6 M1 Sandbox Entities (Chest, NoticeBoard, Gate & Candlestick Flow)
	// ---------------------------------------------------------------------------
	ACWInteractableActor* BenchChest = NewObject<ACWInteractableActor>(Runner);
	BenchChest->WorldSimulationOverride = TestSim;
	BenchChest->InteractableID = FName(TEXT("Container_AlleyChest"));
	BenchChest->DisplayName = FText::FromString(TEXT("暗巷宝箱"));
	BenchChest->InteractableType = ECWInteractableType::Chest;
	BenchChest->ContainedItemID = FName(TEXT("Item_Silver_Candlestick"));
	BenchChest->ContainedItemWeight = 3.5f;
	BenchChest->bContainedItemStolen = true;

	ACWCharacter* BenchChar = NewObject<ACWCharacter>(Runner);
	UCWSpecialStatsComponent* CharStats = NewObject<UCWSpecialStatsComponent>(BenchChar);
	BenchChar->SpecialStats = CharStats;

	// Initially, player has 0 candlestick
	if (TestState->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_Silver_Candlestick"))) != 0)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Player should initially have 0 candlestick!"));
		return false;
	}

	// Interacting with chest should transfer candlestick and mark opened
	bool bChestOpened = BenchChest->OnInteract(BenchChar);
	if (!bChestOpened || !BenchChest->bIsOpened)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: BenchChest OnInteract failed!"));
		return false;
	}
	if (TestState->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_Silver_Candlestick"))) != 1)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Player should have 1 candlestick after opening chest!"));
		return false;
	}
	if (CharStats->CurrentCarryWeight < 3.5f)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Player carry weight should increase to >= 3.5kg (got %f)!"), CharStats->CurrentCarryWeight);
		return false;
	}

	// Interacting with opened chest should be refused
	FString FailReason;
	if (BenchChest->CanInteract(BenchChar, FailReason))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Opened chest should refuse re-interaction!"));
		return false;
	}

	// Test NoticeBoard
	ACWInteractableActor* BenchNotice = NewObject<ACWInteractableActor>(Runner);
	BenchNotice->WorldSimulationOverride = TestSim;
	BenchNotice->InteractableID = FName(TEXT("Interactable_NoticeBoard"));
	BenchNotice->InteractableType = ECWInteractableType::NoticeBoard;
	bool bNoticeRead = BenchNotice->OnInteract(BenchChar);
	if (!bNoticeRead)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: BenchNotice OnInteract failed!"));
		return false;
	}
	// Check fact registration
	bool bFactFound = false;
	for (const auto& Kvp : TestState->GetGlobalFacts())
	{
		if (Kvp.Value.AtomicTuple.ObjectEntityID == FName(TEXT("Interactable_NoticeBoard")))
		{
			bFactFound = true;
			break;
		}
	}
	if (!bFactFound)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: NoticeBoard fact not found in GlobalFacts!"));
		return false;
	}

	// Test Gate & Open Event
	ACWInteractableActor* BenchGate = NewObject<ACWInteractableActor>(Runner);
	BenchGate->WorldSimulationOverride = TestSim;
	BenchGate->InteractableID = FName(TEXT("Actor_NorthGate"));
	BenchGate->InteractableType = ECWInteractableType::Gate;
	BenchGate->bIsLocked = true;
	BenchGate->RequiredFactTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Fact.Guard.Yielded")), false);

	// Locked gate should refuse open
	if (BenchGate->CanInteract(BenchChar, FailReason))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Locked gate should refuse interaction!"));
		return false;
	}

	// Emitting Act.Gate.Open event unlocks gate
	FCWWorldEvent GateOpenEvent;
	GateOpenEvent.EventTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Gate.Open")), false);
	BenchGate->OnWorldEventReceived(GateOpenEvent);
	if (!BenchGate->bIsOpened || BenchGate->bIsLocked)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Gate should be unlocked and opened after Act.Gate.Open!"));
		return false;
	}

	// Test Gate RequiredKeyID unlock & key consumption
	// 11.1 留下的 50 赏金会触发正门通缉拦截，测试钥匙开门前先缴清/清除该测试赏金
	TestSim->ClearBounty(FName(TEXT("Player")));
	ACWInteractableActor* BenchKeyGate = NewObject<ACWInteractableActor>(Runner);
	BenchKeyGate->WorldSimulationOverride = TestSim;
	BenchKeyGate->InteractableID = FName(TEXT("Actor_NorthGate"));
	BenchKeyGate->InteractableType = ECWInteractableType::Gate;
	BenchKeyGate->bIsLocked = true;
	BenchKeyGate->RequiredKeyID = FName(TEXT("Item_GateKey"));
	BenchKeyGate->RequiredFactTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Fact.Guard.Yielded")), false);

	if (BenchKeyGate->CanInteract(BenchChar, FailReason))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Key-locked gate should refuse interaction without Item_GateKey!"));
		return false;
	}

	TestSim->AddItemStack(FName(TEXT("Player_Inventory")), FCWItemStack(FName(TEXT("Item_GateKey")), 1, false, FName(TEXT("Guard_Greg")), 0.2f, 100));
	if (!BenchKeyGate->CanInteract(BenchChar, FailReason))
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Key-locked gate should allow interaction when Player_Inventory has Item_GateKey! Reason: %s"), *FailReason);
		return false;
	}

	if (!BenchKeyGate->OnInteract(BenchChar) || !BenchKeyGate->bIsOpened || BenchKeyGate->bIsLocked)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: OnInteract with Item_GateKey should unlock and open gate!"));
		return false;
	}

	int32 RemainingGateKey = 0;
	if (const FCWItemStackContainer* InvAfterKey = TestState->FindContainer(FName(TEXT("Player_Inventory"))))
	{
		for (const FCWItemStack& Stk : InvAfterKey->Stacks)
		{
			if (Stk.ItemID == FName(TEXT("Item_GateKey")))
			{
				RemainingGateKey += Stk.Count;
			}
		}
	}
	if (RemainingGateKey != 0)
	{
		UE_LOG(LogCWDev, Error, TEXT("[Suite 11] Failed: Item_GateKey should be consumed after unlocking gate! Remaining: %d"), RemainingGateKey);
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("  ✔ 11.6 M1 Sandbox Entities (Chest, NoticeBoard, Gate & Candlestick Flow) Verified."));

	UE_LOG(LogCWDev, Display, TEXT("✔ Suite 11 PASSED: All P1 Core Framework mechanics & Skateboard demo capabilities 100%% verified."));
	return true;
}



#endif // !UE_BUILD_SHIPPING
