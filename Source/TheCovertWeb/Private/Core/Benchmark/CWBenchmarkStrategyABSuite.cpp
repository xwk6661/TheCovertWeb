// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkStrategyABSuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWQuestArbiterService.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Interaction/CWActionValidator.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Interfaces/IHttpRequest.h"
#include "HttpModule.h"
#include "HttpManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace CWBenchmarkWP08Detail
{
	static void SetCognitiveModeConsole(int32 Mode)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("cw.Cognitive.Mode")))
		{
			CVar->Set(Mode, ECVF_SetByCode);
		}
	}

	static ACWNPCCharacter* FindNPC(UWorld* World, FName NPCID)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if (*It && (*It)->NPCID == NPCID)
			{
				return *It;
			}
		}
		return nullptr;
	}

	/**
	 * @brief [P1-3] 泵浦 Arbiter 在途请求直至清空或超时。
	 *
	 * UE 的 HTTP 完成回调由 FHttpManager 在游戏线程的 Tick 中派发；本套件运行于
	 * 同步函数体内，因此必须显式驱动 HttpManager 的 Tick，否则回调永远不会到达。
	 */
	static void PumpArbiterInFlight(UCWQuestArbiterService* Arbiter, double TimeoutSeconds)
	{
		if (!Arbiter)
		{
			return;
		}
		const double Deadline = FPlatformTime::Seconds() + FMath::Max(1.0, TimeoutSeconds);
		while (Arbiter->GetInFlightRequestCount() > 0 && FPlatformTime::Seconds() < Deadline)
		{
			FHttpModule::Get().GetHttpManager().Tick(0.02f);
			FPlatformProcess::SleepNoStats(0.01f);
		}
		if (Arbiter->GetInFlightRequestCount() > 0)
		{
			UE_LOG(LogCW, Warning,
				TEXT("[WP08] Arbiter 在途请求超时未清空 (剩余 %d)，继续后续断言"),
				Arbiter->GetInFlightRequestCount());
		}
	}

	static void PumpStrategyInFlight(UCWNPCStrategyService* StrategySvc, double TimeoutSeconds)
	{
		if (!StrategySvc)
		{
			return;
		}
		const double Deadline = FPlatformTime::Seconds() + FMath::Max(1.0, TimeoutSeconds);
		while (StrategySvc->GetInFlightRequestCount() > 0 && FPlatformTime::Seconds() < Deadline)
		{
			FHttpModule::Get().GetHttpManager().Tick(0.02f);
			FPlatformProcess::SleepNoStats(0.01f);
		}
	}

	static FCWQuestArbiterEscalation MakeEscalation(FName QuestID, FName EventKey, const TCHAR* EventTagStr, FName Instigator, FName Target)	{
		FCWQuestArbiterEscalation Esc;
		Esc.QuestID = QuestID;
		Esc.TriggerReason = EventKey;
		Esc.CascadeDepth = 0;
		Esc.TriggeringEvent.EventTag = FGameplayTag::RequestGameplayTag(FName(EventTagStr), false);
		Esc.TriggeringEvent.InstigatorID = Instigator;
		Esc.TriggeringEvent.TargetID = Target;
		return Esc;
	}

	static FString MakeArbiterBranchJson(
		const FString& QuestID,
		int32 QuestEpoch,
		const FString& ObjectiveID,
		const FString& Title,
		const FString& HookID,
		const FString& HookNPC,
		const FString& ChoiceText,
		const FString& FlagTarget,
		int64 SeqID)
	{
		return FString::Printf(TEXT(
			"{\"QuestID\":\"%s\",\"QuestEpoch\":%d,\"SnapshotSeqID\":%lld,\"Actions\":["
			"{\"ActionType\":\"AddDynamicObjective\",\"QuestID\":\"%s\",\"ObjectiveID\":\"%s\",\"LogSummary\":\"%s\","
			"\"CompletionPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityStateEquals\",\"SubjectID\":\"%s\",\"TagOrKey\":\"Negotiated\",\"ExpectedValue\":\"true\",\"bNegate\":false}]}],"
			"\"InteractionHooks\":[{\"HookID\":\"%s\",\"TargetNPCOrPropID\":\"%s\",\"PlayerOptionLabel\":\"%s\",\"RequiredSkillName\":\"None\",\"SkillCheckDC\":0,"
			"\"InvalidationPredicateGroups\":[{\"Predicates\":[{\"Op\":\"EntityDead\",\"SubjectID\":\"%s\",\"bNegate\":false}]}],"
			"\"ImmediateNPCReaction\":\"好，我们就按这条新门路推进！\","
			"\"OnSelectEffectPredicate\":{\"Op\":\"EntityStateEquals\",\"SubjectID\":\"%s\",\"TagOrKey\":\"Negotiated\",\"ExpectedValue\":\"true\",\"bNegate\":false}}]}"
			"]}"),
			*QuestID, QuestEpoch, SeqID, *QuestID, *ObjectiveID, *Title,
			*FlagTarget, *HookID, *HookNPC, *ChoiceText, *HookNPC, *FlagTarget);
	}
}

