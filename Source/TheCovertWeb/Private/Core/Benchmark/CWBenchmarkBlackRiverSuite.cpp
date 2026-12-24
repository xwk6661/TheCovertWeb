// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkBlackRiverSuite.h"
#include "Core/Benchmark/CWBenchmarkSuiteBase.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWSaveManager.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Simulation/CWSpecialStatsComponent.h"

namespace
{
	const FName BRPlayerInv(TEXT("Player_Inventory"));
	const FName BRCoinsItem(TEXT("Item_PlayerCoins"));
}

bool UCWBenchmarkBlackRiverSuite::RunBlackRiverSuite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport)
{
	OutReport.Scenario = TEXT("blackriver_trade");
	if (!Runner)
	{
		OutReport.RecordCase(TEXT("BR-00_Env"), false, 0.0, TEXT("Runner 为空"));
		return false;
	}

	FCWContentPackTestHarness H;
	if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
	{
		OutReport.RecordCase(TEXT("BR-00_Setup"), false, 0.0, TEXT("BlackRiverTrade.json 加载或世界子系统初始化失败"));
		return false;
	}

	OutReport.RunCase(TEXT("BR-01_BootAndEntities"), [&](FString& Detail) -> bool
	{
		static const TCHAR* ExpectedNPCs[] = {
			TEXT("NPC_CaptainVance"), TEXT("NPC_MerchantOrin"), TEXT("NPC_HerbalistSera"),
			TEXT("NPC_SmugglerRolf"), TEXT("NPC_DockBossMaren"), TEXT("NPC_GuardBram"),
			TEXT("NPC_ClerkHale"), TEXT("NPC_CaravanPorter"), TEXT("NPC_CaravanGuard"),
			TEXT("NPC_ApprenticeLina"), TEXT("NPC_DockLookout"), TEXT("NPC_InnkeeperToma")
		};
		int32 MissingNPCs = 0;
		for (const TCHAR* Name : ExpectedNPCs)
		{
			if (!H.FindNPC(FName(Name))) { ++MissingNPCs; }
		}

		static const TCHAR* ExpectedProps[] = {
			TEXT("Chest_SmugglerCrate"), TEXT("Desk_CheckLedger"), TEXT("Prop_CampBrazier"),
			TEXT("Gate_RiverBridge"), TEXT("Board_BlackRiverDecree"), TEXT("Station_MarketCounter"),
			TEXT("Station_HerbalistTable"), TEXT("Desk_TaxOffice"), TEXT("Chest_DockBribeBox"),
			TEXT("Gate_SmugglerPier")
		};
		int32 MissingProps = 0;
		for (const TCHAR* Name : ExpectedProps)
		{
			if (!H.FindProp(FName(Name))) { ++MissingProps; }
		}

		const int32 Coins = H.WS()->GetItemCount(BRPlayerInv, BRCoinsItem);
		const int32 QuestCount = H.QuestWeb() ? H.QuestWeb()->GetAllQuestsSnapshot(H.WS()).Num() : 0;
		const bool bTruthClean = !H.WS()->IsWorldTruthTrue(FName(TEXT("Truth.Herbs.Destroyed")))
			&& !H.WS()->IsWorldTruthTrue(FName(TEXT("Truth.CaravanLedger.Destroyed")))
			&& !H.WS()->IsWorldTruthTrue(FName(TEXT("Truth.GateUnlocked.Gate_RiverBridge")));

		Detail = FString::Printf(TEXT("MissingNPCs=%d MissingProps=%d Coins=%d Quests=%d TruthClean=%d"),
			MissingNPCs, MissingProps, Coins, QuestCount, bTruthClean ? 1 : 0);
		return MissingNPCs == 0 && MissingProps == 0 && Coins == 80 && QuestCount == 4 && bTruthClean;
	});

	OutReport.RunCase(TEXT("BR-02_Q1_LegalEvidencePath"), [&](FString& Detail) -> bool
	{
		ACWNPCCharacter* Vance = H.FindNPC(FName(TEXT("NPC_CaptainVance")));
		UCWQuestWebSubsystem* QW = H.QuestWeb();
		if (!Vance || !QW || !H.Reg())
		{
			Detail = TEXT("缺少 Vance / QuestWeb / Registry");
			return false;
		}

		const bool bExposedBefore = QW->CollectActiveHooksForTarget(Vance->NPCID, H.WS(), H.Reg())
			.ContainsByPredicate([](const FCWDynamicInteractionHook& Hook)
			{
				return Hook.HookID == FName(TEXT("Hook_Vance_AccuseOrin"));
			});
		if (bExposedBefore)
		{
			Detail = TEXT("未持有账本时提前曝光 Hook_Vance_AccuseOrin");
			return false;
		}

		H.GivePlayerItem(FName(TEXT("Item_CaravanLedger")), 1);
		if (H.PlayerChar && H.PlayerChar->SpecialStats)
		{
			H.PlayerChar->SpecialStats->Charisma = 8;
			H.PlayerChar->SpecialStats->SkillLevelUpPoints.FindOrAdd(FName(TEXT("Speech"))) = 20;
		}

		// 币种（行省银币）绝不可被误判为交付给黑尔/玛伦的任务道具
		const CWDialogueHelper::FCWItemHandoffInfo TomaCoinHandoff = CWDialogueHelper::ResolveActiveItemHandoff(
			H.WS(), H.Reg(), FName(TEXT("NPC_InnkeeperToma")), FName(TEXT("Faction.Caravan")), BRCoinsItem);
		const CWDialogueHelper::FCWItemHandoffInfo VanceLedgerHandoff = CWDialogueHelper::ResolveActiveItemHandoff(
			H.WS(), H.Reg(), Vance->NPCID, FName(TEXT("Faction.Lordship")), FName(TEXT("Item_CaravanLedger")));
		const bool bHandoffOk = (TomaCoinHandoff.Role == CWDialogueHelper::ECWItemHandoffRole::None)
			&& (VanceLedgerHandoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient);

		FString OutLine;
		const bool bChose = H.RunDialogueChoice(Vance, FName(TEXT("Hook_Hook_Vance_AccuseOrin")), OutLine);
		const bool bLedgerConsumed = !H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_CaravanLedger")));
		const FCWQuestRuntimeState* Q1 = H.WS()->FindQuestState(FName(TEXT("Q1_TradeDispute")));
		const bool bResolved = Q1 && Q1->Lifecycle == ECWQuestLifecycle::Resolved
			&& FCWContentPackTestHarness::IsHookConsumed(Q1, FName(TEXT("Hook_Vance_AccuseOrin")));
		const FCWBeliefSlice* VanceSlice = H.WS()->FindNPCBeliefSlice(Vance->NPCID);
		const FCWBeliefEntry* VanceSusp = VanceSlice ? VanceSlice->Entries.Find(FName(TEXT("Belief.Vance.SuspiciousOfCaravan"))) : nullptr;
		const bool bBeliefCleared = VanceSusp && VanceSusp->Value.Equals(TEXT("false"), ESearchCase::IgnoreCase);

		// 同一对话会话内立即探询近况，不应再返回初始封锁台词
		FString SameSessionStatus;
		const TArray<FCWDialogueChoice> PostChoices = Vance->DialogueSession->GetAvailableChoices();
		for (int32 i = 0; i < PostChoices.Num(); ++i)
		{
			if (PostChoices[i].ChoiceID == FName(TEXT("Dyn_AskStatus")))
			{
				Vance->DialogueSession->ChooseOption(i);
				SameSessionStatus = Vance->DialogueSession->GetCurrentDialogueFullText();
				break;
			}
		}
		const bool bStatusUpdated = !SameSessionStatus.IsEmpty() && !SameSessionStatus.Contains(TEXT("依旧封锁"));

		Detail = FString::Printf(TEXT("Handoff=%d Chose=%d Consumed=%d Q1Resolved=%d BeliefCleared=%d StatusUpdated=%d"),
			bHandoffOk ? 1 : 0, bChose ? 1 : 0, bLedgerConsumed ? 1 : 0, bResolved ? 1 : 0, bBeliefCleared ? 1 : 0, bStatusUpdated ? 1 : 0);
		return bHandoffOk && bChose && bLedgerConsumed && bResolved && bBeliefCleared && bStatusUpdated;
	});

	OutReport.RunCase(TEXT("BR-03_TradeAndBribeRules"), [&](FString& Detail) -> bool
	{
		ACWNPCCharacter* Toma = H.FindNPC(FName(TEXT("NPC_InnkeeperToma")));
		ACWNPCCharacter* Hale = H.FindNPC(FName(TEXT("NPC_ClerkHale")));
		ACWNPCCharacter* Maren = H.FindNPC(FName(TEXT("NPC_DockBossMaren")));
		if (!Toma || !Hale || !Maren)
		{
			Detail = TEXT("缺少 Toma / Hale / Maren");
			return false;
		}

		H.GivePlayerItem(BRCoinsItem, 100);
		const int32 CoinsBefore = H.WS()->GetItemCount(BRPlayerInv, BRCoinsItem);

		H.TriggerWorldAction(FName(TEXT("Act.BlackRiver.BuyLockpick")), Toma);
		H.TriggerWorldAction(FName(TEXT("Hook_Hale_BribeCharter")), Hale);
		H.TriggerWorldAction(FName(TEXT("Hook_Maren_BuyPassage")), Maren);

		const bool bHasLockpick = H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_LockpickSet")));
		const bool bHasCharter = H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_TradeCharter")));
		const bool bHasToken = H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_SmuggleToken")));
		const int32 Spent = CoinsBefore - H.WS()->GetItemCount(BRPlayerInv, BRCoinsItem);

		Detail = FString::Printf(TEXT("Lockpick=%d Charter=%d Token=%d Spent=%d"),
			bHasLockpick ? 1 : 0, bHasCharter ? 1 : 0, bHasToken ? 1 : 0, Spent);
		return bHasLockpick && bHasCharter && bHasToken && Spent == 120;
	});

	OutReport.RunCase(TEXT("BR-04_Q2_HerbDestructionTruth"), [&](FString& Detail) -> bool
	{
		H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);

		// 验证全部关键物品交付归属（接收方自认、非接收方引导至正确收件人、不出现错误兜底）
		ACWNPCCharacter* Sera = H.FindNPC(FName(TEXT("NPC_HerbalistSera")));
		ACWNPCCharacter* Lina = H.FindNPC(FName(TEXT("NPC_ApprenticeLina")));
		bool bDialogueHandoffOk = false;
		if (Sera && Lina && H.PlayerChar)
		{
			if (!Sera->DialogueSession) { Sera->InitializeDialogue(); }
			if (!Lina->DialogueSession) { Lina->InitializeDialogue(); }
			Sera->DialogueSession->StartSession(Sera, H.PlayerChar);
			const FString SeraLine = Sera->DialogueSession->GetCurrentDialogueFullText();
			Sera->DialogueSession->EndSession();

			Lina->DialogueSession->StartSession(Lina, H.PlayerChar);
			const FString LinaLine = Lina->DialogueSession->GetCurrentDialogueFullText();
			Lina->DialogueSession->EndSession();

			const CWDialogueHelper::FCWItemHandoffInfo AltHerb = CWDialogueHelper::ResolveActiveItemHandoff(
				H.WS(), H.Reg(), FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Faction.Herbalist")), FName(TEXT("Item_BlackMarketHerbs")));
			const CWDialogueHelper::FCWItemHandoffInfo BribeNote = CWDialogueHelper::ResolveActiveItemHandoff(
				H.WS(), H.Reg(), FName(TEXT("NPC_CaptainVance")), FName(TEXT("Faction.Lordship")), FName(TEXT("Item_DockBribeNote")));
			const CWDialogueHelper::FCWItemHandoffInfo TaxSeal = CWDialogueHelper::ResolveActiveItemHandoff(
				H.WS(), H.Reg(), FName(TEXT("NPC_CaptainVance")), FName(TEXT("Faction.Lordship")), FName(TEXT("Item_TaxSealCopy")));

			bDialogueHandoffOk = SeraLine.Contains(TEXT("交给我"))
				&& !SeraLine.Contains(TEXT("若是要交付的人在这边"))
				&& LinaLine.Contains(TEXT("塞拉"))
				&& AltHerb.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
				&& BribeNote.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
				&& TaxSeal.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient;
		}

		const bool bDestroyed = H.Sim()->DestroyItemWithTruth(
			BRPlayerInv, FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")));
		const bool bTruthSet = H.WS()->IsWorldTruthTrue(FName(TEXT("Truth.Herbs.Destroyed")));
		const bool bItemGone = !H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_SmuggledHerbs")));
		Detail = FString::Printf(TEXT("Handoff=%d Destroyed=%d TruthSet=%d ItemGone=%d"),
			bDialogueHandoffOk ? 1 : 0, bDestroyed ? 1 : 0, bTruthSet ? 1 : 0, bItemGone ? 1 : 0);
		return bDialogueHandoffOk && bDestroyed && bTruthSet && bItemGone;
	});

	OutReport.RunCase(TEXT("BR-05_Q4_UpheavalConvergence"), [&](FString& Detail) -> bool
	{
		H.Sim()->SetZoneControl(FName(TEXT("Zone_CaravanCamp")), FName(TEXT("Faction.Lordship")));
		H.Sim()->SetZoneFlag(FName(TEXT("Zone_HerbalistShed")), FName(TEXT("SupplyStatus")), TEXT("Restored"));
		if (UCWQuestWebSubsystem* QW = H.QuestWeb())
		{
			QW->EvaluateAllActiveQuests();
		}
		const bool bZoneCtrl = H.WS()->GetZoneControllingFaction(FName(TEXT("Zone_CaravanCamp"))) == FName(TEXT("Faction.Lordship"));
		const bool bFlagOk = H.WS()->GetZoneFlag(FName(TEXT("Zone_HerbalistShed")), FName(TEXT("SupplyStatus"))) == TEXT("Restored");
		const FCWQuestRuntimeState* Q2 = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const bool bQ2Resolved = Q2 && Q2->Lifecycle == ECWQuestLifecycle::Resolved;

		auto IsBeliefFalse = [&](FName NPCID, FName Key) -> bool
		{
			const FCWBeliefSlice* Slice = H.WS()->FindNPCBeliefSlice(NPCID);
			const FCWBeliefEntry* Entry = Slice ? Slice->Entries.Find(Key) : nullptr;
			return Entry && Entry->Value.Equals(TEXT("false"), ESearchCase::IgnoreCase);
		};
		const bool bBeliefsCleared = IsBeliefFalse(FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Belief.Sera.NeedsHerbs")))
			&& IsBeliefFalse(FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Belief.Sera.SupplyCritical")))
			&& IsBeliefFalse(FName(TEXT("NPC_ApprenticeLina")), FName(TEXT("Belief.Lina.MarketPricesRising")));

		FString SeraStatus;
		FString LinaStatus;
		const bool bSeraAsked = H.RunDialogueChoice(H.FindNPC(FName(TEXT("NPC_HerbalistSera"))), FName(TEXT("Dyn_AskStatus")), SeraStatus);
		const bool bLinaAsked = H.RunDialogueChoice(H.FindNPC(FName(TEXT("NPC_ApprenticeLina"))), FName(TEXT("Dyn_AskStatus")), LinaStatus);
		const bool bStatusFresh = bSeraAsked && bLinaAsked
			&& !SeraStatus.Contains(TEXT("已经见底"))
			&& !LinaStatus.Contains(TEXT("撑不过去"));

		// 已解决后，学徒的筹药锚点与塞拉的急症/药材对比子锚点（即使父锚点已点过）均应隐藏
		bool bResolvedAnchorsHidden = true;
		if (ACWNPCCharacter* LinaNPC = H.FindNPC(FName(TEXT("NPC_ApprenticeLina"))))
		{
			for (const FCWDialogueChoice& C : LinaNPC->DialogueSession->GetAvailableChoices())
			{
				if (C.ChoiceID == FName(TEXT("Anchor_Anchor_Lina_AskHerbs"))) { bResolvedAnchorsHidden = false; }
			}
		}
		if (ACWNPCCharacter* SeraNPC = H.FindNPC(FName(TEXT("NPC_HerbalistSera"))))
		{
			SeraNPC->DialogueSession->ChoicesTaken.Add(FName(TEXT("Anchor_Anchor_Sera_AskShortage")));
			for (const FCWDialogueChoice& C : SeraNPC->DialogueSession->GetAvailableChoices())
			{
				if (C.ChoiceID == FName(TEXT("Anchor_Anchor_Sera_AskShortage"))
					|| C.ChoiceID == FName(TEXT("Anchor_Anchor_Sera_AskOutbreak"))
					|| C.ChoiceID == FName(TEXT("Anchor_Anchor_Sera_AskHerbQuality")))
				{
					bResolvedAnchorsHidden = false;
				}
			}
		}

		Detail = FString::Printf(TEXT("ZoneCtrl=%d SupplyRestored=%d Q2Resolved=%d BeliefsCleared=%d StatusFresh=%d AnchorsHidden=%d"),
			bZoneCtrl ? 1 : 0, bFlagOk ? 1 : 0, bQ2Resolved ? 1 : 0, bBeliefsCleared ? 1 : 0, bStatusFresh ? 1 : 0, bResolvedAnchorsHidden ? 1 : 0);
		return bZoneCtrl && bFlagOk && bQ2Resolved && bBeliefsCleared && bStatusFresh && bResolvedAnchorsHidden;
	});

	OutReport.RunCase(TEXT("BR-06_SaveLoadRoundtrip"), [&](FString& Detail) -> bool
	{
		UCWSaveManager* SaveMgr = H.Owner ? H.Owner->SaveManager : nullptr;
		if (!SaveMgr)
		{
			Detail = TEXT("SaveManager 不可用");
			return false;
		}
		const FString TestSlot(TEXT("Bench_BlackRiver_Roundtrip"));
		SaveMgr->DeleteSaveSlot(TestSlot);
		if (!SaveMgr->SaveGame(TestSlot, ECWSaveSlotType::Manual, TEXT("BlackRiver Benchmark Roundtrip")))
		{
			Detail = TEXT("SaveGame 失败");
			return false;
		}

		if (const FCWQuestRuntimeState* Q1Before = H.WS()->FindQuestState(FName(TEXT("Q1_TradeDispute"))))
		{
			FCWQuestRuntimeState Mutated = *Q1Before;
			Mutated.Lifecycle = ECWQuestLifecycle::Failed;
			H.Sim()->UpsertQuestRuntimeState(Mutated);
		}
		H.Sim()->SetWorldTruth(FName(TEXT("Truth.Herbs.Destroyed")), TEXT("false"));

		const bool bLoaded = SaveMgr->LoadGame(TestSlot);
		const FCWQuestRuntimeState* Q1After = H.WS()->FindQuestState(FName(TEXT("Q1_TradeDispute")));
		const bool bQ1Restored = Q1After && Q1After->Lifecycle == ECWQuestLifecycle::Resolved;
		const bool bTruthRestored = H.WS()->IsWorldTruthTrue(FName(TEXT("Truth.Herbs.Destroyed")));
		const bool bLockpickRestored = H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_LockpickSet")));
		SaveMgr->DeleteSaveSlot(TestSlot);

		Detail = FString::Printf(TEXT("Loaded=%d Q1Restored=%d TruthRestored=%d LockpickRestored=%d"),
			bLoaded ? 1 : 0, bQ1Restored ? 1 : 0, bTruthRestored ? 1 : 0, bLockpickRestored ? 1 : 0);
		return bLoaded && bQ1Restored && bTruthRestored && bLockpickRestored;
	});

	return OutReport.AllPassed();
}
