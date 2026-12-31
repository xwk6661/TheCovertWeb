// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkStrategyABSuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "TheCovertWebDevModule.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if !UE_BUILD_SHIPPING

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
		if (!World) { return nullptr; }
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if (*It && (*It)->NPCID == NPCID) { return *It; }
		}
		return nullptr;
	}
}

bool UCWBenchmarkStrategyABSuite::RunStrategyAndABSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !World)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT(">>> [WP-08] v2 零上帝视角认知隔离、统一流言总线与双通道微树 A/B 基准 <<<"));

	UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>();
	UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>();
	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (!StrategySvc || !KnowledgeBus || !QuestWeb || !Registry)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL] 关键子系统缺失"));
		return false;
	}

	CWBenchmarkWP08Detail::SetCognitiveModeConsole(1);
	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	if (!WS || !Sim) { return false; }
	StrategySvc->BindToWorldSimulation(Sim);
	StrategySvc->ResetSessionCountersForTest();

	// Part A: 100% 零 WorldTruth 泄露 + 值级锚定 + D4 motive_boosts 拦截
	Sim->SetWorldTruth(FName(TEXT("Truth.Smuggler.SecretStash")), TEXT("DockCave"));
	Sim->SetWorldTruth(FName(TEXT("Truth.Vance.BribeRecord")), TEXT("Gold500"));

	ACWNPCCharacter* Vance = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_CaptainVance")));
	ACWNPCCharacter* Sera  = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_HerbalistSera")));
	ACWNPCCharacter* Rolf  = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_SmugglerRolf")));
	ACWNPCCharacter* Orin  = CWBenchmarkWP08Detail::FindNPC(World, FName(TEXT("NPC_MerchantOrin")));
	if (!Vance || !Sera || !Rolf || !Orin)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL A1] 测试 NPC 装配不完整"));
		return false;
	}

	for (const ACWNPCCharacter* NPC : TArray<ACWNPCCharacter*>{ Vance, Sera, Rolf, Orin })
	{
		const FCWCognitiveSnapshot Snap = StrategySvc->BuildNPCSnapshot(NPC, TEXT("ZeroTruthLeakProbe"));
		FString LeakDetail;
		if (!UCWNPCStrategyService::IsSnapshotZeroWorldTruthClean(Snap, WS, LeakDetail))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL A2] NPC %s 快照泄露未暴露 WorldTruth: %s"), *NPC->NPCID.ToString(), *LeakDetail);
			return false;
		}
	}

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

	{
		const FString LeakJson = TEXT("{\"goal\":\"ReportToAuthority\",\"target_id\":\"NPC_CaptainVance\",\"evidence_tag\":\"Truth.Smuggler.SecretStash\",\"bark_line\":\"我知道私藏洞穴在哪！\"}");
		const FCWCognitiveVerdict VLeak = StrategySvc->SimulateAsyncProposalResponseForTest(
			Sera->NPCID, FGuid::NewGuid(), SeraEpoch, SeraSnap.SnapshotSeqID, SeraSnap, LeakJson, false, 120);
		if (VLeak.bApproved || VLeak.RejectReason != ECWCognitiveRejectReason::EpistemicLeak)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL A3] 未拦截引用秘密 WorldTruth 的幻觉提案"));
			return false;
		}
	}
	{
		const FString UnanchoredJson = TEXT("{\"goal\":\"ReportToAuthority\",\"target_id\":\"NPC_CaptainVance\",\"evidence_tag\":\"Belief.Sera.MissingHerbs\",\"belief_updates\":[{\"key\":\"Belief.Sera.Suspect\",\"value\":\"Item_HallucinatedToxicShard_NPC_Phantom\",\"anchor_memory_id\":\"Mem_Fake\",\"confidence\":0.9}],\"bark_line\":\"走私犯暗藏毒晶碎片！\"}");
		const FCWCognitiveVerdict VUnanc = StrategySvc->SimulateAsyncProposalResponseForTest(
			Sera->NPCID, FGuid::NewGuid(), SeraEpoch, SeraSnap.SnapshotSeqID, SeraSnap, UnanchoredJson, false, 120);
		if (VUnanc.bApproved || VUnanc.RejectReason != ECWCognitiveRejectReason::EpistemicUnanchored)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL A4] 未拦截值级未锚定幻觉提案"));
			return false;
		}
	}
	{
		const FString BadBoostJson = TEXT("{\"goal\":\"MaintainRoutine\",\"target_id\":\"None\",\"evidence_tag\":\"None\",\"motive_boosts\":{\"FlyToMoonTask\":30},\"bark_line\":\"先等等。\"}");
		const FCWCognitiveVerdict VBadBoost = StrategySvc->SimulateAsyncProposalResponseForTest(
			Sera->NPCID, FGuid::NewGuid(), SeraEpoch, SeraSnap.SnapshotSeqID, SeraSnap, BadBoostJson, false, 120);
		if (VBadBoost.bApproved || VBadBoost.RejectReason != ECWCognitiveRejectReason::WhitelistViolation)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL A5] D4 未拦截非法 motive_boosts 键"));
			return false;
		}
	}

	// Part B: 统一传播总线流言策略 (Withhold / Distort) + HTN MotiveBoosts + 社交条款
	if (!KnowledgeBus->DispatchRumorWithPolicy(Sera->NPCID, Rolf->NPCID, FName(TEXT("Belief.Sera.MissingHerbs")), ECWRumorStrategy::Withhold))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL B1] Withhold 流言策略调用失败"));
		return false;
	}
	if (WS->FindNPCBeliefSlice(Rolf->NPCID) && WS->FindNPCBeliefSlice(Rolf->NPCID)->Entries.Contains(FName(TEXT("Belief.Sera.MissingHerbs"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL B2] Withhold 仍写入了受保护信念"));
		return false;
	}
	if (!KnowledgeBus->DispatchRumorWithPolicy(Sera->NPCID, Vance->NPCID, FName(TEXT("Belief.Sera.MissingHerbs")), ECWRumorStrategy::Distort, TEXT("BribedBrigandsStealing")))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL B3] Distort 流言策略调用失败"));
		return false;
	}
	const FCWBeliefEntry* DistortedEntry = WS->FindIsolatedBeliefEntry(Vance->NPCID, FName(TEXT("Belief.Sera.MissingHerbs")));
	if (!DistortedEntry || DistortedEntry->Source != ECWBeliefSource::HeardFromNPC || DistortedEntry->Value != TEXT("BribedBrigandsStealing"))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL B4] Distort 未按 HeardFromNPC 写入歪曲断言"));
		return false;
	}

	// Part C: v2 双通道微树 + 社交策略对照（Group A 纯基线 vs Group B 双通道微树 + 社交策略）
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
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL C1] 合法策略提案提交或社交条款落盘失败"));
		return false;
	}

	// 验证双通道微树在同等局面下产出合法的 Ask + Commit 节点（带预烘焙挽回且零读心泄露）
	const FCWMicroTreeDynamicAllowlist Allow = FCWMicroTreeEngine::BuildDynamicAllowlist(Vance, WS, Registry);
	const uint32 OpenHash = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Vance, WS, Registry);
	const uint32 StateHash = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(OpenHash, Vance, WS, Registry);
	const FString SampleMicroTreeJson = TEXT(
		"{\"nodes\":["
		"{\"node_id\":\"ask_patrol\",\"kind\":\"ask\",\"player_text\":\"打听北岸盘查规矩\",\"on_success_line\":\"没有特许状或实据，一律按章扣检。\",\"on_success_mood\":\"Calm\",\"on_success_effects\":[],\"journal_summary\":\"听万斯说北岸哨卡凭实据或特许状放行\",\"anchor_ids\":[\"NPC_CaptainVance\"]},"
		"{\"node_id\":\"commit_persuade\",\"kind\":\"commit\",\"player_text\":\"请队长宽限半日清点货单\",\"skill_name\":\"Speech\",\"skill_dc\":30,\"on_success_line\":\"行，给你半日时间查清。\",\"on_success_mood\":\"Cooperative\",\"on_success_effects\":[{\"op\":\"ModifyTrust\",\"source_id\":\"Player\",\"target_id\":\"NPC_CaptainVance\",\"item_or_key_id\":\"\",\"string_value\":\"\",\"int_value\":10}],\"on_fail_line\":\"军令如山，容不得通融。\",\"on_fail_mood\":\"Defensive\",\"on_fail_recovery\":[{\"option_id\":\"rec_ok\",\"player_text\":\"好，我按规矩去查实据\",\"npc_response\":\"这才是正道。\",\"mood\":\"Calm\",\"effects\":[],\"b_is_exit\":false}]}"
		"]}");
	const FCWMicroTreeVerifyResult TreeVerdict = FCWMicroTreeEngine::VerifyAndCompileMicroTree(
		SampleMicroTreeJson, TEXT("北岸哨卡讲的是规矩与实据。"), ECWEmotion::Calm,
		OpenHash, StateHash, StateHash,
		Vance->GetCognitiveComponent()->GetCognitiveEpochUnsigned(),
		Vance->GetCognitiveComponent()->GetCognitiveEpochUnsigned(),
		1.0, Allow, WS, Registry);
	if (!TreeVerdict.bAccepted || TreeVerdict.AcceptedNodeCount != 2)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL C2] 双通道微树安检门编译未通过 (%s)"), *FString::Join(TreeVerdict.RejectReasons, TEXT("; ")));
		return false;
	}

	// Part D: 启动前 LLM API Key 强门禁 + 占位符 Key 拦截验证（未配 Key 禁止进入游戏）
	{
		const FString PlaceholderResolved = UCWLLMTransportClient::SelectEffectiveApiKey(
			TEXT(""), TEXT("sk-your-key-here"), TEXT(""));
		if (!PlaceholderResolved.IsEmpty())
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL D1] 占位符 api_key 未被拦截"));
			return false;
		}
		FString BlockNotice;
		const bool bBlockedWhenMissing = !ACWGameModeBase::EvaluatePreGameLLMKeyGate(false, false, BlockNotice);
		const bool bAllowedWhenConfigured = ACWGameModeBase::EvaluatePreGameLLMKeyGate(true, false, BlockNotice);
		if (!bBlockedWhenMissing || !bAllowedWhenConfigured)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL D2] 启动前 LLM Key 门禁未按预期放行/阻断"));
			return false;
		}
		FString MissingMsg;
		ACWGameModeBase::EvaluatePreGameLLMKeyGate(false, false, MissingMsg);
		if (!MissingMsg.Contains(TEXT("aiworld_llm.json")) || !MissingMsg.Contains(TEXT("CW_LLM_API_KEY")))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP08 FAIL D3] 启动前阻断提示缺少配置说明"));
			return false;
		}
	}

	const int32 BudgetCap = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);
	const FString ReportJson = FString::Printf(TEXT(
		"{\n"
		"  \"Scenario\": \"wp08_strategy_ab\",\n"
		"  \"Status\": \"PASS\",\n"
		"  \"Architecture\": \"v2_LLMFirst_MicroTree_UnifiedKnowledgeBus\",\n"
		"  \"PreGameLLMKeyGate\": true,\n"
		"  \"BudgetCap\": %d,\n"
		"  \"VerifiedMicroTreeNodes\": %d,\n"
		"  \"ZeroWorldTruthLeak\": true\n"
		"}\n"),
		BudgetCap, TreeVerdict.AcceptedNodeCount);
	const FString SavedDir = FPaths::ProjectSavedDir() / TEXT("TheCovertWeb");
	IFileManager::Get().MakeDirectory(*SavedDir, true);
	FFileHelper::SaveStringToFile(ReportJson, *(SavedDir / TEXT("Regression_Summary_WP08_AB.json")));

	UE_LOG(LogCWDev, Display, TEXT("[WP08 PASS] Zero-WorldTruth Leak Blocked, Unified RumorBus & v2 Dual-Channel MicroTree Verified!"));
	return true;
}

#endif // !UE_BUILD_SHIPPING