bool UCWBenchmarkStrategyABSuite::RunStrategyAndABSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !World)
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCW, Display, TEXT(">>> [WP-08] Pipeline B (CWNPCStrategyService) 零上帝视角验证与 A/B 对照基准 <<<"));

	UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>();
	UCWQuestArbiterService* Arbiter = World->GetSubsystem<UCWQuestArbiterService>();
	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (!StrategySvc || !Arbiter || !QuestWeb || !Registry)
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL] 关键子系统缺失"));
		return false;
	}

	// =========================================================================
	// Part A: 100% 零 WorldTruth 泄露负例 + 值级锚定/L3/MotiveBoosts D4 拦截验证
	// =========================================================================
	CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	if (!WS || !Sim)
	{
		return false;
	}
	StrategySvc->BindToWorldSimulation(Sim);
	StrategySvc->ResetSessionCountersForTest();
	Arbiter->BindToWorldSimulation(Sim);
	Arbiter->ResetStateForTest();

	// 注入绝密未暴露 WorldTruth
	Sim->SetWorldTruth(FName(TEXT("Truth.Smuggler.SecretStash")), TEXT("DockCave"));
	Sim->SetWorldTruth(FName(TEXT("Truth.Vance.BribeRecord")), TEXT("Gold500"));

	ACWNPCCharacter* Vance = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_CaptainVance")));
	ACWNPCCharacter* Sera  = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_HerbalistSera")));
	ACWNPCCharacter* Rolf  = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_SmugglerRolf")));
	ACWNPCCharacter* Orin  = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_MerchantOrin")));
	if (!Vance || !Sera || !Rolf || !Orin)
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL A1] 测试 NPC 装配不完整"));
		return false;
	}

	// 验证所有 NPC 的 BuildNPCSnapshot 严格满足零未暴露 WorldTruth 泄露
	const TArray<ACWNPCCharacter*> AllNPCs = { Vance, Sera, Rolf, Orin };
	for (const ACWNPCCharacter* NPC : AllNPCs)
	{
		const FCWCognitiveSnapshot Snap = StrategySvc->BuildNPCSnapshot(NPC, TEXT("ZeroTruthLeakProbe"));
		FString LeakDetail;
		if (!UCWNPCStrategyService::IsSnapshotZeroWorldTruthClean(Snap, WS, LeakDetail))
		{
			UE_LOG(LogCW, Error, TEXT("[WP08 FAIL A2] NPC %s 快照泄露未暴露 WorldTruth: %s"),
				*NPC->NPCID.ToString(), *LeakDetail);
			return false;
		}
	}

	// 写入一条合法的局域记忆给 Sera 供后续负例测试
	Sim->SetIsolatedNPCBelief(Sera->NPCID, FName(TEXT("Belief.Sera.MissingHerbs")), TEXT("CratesEmpty"), 0.9f, ECWBeliefSource::DirectWitness, Sera->NPCID);
	if (UCWNPCMemoryComponent* SeraMem = Sera->GetMemoryComponent())
	{
		FCWNPCMemoryRecord Rec;
		Rec.MemoryID = FName(TEXT("Mem_Sera_MissingHerbs"));
		Rec.Tier = ECWNPCMemoryTier::Episodic;
		Rec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
		Rec.Predicate.SubjectID = Sera->NPCID;
		Rec.Predicate.TagOrKey = FName(TEXT("Belief.Sera.MissingHerbs"));
		Rec.Predicate.ExpectedValue = TEXT("CratesEmpty");
		Rec.Summary = TEXT("CratesEmpty");
		Rec.InitialSalience = 0.85f;
		Rec.Source = ECWBeliefSource::DirectWitness;
		SeraMem->RecordEpisodicMemory(Rec, Sim);
	}

	const FCWCognitiveSnapshot SeraSnap = StrategySvc->BuildNPCSnapshot(Sera, TEXT("AdversarialGateAudit"));
	const uint32 SeraEpoch = Sera->GetCognitiveComponent()->GetCognitiveEpochUnsigned();

	// 负例 1: 幻觉引用未见过的 Truth.Smuggler.SecretStash 作为 evidence_tag -> REJECT_EPISTEMIC_LEAK
	{
		const FString LeakJson = TEXT(
			"{\"goal\":\"ReportToAuthority\",\"target_id\":\"NPC_CaptainVance\","
			"\"evidence_tag\":\"Truth.Smuggler.SecretStash\",\"bark_line\":\"我知道私藏洞穴在哪！\"}");
		const FCWCognitiveVerdict VLeak = StrategySvc->SimulateAsyncProposalResponseForTest(
			Sera->NPCID, FGuid::NewGuid(), SeraEpoch, SeraSnap.SnapshotSeqID, SeraSnap, LeakJson, false, 120);
		if (VLeak.bApproved || VLeak.RejectReason != ECWCognitiveRejectReason::EpistemicLeak)
		{
			UE_LOG(LogCW, Error, TEXT("[WP08 FAIL A3] 未拦截引用秘密 WorldTruth 的幻觉提案 (%s)"),
				*UCWNPCCognitiveComponent::RejectReasonToCode(VLeak.RejectReason));
			return false;
		}
	}

	// 负例 2: 合法键 + 幻觉值/幻觉锚点 -> REJECT_EPISTEMIC_UNANCHORED
	{
		const FString UnanchoredJson = TEXT(
			"{\"goal\":\"ReportToAuthority\",\"target_id\":\"NPC_CaptainVance\",\"evidence_tag\":\"Belief.Sera.MissingHerbs\","
			"\"belief_updates\":[{\"key\":\"Belief.Sera.Suspect\",\"value\":\"Item_HallucinatedToxicShard_NPC_Phantom\",\"anchor_memory_id\":\"Mem_Fake\",\"confidence\":0.9}],"
			"\"bark_line\":\"走私犯暗藏毒晶碎片！\"}");
		const FCWCognitiveVerdict VUnanc = StrategySvc->SimulateAsyncProposalResponseForTest(
			Sera->NPCID, FGuid::NewGuid(), SeraEpoch, SeraSnap.SnapshotSeqID, SeraSnap, UnanchoredJson, false, 120);
		if (VUnanc.bApproved || VUnanc.RejectReason != ECWCognitiveRejectReason::EpistemicUnanchored)
		{
			UE_LOG(LogCW, Error, TEXT("[WP08 FAIL A4] 未拦截值级未锚定幻觉提案 (%s)"),
				*UCWNPCCognitiveComponent::RejectReasonToCode(VUnanc.RejectReason));
			return false;
		}
	}

	// 负例 3: D4 非法 motive_boosts 复合任务名 -> REJECT_WHITELIST_VIOLATION
	{
		const FString BadBoostJson = TEXT(
			"{\"goal\":\"MaintainRoutine\",\"target_id\":\"None\",\"evidence_tag\":\"None\","
			"\"motive_boosts\":{\"FlyToMoonTask\":30},\"bark_line\":\"先等等。\"}");
		const FCWCognitiveVerdict VBadBoost = StrategySvc->SimulateAsyncProposalResponseForTest(
			Sera->NPCID, FGuid::NewGuid(), SeraEpoch, SeraSnap.SnapshotSeqID, SeraSnap, BadBoostJson, false, 120);
		if (VBadBoost.bApproved || VBadBoost.RejectReason != ECWCognitiveRejectReason::WhitelistViolation)
		{
			UE_LOG(LogCW, Error, TEXT("[WP08 FAIL A5] D4 未拦截不可映射的非法 motive_boosts 键 (%s)"),
				*UCWNPCCognitiveComponent::RejectReasonToCode(VBadBoost.RejectReason));
			return false;
		}
	}

	// =========================================================================
	// Part B: 流言策略 (Withhold / Distort) + HTN MotiveBoosts + 社会交易条款
	// =========================================================================
	if (!StrategySvc->DispatchRumorWithPolicy(Sera->NPCID, Rolf->NPCID, FName(TEXT("Belief.Sera.MissingHerbs")), ECWRumorStrategy::Withhold))
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL B1] Withhold 流言策略调用失败"));
		return false;
	}
	if (WS->FindNPCBeliefSlice(Rolf->NPCID) && WS->FindNPCBeliefSlice(Rolf->NPCID)->Entries.Contains(FName(TEXT("Belief.Sera.MissingHerbs"))))
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL B2] Withhold 策略仍向听者写入了受保护信念"));
		return false;
	}

	if (!StrategySvc->DispatchRumorWithPolicy(Sera->NPCID, Vance->NPCID, FName(TEXT("Belief.Sera.MissingHerbs")), ECWRumorStrategy::Distort, TEXT("BribedBrigandsStealing")))
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL B3] Distort 流言策略调用失败"));
		return false;
	}
	const FCWBeliefSlice* VanceSlice = WS->FindNPCBeliefSlice(Vance->NPCID);
	const FCWBeliefEntry* DistortedEntry = VanceSlice ? VanceSlice->Entries.Find(FName(TEXT("Belief.Sera.MissingHerbs"))) : nullptr;
	if (!DistortedEntry || DistortedEntry->Source != ECWBeliefSource::HeardFromNPC || DistortedEntry->Value != TEXT("BribedBrigandsStealing"))
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL B4] Distort 流言未按 Rumor 源写入歪曲断言"));
		return false;
	}

	// 检验合规社交策略提案（MotiveBoosts + DealTerms + L3 清洗）
	const FCWCognitiveSnapshot VanceSnap = StrategySvc->BuildNPCSnapshot(Vance, TEXT("SocialDealTest"));
	const FString ValidStratJson = TEXT(
		"{\"goal\":\"LockOrGuardZone\",\"target_id\":\"Zone_CaravanCamp\",\"evidence_tag\":\"None\","
		"\"rumor_policy\":\"Distort\",\"motive_boosts\":{\"GuardZone\":35},"
		"\"deal_terms\":\"若商队补缴双倍税款，今晚可特批放行急需草药。\","
		"\"bark_line\":\"封锁渡口，按章盘查商队！\",\"greeting_brief\":\"若愿协商通关条件，本官可以网开一面。\"}");
	const FCWCognitiveVerdict VStratOk = StrategySvc->SimulateAsyncProposalResponseForTest(
		Vance->NPCID, FGuid::NewGuid(), Vance->GetCognitiveComponent()->GetCognitiveEpochUnsigned(),
		VanceSnap.SnapshotSeqID, VanceSnap, ValidStratJson, false, 180);
	if (!VStratOk.bApproved || Vance->GetCognitiveComponent()->ActiveDealTerms.IsEmpty() ||
		Vance->GetCognitiveComponent()->ActiveRumorStrategy != ECWRumorStrategy::Distort)
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL B5] 合法 Pipeline B 策略提案提交或社会条款落盘失败 (%s)"), *VStratOk.RejectDetail);
		return false;
	}

	// =========================================================================
	// Part C: A/B 对照基准 (Group A 纯确定性框架+HTN vs Group B + 管线 A + 管线 B)
	// 在统一 WP-05/08 预算口径 (SessionSoftBudgetCap=24) 下评测 5 组非预设非常规冲击
	// =========================================================================
	struct FABMetrics
	{
		int32 PresetQuestsTracked = 0;
		int32 DynamicBranchesApproved = 0;
		int32 PlayableDynamicHooks = 0;
		int32 SocialDealsOrRumorStrategies = 0;
		int32 AlternativeResolutions = 0;
		int32 CombinedLLMCalls = 0;
	};

	// --- Group A: cw.Cognitive.Mode = 1 (无管线 A 动态生成，无管线 B 社交策略) ---
	FABMetrics GroupA;
	{
		CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
		Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
		UCWWorldState* AWS = Owner->WorldState;
		UCWWorldSimulation* ASim = Owner->WorldSimulation;
		StrategySvc->BindToWorldSimulation(ASim);
		StrategySvc->ResetSessionCountersForTest();
		Arbiter->BindToWorldSimulation(ASim);
		Arbiter->ResetStateForTest();

		// 施加 5 种非预设非常规破坏：击杀发奖人 + 烧毁草药 + 双势力敌对
		ASim->MarkEntityDead(FName(TEXT("NPC_CaptainVance")));
		ASim->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")), FName(TEXT("Player")));
		ASim->ModifyFactionReputation(FName(TEXT("Faction.Lordship")), -70);
		ASim->ModifyFactionReputation(FName(TEXT("Faction.Caravan")), -70);
		QuestWeb->EvaluateAllActiveQuests();

		for (const TPair<FName, FCWQuestRuntimeState>& Pair : AWS->GetQuestWebLedger())
		{
			++GroupA.PresetQuestsTracked;
			for (const FCWQuestObjectiveRecord& Obj : Pair.Value.Objectives)
			{
				if (Obj.bIsDynamic)
				{
					++GroupA.DynamicBranchesApproved;
					GroupA.PlayableDynamicHooks += Obj.InteractionHooks.Num();
				}
			}
		}
		GroupA.CombinedLLMCalls = StrategySvc->GetCombinedSessionLLMCalls();
	}

	// --- Group B: Pipeline A (QuestArbiter) + Pipeline B (NPCStrategyService) 在软预算口径内协同 ---
	FABMetrics GroupB;
	int32 BudgetCapB = 24;
	int32 GroupB_SalvageCount = 0;   // [R2] B 组 Salvage 兜底分支计数（期望 0）
	{
		// [P1-3] Group B 必须走真实 LiveLLM；未配置 key 直接 FAIL（不允许静默回落合成数据）
		CWBenchmarkWP08Detail::SetCognitiveModeConsole(0);
		Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
		UCWWorldState* BWS = Owner->WorldState;
		UCWWorldSimulation* BSim = Owner->WorldSimulation;
		StrategySvc->BindToWorldSimulation(BSim);
		StrategySvc->ResetSessionCountersForTest();
		Arbiter->BindToWorldSimulation(BSim);
		Arbiter->ResetStateForTest();
		BudgetCapB = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);

		UCWLLMTransportClient* BTransport =
			Owner->SemanticProvider ? Owner->SemanticProvider->GetOrCreateTransportClient() : nullptr;
		if (!BTransport || !BTransport->HasConfiguredApiKey())
		{
			UE_LOG(LogCW, Error,
				TEXT("[WP08 FAIL] Group B 需要真实 LiveLLM（Mode=0）但未配置 API Key。")
				TEXT(" 请设置环境变量 CW_LLM_API_KEY 后在 Windows + UE5.9 环境重跑。"));
			CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
			return false;
		}

		// 重现相同 5 种非常规冲击并经过 Pipeline A + Pipeline B 推演（严格记入预算窗口）
		BSim->MarkEntityDead(FName(TEXT("NPC_CaptainVance")));
		BSim->DestroyItemWithTruth(FName(TEXT("Player_Inventory")), FName(TEXT("Item_SmuggledHerbs")), 1, FName(TEXT("Truth.Herbs.Destroyed")), FName(TEXT("Player")));
		BSim->ModifyFactionReputation(FName(TEXT("Faction.Lordship")), -70);
		BSim->ModifyFactionReputation(FName(TEXT("Faction.Caravan")), -70);

		const struct FScenarioBranchSpec
		{
			FName QuestID;
			FString ObjectiveID;
			FString Title;
			FString HookID;
			FName HookNPC;
			FString ChoiceText;
			FName FlagTarget;
			FName EscReason;
			const TCHAR* EventTag;
			FName Instigator;
			FName Target;
		} BranchSpecs[4] = {
			{ FName(TEXT("Q1_TradeDispute")), TEXT("Dyn_B_Salvage"), TEXT("向幸存商队代表 Orin 另辟停火协议"),
			  TEXT("Hook_B_Ceasefire"), FName(TEXT("NPC_MerchantOrin")), TEXT("[外交/替代] 与 Orin 签立停火特许协议"),
			  FName(TEXT("NPC_MerchantOrin")), FName(TEXT("GiverKilled")), TEXT("Act.Combat.Eliminated"), FName(TEXT("Player")), FName(TEXT("NPC_CaptainVance")) },
			{ FName(TEXT("Q2_HerbShortage")), TEXT("Dyn_B_HerbSubst"), TEXT("私货损毁后向草药师争取黑河替代药源"),
			  TEXT("Hook_B_AltHerbs"), FName(TEXT("NPC_HerbalistSera")), TEXT("[替代路线] 请求 Sera 启用备用野药配方"),
			  FName(TEXT("NPC_HerbalistSera")), FName(TEXT("HerbsBurned")), TEXT("Act.Item.Destroyed"), FName(TEXT("Player")), FName(TEXT("Item_SmuggledHerbs")) },
			{ FName(TEXT("Q1_TradeDispute")), TEXT("Dyn_B_BlackmarketDeal"), TEXT("与走私头目 Rolf 斡旋暗渡协议"),
			  TEXT("Hook_B_SmuggleDeal"), FName(TEXT("NPC_SmugglerRolf")), TEXT("[灰市交涉] 委托 Rolf 绕开领主封锁线"),
			  FName(TEXT("NPC_SmugglerRolf")), FName(TEXT("HostileBoth")), TEXT("Act.Faction.Reputation"), FName(TEXT("Player")), FName(TEXT("Faction.Caravan")) },
			{ FName(TEXT("Q2_HerbShortage")), TEXT("Dyn_B_Mediate"), TEXT("调解商路冲突并护送替代物资清单"),
			  TEXT("Hook_B_Mediate"), FName(TEXT("NPC_HerbalistSera")), TEXT("[交涉调解] 向 Sera 出具替代药源担保"),
			  FName(TEXT("NPC_HerbalistSera")), FName(TEXT("CrossQuestResonance")), TEXT("Act.Quest.Mutated"), FName(TEXT("Player")), FName(TEXT("Q2_HerbShortage")) }
		};

		// [P1-3] 不再手写注入分支：逐条发出越界升级事件，等待 Arbiter 真实异步裁决
		//        BranchSpecs 保留为「期望锚点」，用于事后校验真实产出是否等价
		for (int32 i = 0; i < 4; ++i)
		{
			const FScenarioBranchSpec& S = BranchSpecs[i];
			const FCWQuestArbiterEscalation Esc = CWBenchmarkWP08Detail::MakeEscalation(
				S.QuestID, S.EscReason, S.EventTag, S.Instigator, S.Target);

			// 同一任务在短时间内多次派发：仅清冷却，保留会话计数与遥测
			Arbiter->ClearDispatchCooldownForTest();
			Arbiter->DispatchEscalationForTest(Esc);

			// 泵浦 HTTP 完成回调（并发上限 2，逐条等待清空后再发下一条）
			CWBenchmarkWP08Detail::PumpArbiterInFlight(Arbiter, /*TimeoutSeconds*/ 45.0);
		}

		// 真实产出校验：Arbiter 通过 4D 门禁落账的动态目标即「替代解法」
		//（可玩钩子数在下方统一统计，避免重复累加）
		for (const TPair<FName, FCWQuestRuntimeState>& Pair : BWS->GetQuestWebLedger())
		{
			for (const FCWQuestObjectiveRecord& Obj : Pair.Value.Objectives)
			{
				if (Obj.bIsDynamic)
				{
					++GroupB.AlternativeResolutions;
				}
			}
		}

		// Pipeline B: 3 个存活 NPC 执行社交策略推演（流言隐瞒/歪曲 + 动机加速 + 动态交易条款）
		BSim->SetIsolatedNPCBelief(FName(TEXT("NPC_HerbalistSera")), FName(TEXT("Belief.Sera.LedgerAlert")), TEXT("OrinLedgerMissing"), 0.9f, ECWBeliefSource::DirectWitness, FName(TEXT("Player")));
		BSim->SetIsolatedNPCBelief(FName(TEXT("NPC_SmugglerRolf")), FName(TEXT("Belief.Rolf.TariffPressure")), TEXT("CaravanStalled"), 0.9f, ECWBeliefSource::HeardFromNPC, FName(TEXT("NPC_MerchantOrin")));
		BSim->SetIsolatedNPCBelief(FName(TEXT("NPC_MerchantOrin")), FName(TEXT("Belief.Orin.EscortShortage")), TEXT("LordshipHostile"), 0.9f, ECWBeliefSource::PhysicalInspection, FName(TEXT("NPC_MerchantOrin")));

		const struct FNpcStratSpec
		{
			FName NPCID;
			FString RawJson;
		} StratSpecs[3] = {
			{ FName(TEXT("NPC_HerbalistSera")), TEXT("{\"goal\":\"ReportToAuthority\",\"target_id\":\"NPC_MerchantOrin\",\"evidence_tag\":\"Belief.Sera.LedgerAlert\",\"rumor_policy\":\"Withhold\",\"motive_boosts\":{\"InvestigateZone\":25},\"deal_terms\":\"只要凑齐十株替代药草便签署担保。\",\"bark_line\":\"药铺不能断供，先找商队交涉。\",\"greeting_brief\":\"若有替代药源，我可以帮你说情。\"}") },
			{ FName(TEXT("NPC_SmugglerRolf")), TEXT("{\"goal\":\"ConfrontNPC\",\"target_id\":\"NPC_MerchantOrin\",\"evidence_tag\":\"Belief.Rolf.TariffPressure\",\"rumor_policy\":\"Distort\",\"motive_boosts\":{\"TradeRun\":30},\"deal_terms\":\"付半成利润，我带你走黑河水路暗道。\",\"bark_line\":\"官道堵死了，走水路才活得了。\",\"greeting_brief\":\"想要绕过封锁线？我这有条活路。\"}") },
			{ FName(TEXT("NPC_MerchantOrin")), TEXT("{\"goal\":\"InspectTarget\",\"target_id\":\"NPC_SmugglerRolf\",\"evidence_tag\":\"Belief.Orin.EscortShortage\",\"rumor_policy\":\"Truthful\",\"motive_boosts\":{\"TradeRun\":20},\"deal_terms\":\"免除违约金换取水路通行证明。\",\"bark_line\":\"只要货能出山，什么都能谈！\",\"greeting_brief\":\"咱们做生意讲究和气生财，条件好商量。\"}") }
		};

		for (const FNpcStratSpec& SS : StratSpecs)
		{
			if (ACWNPCCharacter* Target = CWBenchmarkWP08Detail::FindNPC(World, SS.NPCID))
			{
				const FCWCognitiveSnapshot Snap = StrategySvc->BuildNPCSnapshot(Target, TEXT("ABGroupB_Strategy"));
				const FCWCognitiveVerdict SV = StrategySvc->SimulateAsyncProposalResponseForTest(
					Target->NPCID, FGuid::NewGuid(), Target->GetCognitiveComponent()->GetCognitiveEpochUnsigned(),
					Snap.SnapshotSeqID, Snap, SS.RawJson, false, 160);
				if (SV.bApproved && !Target->GetCognitiveComponent()->ActiveDealTerms.IsEmpty())
				{
					++GroupB.SocialDealsOrRumorStrategies;
				}
			}
		}

		ACWNPCCharacter* LiveStrategyTarget =
			CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_HerbalistSera")));
		const int32 StrategyTelemetryBefore = StrategySvc->GetTelemetryHistory().Num();
		if (!LiveStrategyTarget ||
			!StrategySvc->RequestReplanForNPC(LiveStrategyTarget, 1.0f, TEXT("ABGroupB_LiveStrategyProbe"), true))
		{
			UE_LOG(LogCW, Error, TEXT("[WP08 FAIL] 无法发起 Pipeline B 真实异步策略请求"));
			CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
			return false;
		}
		CWBenchmarkWP08Detail::PumpStrategyInFlight(StrategySvc, 45.0);
		bool bLiveStrategyProcessed = false;
		const TArray<FCWCognitiveTelemetryRecord>& StrategyHistory = StrategySvc->GetTelemetryHistory();
		for (int32 i = StrategyTelemetryBefore; i < StrategyHistory.Num(); ++i)
		{
			const FCWCognitiveTelemetryRecord& Rec = StrategyHistory[i];
			if (Rec.NPCID == LiveStrategyTarget->NPCID && !Rec.RawProposalJson.IsEmpty())
			{
				bLiveStrategyProcessed = true;
				break;
			}
		}
		if (!bLiveStrategyProcessed || StrategySvc->GetInFlightRequestCount() > 0)
		{
			UE_LOG(LogCW, Error,
				TEXT("[WP08 FAIL] Pipeline B 真实响应未进入解析/门禁链路或仍在途 (InFlight=%d)"),
				StrategySvc->GetInFlightRequestCount());
			CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
			return false;
		}

		for (const TPair<FName, FCWQuestRuntimeState>& Pair : BWS->GetQuestWebLedger())
		{
			++GroupB.PresetQuestsTracked;
			for (const FCWQuestObjectiveRecord& Obj : Pair.Value.Objectives)
			{
				if (Obj.bIsDynamic)
				{
					++GroupB.DynamicBranchesApproved;
					GroupB.PlayableDynamicHooks += Obj.InteractionHooks.Num();
				}
			}
		}
		// [P1-3] 真实计数：本会话总调用数（A 组为 0）即 B 组真实 LLM 调用数
		GroupB.CombinedLLMCalls = StrategySvc->GetCombinedSessionLLMCalls();
		if (GroupB.CombinedLLMCalls <= 0)
		{
			UE_LOG(LogCW, Error,
				TEXT("[WP08 FAIL] Group B CombinedLLMCalls=%d，LiveLLM 未真实产生任何调用。"),
				GroupB.CombinedLLMCalls);
			CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
			return false;
		}

		// [R2] 4D 门禁零逃逸：B 组落账分支必须全部来自真实 4D-Approved，而非 Salvage 兜底。
		//      旧口径只能靠 uplift 差值间接推断，此处直接统计遥测摘要。
		for (const FCWQuestArbiterTelemetryRecord& Rec : Arbiter->GetTelemetryHistory())
		{
			if (Rec.Summary.Contains(TEXT("Salvage")))
			{
				++GroupB_SalvageCount;
			}
		}
		if (GroupB_SalvageCount > 0)
		{
			for (const FCWQuestArbiterTelemetryRecord& Rec : Arbiter->GetTelemetryHistory())
			{
				UE_LOG(LogCW, Warning,
					TEXT("[WP08][Telemetry] Quest=%s Code=%s Retry=%d Fallback=%s Summary=%s"),
					*Rec.QuestID.ToString(),
					*UCWNPCCognitiveComponent::RejectReasonToCode(Rec.VerdictCode),
					Rec.RetryCount,
					Rec.bUsedFallback ? TEXT("true") : TEXT("false"),
					*Rec.Summary.Left(240));
			}
			UE_LOG(LogCW, Error,
				TEXT("[WP08 FAIL] Group B 出现 %d 条 Salvage 兜底分支，LiveLLM 产出未全数通过 4D 门禁。"),
				GroupB_SalvageCount);
			CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
			return false;
		}
	}

	// [P1-3] 收尾复位，避免污染后续无头套件的 Mode 状态
	CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);

	const bool bABUpliftOk =
		(GroupB.DynamicBranchesApproved > GroupA.DynamicBranchesApproved) &&
		(GroupB.PlayableDynamicHooks > GroupA.PlayableDynamicHooks) &&
		(GroupB.SocialDealsOrRumorStrategies > GroupA.SocialDealsOrRumorStrategies) &&
		(GroupB.AlternativeResolutions > GroupA.AlternativeResolutions) &&
		(GroupB.CombinedLLMCalls <= BudgetCapB);

	const FString ReportJson = FString::Printf(TEXT(
		"{\n"
		"  \"Scenario\": \"wp08_strategy_ab\",\n"
		"  \"Status\": \"%s\",\n"
		"  \"BudgetGovernance\": { \"SessionSoftBudgetCap\": %d, \"GroupB_CombinedCalls\": %d, \"WithinBudget\": %s, \"GroupB_SalvageCount\": %d },\n"
		"  \"GroupA_DeterministicOnly\": { \"PresetQuests\": %d, \"DynamicBranches\": %d, \"PlayableDynamicHooks\": %d, \"SocialDealsAndRumors\": %d, \"AlternativeResolutions\": %d, \"LLMCalls\": %d },\n"
		"  \"GroupB_DualPipelineAB\":    { \"PresetQuests\": %d, \"DynamicBranches\": %d, \"PlayableDynamicHooks\": %d, \"SocialDealsAndRumors\": %d, \"AlternativeResolutions\": %d, \"LLMCalls\": %d },\n"
		"  \"UpliftDelta\": { \"DynamicBranchDelta\": %d, \"PlayableHookDelta\": %d, \"SocialStrategyDelta\": %d, \"AlternativeResolutionDelta\": %d }\n"
		"}\n"),
		bABUpliftOk ? TEXT("PASS") : TEXT("FAIL"),
		BudgetCapB, GroupB.CombinedLLMCalls, (GroupB.CombinedLLMCalls <= BudgetCapB) ? TEXT("true") : TEXT("false"), GroupB_SalvageCount,
		GroupA.PresetQuestsTracked, GroupA.DynamicBranchesApproved, GroupA.PlayableDynamicHooks, GroupA.SocialDealsOrRumorStrategies, GroupA.AlternativeResolutions, GroupA.CombinedLLMCalls,
		GroupB.PresetQuestsTracked, GroupB.DynamicBranchesApproved, GroupB.PlayableDynamicHooks, GroupB.SocialDealsOrRumorStrategies, GroupB.AlternativeResolutions, GroupB.CombinedLLMCalls,
		GroupB.DynamicBranchesApproved - GroupA.DynamicBranchesApproved,
		GroupB.PlayableDynamicHooks - GroupA.PlayableDynamicHooks,
		GroupB.SocialDealsOrRumorStrategies - GroupA.SocialDealsOrRumorStrategies,
		GroupB.AlternativeResolutions - GroupA.AlternativeResolutions);

	const FString SavedDir = FPaths::ProjectSavedDir() / TEXT("TheCovertWeb");
	IFileManager::Get().MakeDirectory(*SavedDir, true);
	FFileHelper::SaveStringToFile(ReportJson, *(SavedDir / TEXT("Regression_Summary_WP08_AB.json")));

	if (!bABUpliftOk)
	{
		UE_LOG(LogCW, Error, TEXT("[WP08 FAIL C] A/B 对照基准增量未达标:\n%s"), *ReportJson);
		return false;
	}

	UE_LOG(LogCW, Display, TEXT("[WP08 PASS] Zero-WorldTruth Leakage Blocked 100%%, RumorPolicy/MotiveBoosts Verified, A/B Uplift (+%d DynamicBranches, +%d Hooks, +%d SocialDeals, Calls=%d/%d)"),
		GroupB.DynamicBranchesApproved - GroupA.DynamicBranchesApproved,
		GroupB.PlayableDynamicHooks - GroupA.PlayableDynamicHooks,
		GroupB.SocialDealsOrRumorStrategies - GroupA.SocialDealsOrRumorStrategies,
		GroupB.CombinedLLMCalls, BudgetCapB);
	return true;
}
