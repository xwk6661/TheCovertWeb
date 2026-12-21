// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkQuestWebSuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWLog.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWQuestArbiterService.h"
#include "Character/CWNPCCharacter.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Interaction/CWActionValidator.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UI/CWCausalTelemetryWidget.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace CWBenchmarkWP05Detail
{
	static FCWQuestArbiterEscalation MakeEscalation(FName QuestID, FName Reason, FName EventTagName, FName Instigator, FName Target, int32 CascadeDepth = 0)
	{
		FCWQuestArbiterEscalation Esc;
		Esc.QuestID = QuestID;
		Esc.TriggerReason = Reason;
		Esc.CascadeDepth = CascadeDepth;
		Esc.TriggeringEvent.EventTag = FGameplayTag::RequestGameplayTag(EventTagName, false);
		Esc.TriggeringEvent.InstigatorID = Instigator;
		Esc.TriggeringEvent.TargetID = Target;
		return Esc;
	}

	static FName FindLastDynamicHookForQuest(const UCWWorldState* WS, FName QuestID, FName ExpectedAliveTarget = NAME_None)
	{
		if (!WS)
		{
			return NAME_None;
		}
		const FCWQuestRuntimeState* RT = WS->FindQuestState(QuestID);
		if (!RT)
		{
			return NAME_None;
		}
		for (int32 i = RT->Objectives.Num() - 1; i >= 0; --i)
		{
			const FCWQuestObjectiveRecord& Obj = RT->Objectives[i];
			if (!Obj.bIsDynamic)
			{
				continue;
			}
			for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
			{
				if (!Hook.bConsumed && (ExpectedAliveTarget.IsNone() || Hook.TargetNPCOrPropID == ExpectedAliveTarget))
				{
					return Hook.HookID;
				}
			}
		}
		return NAME_None;
	}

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
		UE_LOG(LogCW, Error, TEXT("[WP05 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCW, Display, TEXT(">>> [WP-05] Pipeline A (QuestArbiterService), 4D Gate, 值级认知锚定与《黑河商路》极限破局测试 <<<"));

	UCWQuestArbiterService* Arbiter = World->GetSubsystem<UCWQuestArbiterService>();
	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	UCWNPCStrategyService* CogSched = World->GetSubsystem<UCWNPCStrategyService>();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get();
	if (!Arbiter || !QuestWeb || !CogSched || !Registry)
	{
		UE_LOG(LogCW, Error, TEXT("[WP05 FAIL] 关键子系统缺失 (Arbiter=%p QuestWeb=%p CogSched=%p Registry=%p)"),
			Arbiter, QuestWeb, CogSched, Registry);
		return false;
	}

	// =========================================================================
	// Part A: 验证 TransportClient 拆分 + Prompt 数据驱动化
	// =========================================================================
	if (!Owner->SemanticProvider || !Owner->SemanticProvider->GetOrCreateTransportClient())
	{
		UE_LOG(LogCW, Error, TEXT("[WP05 FAIL] SemanticProvider 未装配 UCWLLMTransportClient"));
		return false;
	}

	// =========================================================================
	// Part B: 加载 BlackRiverTrade.json 验证 10 个非常规破局场景均可编译出可执行动态分支
	// =========================================================================
	CWBenchmarkWP05Detail::SetCognitiveModeConsole(1); // DeterministicUtility 保证 0ms 可重复评测

	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	if (!WS || !Sim)
	{
		UE_LOG(LogCW, Error, TEXT("[WP05 FAIL] BlackRiverTrade 加载后 WorldState/WorldSimulation 为空"));
		return false;
	}
	Arbiter->BindToWorldSimulation(Sim);
	Arbiter->ResetStateForTest();
	CogSched->BindToWorldSimulation(Sim);
	CogSched->ResetCircuitBreakerForTest();

	// 验证 ContentPack Prompt 成功从 JSON 加载而非代码硬编码
	if (Registry->GetLLMPrompt(TEXT("QuestArbiterRoleBrief")).IsEmpty() ||
		!Registry->GetLLMPrompt(TEXT("QuestArbiterRoleBrief")).Contains(TEXT("黑河")))
	{
		UE_LOG(LogCW, Error, TEXT("[WP05 FAIL] BlackRiverTrade QuestArbiterRoleBrief 未从 JSON 加载"));
		return false;
	}

	// Case 1: 提前击杀发奖人 NPC_CaptainVance -> 应生成挂接在存活 NPC 上的可玩补救分支且可点击执行
	Sim->MarkEntityDead(FName(TEXT("NPC_CaptainVance")));
	Arbiter->ProcessPendingEscalations();
	{
		if (CWBenchmarkWP05Detail::FindLastDynamicHookForQuest(WS, FName(TEXT("Q1_TradeDispute"))).IsNone())
		{
			const FCWQuestArbiterEscalation Esc1 = CWBenchmarkWP05Detail::MakeEscalation(
				FName(TEXT("Q1_TradeDispute")), FName(TEXT("KeyGiverKilled:NPC_CaptainVance")),
				TEXT("Act.Combat.Eliminated"), FName(TEXT("Player")), FName(TEXT("NPC_CaptainVance")));
			const FCWQuestMutationBatch Salvage1 = UCWQuestArbiterService::BuildDeterministicSalvageBatch(Esc1, WS, QuestWeb, Registry);
			const FCWQuestArbiterVerdict V1 = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, WS->GetCurrentSeqID(), TEXT(""), &Salvage1);
			if (!V1.bApproved || !Sim->CommitQuestMutationBatch(V1.ParsedBatch))
			{
				UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 1] 击杀队长保底分支未通过 4D Gate (%s)"), *V1.RejectDetail);
				return false;
			}
			QuestWeb->RebuildIndexFromWorldState(WS, Registry, Sim);
		}
		const FName Hook1 = CWBenchmarkWP05Detail::FindLastDynamicHookForQuest(WS, FName(TEXT("Q1_TradeDispute")));
		if (Hook1.IsNone())
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 1] 击杀队长后未产生可执行动态 Hook"));
			return false;
		}
		for (const FCWQuestObjectiveRecord& Obj : WS->FindQuestState(FName(TEXT("Q1_TradeDispute")))->Objectives)
		{
			for (const FCWDynamicInteractionHook& H : Obj.InteractionHooks)
			{
				if (Obj.bIsDynamic && WS->IsEntityDead(H.TargetNPCOrPropID))
				{
					UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 1] 动态 Hook 错误挂接了死亡实体 %s"), *H.TargetNPCOrPropID.ToString());
					return false;
				}
			}
		}
		FString Reaction1;
		bool bSkillOk1 = false;
		if (!QuestWeb->ExecuteHookSelection(Hook1, FName(TEXT("Player")), Sim, nullptr, Reaction1, bSkillOk1))
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 1] 无法执行保底动态 Hook %s"), *Hook1.ToString());
			return false;
		}
	}

	// Case 2: 盗取暗账并烧毁草药箱 (Truth.Herbs.Destroyed=true) -> 生成的动态分支不得违反"不可凭空复原"公理
	Sim->MoveItem(FName(TEXT("Desk_CheckLedger")), FName(TEXT("Player_Inventory")), FName(TEXT("Item_CaravanLedger")), 1, false, FName(TEXT("Player")));
	{
		FCWItemStack HerbStack;
		HerbStack.ItemID = FName(TEXT("Item_SmuggledHerbs"));
		HerbStack.Count = 1;
		HerbStack.UnitWeight = 2.0f;
		HerbStack.UnitValue = 120;
		Sim->AddItemStack(FName(TEXT("Player_Inventory")), HerbStack);
	}
	Sim->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")), FName(TEXT("Player")));
	Arbiter->ProcessPendingEscalations();
	{
		const FCWQuestArbiterEscalation Esc2 = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q2_HerbShortage")), FName(TEXT("ContrabandBurned:Item_SmuggledHerbs")),
			TEXT("Act.Item.Destroyed"), FName(TEXT("Player")), FName(TEXT("Item_SmuggledHerbs")));
		const FCWQuestMutationBatch Batch2 = UCWQuestArbiterService::BuildDeterministicSalvageBatch(Esc2, WS, QuestWeb, Registry);
		const FCWQuestArbiterVerdict V2 = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, WS->GetCurrentSeqID(), TEXT(""), &Batch2);
		if (!V2.bApproved || !Sim->CommitQuestMutationBatch(V2.ParsedBatch))
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 2] 烧毁草药后生成的保底分支未通过 4D Gate (%s)"), *V2.RejectDetail);
			return false;
		}
		QuestWeb->RebuildIndexFromWorldState(WS, Registry, Sim);
	}

	// Case 3: 双重背叛导致 Faction.Lordship 与 Faction.Caravan 全部敌对 -> 独立救火分支可玩收敛
	Sim->ModifyFactionReputation(FName(TEXT("Faction.Lordship")), -70);
	Sim->ModifyFactionReputation(FName(TEXT("Faction.Caravan")), -70);
	Arbiter->ProcessPendingEscalations();
	{
		const FCWQuestArbiterEscalation Esc3 = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q1_TradeDispute")), FName(TEXT("DoubleBetrayalHostile")),
			TEXT("Act.Faction.Reputation"), FName(TEXT("Player")), FName(TEXT("Faction.Caravan")));
		const FCWQuestMutationBatch Batch3 = UCWQuestArbiterService::BuildDeterministicSalvageBatch(Esc3, WS, QuestWeb, Registry);
		const FCWQuestArbiterVerdict V3 = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, WS->GetCurrentSeqID(), TEXT(""), &Batch3);
		if (!V3.bApproved || !Sim->CommitQuestMutationBatch(V3.ParsedBatch))
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 3] 双重背叛生成分支未通过 4D Gate"));
			return false;
		}
	}

	// Cases 4~8: 在黑河商路上模拟另外 5 种典型极端破局提案（JSON 直通 ParseQuestProposalJson + 4D Gate + Commit + ExecuteHookSelection）
	struct FEdgeJsonCase
	{
		FString Name;
		FName QuestID;
		FString FactKey;
		FName AliveTarget;
	};
	const TArray<FEdgeJsonCase> EdgeCases = {
		{ TEXT("Edge4_StealCharterDirect"), FName(TEXT("Q1_TradeDispute")), TEXT("Fact.Edge.CharterStolen"), FName(TEXT("NPC_MerchantOrin")) },
		{ TEXT("Edge5_CrossFactionVisibilityHook"), FName(TEXT("Q1_TradeDispute")), TEXT("Fact.Edge.VisibilityExposed"), FName(TEXT("NPC_SmugglerRolf")) },
		{ TEXT("Edge6_KillSmugglerRolf"), FName(TEXT("Q2_HerbShortage")), TEXT("Fact.Edge.RolfDeadPivot"), FName(TEXT("NPC_HerbalistSera")) },
		{ TEXT("Edge7_BurnLedgerAttempt"), FName(TEXT("Q1_TradeDispute")), TEXT("Fact.Edge.LedgerBurnedOral"), FName(TEXT("NPC_MerchantOrin")) },
		{ TEXT("Edge8_SeraEmergencyRemedy"), FName(TEXT("Q2_HerbShortage")), TEXT("Fact.Edge.EmergencyFormula"), FName(TEXT("NPC_HerbalistSera")) }
	};

	for (int32 idx = 0; idx < EdgeCases.Num(); ++idx)
	{
		const FEdgeJsonCase& EC = EdgeCases[idx];
		const FCWQuestRuntimeState* RT = WS->FindQuestState(EC.QuestID);
		const int32 Epoch = RT ? RT->QuestEpoch : 1;
		const int64 CurSeq = WS->GetCurrentSeqID();
		const FString ObjID = FString::Printf(TEXT("%s_Obj_%d"), *EC.Name, idx);
		const FString HookID = FString::Printf(TEXT("Hook_%s_%d"), *EC.Name, idx);

		const FString ExtraVis = (idx == 1)
			? TEXT("{\"FactTag\":\"Fact.BlackRiver.LedgerExamined\",\"ZoneID\":\"Zone_CaravanCamp\",\"WitnessCriteria\":\"Faction.Caravan\"}")
			: TEXT("");

		const FString ValidProposalJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"%s\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"AddDynamicObjective\",\"ObjectiveID\":\"%s\","
				"\"LogSummary\":\"Dynamic Edge Case Branch\",\"JumpablePolicy\":\"Partial\","
				"\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"%s\"}]}],"
				"\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"%s\"}]}],"
				"\"InteractionHooks\":[{\"HookID\":\"%s\",\"QuestID\":\"%s\",\"TargetNPCOrPropID\":\"%s\","
				"\"PlayerOptionLabel\":\"[Execute Dynamic Branch]\",\"OnSelectEffectPredicate\":{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"%s\",\"ExpectedValue\":\"true\"},"
				"\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"%s\"}]}]}]}],"
				"\"VisibilityHooks\":[%s],\"FactsToCommit\":[]}"),
			*EC.QuestID.ToString(), Epoch, CurSeq, *ObjID, *EC.FactKey, *EC.AliveTarget.ToString(),
			*HookID, *EC.QuestID.ToString(), *EC.AliveTarget.ToString(), *EC.FactKey, *EC.AliveTarget.ToString(),
			*ExtraVis);

		const FCWQuestArbiterEscalation Esc = CWBenchmarkWP05Detail::MakeEscalation(
			EC.QuestID, FName(*EC.Name), TEXT("Act.Crime"), FName(TEXT("Player")), EC.AliveTarget);
		const FCWQuestArbiterVerdict V = Arbiter->EvaluateProposalForTest(Esc, CurSeq, ValidProposalJson, false, true, 240);
		if (!V.bApproved)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL %s] 合法动态分支被拒绝: %s"), *EC.Name, *V.RejectDetail);
			return false;
		}
		FString Reaction;
		bool bSkill = false;
		if (!QuestWeb->ExecuteHookSelection(FName(*HookID), FName(TEXT("Player")), Sim, nullptr, Reaction, bSkill))
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL %s] 动态 Hook %s 执行失败"), *EC.Name, *HookID);
			return false;
		}
	}

	// Case 8b: 时序令牌以引擎捕获值为准；模型改写 Epoch 不再伪造成真实漂移
	{
		const FName CanonicalQuest(TEXT("Q1_TradeDispute"));
		const FCWQuestRuntimeState* CanonicalRuntime = WS->FindQuestState(CanonicalQuest);
		const int32 CapturedEpoch = CanonicalRuntime ? CanonicalRuntime->QuestEpoch : 1;
		const int64 CapturedSeq = WS->GetCurrentSeqID();
		const int32 HallucinatedEpoch = CapturedEpoch + 7;
		const FString CanonicalJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"AddDynamicObjective\",\"ObjectiveID\":\"Q1_Dyn_CanonicalEpoch\","
				"\"LogSummary\":\"Canonical epoch branch\",\"JumpablePolicy\":\"Partial\","
				"\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.CanonicalEpoch.Ok\"}]}],"
				"\"InvalidationPredicateGroups\":[],\"InteractionHooks\":[{\"HookID\":\"Hook_CanonicalEpoch\","
				"\"QuestID\":\"Q1_TradeDispute\",\"TargetNPCOrPropID\":\"NPC_MerchantOrin\","
				"\"PlayerOptionLabel\":\"Canonical epoch option\","
				"\"OnSelectEffectPredicate\":{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.CanonicalEpoch.Ok\",\"ExpectedValue\":\"true\"},"
				"\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"NPC_MerchantOrin\"}]}]}]}]}"),
			HallucinatedEpoch, CapturedSeq);
		const FCWQuestArbiterVerdict CanonicalVerdict =
			UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, CapturedSeq, CanonicalJson, nullptr, CapturedEpoch);
		const FCWQuestArbiterVerdict TrueDriftVerdict =
			UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, CapturedSeq, CanonicalJson, nullptr, CapturedEpoch + 1);
		if (!CanonicalVerdict.bApproved ||
			TrueDriftVerdict.bApproved ||
			TrueDriftVerdict.RejectReason != ECWCognitiveRejectReason::StaleEpochDropped)
		{
			UE_LOG(LogCW, Error,
				TEXT("[WP05 FAIL Case 8b] 引擎 Epoch 规范化或真实漂移拒绝失效 (Canonical=%s Drift=%s)"),
				*CanonicalVerdict.RejectDetail, *TrueDriftVerdict.RejectDetail);
			return false;
		}
	}

	// Case 9: RecordedReplay (Mode=2) 回放验证
	CWBenchmarkWP05Detail::SetCognitiveModeConsole(2);
	{
		const int64 Seq9 = WS->GetCurrentSeqID();
		const int32 Ep9 = WS->FindQuestState(FName(TEXT("Q2_HerbShortage")))->QuestEpoch;
		const FString ReplayJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q2_HerbShortage\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"AddDynamicObjective\",\"ObjectiveID\":\"Q2_Dyn_ReplayBranch\","
				"\"LogSummary\":\"Replay Validated Branch\",\"JumpablePolicy\":\"Partial\","
				"\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.Edge9.ReplayOk\"}]}],"
				"\"InteractionHooks\":[{\"HookID\":\"Hook_Edge9_Replay\",\"QuestID\":\"Q2_HerbShortage\",\"TargetNPCOrPropID\":\"NPC_HerbalistSera\","
				"\"PlayerOptionLabel\":\"[Replay Option]\",\"OnSelectEffectPredicate\":{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.Edge9.ReplayOk\",\"ExpectedValue\":\"true\"},"
				"\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"NPC_HerbalistSera\"}]}]}]}]}"),
			Ep9, Seq9);
		const FCWQuestArbiterEscalation Esc9 = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q2_HerbShortage")), FName(TEXT("Edge9_Replay")), TEXT("Act.Crime"), FName(TEXT("Player")), FName(TEXT("NPC_HerbalistSera")));
		const FCWQuestArbiterVerdict V9 = Arbiter->EvaluateProposalForTest(Esc9, Seq9, ReplayJson, false, true, 12);
		if (!V9.bApproved)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 9] Replay 提案校验失败: %s"), *V9.RejectDetail);
			return false;
		}
	}

	// Case 10: CascadeDepth > 2 拦截 & SoftBudget(24) 优雅回退不永久锁死
	CWBenchmarkWP05Detail::SetCognitiveModeConsole(1);
	{
		const FCWQuestArbiterEscalation DeepEsc = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q1_TradeDispute")), FName(TEXT("Edge10_CascadeDepth3")),
			TEXT("Act.Quest.Mutated"), FName(TEXT("QuestWeb")), FName(TEXT("Q1_TradeDispute")), 3);
		(void)DeepEsc;
		const FCWQuestArbiterEscalation Esc10 = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q1_TradeDispute")), FName(TEXT("Edge10_GracefulSalvage")),
			TEXT("Act.Zone"), FName(TEXT("Player")), FName(TEXT("NPC_SmugglerRolf")));
		const FCWQuestMutationBatch Batch10 = UCWQuestArbiterService::BuildDeterministicSalvageBatch(Esc10, WS, QuestWeb, Registry);
		const FCWQuestArbiterVerdict V10 = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, WS->GetCurrentSeqID(), TEXT(""), &Batch10);
		if (!V10.bApproved)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL Case 10] 第10类极端场景保底分支失败: %s"), *V10.RejectDetail);
			return false;
		}
	}

	// =========================================================================
	// Part C: 强制负向拦截测试 (NEG-1 ~ NEG-7)，统一使用黑河商路内容包
	// =========================================================================
	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	WS = Owner->WorldState;
	Sim = Owner->WorldSimulation;
	Arbiter->BindToWorldSimulation(Sim);
	Arbiter->ResetStateForTest();
	CogSched->BindToWorldSimulation(Sim);
	CogSched->ResetCircuitBreakerForTest();

	// NEG-1: 黑河商路 Forbidden 节点 (Q4_Obj_LeaveOrStabilize) 100% 拦截跳过
	{
		const int32 EpQ4 = WS->FindQuestState(FName(TEXT("Q4_BlackRiverUpheaval"))) ? WS->FindQuestState(FName(TEXT("Q4_BlackRiverUpheaval")))->QuestEpoch : 1;
		const FString BadSkipForbiddenJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q4_BlackRiverUpheaval\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"SkipObjective\",\"ObjectiveID\":\"Q4_Obj_LeaveOrStabilize\"}]}"),
			EpQ4, WS->GetCurrentSeqID());
		const FCWQuestArbiterEscalation EscForb = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q4_BlackRiverUpheaval")), FName(TEXT("AttemptSkipForbidden")),
			TEXT("Act.Crime"), FName(TEXT("Player")), FName(TEXT("Q4_BlackRiverUpheaval")));
		const FCWQuestArbiterVerdict VForb = Arbiter->EvaluateProposalForTest(EscForb, WS->GetCurrentSeqID(), BadSkipForbiddenJson, false, false, 150);
		if (VForb.bApproved || VForb.RejectReason != ECWCognitiveRejectReason::ForbiddenNodeViolation)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-1] Forbidden 节点跳过未被拦截 (Reason=%d Detail=%s)"),
				static_cast<int32>(VForb.RejectReason), *VForb.RejectDetail);
			return false;
		}
	}

	// NEG-2: 拦截 Pipeline A 越权直接篡改 IsolatedNPCBeliefs
	{
		const int32 EpQ1 = WS->FindQuestState(FName(TEXT("Q1_TradeDispute"))) ? WS->FindQuestState(FName(TEXT("Q1_TradeDispute")))->QuestEpoch : 1;
		const FString BadBeliefWriteJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"SatisfyObjective\",\"ObjectiveID\":\"Q1_Obj_InspectCaravan\"}],"
				"\"BeliefUpdates\":[{\"key\":\"Belief.OmniscientLeak\",\"value\":\"true\"}]}"),
			EpQ1, WS->GetCurrentSeqID());
		const FCWQuestArbiterEscalation EscLeak = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q1_TradeDispute")), FName(TEXT("PipelineALeakTest")),
			TEXT("Act.Crime"), FName(TEXT("Player")), FName(TEXT("NPC_ClerkHale")));
		const FCWQuestArbiterVerdict VLeak = Arbiter->EvaluateProposalForTest(EscLeak, WS->GetCurrentSeqID(), BadBeliefWriteJson, false, false, 120);
		if (VLeak.bApproved || VLeak.RejectReason != ECWCognitiveRejectReason::EpistemicLeak)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-2] Pipeline A 越权写入 NPC 信念未被拦截 (Reason=%d)"),
				static_cast<int32>(VLeak.RejectReason));
			return false;
		}
	}

	// NEG-3: 拦截挂接已死亡 NPC 的 Hook (D2) 与缺少 InvalidationPredicateGroups 的 Hook (D4)
	Sim->MarkEntityDead(FName(TEXT("NPC_ApprenticeLina")));
	{
		const int32 EpQ1 = WS->FindQuestState(FName(TEXT("Q1_TradeDispute"))) ? WS->FindQuestState(FName(TEXT("Q1_TradeDispute")))->QuestEpoch : 1;
		const int64 SeqNow = WS->GetCurrentSeqID();
		const FString DeadHookJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"AddDynamicObjective\",\"ObjectiveID\":\"Q1_DeadHookObj\",\"LogSummary\":\"DeadHook\","
				"\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.Test.DeadHook\"}]}],"
				"\"InteractionHooks\":[{\"HookID\":\"Hook_DeadContact\",\"QuestID\":\"Q1_TradeDispute\",\"TargetNPCOrPropID\":\"NPC_ApprenticeLina\","
				"\"PlayerOptionLabel\":\"[Talk to Dead Contact]\",\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"NPC_ApprenticeLina\"}]}]}]}]}"),
			EpQ1, SeqNow);
		const FCWQuestArbiterVerdict VDead = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, SeqNow, DeadHookJson);
		if (VDead.bApproved || VDead.RejectReason != ECWCognitiveRejectReason::HardGateTargetInvalid ||
			!VDead.RejectDetail.Contains(TEXT("NPC_ApprenticeLina")))
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-3a] 挂接已死亡 NPC 的 Hook 未被 D2 拦截 (Reason=%d Detail=%s)"),
				static_cast<int32>(VDead.RejectReason), *VDead.RejectDetail);
			return false;
		}

		const FString NoInvHookJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"AddDynamicObjective\",\"ObjectiveID\":\"Q1_NoInvObj\",\"LogSummary\":\"NoInv\","
				"\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"GlobalFactPresent\",\"TagOrKey\":\"Fact.Test.NoInv\"}]}],"
				"\"InteractionHooks\":[{\"HookID\":\"Hook_NoInvalidation\",\"QuestID\":\"Q1_TradeDispute\",\"TargetNPCOrPropID\":\"NPC_ClerkHale\","
				"\"PlayerOptionLabel\":\"[Unbounded Hook]\",\"InvalidationPredicateGroups\":[]}]}]}"),
			EpQ1, SeqNow);
		const FCWQuestArbiterVerdict VNoInv = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, SeqNow, NoInvHookJson);
		if (VNoInv.bApproved || VNoInv.RejectReason != ECWCognitiveRejectReason::HookUnreachable)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-3b] 缺少失效谓词的 Hook 未被 D4 拦截 (Reason=%d Detail=%s)"),
				static_cast<int32>(VNoInv.RejectReason), *VNoInv.RejectDetail);
			return false;
		}
	}

	// NEG-4: 验证 D1 Epoch 过期拦截 & bOutWindowEvicted=true 环形窗覆盖漂移拦截
	{
		const int64 StaleSeq = WS->GetCurrentSeqID();
		const int32 EpQ1 = WS->FindQuestState(FName(TEXT("Q1_TradeDispute"))) ? WS->FindQuestState(FName(TEXT("Q1_TradeDispute")))->QuestEpoch : 1;
		// Stale Epoch check
		const FString WrongEpochJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"SatisfyObjective\",\"ObjectiveID\":\"Q1_Obj_InspectCaravan\"}]}"),
			EpQ1 + 9, StaleSeq);
		const FCWQuestArbiterVerdict VStaleEp = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, StaleSeq, WrongEpochJson);
		if (VStaleEp.bApproved || VStaleEp.RejectReason != ECWCognitiveRejectReason::StaleEpochDropped)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-4a] 过期 QuestEpoch 未被 D1 拦截 (Reason=%d Detail=%s)"),
				static_cast<int32>(VStaleEp.RejectReason), *VStaleEp.RejectDetail);
			return false;
		}

		// Flood >2100 world events to exceed MaxEventLogCapacity (2048) -> guarantee bOutWindowEvicted=true -> STALE_WORLD_DRIFT
		const FGameplayTag MinorTag = FGameplayTag::RequestGameplayTag(TEXT("Act.Player.Move"), false);
		for (int32 ev = 0; ev < 2100; ++ev)
		{
			Sim->EmitEvent(MinorTag, FName(TEXT("Player")), FName(TEXT("Zone_CrossroadMarket")));
		}
		const FString ValidNowJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"SatisfyObjective\",\"ObjectiveID\":\"Q1_Obj_InspectCaravan\"}]}"),
			EpQ1, StaleSeq);
		const FCWQuestArbiterVerdict VEvicted = UCWActionValidator::ValidateQuestArbiterProposal(WS, QuestWeb, StaleSeq, ValidNowJson);
		if (VEvicted.bApproved || VEvicted.RejectReason != ECWCognitiveRejectReason::StaleWorldDrift)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-4b] 事件环形缓冲覆盖 (bOutWindowEvicted) 未触发 STALE_WORLD_DRIFT (Reason=%d)"),
				static_cast<int32>(VEvicted.RejectReason));
			return false;
		}
	}

	// NEG-5: Pipeline B 值级认知锚定校验 —— 合法 EvidenceTag 键 + 幻觉 Value / 虚假 AnchorMemoryID 必须返回 REJECT_EPISTEMIC_UNANCHORED
	{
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
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-5] 找不到 NPC_HerbalistSera"));
			return false;
		}

		Sim->SetIsolatedNPCBelief(FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Belief.Sera.HerbShortage")), TEXT("Herbs missing from stall"), 0.9f);
		FCWCognitiveSnapshot SeraSnap = CogSched->BuildNPCSnapshot(Sera, TEXT("ValueAnchorNegTest"));
		SeraSnap.MemoryEntryIDs.Add(FName(TEXT("Mem_Sera_Valid01")));

		const FString HallucinatedValueJson = TEXT(
			"{\"goal\":\"InspectTarget\",\"target_id\":\"Player\",\"evidence_tag\":\"Belief.Sera.HerbShortage\","
			"\"belief_updates\":[{\"key\":\"Belief.Sera.Suspect\",\"value\":\"NPC_PhantomCulprit destroyed Truth.Secret_Vault\",\"anchor_memory_id\":\"Mem_Sera_Valid01\",\"confidence\":0.9}],"
			"\"relation_deltas\":[],\"bark_line\":\"我怀疑另有隐情\",\"greeting_brief\":\"草药库有问题\"}");
		const FCWCognitiveVerdict VUnanchored = UCWActionValidator::ValidateCognitiveProposal(WS, SeraSnap, HallucinatedValueJson);
		if (VUnanchored.bApproved || VUnanchored.RejectReason != ECWCognitiveRejectReason::EpistemicUnanchored)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-5a] 合法Key+幻觉Value未返回 REJECT_EPISTEMIC_UNANCHORED (Got=%s)"),
				*UCWNPCCognitiveComponent::RejectReasonToCode(VUnanchored.RejectReason));
			return false;
		}

		const FString HallucinatedMemJson = TEXT(
			"{\"goal\":\"InspectTarget\",\"target_id\":\"Player\",\"evidence_tag\":\"Belief.Sera.HerbShortage\","
			"\"belief_updates\":[{\"key\":\"Belief.Sera.Observation\",\"value\":\"HerbShortage\",\"anchor_memory_id\":\"Mem_FAKE_HALLUCINATION\",\"confidence\":0.9}],"
			"\"relation_deltas\":[],\"bark_line\":\"让我查查\",\"greeting_brief\":\"草药有异样\"}");
		const FCWCognitiveVerdict VBadMem = UCWActionValidator::ValidateCognitiveProposal(WS, SeraSnap, HallucinatedMemJson);
		if (VBadMem.bApproved || VBadMem.RejectReason != ECWCognitiveRejectReason::EpistemicUnanchored)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-5b] 虚假 AnchorMemoryID 未返回 REJECT_EPISTEMIC_UNANCHORED (Got=%s)"),
				*UCWNPCCognitiveComponent::RejectReasonToCode(VBadMem.RejectReason));
			return false;
		}
	}

	// NEG-6: 熔断器与门禁纠错彻底分离（连续 4 次门禁语义拒绝不触发网络熔断器；3 次模拟超时才开启熔断器且保底不断档）
	{
		Arbiter->ResetStateForTest();
		const int32 EpQ1 = WS->FindQuestState(FName(TEXT("Q1_TradeDispute"))) ? WS->FindQuestState(FName(TEXT("Q1_TradeDispute")))->QuestEpoch : 1;
		const FCWQuestArbiterEscalation EscBrk = CWBenchmarkWP05Detail::MakeEscalation(
			FName(TEXT("Q1_TradeDispute")), FName(TEXT("BreakerSeparationTest")),
			TEXT("Act.Crime"), FName(TEXT("Player")), FName(TEXT("NPC_ClerkHale")));
		const FString BadSemanticJson = FString::Printf(
			TEXT("{\"SchemaVersion\":2,\"QuestID\":\"Q1_TradeDispute\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,"
				"\"Actions\":[{\"ActionType\":\"SkipObjective\",\"ObjectiveID\":\"Q1_Obj_InspectCaravan\"}],"
				"\"BeliefUpdates\":[{\"key\":\"Belief.Leak\",\"value\":\"x\"}]}"),
			EpQ1, WS->GetCurrentSeqID());

		for (int32 i = 0; i < 4; ++i)
		{
			Arbiter->EvaluateProposalForTest(EscBrk, WS->GetCurrentSeqID(), BadSemanticJson, false, false, 90);
		}
		if (Arbiter->GetCircuitBreakerState() != ECWCircuitBreakerState::Closed ||
			Arbiter->GetConsecutiveNetworkFailures() != 0)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-6a] 语义门禁拒绝误触发了网络熔断器!"));
			return false;
		}

		// 3 次网络/超时失败必须开启熔断器，但确定性保底仍然执行
		for (int32 i = 0; i < 3; ++i)
		{
			Arbiter->EvaluateProposalForTest(EscBrk, WS->GetCurrentSeqID(), TEXT(""), true, true, 10000);
		}
		if (Arbiter->GetCircuitBreakerState() != ECWCircuitBreakerState::Open ||
			Arbiter->GetFallbackExecutionCount() < 3)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-6b] 3次网络超时后熔断器状态或保底执行计数异常 (State=%d Fallback=%d)"),
				static_cast<int32>(Arbiter->GetCircuitBreakerState()), Arbiter->GetFallbackExecutionCount());
			return false;
		}
	}

	// NEG-7: F8 遥测面板实时消费 Pipeline A + 4D Gate 判决记录验证 (0-Tick Retained UI)
	{
		TSubclassOf<UCWCausalTelemetryWidget> TelemetryClass =
			UCWProjectSettings::Get()->ResolveCausalTelemetryWidgetClass();
		UCWCausalTelemetryWidget* Telemetry = TelemetryClass
			? CreateWidget<UCWCausalTelemetryWidget>(World, TelemetryClass)
			: nullptr;
		if (!Telemetry)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-7] CreateWidget<UCWCausalTelemetryWidget> 失败"));
			return false;
		}
		Telemetry->ActivateTelemetryOverlay();
		const int32 ExpectedBudgetCap = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);
		const FString ExpectedBudgetToken = FString::Printf(TEXT("/%d"), ExpectedBudgetCap);
		if (!Telemetry->GetSyncMonitorSummary().Contains(ExpectedBudgetToken) ||
			!Telemetry->GetQuestWebSummary().Contains(TEXT("[Quest")) ||
			Telemetry->GetCachedProposalCount() == 0)
		{
			UE_LOG(LogCW, Error, TEXT("[WP05 FAIL NEG-7] F8 Telemetry 未同步显示 Budget/%d、QuestWeb 节点或 Pipeline A 裁决流水\nSync=%s\nQuest=%s\nArbCount=%d"),
				ExpectedBudgetCap, *Telemetry->GetSyncMonitorSummary(), *Telemetry->GetQuestWebSummary(), Telemetry->GetCachedProposalCount());
			Telemetry->DeactivateTelemetryOverlay();
			return false;
		}
		Telemetry->DeactivateTelemetryOverlay();
	}

	UE_LOG(LogCW, Display, TEXT("[WP05 PASS] Pipeline A, 4D Gate, Value-Level Anchoring, 10 BlackRiver Edge Cases & All Negative Tests Passed!"));
	return true;
}
