// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkBlackRiverSuite.h"
#include "Core/Benchmark/CWBenchmarkSuiteBase.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWSaveManager.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "AI/CWNPCStrategyService.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Simulation/CWSpecialStatsComponent.h"

#if !UE_BUILD_SHIPPING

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
		return MissingNPCs == 0 && MissingProps == 0 && Coins == 120 && QuestCount == 4 && bTruthClean;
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

		// 验证数据驱动正式货架：塞拉仅按配置备货急症退热合剂（不错卖锁具），托马备货精钢开锁工具，且旧版对话一口价按钮已退场
		ACWNPCCharacter* Sera = H.FindNPC(FName(TEXT("NPC_HerbalistSera")));
		bool bTradeDataDriven = false;
		if (Sera && H.PlayerChar && H.Sim())
		{
			FString SeraReject, TomaReject;
			const bool bSeraShelf = H.Sim()->CanMerchantTradeWithPlayer(Sera->NPCID, SeraReject);
			const bool bTomaShelf = H.Sim()->CanMerchantTradeWithPlayer(Toma->NPCID, TomaReject);
			const bool bSeraStock = H.Sim()->GetMerchantStockCount(Sera->NPCID, FName(TEXT("Item_FeverRemedy"))) > 0
				&& H.Sim()->GetMerchantStockCount(Sera->NPCID, FName(TEXT("Item_LockpickSet"))) == 0;
			const bool bTomaStock = H.Sim()->GetMerchantStockCount(Toma->NPCID, FName(TEXT("Item_LockpickSet"))) > 0;

			if (!Sera->DialogueSession) { Sera->InitializeDialogue(); }
			if (!Toma->DialogueSession) { Toma->InitializeDialogue(); }
			Sera->DialogueSession->StartSession(Sera, H.PlayerChar);
			const TArray<FCWDialogueChoice> SeraSec = Sera->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
			Sera->DialogueSession->EndSession();
			const bool bSeraNoLegacyBuy = !SeraSec.ContainsByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID.ToString().StartsWith(TEXT("Dyn_Action_BuyItem_"));
			});

			Toma->DialogueSession->StartSession(Toma, H.PlayerChar);
			const TArray<FCWDialogueChoice> TomaSec = Toma->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
			Toma->DialogueSession->EndSession();
			const bool bTomaNoLegacyBuy = !TomaSec.ContainsByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Dyn_Action_BuyItem_Item_LockpickSet"));
			});
			bTradeDataDriven = bSeraShelf && bTomaShelf && bSeraStock && bTomaStock && bSeraNoLegacyBuy && bTomaNoLegacyBuy;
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

		Detail = FString::Printf(TEXT("DataDriven=%d Lockpick=%d Charter=%d Token=%d Spent=%d"),
			bTradeDataDriven ? 1 : 0, bHasLockpick ? 1 : 0, bHasCharter ? 1 : 0, bHasToken ? 1 : 0, Spent);
		return bTradeDataDriven && bHasLockpick && bHasCharter && bHasToken && Spent == 120;
	});

	OutReport.RunCase(TEXT("BR-04_Q2_HerbDestructionTruth"), [&](FString& Detail) -> bool
	{
		H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);

		// 验证关键物品交付归属；违禁草药属于隐蔽物，任何 NPC 的开场都不得主动点破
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

			const FString HerbDisplay = H.Reg() ? H.Reg()->ResolveEntityDisplayName(FName(TEXT("Item_SmuggledHerbs"))) : FString();
			const bool bConcealedHandoffSilent = !HerbDisplay.IsEmpty()
				&& !SeraLine.Contains(HerbDisplay)
				&& !LinaLine.Contains(HerbDisplay)
				&& !SeraLine.Contains(TEXT("交给我"))
				&& !LinaLine.Contains(TEXT("塞拉"));
			bDialogueHandoffOk = bConcealedHandoffSilent
				&& AltHerb.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
				&& BribeNote.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
				&& TaxSeal.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient;
		}

		const bool bDestroyed = H.Sim()->DestroyItemWithTruth(
			BRPlayerInv, FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")));
		const bool bTruthSet = H.WS()->IsWorldTruthTrue(FName(TEXT("Truth.Herbs.Destroyed")));
		const bool bItemGone = !H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_SmuggledHerbs")));
		// 半破坏闭环：只烧商队正牌草药时 Q2 仍保持 Active，触发统一传播总线单向扩散，且玛伦可正常数据驱动售卖 60 银币灰市替代药
		const FCWQuestRuntimeState* Q2AfterHalf = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const bool bQ2StillActive = Q2AfterHalf && Q2AfterHalf->Lifecycle == ECWQuestLifecycle::Active;
		const UCWKnowledgePropagationSubsystem* KnowledgeBus = Runner->GetWorld() ? Runner->GetWorld()->GetSubsystem<UCWKnowledgePropagationSubsystem>() : nullptr;
		const bool bDestroyRipple = KnowledgeBus && KnowledgeBus->HasPropagatedMilestone(FName(TEXT("Destroyed_Item_SmuggledHerbs")));
		const bool bBramStillIsolated = !H.WS()->HasIsolatedBelief(FName(TEXT("NPC_GuardBram")), FName(TEXT("Belief.Ripple.Destroyed_Item_SmuggledHerbs")));
		bool bMarenSellsAltHerbs = false;
		if (ACWNPCCharacter* Maren = H.FindNPC(FName(TEXT("NPC_DockBossMaren"))))
		{
			FString MarenReject;
			const FCWSceneNPCSpec* MarenSpec = H.Reg() ? H.Reg()->FindNPCSpec(Maren->NPCID) : nullptr;
			const int32 AltPrice = MarenSpec ? MarenSpec->ItemOrServiceCoinCost.FindRef(FName(TEXT("Item_BlackMarketHerbs"))) : 0;
			const bool bMarenShelf = H.Sim()
				&& H.Sim()->CanMerchantTradeWithPlayer(Maren->NPCID, MarenReject)
				&& H.Sim()->GetMerchantStockCount(Maren->NPCID, FName(TEXT("Item_BlackMarketHerbs"))) > 0;
			if (!Maren->DialogueSession) { Maren->InitializeDialogue(); }
			Maren->DialogueSession->StartSession(Maren, H.PlayerChar);
			const TArray<FCWDialogueChoice> MarenSec = Maren->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
			Maren->DialogueSession->EndSession();
			const bool bNoLegacyAltBuy = !MarenSec.ContainsByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Dyn_Action_BuyItem_Item_BlackMarketHerbs"));
			});
			bMarenSellsAltHerbs = bMarenShelf && bNoLegacyAltBuy && AltPrice == 60;
		}
		Detail = FString::Printf(TEXT("Handoff=%d Destroyed=%d TruthSet=%d ItemGone=%d Q2Active=%d DestroyRipple=%d BramIsolated=%d MarenAlt=%d"),
			bDialogueHandoffOk ? 1 : 0, bDestroyed ? 1 : 0, bTruthSet ? 1 : 0, bItemGone ? 1 : 0,
			bQ2StillActive ? 1 : 0, bDestroyRipple ? 1 : 0, bBramStillIsolated ? 1 : 0, bMarenSellsAltHerbs ? 1 : 0);
		return bDialogueHandoffOk && bDestroyed && bTruthSet && bItemGone
			&& bQ2StillActive && bDestroyRipple && bBramStillIsolated && bMarenSellsAltHerbs;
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
		const FCWQuestRuntimeState* Q4 = H.WS()->FindQuestState(FName(TEXT("Q4_BlackRiverUpheaval")));
		const bool bQ4Resolved = Q4 && Q4->Lifecycle == ECWQuestLifecycle::Resolved;

		auto IsBeliefFalse = [&](FName NPCID, FName Key) -> bool
		{
			const FCWBeliefSlice* Slice = H.WS()->FindNPCBeliefSlice(NPCID);
			const FCWBeliefEntry* Entry = Slice ? Slice->Entries.Find(Key) : nullptr;
			return Entry && Entry->Value.Equals(TEXT("false"), ESearchCase::IgnoreCase);
		};
		const bool bBeliefsCleared = IsBeliefFalse(FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Belief.Sera.NeedsHerbs")))
			&& IsBeliefFalse(FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Belief.Sera.SupplyCritical")))
			&& IsBeliefFalse(FName(TEXT("NPC_ApprenticeLina")), FName(TEXT("Belief.Lina.MarketPricesRising")));

		// 塞拉首次重开对话时应主动把感谢合剂交给玩家并在开场白提及，且不生成机械按钮
		bool bSeraGratitudeClaimed = false;
		if (ACWNPCCharacter* SeraNPC = H.FindNPC(FName(TEXT("NPC_HerbalistSera"))))
		{
			const int32 RemedyBefore = H.WS()->GetItemCount(BRPlayerInv, FName(TEXT("Item_FeverRemedy")));
			if (!SeraNPC->DialogueSession) { SeraNPC->InitializeDialogue(); }
			SeraNPC->DialogueSession->StartSession(SeraNPC, H.PlayerChar);
			const FString SeraOpen = SeraNPC->DialogueSession->GetCurrentDialogueFullText();
			const TArray<FCWDialogueChoice> SeraChoices = SeraNPC->DialogueSession->GetAvailableChoices();
			const bool bNoGiftButton = !SeraChoices.ContainsByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Dyn_DealTerms_Accept"));
			});
			SeraNPC->DialogueSession->EndSession();
			const int32 RemedyAfter = H.WS()->GetItemCount(BRPlayerInv, FName(TEXT("Item_FeverRemedy")));
			bSeraGratitudeClaimed = (RemedyAfter > RemedyBefore) && SeraOpen.Contains(TEXT("急症退热合剂")) && bNoGiftButton;
		}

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

		// 单向因果扩散验真：Q2 解决后应沿 RelationNotes 传给熟人托马，远方无关守卫布拉姆保持不知情；
		// 已打开对话时后台改写条款不引起 UI 跳变。
		const FName RippleKey(TEXT("Belief.Ripple.Q2_HerbShortage"));
		const UCWKnowledgePropagationSubsystem* KnowledgeBus = Runner->GetWorld() ? Runner->GetWorld()->GetSubsystem<UCWKnowledgePropagationSubsystem>() : nullptr;
		const bool bRippleFired = KnowledgeBus && KnowledgeBus->HasPropagatedMilestone(FName(TEXT("Q2_HerbShortage")));
		const FCWBeliefEntry* TomaRipple = H.WS()->FindIsolatedBeliefEntry(FName(TEXT("NPC_InnkeeperToma")), RippleKey);
		const bool bTomaHeard = TomaRipple && TomaRipple->Source == ECWBeliefSource::HeardFromNPC;
		const bool bBramIsolated = !H.WS()->HasIsolatedBelief(FName(TEXT("NPC_GuardBram")), RippleKey);

		bool bTomaOpeningHasRumor = false;
		if (ACWNPCCharacter* TomaNPC = H.FindNPC(FName(TEXT("NPC_InnkeeperToma"))))
		{
			if (!TomaNPC->DialogueSession) { TomaNPC->InitializeDialogue(); }
			TomaNPC->DialogueSession->StartSession(TomaNPC, H.PlayerChar);
			const FString TomaOpening = TomaNPC->DialogueSession->GetCurrentDialogueFullText();
			bTomaOpeningHasRumor = TomaOpening.Contains(TEXT("听说"));
			// 会话快照冻结验真：对话打开期间后台改写 ActiveDealTerms 不得中途插进当前菜单
			if (UCWNPCCognitiveComponent* TomaCog = TomaNPC->GetCognitiveComponent())
			{
				TomaCog->ActiveDealTerms = TEXT("迟到异步条款不应中途插入");
				const TArray<FCWDialogueChoice> FrozenChoices = TomaNPC->DialogueSession->GetAvailableChoices();
				const bool bInjectedMidSession = FrozenChoices.ContainsByPredicate([](const FCWDialogueChoice& C)
				{
					return C.ChoiceID == FName(TEXT("Dyn_DealTerms_Accept"));
				});
				if (bInjectedMidSession) { bTomaOpeningHasRumor = false; }
				TomaCog->ActiveDealTerms.Empty();
			}
			TomaNPC->DialogueSession->EndSession();
		}

		Detail = FString::Printf(TEXT("ZoneCtrl=%d SupplyRestored=%d Q2Resolved=%d Q4Resolved=%d BeliefsCleared=%d StatusFresh=%d AnchorsHidden=%d Ripple=%d TomaHeard=%d BramIsolated=%d TomaRumor=%d SeraGift=%d"),
			bZoneCtrl ? 1 : 0, bFlagOk ? 1 : 0, bQ2Resolved ? 1 : 0, bQ4Resolved ? 1 : 0, bBeliefsCleared ? 1 : 0, bStatusFresh ? 1 : 0, bResolvedAnchorsHidden ? 1 : 0,
			bRippleFired ? 1 : 0, bTomaHeard ? 1 : 0, bBramIsolated ? 1 : 0, bTomaOpeningHasRumor ? 1 : 0, bSeraGratitudeClaimed ? 1 : 0);
		return bZoneCtrl && bFlagOk && bQ2Resolved && bQ4Resolved && bBeliefsCleared && bStatusFresh && bResolvedAnchorsHidden
			&& bRippleFired && bTomaHeard && bBramIsolated && bTomaOpeningHasRumor && bSeraGratitudeClaimed;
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

	OutReport.RunCase(TEXT("BR-07_Q2_TotalDestructionFail"), [&](FString& Detail) -> bool
	{
		// 彻底绝路验证：独立重置黑河内容包，先后烧毁商队正牌草药与渡帮灰市替代药 -> Q2 自动转 Failed，
		// 触发负向单向因果扩散（托马听说噩耗、布拉姆不知情、塞拉绝不送礼且隐藏旧求助锚点）。
		if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
		{
			Detail = TEXT("重置黑河内容包失败");
			return false;
		}
		H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);
		H.GivePlayerItem(FName(TEXT("Item_BlackMarketHerbs")), 1);
		H.Sim()->DestroyItemWithTruth(BRPlayerInv, FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")));
		H.Sim()->DestroyItemWithTruth(BRPlayerInv, FName(TEXT("Item_BlackMarketHerbs")), 1, FName(TEXT("Truth.BlackMarketHerbs.Destroyed")));

		const FCWQuestRuntimeState* Q2 = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const bool bQ2Failed = Q2 && Q2->Lifecycle == ECWQuestLifecycle::Failed;
		const UCWKnowledgePropagationSubsystem* KnowledgeBus = Runner->GetWorld() ? Runner->GetWorld()->GetSubsystem<UCWKnowledgePropagationSubsystem>() : nullptr;
		const bool bFailRipple = KnowledgeBus && KnowledgeBus->HasPropagatedMilestone(FName(TEXT("Q2_HerbShortage")));
		const FName RippleKey(TEXT("Belief.Ripple.Q2_HerbShortage"));
		const FCWBeliefEntry* TomaRipple = H.WS()->FindIsolatedBeliefEntry(FName(TEXT("NPC_InnkeeperToma")), RippleKey);
		const bool bTomaHeardBad = TomaRipple && TomaRipple->Source == ECWBeliefSource::HeardFromNPC;
		const bool bBramIsolated = !H.WS()->HasIsolatedBelief(FName(TEXT("NPC_GuardBram")), RippleKey);

		bool bSeraNoGiftAndClean = false;
		if (ACWNPCCharacter* SeraNPC = H.FindNPC(FName(TEXT("NPC_HerbalistSera"))))
		{
			const int32 RemedyBefore = H.WS()->GetItemCount(BRPlayerInv, FName(TEXT("Item_FeverRemedy")));
			if (!SeraNPC->DialogueSession) { SeraNPC->InitializeDialogue(); }
			SeraNPC->DialogueSession->StartSession(SeraNPC, H.PlayerChar);
			const TArray<FCWDialogueChoice> Choices = SeraNPC->DialogueSession->GetAvailableChoices();
			const bool bAnchorHidden = !Choices.ContainsByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Anchor_Anchor_Sera_AskShortage"));
			});
			SeraNPC->DialogueSession->EndSession();
			const int32 RemedyAfter = H.WS()->GetItemCount(BRPlayerInv, FName(TEXT("Item_FeverRemedy")));
			bSeraNoGiftAndClean = (RemedyAfter == RemedyBefore) && bAnchorHidden;
		}

		Detail = FString::Printf(TEXT("Q2Failed=%d FailRipple=%d TomaHeardBad=%d BramIsolated=%d SeraNoGiftClean=%d"),
			bQ2Failed ? 1 : 0, bFailRipple ? 1 : 0, bTomaHeardBad ? 1 : 0, bBramIsolated ? 1 : 0, bSeraNoGiftAndClean ? 1 : 0);
		return bQ2Failed && bFailRipple && bTomaHeardBad && bBramIsolated && bSeraNoGiftAndClean;
	});

	OutReport.RunCase(TEXT("BR-08_ExploitAndCrimeContracts"), [&](FString& Detail) -> bool
	{
		if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
		{
			Detail = TEXT("重置黑河内容包失败");
			return false;
		}

		// 1. 购买/持有急症退热合剂绝不可直接绕过 Q2_HerbShortage
		H.GivePlayerItem(FName(TEXT("Item_FeverRemedy")), 1);
		if (UCWQuestWebSubsystem* QW = H.QuestWeb())
		{
			QW->EvaluateAllActiveQuests();
		}
		const FCWQuestRuntimeState* Q2AfterBuy = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const bool bNoRemedyExploit = Q2AfterBuy && Q2AfterBuy->Lifecycle == ECWQuestLifecycle::Active;

		// 2. 隐蔽密件（黑河税关暗账）不触发 NPC 隔空点破开场白，但保留接收方归属
		H.GivePlayerItem(FName(TEXT("Item_CaravanLedger")), 1);
		const CWDialogueHelper::FCWItemHandoffInfo LedgerInfo = CWDialogueHelper::ResolveActiveItemHandoff(
			H.WS(), H.Reg(), FName(TEXT("NPC_CaptainVance")), FName(TEXT("Faction.Lordship")), FName(TEXT("Item_CaravanLedger")));
		bool bConcealedOk = (LedgerInfo.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient) && LedgerInfo.bConcealed;
		if (ACWNPCCharacter* Vance = H.FindNPC(FName(TEXT("NPC_CaptainVance"))))
		{
			if (!Vance->DialogueSession) { Vance->InitializeDialogue(); }
			Vance->DialogueSession->StartSession(Vance, H.PlayerChar);
			const FString VanceOpen = Vance->DialogueSession->GetCurrentDialogueFullText();
			Vance->DialogueSession->EndSession();
			bConcealedOk = bConcealedOk && !VanceOpen.Contains(TEXT("黑河税关暗账"));
		}

		// 3. 把柄要挟黑尔可消除 0 银币经济死锁（拿特许状 + 20 银币）
		H.GivePlayerItem(FName(TEXT("Item_DockBribeNote")), 1);
		const int32 CoinsBeforeExtort = H.WS()->GetItemCount(BRPlayerInv, BRCoinsItem);
		H.TriggerWorldAction(FName(TEXT("Hook_Hale_ExtortCharter")), H.FindNPC(FName(TEXT("NPC_ClerkHale"))));
		const bool bExtortOk = H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_TradeCharter")))
			&& (H.WS()->GetItemCount(BRPlayerInv, BRCoinsItem) == CoinsBeforeExtort + 20)
			&& !H.WS()->HasItem(BRPlayerInv, FName(TEXT("Item_DockBribeNote")));

		// 4. 烧毁草药的因果扩散应过滤敌对关系（移至塞拉旁以确认塞拉为第一目击者；玛伦与塞拉初始关系 -10，不应被塞拉主动告知）
		bool bHostileFiltered = false;
		if (ACWNPCCharacter* SeraWitness = H.FindNPC(FName(TEXT("NPC_HerbalistSera"))))
		{
			const FVector OrigPlayerLoc = H.PlayerChar ? H.PlayerChar->GetActorLocation() : FVector::ZeroVector;
			if (H.PlayerChar)
			{
				H.PlayerChar->SetActorLocation(SeraWitness->GetActorLocation(), false, nullptr, ETeleportType::TeleportPhysics);
			}
			H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);
			H.Sim()->DestroyItemWithTruth(BRPlayerInv, FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")));
			if (H.PlayerChar)
			{
				H.PlayerChar->SetActorLocation(OrigPlayerLoc, false, nullptr, ETeleportType::TeleportPhysics);
			}
			const FName DestroyKey(TEXT("Belief.Ripple.Destroyed_Item_SmuggledHerbs"));
			const bool bSeraWitnessed = H.WS()->HasIsolatedBelief(FName(TEXT("NPC_HerbalistSera")), DestroyKey);
			const bool bTomaHeard = H.WS()->HasIsolatedBelief(FName(TEXT("NPC_InnkeeperToma")), DestroyKey);
			const bool bMarenExcluded = !H.WS()->HasIsolatedBelief(FName(TEXT("NPC_DockBossMaren")), DestroyKey);
			bHostileFiltered = bSeraWitnessed && bTomaHeard && bMarenExcluded;
		}

		// 5. 框架加固：暗渡铜牌隐蔽、非保护帮派内部目击不触发官方通缉、通缉拒门与销案清空犯罪事实闭环
		const CWDialogueHelper::FCWItemHandoffInfo TokenInfo = CWDialogueHelper::ResolveActiveItemHandoff(
			H.WS(), H.Reg(), FName(TEXT("NPC_CaptainVance")), FName(TEXT("Faction.Lordship")), FName(TEXT("Item_SmuggleToken")));
		const bool bTokenConcealed = TokenInfo.bConcealed;

		H.Sim()->EmitEvent(
			FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Combat.Death")), false),
			FName(TEXT("Player")),
			FName(TEXT("NPC_DockBossMaren")),
			TEXT("{\"Source\":\"BR-08\"}"));
		const bool bLookoutSawDeath = H.WS()->HasIsolatedBelief(
			FName(TEXT("NPC_DockLookout")), FName(TEXT("Belief.Ripple.Killed_NPC_DockBossMaren")));
		const bool bOutlawNoBounty = bLookoutSawDeath
			&& !H.WS()->HasGlobalFact(FName(TEXT("Fact.Crime.MurderWitnessed")))
			&& H.WS()->GetBounty(FName(TEXT("Player"))) == 0;

		bool bBountyClearCycle = false;
		if (ACWNPCCharacter* VanceAuth = H.FindNPC(FName(TEXT("NPC_CaptainVance"))))
		{
			FCWSemanticEntry CrimeFact;
			CrimeFact.EntryID = FName(TEXT("Fact.Crime.MurderWitnessed"));
			CrimeFact.PayloadType = ECWPayloadType::WorldFact;
			H.Sim()->AddGlobalFact(CrimeFact);
			H.Sim()->AddBounty(FName(TEXT("Player")), 60);
			if (!VanceAuth->DialogueSession) { VanceAuth->InitializeDialogue(); }
			VanceAuth->DialogueSession->StartSession(VanceAuth, H.PlayerChar);
			const FString WantedOpen = VanceAuth->DialogueSession->GetCurrentDialogueFullText();
			const TArray<FCWDialogueChoice> AuthRoot = VanceAuth->DialogueSession->GetAvailableChoices();
			const TArray<FCWDialogueChoice> AuthSec = VanceAuth->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
			VanceAuth->DialogueSession->EndSession();
			const bool bPayAtRootTop = AuthRoot.Num() > 0 && AuthRoot[0].ChoiceID == FName(TEXT("Dyn_Action_PayBounty"))
				&& AuthRoot[0].EffectiveCoinCost == 60;
			const bool bNoPayDuplicateInSecondary = !AuthSec.ContainsByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Dyn_Action_PayBounty"));
			});
			H.Sim()->ClearBounty(FName(TEXT("Player")));
			bBountyClearCycle = WantedOpen.Contains(TEXT("通缉"))
				&& bPayAtRootTop
				&& bNoPayDuplicateInSecondary
				&& H.WS()->GetBounty(FName(TEXT("Player"))) == 0
				&& !H.WS()->HasGlobalFact(FName(TEXT("Fact.Crime.MurderWitnessed")));
		}

		// 6. 第二轮框架加固：敌对/失主视角排除交证提示、Q3 在玛伦死亡后保留告发分支、高危目击开场白不被中途任务推进冲掉、已解决任务锚点隐藏
		H.GivePlayerItem(FName(TEXT("Item_DockBribeNote")), 1);
		H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);
		const CWDialogueHelper::FCWItemHandoffInfo MarenBribeHandoff = CWDialogueHelper::ResolveActiveItemHandoff(
			H.WS(), H.Reg(), FName(TEXT("NPC_DockBossMaren")), FName(TEXT("Faction.RiverGuild")), FName(TEXT("Item_DockBribeNote")));
		const CWDialogueHelper::FCWItemHandoffInfo OrinHerbsHandoff = CWDialogueHelper::ResolveActiveItemHandoff(
			H.WS(), H.Reg(), FName(TEXT("NPC_MerchantOrin")), FName(TEXT("Faction.Caravan")), FName(TEXT("Item_SmuggledHerbs")));
		const bool bAdverseHandoffOk = MarenBribeHandoff.bSpeakerIsAdverseToHandoff && OrinHerbsHandoff.bSpeakerIsAdverseToHandoff;

		const FCWQuestRuntimeState* Q3AfterMarenDead = H.WS()->FindQuestState(FName(TEXT("Q3_SmugglerUndercurrent")));
		const bool bQ3AliveAfterMarenDead = Q3AfterMarenDead && Q3AfterMarenDead->Lifecycle == ECWQuestLifecycle::Active;

		bool bHighPrioritySurvivesTick = false;
		if (ACWNPCCharacter* OrinNPC = H.FindNPC(FName(TEXT("NPC_MerchantOrin"))))
		{
			if (UCWNPCCognitiveComponent* OrinCog = OrinNPC->GetCognitiveComponent())
			{
				const uint32 SigNow = CWDialogueHelper::BuildQuestStateSignature(H.WS(), H.Reg(), OrinNPC->NPCID, FName(TEXT("Faction.Caravan")));
				OrinCog->CacheDynamicDialogue(TEXT("刚刚这里起了大火！"), { TEXT("发生什么事了？") }, OrinCog->GetCognitiveEpochUnsigned(), NAME_None, FString(), SigNow, true);
				if (UCWQuestWebSubsystem* QW2 = H.QuestWeb()) { QW2->EvaluateAllActiveQuests(); }
				H.Sim()->EmitEvent(
					FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Quest.Mutated")), false),
					FName(TEXT("Player")), FName(TEXT("Q2_HerbShortage")), TEXT("{}"));
				bHighPrioritySurvivesTick = OrinCog->IsHighPriorityEventGreeting()
					&& OrinCog->GetValidGreetingBrief().Contains(TEXT("起了大火"));
				OrinCog->InvalidateCachedBrief();
			}
		}

		bool bQ1AnchorHiddenAfterResolve = false;
		if (const FCWQuestRuntimeState* Q1State = H.WS()->FindQuestState(FName(TEXT("Q1_TradeDispute"))))
		{
			FCWQuestRuntimeState ResolvedQ1 = *Q1State;
			ResolvedQ1.Lifecycle = ECWQuestLifecycle::Resolved;
			H.Sim()->UpsertQuestRuntimeState(ResolvedQ1);
			if (ACWNPCCharacter* OrinNPC = H.FindNPC(FName(TEXT("NPC_MerchantOrin"))))
			{
				if (!OrinNPC->DialogueSession) { OrinNPC->InitializeDialogue(); }
				OrinNPC->DialogueSession->StartSession(OrinNPC, H.PlayerChar);
				const TArray<FCWDialogueChoice> OrinChoices = OrinNPC->DialogueSession->GetAvailableChoices();
				OrinNPC->DialogueSession->EndSession();
				bQ1AnchorHiddenAfterResolve = !OrinChoices.ContainsByPredicate([](const FCWDialogueChoice& C)
				{
					return C.ChoiceID == FName(TEXT("Anchor_Anchor_Orin_AskCargo"));
				});
			}
		}

		Detail = FString::Printf(TEXT("NoRemedyExploit=%d ConcealedOk=%d ExtortOk=%d HostileFiltered=%d TokenConcealed=%d OutlawNoBounty=%d BountyClear=%d Adverse=%d Q3Alive=%d HighPrio=%d Q1AnchorHide=%d"),
			bNoRemedyExploit ? 1 : 0, bConcealedOk ? 1 : 0, bExtortOk ? 1 : 0, bHostileFiltered ? 1 : 0,
			bTokenConcealed ? 1 : 0, bOutlawNoBounty ? 1 : 0, bBountyClearCycle ? 1 : 0,
			bAdverseHandoffOk ? 1 : 0, bQ3AliveAfterMarenDead ? 1 : 0, bHighPrioritySurvivesTick ? 1 : 0, bQ1AnchorHiddenAfterResolve ? 1 : 0);
		return bNoRemedyExploit && bConcealedOk && bExtortOk && bHostileFiltered
			&& bTokenConcealed && bOutlawNoBounty && bBountyClearCycle
			&& bAdverseHandoffOk && bQ3AliveAfterMarenDead && bHighPrioritySurvivesTick && bQ1AnchorHiddenAfterResolve;
	});

	return OutReport.AllPassed();
}

#endif // !UE_BUILD_SHIPPING
