// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkQuestWebSuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWProjectSettings.h"
#include "TheCovertWebDevModule.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "Character/CWNPCCharacter.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "Interaction/CWActionValidator.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UI/CWCausalTelemetryWidget.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING

namespace CWBenchmarkWP05Detail
{
	static void SetCognitiveModeConsole(int32 ModeVal)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("cw.Cognitive.Mode")))
		{
			Var->Set(ModeVal);
		}
	}
}

bool UCWBenchmarkQuestWebSuite::RunQuestWebSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !World)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT(">>> [WP-05] v2 任务收敛、通用不可达公理、值级认知锚定与 F8 遥测回归 <<<"));

	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	UCWNPCStrategyService* CogSched = World->GetSubsystem<UCWNPCStrategyService>();
	UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (!QuestWeb || !CogSched || !KnowledgeBus || !Registry)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL] 关键子系统缺失"));
		return false;
	}

	if (!Owner->SemanticProvider || !Owner->SemanticProvider->GetOrCreateTransportClient())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL] SemanticProvider 未装配 UCWLLMTransportClient"));
		return false;
	}

	CWBenchmarkWP05Detail::SetCognitiveModeConsole(1);
	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	if (!WS || !Sim)
	{
		return false;
	}
	CogSched->BindToWorldSimulation(Sim);
	CogSched->ResetCircuitBreakerForTest();

	// 1. 验证内容包 v2 提示词与 Schema v3 主目标从 JSON 加载
	if (Registry->GetLLMPrompt(TEXT("NPCDialogueRoleBrief")).IsEmpty() ||
		QuestWeb->GetQuestMainObjectiveText(FName(TEXT("Q1_TradeDispute"))).IsEmpty())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 1] Schema v3 提示词或主目标缺失"));
		return false;
	}

	// 2. 暴力杀官不死锁：提前击杀万斯后，凭特许状仍可 0ms 跳步收敛 Q1 并沉淀 OnConvergeWorldFacts
	Sim->MarkEntityDead(FName(TEXT("NPC_CaptainVance")));
	Sim->AddItemStack(FName(TEXT("Player_Inventory")), FCWItemStack(FName(TEXT("Item_TradeCharter")), 1));
	QuestWeb->EvaluateAllActiveQuests();
	const FCWQuestRuntimeState* Q1 = WS->FindQuestState(FName(TEXT("Q1_TradeDispute")));
	if (!Q1 || Q1->Lifecycle != ECWQuestLifecycle::Resolved || !WS->HasGlobalFact(FName(TEXT("Fact.BlackRiver.Q1Settled"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 2] 击杀队长后凭特许状未能 0ms 收敛 Q1 或未沉淀世界事实"));
		return false;
	}

	// 3. 通用不可达公理：双药源全毁 -> FeverCure 因果标签全图灭绝 -> Q2 确定性收敛至 Failed
	Sim->AddItemStack(FName(TEXT("Player_Inventory")), FCWItemStack(FName(TEXT("Item_SmuggledHerbs")), 1));
	Sim->AddItemStack(FName(TEXT("Player_Inventory")), FCWItemStack(FName(TEXT("Item_BlackMarketHerbs")), 1));
	Sim->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")), FName(TEXT("Player")));
	Sim->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_BlackMarketHerbs")), 1, FName(TEXT("Truth.BlackMarketHerbs.Destroyed")), FName(TEXT("Player")));
	QuestWeb->EvaluateAllActiveQuests();
	const FCWQuestRuntimeState* Q2 = WS->FindQuestState(FName(TEXT("Q2_HerbShortage")));
	if (!Q2 || Q2->Lifecycle != ECWQuestLifecycle::Failed)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 3] FeverCure 全图灭绝后 Q2 未自动收敛至 Failed"));
		return false;
	}

	// 4. 锚点化 PlayerKnowledge 实时同步：人物身亡自动划叉 Invalidated
	Sim->UpsertPlayerKnowledge(
		FName(TEXT("Lead.WP05.Hale")),
		TEXT("找书吏黑尔核查码头行贿记录"),
		ECWBeliefSource::HeardFromNPC,
		FName(TEXT("NPC_InnkeeperToma")),
		{ FName(TEXT("NPC_ClerkHale")) },
		ECWPlayerKnowledgeState::Active);
	Sim->MarkEntityDead(FName(TEXT("NPC_ClerkHale")));
	const FCWPlayerKnowledgeEntry* HaleLead = WS->FindPlayerKnowledgeEntry(FName(TEXT("Lead.WP05.Hale")));
	if (!HaleLead || HaleLead->State != ECWPlayerKnowledgeState::Invalidated)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 4] 锚点人物死亡后 PlayerKnowledge 未自动划叉"));
		return false;
	}

	// 5. 值级认知锚定校验（合法键 + 幻觉值 / 虚假 AnchorMemoryID 必须返回 REJECT_EPISTEMIC_UNANCHORED）
	ACWNPCCharacter* Sera = nullptr;
	for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
	{
		if (*It && (*It)->NPCID == FName(TEXT("NPC_HerbalistSera")))
		{
			Sera = *It;
			break;
		}
	}
	if (!Sera)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 5] 找不到 NPC_HerbalistSera"));
		return false;
	}
	Sim->SetIsolatedNPCBelief(Sera->NPCID, FName(TEXT("Belief.Sera.HerbShortage")), TEXT("Herbs missing from stall"), 0.9f);
	FCWCognitiveSnapshot SeraSnap = CogSched->BuildNPCSnapshot(Sera, TEXT("WP05ValueAnchor"));
	SeraSnap.MemoryEntryIDs.Add(FName(TEXT("Mem_Sera_Valid01")));

	const FString HallucinatedValueJson = TEXT(
		"{\"goal\":\"InspectTarget\",\"target_id\":\"Player\",\"evidence_tag\":\"Belief.Sera.HerbShortage\","
		"\"belief_updates\":[{\"key\":\"Belief.Sera.Suspect\",\"value\":\"NPC_PhantomCulprit destroyed Truth.Secret_Vault\",\"anchor_memory_id\":\"Mem_Sera_Valid01\",\"confidence\":0.9}],"
		"\"relation_deltas\":[],\"bark_line\":\"我怀疑另有隐情\",\"greeting_brief\":\"草药库有问题\"}");
	const FCWCognitiveVerdict VUnanchored = UCWActionValidator::ValidateCognitiveProposal(WS, SeraSnap, HallucinatedValueJson);
	if (VUnanchored.bApproved || VUnanchored.RejectReason != ECWCognitiveRejectReason::EpistemicUnanchored)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 5a] 合法Key+幻觉Value未返回 REJECT_EPISTEMIC_UNANCHORED"));
		return false;
	}

	const FString HallucinatedMemJson = TEXT(
		"{\"goal\":\"InspectTarget\",\"target_id\":\"Player\",\"evidence_tag\":\"Belief.Sera.HerbShortage\","
		"\"belief_updates\":[{\"key\":\"Belief.Sera.Observation\",\"value\":\"HerbShortage\",\"anchor_memory_id\":\"Mem_FAKE_HALLUCINATION\",\"confidence\":0.9}],"
		"\"relation_deltas\":[],\"bark_line\":\"让我查查\",\"greeting_brief\":\"草药有异样\"}");
	const FCWCognitiveVerdict VBadMem = UCWActionValidator::ValidateCognitiveProposal(WS, SeraSnap, HallucinatedMemJson);
	if (VBadMem.bApproved || VBadMem.RejectReason != ECWCognitiveRejectReason::EpistemicUnanchored)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 5b] 虚假 AnchorMemoryID 未返回 REJECT_EPISTEMIC_UNANCHORED"));
		return false;
	}

	// 6. 产生一条 v2 认知遥测记录并校验 F8 遥测面板实时消费（0-Tick Retained UI）
	CogSched->SimulateAsyncProposalResponseForTest(
		Sera->NPCID, FGuid::NewGuid(), Sera->GetCognitiveComponent()->GetCognitiveEpochUnsigned(),
		SeraSnap.SnapshotSeqID, SeraSnap, HallucinatedValueJson, false, 45);
	{
		TSubclassOf<UCWCausalTelemetryWidget> TelemetryClass =
			UCWProjectSettings::Get()->ResolveCausalTelemetryWidgetClass();
		UCWCausalTelemetryWidget* Telemetry = TelemetryClass
			? CreateWidget<UCWCausalTelemetryWidget>(World, TelemetryClass)
			: nullptr;
		if (!Telemetry)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 6] CreateWidget<UCWCausalTelemetryWidget> 失败"));
			return false;
		}
		Telemetry->ActivateTelemetryOverlay();
		const int32 ExpectedBudgetCap = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);
		const FString ExpectedBudgetToken = FString::Printf(TEXT("/%d"), ExpectedBudgetCap);
		if (!Telemetry->GetSyncMonitorSummary().Contains(ExpectedBudgetToken) ||
			!Telemetry->GetQuestWebSummary().Contains(TEXT("[Quest")) ||
			Telemetry->GetCachedProposalCount() == 0)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP05 FAIL 6] F8 Telemetry 未同步显示 Budget/%d、QuestWeb 节点或认知流水"), ExpectedBudgetCap);
			Telemetry->DeactivateTelemetryOverlay();
			return false;
		}
		Telemetry->DeactivateTelemetryOverlay();
	}

	UE_LOG(LogCWDev, Display, TEXT("[WP05 PASS] v2 Quest Convergence, Universal Unreachability, Anchored Leads, Value-Level Gate & F8 Telemetry Passed!"));
	return true;
}

#endif // !UE_BUILD_SHIPPING
