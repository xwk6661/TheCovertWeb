// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkPhase3Suite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWHUD.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UI/CWQuestLogController.h"
#include "GameFramework/PlayerController.h"

#if !UE_BUILD_SHIPPING

bool FCWBenchmarkPhase3Suite::RunPhase3Suite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport)
{
	if (!Runner)
	{
		return false;
	}

	FCWContentPackTestHarness H;
	if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
	{
		OutReport.RecordCase(TEXT("P3-00_SetupPack"), false, 0.0, TEXT("Failed to setup BlackRiverTrade.json (Schema v3)"));
		return false;
	}

	// P3-01: Schema v3 解析 + ContainerHasTag(FeverCure) 泛用收敛 + OnConvergeWorldFacts 沉淀 + 禁急症退热合剂绕过
	OutReport.RunCase(TEXT("P3-01_SchemaV3TagConvergenceAndFacts"), [&H](FString& OutDetail) -> bool
	{
		UCWQuestWebSubsystem* QW = H.QuestWeb();
		if (!QW || !H.WS() || !H.Sim() || !H.Reg())
		{
			OutDetail = TEXT("Missing QuestWeb/WorldState/Registry");
			return false;
		}
		const FCWContentQuestFrameSpec* Q2Spec = QW->FindQuestFrameSpec(FName(TEXT("Q2_HerbShortage")));
		const FCWSceneNPCSpec* SeraSpec = H.Reg()->FindNPCSpec(FName(TEXT("NPC_HerbalistSera")));
		if (!Q2Spec || Q2Spec->MainObjectiveText.IsEmpty() || !SeraSpec || SeraSpec->TimelessPersona.IsEmpty())
		{
			OutDetail = TEXT("Schema v3 MainObjectiveText or TimelessPersona missing");
			return false;
		}

		// 验证 ContainerHasTag("FeverCure") 精准命中走私/灰市草药，而不被 Item_FeverRemedy 误触发
		H.GivePlayerItem(FName(TEXT("Item_FeverRemedy")), 1);
		FCWStructuredPredicate TagPred;
		TagPred.Op = ECWPredicateOp::ContainerHasTag;
		TagPred.SubjectID = FName(TEXT("Player_Inventory"));
		TagPred.TagOrKey = FName(TEXT("FeverCure"));
		TagPred.Threshold = 1;
		const bool bRemedyWrongMatch = UCWQuestWebSubsystem::EvaluatePredicate(TagPred, H.WS(), FName(TEXT("Q2_HerbShortage")), H.Reg());

		H.GivePlayerItem(FName(TEXT("Item_BlackMarketHerbs")), 1);
		const bool bAltHerbMatch = UCWQuestWebSubsystem::EvaluatePredicate(TagPred, H.WS(), FName(TEXT("Q2_HerbShortage")), H.Reg());

		// 暴力杀官（击杀万斯）不卡死 Q1：直接拿到特许状即可 0ms 跳步收敛并沉淀 OnConvergeWorldFacts
		H.Sim()->MarkEntityDead(FName(TEXT("NPC_CaptainVance")));
		H.GivePlayerItem(FName(TEXT("Item_TradeCharter")), 1);
		QW->EvaluateAllActiveQuests();
		const FCWQuestRuntimeState* Q1 = H.WS()->FindQuestState(FName(TEXT("Q1_TradeDispute")));
		const bool bQ1ResolvedWithoutVance = Q1 && Q1->Lifecycle == ECWQuestLifecycle::Resolved;
		const bool bConvergeFactCommitted = H.WS()->HasGlobalFact(FName(TEXT("Fact.BlackRiver.Q1Settled")));

		OutDetail = FString::Printf(TEXT("RemedyBlocked=%d AltHerbTag=%d Q1NoDeadlock=%d ConvergeFact=%d"),
			!bRemedyWrongMatch ? 1 : 0, bAltHerbMatch ? 1 : 0, bQ1ResolvedWithoutVance ? 1 : 0, bConvergeFactCommitted ? 1 : 0);
		return !bRemedyWrongMatch && bAltHerbMatch && bQ1ResolvedWithoutVance && bConvergeFactCommitted;
	});

	// P3-02: 通用不可达公理（全图 FeverCure 因果标签灭绝 -> Q2 自动转 Failed；受益人死亡 -> 自动转 Failed）
	OutReport.RunCase(TEXT("P3-02_UniversalUnreachabilityAxiom"), [&H, Runner](FString& OutDetail) -> bool
	{
		if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
		{
			return false;
		}
		UCWQuestWebSubsystem* QW = H.QuestWeb();
		if (!QW || !H.WS() || !H.Sim() || !H.Reg()) { return false; }

		// 1. 仅烧一半（走私草药）时仍存在灰市替代药 -> 不得判定不可达
		H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);
		H.Sim()->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")));
		FString ReasonHalf;
		const bool bHalfUnreach = QW->IsQuestUniversallyUnreachable(FName(TEXT("Q2_HerbShortage")), H.WS(), H.Reg(), ReasonHalf);

		// 2. 再烧毁灰市替代药 -> 全图 FeverCure 归零 -> 通用不可达判定命中且 Q2 收敛至 Failed
		H.GivePlayerItem(FName(TEXT("Item_BlackMarketHerbs")), 1);
		H.Sim()->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_BlackMarketHerbs")), 1, FName(TEXT("Truth.BlackMarketHerbs.Destroyed")));
		QW->EvaluateAllActiveQuests();
		const FCWQuestRuntimeState* Q2AfterExtinct = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const bool bQ2FailedByExtinct = Q2AfterExtinct && Q2AfterExtinct->Lifecycle == ECWQuestLifecycle::Failed;

		// 3. 重置场景后直接击杀唯一受益人塞拉 -> 受益人全灭触发通用不可达 -> Q2 立刻转 Failed
		if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
		{
			return false;
		}
		H.Sim()->MarkEntityDead(FName(TEXT("NPC_HerbalistSera")));
		H.QuestWeb()->EvaluateAllActiveQuests();
		const FCWQuestRuntimeState* Q2AfterSeraDead = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const bool bQ2FailedByBeneficiaryDead = Q2AfterSeraDead && Q2AfterSeraDead->Lifecycle == ECWQuestLifecycle::Failed;

		OutDetail = FString::Printf(TEXT("HalfStillReachable=%d TagExtinctFail=%d BeneficiaryDeadFail=%d"),
			!bHalfUnreach ? 1 : 0, bQ2FailedByExtinct ? 1 : 0, bQ2FailedByBeneficiaryDead ? 1 : 0);
		return !bHalfUnreach && bQ2FailedByExtinct && bQ2FailedByBeneficiaryDead;
	});

	// P3-03: 锚点化 PlayerKnowledge 活线索自动打勾（物品入包）与自动划叉（人物身亡 / 物品烧毁）
	OutReport.RunCase(TEXT("P3-03_AnchoredLeadsAutoTickAndCross"), [&H, Runner](FString& OutDetail) -> bool
	{
		if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
		{
			return false;
		}
		if (!H.WS() || !H.Sim()) { return false; }

		// 写入两条锚点活线索：1 条锚定物品（暗账），1 条锚定人物（税关书吏黑尔）
		H.Sim()->UpsertPlayerKnowledge(
			FName(TEXT("Lead.Q1.FindLedger")),
			TEXT("听托马说货栈账台里藏着商队暗账"),
			ECWBeliefSource::HeardFromNPC,
			FName(TEXT("NPC_InnkeeperToma")),
			{ FName(TEXT("Item_CaravanLedger")), FName(TEXT("Q1_TradeDispute")) },
			ECWPlayerKnowledgeState::Active);

		H.Sim()->UpsertPlayerKnowledge(
			FName(TEXT("Lead.Q1.NegotiateHale")),
			TEXT("听罗尔夫说可以私下找黑尔买通行特许状"),
			ECWBeliefSource::HeardFromNPC,
			FName(TEXT("NPC_SmugglerRolf")),
			{ FName(TEXT("NPC_ClerkHale")), FName(TEXT("Q1_TradeDispute")) },
			ECWPlayerKnowledgeState::Active);

		// 1. 物品进入玩家背包 -> Lead.Q1.FindLedger 自动打勾 (Resolved)
		H.Sim()->AddItemStack(FName(TEXT("Desk_CheckLedger")), FCWItemStack(FName(TEXT("Item_CaravanLedger")), 1));
		H.Sim()->MoveItem(FName(TEXT("Desk_CheckLedger")), FName(TEXT("Player_Inventory")), FName(TEXT("Item_CaravanLedger")), 1, false, FName(TEXT("Player")));
		const FCWPlayerKnowledgeEntry* LedgerLead = H.WS()->FindPlayerKnowledgeEntry(FName(TEXT("Lead.Q1.FindLedger")));
		const bool bLedgerAutoTicked = LedgerLead && LedgerLead->State == ECWPlayerKnowledgeState::Resolved;

		// 2. 锚点人物黑尔身亡 -> Lead.Q1.NegotiateHale 自动划叉 (Invalidated)
		H.Sim()->MarkEntityDead(FName(TEXT("NPC_ClerkHale")));
		const FCWPlayerKnowledgeEntry* HaleLead = H.WS()->FindPlayerKnowledgeEntry(FName(TEXT("Lead.Q1.NegotiateHale")));
		const bool bHaleAutoCrossed = HaleLead && HaleLead->State == ECWPlayerKnowledgeState::Invalidated;

		OutDetail = FString::Printf(TEXT("LedgerAutoTicked=%d HaleAutoCrossed=%d"),
			bLedgerAutoTicked ? 1 : 0, bHaleAutoCrossed ? 1 : 0);
		return bLedgerAutoTicked && bHaleAutoCrossed;
	});

	// P3-04: 零改 .uasset 任务栏投影（主目标进 Epoch + 4 槽归并 + 来源标注 [听XX说] + 反复拿放物品笔记去重）
	OutReport.RunCase(TEXT("P3-04_AnchoredQuestLog4SlotProjection"), [&H](FString& OutDetail) -> bool
	{
		if (!H.World || !H.WS() || !H.Sim()) { return false; }
		APlayerController* PC = H.World->GetFirstPlayerController();
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (!HUD)
		{
			OutDetail = TEXT("HUD unavailable");
			return false;
		}

		// 反复拿放暗账 5 次，验证历史笔记绝不重复刷屏
		for (int32 i = 0; i < 5; ++i)
		{
			H.Sim()->RemoveItemStack(FName(TEXT("Player_Inventory")), FName(TEXT("Item_CaravanLedger")), 1);
			H.GivePlayerItem(FName(TEXT("Item_CaravanLedger")), 1);
		}

		UCWQuestLogController* Ctrl = NewObject<UCWQuestLogController>(HUD);
		Ctrl->Refresh(HUD, true);
		const FCWQuestLogViewModel& VM = Ctrl->GetViewModel();

		const FCWQuestLogRowViewModel* Q1Row = nullptr;
		for (const FCWQuestLogRowViewModel& R : VM.Rows)
		{
			if (R.Title.ToString().Contains(TEXT("商路风波")))
			{
				Q1Row = &R;
				break;
			}
		}
		if (!Q1Row)
		{
			OutDetail = TEXT("Q1_TradeDispute row not projected");
			return false;
		}

		const FString EpochStr = Q1Row->EpochText.ToString();
		const bool bMainObjInEpoch = EpochStr.Contains(TEXT("主目标："));
		bool bHasTickedLead = false;
		bool bHasCrossedLead = false;
		int32 LedgerNoteCount = 0;
		for (const FCWQuestLogObjectiveViewModel& Slot : Q1Row->Objectives)
		{
			const FString Txt = Slot.Text.ToString();
			if (Txt.Contains(TEXT("✓")) && Txt.Contains(TEXT("[听")) && Txt.Contains(TEXT("商队暗账")))
			{
				bHasTickedLead = true;
			}
			if (Txt.Contains(TEXT("✕")) && Txt.Contains(TEXT("黑尔")) && Txt.Contains(TEXT("已失效")))
			{
				bHasCrossedLead = true;
			}
			int32 SearchPos = 0;
			while ((SearchPos = Txt.Find(TEXT("▪ 笔记：已取得「黑河税关暗账」"), ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchPos)) != INDEX_NONE)
			{
				++LedgerNoteCount;
				SearchPos += 4;
			}
		}

		const bool bWithin4Slots = (Q1Row->Objectives.Num() <= 4);
		OutDetail = FString::Printf(TEXT("MainObj=%d Ticked=%d Crossed=%d DedupNotes=%d Slots=%d"),
			bMainObjInEpoch ? 1 : 0, bHasTickedLead ? 1 : 0, bHasCrossedLead ? 1 : 0, LedgerNoteCount, Q1Row->Objectives.Num());
		return bMainObjInEpoch && bHasTickedLead && bHasCrossedLead && (LedgerNoteCount == 1) && bWithin4Slots;
	});

	return OutReport.AllPassed();
}

#endif // !UE_BUILD_SHIPPING
