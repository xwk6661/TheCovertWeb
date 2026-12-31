// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkMemorySuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "TheCovertWebDevModule.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "EngineUtils.h"

#if !UE_BUILD_SHIPPING

namespace CWBenchmarkWP06Detail
{
	static ACWNPCCharacter* FindNPC(UWorld* World, FName NPCID)
	{
		if (!World) { return nullptr; }
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if (*It && (*It)->NPCID == NPCID)
			{
				return *It;
			}
		}
		return nullptr;
	}
}

bool UCWBenchmarkMemorySuite::RunMemorySuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !World)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT(">>> [WP-06] 三层记忆、72h 防挤出相关性检索、封闭谓词总线与存档往返回归 <<<"));

	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>();
	UCWNPCStrategyService* CogSched = World->GetSubsystem<UCWNPCStrategyService>();
	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	if (!WS || !Sim || !KnowledgeBus || !CogSched || !QuestWeb)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL] 关键子系统缺失"));
		return false;
	}
	KnowledgeBus->BindToWorldSimulation(Sim);
	CogSched->BindToWorldSimulation(Sim);

	ACWNPCCharacter* Vance = CWBenchmarkWP06Detail::FindNPC(World, FName(TEXT("NPC_CaptainVance")));
	ACWNPCCharacter* Sera = CWBenchmarkWP06Detail::FindNPC(World, FName(TEXT("NPC_HerbalistSera")));
	ACWNPCCharacter* Rolf = CWBenchmarkWP06Detail::FindNPC(World, FName(TEXT("NPC_SmugglerRolf")));
	if (!Vance || !Sera || !Rolf || !Vance->GetMemoryComponent() || !Sera->GetMemoryComponent())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL] 测试 NPC 或 MemoryComponent 未挂载"));
		return false;
	}

	UCWNPCMemoryComponent* VanceMem = Vance->GetMemoryComponent();
	UCWNPCMemoryComponent* SeraMem = Sera->GetMemoryComponent();

	// 1. 注入高优先任务恩怨与线索（应跨 72 小时 + 85 条琐事而不被淘汰）
	FCWNPCMemoryRecord KeyMemory;
	KeyMemory.MemoryID = FName(TEXT("Mem_Vance_SmugglingEvidence"));
	KeyMemory.Tier = ECWNPCMemoryTier::Episodic;
	KeyMemory.Predicate.Op = ECWPredicateOp::EntityStateEquals;
	KeyMemory.Predicate.SubjectID = FName(TEXT("NPC_MerchantOrin"));
	KeyMemory.Predicate.TagOrKey = FName(TEXT("SmugglingEvidence"));
	KeyMemory.Predicate.ExpectedValue = TEXT("true");
	KeyMemory.Summary = TEXT("Observed Orin contraband ledger trace");
	KeyMemory.LinkedQuestID = FName(TEXT("Q1_TradeDispute"));
	KeyMemory.LinkedFactionID = FName(TEXT("Faction.Lordship"));
	KeyMemory.InitialSalience = 0.95f;
	KeyMemory.DecayRatePerGameHour = 0.002f;
	KeyMemory.Severity = 90;
	KeyMemory.CreatedGameHours = 0.0;
	KeyMemory.Source = ECWBeliefSource::PhysicalInspection;
	KeyMemory.SourceActorID = FName(TEXT("Player"));
	KeyMemory.Confidence = 0.95f;
	VanceMem->RecordEpisodicMemory(KeyMemory, Sim, 0.0);

	// 注入语义长期印象
	FCWStructuredPredicate SemPred;
	SemPred.Op = ECWPredicateOp::FactionRelationLE;
	SemPred.SubjectID = FName(TEXT("Faction.Caravan"));
	SemPred.Threshold = -20;
	VanceMem->ConsolidateSemanticStance(
		FName(TEXT("Sem_Vance_CaravanDistrust")),
		SemPred, -35.0f,
		TEXT("Longterm distrust toward caravan faction"),
		FName(TEXT("Faction.Caravan")), Sim);

	// 2. 跨 72 小时写入 85 条低显著性日常琐事（超出 64 上限），验证工作/情景容量控制及防挤出
	for (int32 i = 0; i < 85; ++i)
	{
		const double SimHour = static_cast<double>(i) * 0.9; // 跨度 > 75 小时
		FCWNPCMemoryRecord Chatter;
		Chatter.MemoryID = FName(*FString::Printf(TEXT("Mem_Vance_Chatter_%02d"), i));
		Chatter.Predicate.Op = ECWPredicateOp::GlobalFactPresent;
		Chatter.Predicate.TagOrKey = FName(*FString::Printf(TEXT("Fact.RoutinePatrol_%02d"), i));
		Chatter.Predicate.ExpectedValue = TEXT("true");
		Chatter.Summary = FString::Printf(TEXT("Routine gate weather observation #%d"), i);
		Chatter.InitialSalience = 0.22f;
		Chatter.DecayRatePerGameHour = 0.08f;
		Chatter.Severity = 10;
		Chatter.CreatedGameHours = SimHour;
		Chatter.Source = ECWBeliefSource::InitialKnowledge;
		VanceMem->RecordEpisodicMemory(Chatter, Sim, SimHour);

		if (i < 20)
		{
			VanceMem->PushWorkingMemory(Chatter, Sim);
		}
	}

	if (VanceMem->GetWorkingMemoryCount() > UCWNPCMemoryComponent::MaxWorkingMemoryCapacity ||
		VanceMem->GetEpisodicMemoryCount() != UCWNPCMemoryComponent::MaxEpisodicMemoryCapacity)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 1] 容量上限校验失败 (Working=%d/%d Episodic=%d/%d)"),
			VanceMem->GetWorkingMemoryCount(), UCWNPCMemoryComponent::MaxWorkingMemoryCapacity,
			VanceMem->GetEpisodicMemoryCount(), UCWNPCMemoryComponent::MaxEpisodicMemoryCapacity);
		return false;
	}

	const bool bKeptKeyMemory = VanceMem->GetEpisodicMemories().ContainsByPredicate([](const FCWNPCMemoryRecord& R)
	{
		return R.MemoryID == FName(TEXT("Mem_Vance_SmugglingEvidence"));
	});
	if (!bKeptKeyMemory)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 2] 高优先任务记忆在 72h / 85 条琐事后被挤出!"));
		return false;
	}

	// 相关性检索应置顶高匹配实体/任务记忆，而非只返回最后几条流水
	const TArray<FCWNPCMemoryRecord> Retrieved = VanceMem->RetrieveRelevantMemories(
		{ FName(TEXT("NPC_MerchantOrin")) },
		{ FName(TEXT("Faction.Lordship")) },
		{ FName(TEXT("Q1_TradeDispute")) },
		76.0,
		5);
	const bool bRetrievedSmuggling = Retrieved.ContainsByPredicate([](const FCWNPCMemoryRecord& R)
	{
		return R.MemoryID == FName(TEXT("Mem_Vance_SmugglingEvidence"));
	});
	if (!bRetrievedSmuggling)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 3] RetrieveRelevantMemories 未能召回跨昼夜关联恩怨证据"));
		return false;
	}

	// 3. KnowledgePropagationSubsystem 封闭谓词写入 + SpecialStats 影子吸收
	const FGameplayTag TheftTag = FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Theft"), false);
	KnowledgeBus->RecordWitnessedStimulus(
		Sera->NPCID,
		TheftTag,
		FName(TEXT("Player")),
		FName(TEXT("Chest_SmugglerCrate")),
		Sera->GetActorLocation(),
		FName(TEXT("Belief.Witnessed.Theft")),
		TEXT("true"));
	if (!SeraMem->HasMatchingPredicateMemory(ECWPredicateOp::EntityStateEquals, FName(TEXT("Player")), FName(TEXT("Belief.Witnessed.Theft"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 4] KnowledgeBus 目击刺激未落盘封闭谓词到 NPCMemoryComponent"));
		return false;
	}

	// 验证 MemoryComponent 吸收传统 FCWMemoryEntry 路径（原 SpecialStats 影子记忆已退役）
	{
		FCWMemoryEntry LegacyGrievance;
		LegacyGrievance.SubjectID = FName(TEXT("Player"));
		LegacyGrievance.EventTag = FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Grievance"), false);
		LegacyGrievance.Description = FText::FromString(TEXT("BribeAttemptRefused"));
		LegacyGrievance.Severity = 82;
		VanceMem->IngestLegacyMemoryEntry(LegacyGrievance);
		if (!VanceMem->HasMatchingPredicateMemory(ECWPredicateOp::EntityStateEquals, FName(TEXT("Player"))))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 5] MemoryComponent::IngestLegacyMemoryEntry 未落盘到情景记忆"));
			return false;
		}
	}

	// 4. 负向隔离：未携带 NPCID 查 MemoryBank 返回空，Rolf 不可读取 Vance 记忆，CogSched 正确注入 MemoryEntryIDs
	if (WS->FindNPCMemoryBank(NAME_None) != nullptr)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 6a] FindNPCMemoryBank(NAME_None) 违反 NPC 范围化隔离"));
		return false;
	}
	if (const FCWNPCMemoryBankSnapshot* RolfBank = WS->FindNPCMemoryBank(Rolf->NPCID))
	{
		if (RolfBank->EpisodicMemories.ContainsByPredicate([](const FCWNPCMemoryRecord& R)
		{
			return R.MemoryID == FName(TEXT("Mem_Vance_SmugglingEvidence"));
		}))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 6b] 跨 NPC 记忆发生越权串台"));
			return false;
		}
	}
	const FCWCognitiveSnapshot VanceSnap = CogSched->BuildNPCSnapshot(Vance, TEXT("WP06MemorySnapshotProbe"));
	if (!VanceSnap.MemoryEntryIDs.Contains(FName(TEXT("Mem_Vance_SmugglingEvidence"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 6c] CogSched::BuildNPCSnapshot 未接入 CWNPCMemoryComponent::MemoryEntryIDs"));
		return false;
	}

	// 5. 无损 Save/Load 往返：Export -> ResetWorldState + 清空内存组件 -> Import -> LoadFromWorldState
	FString SaveJson;
	if (!Sim->ExportDeltaSave(SaveJson) || SaveJson.IsEmpty())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 7a] ExportDeltaSave 失败"));
		return false;
	}
	const int32 PreSaveQuestCount = WS->GetQuestWebLedger().Num();
	Sim->ResetWorldState();
	VanceMem->ClearAllMemories();
	SeraMem->ClearAllMemories();

	if (!Sim->ImportDeltaSave(SaveJson))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 7b] ImportDeltaSave 失败"));
		return false;
	}
	const bool bLoadedVance = VanceMem->LoadFromWorldState(WS);
	const bool bLoadedSera = SeraMem->LoadFromWorldState(WS);
	if (!bLoadedVance || !bLoadedSera)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 7c] LoadFromWorldState 恢复 NPCMemoryBanks 失败"));
		return false;
	}

	const bool bRestoredKeyMemory = VanceMem->GetEpisodicMemories().ContainsByPredicate([](const FCWNPCMemoryRecord& R)
	{
		return R.MemoryID == FName(TEXT("Mem_Vance_SmugglingEvidence"))
			&& R.Predicate.Op == ECWPredicateOp::EntityStateEquals
			&& R.Predicate.SubjectID == FName(TEXT("NPC_MerchantOrin"))
			&& R.LinkedQuestID == FName(TEXT("Q1_TradeDispute"))
			&& R.Source == ECWBeliefSource::PhysicalInspection
			&& R.SourceActorID == FName(TEXT("Player"));
	});
	const bool bRestoredSeraPredicate = SeraMem->HasMatchingPredicateMemory(
		ECWPredicateOp::EntityStateEquals, FName(TEXT("Player")), FName(TEXT("Belief.Witnessed.Theft")));
	const bool bRestoredSemantic = FMath::IsNearlyEqual(VanceMem->GetSemanticFactionImpression(FName(TEXT("Faction.Caravan"))), -35.0f, 0.1f);
	if (!bRestoredKeyMemory || !bRestoredSeraPredicate || !bRestoredSemantic || WS->GetQuestWebLedger().Num() != PreSaveQuestCount)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP06 FAIL 7d] 读档后三层记忆谓词/溯源/语义立场或 QuestWebLedger 不一致 (Key=%d Sera=%d Sem=%d Quests=%d/%d)"),
			bRestoredKeyMemory ? 1 : 0, bRestoredSeraPredicate ? 1 : 0, bRestoredSemantic ? 1 : 0,
			WS->GetQuestWebLedger().Num(), PreSaveQuestCount);
		return false;
	}

	// =========================================================================
	// Part 8 [R5]: 结构化 Unknown 施害者实弹用例（黑河夜袭：只见「一名穿制服的人」）
	// =========================================================================
	{
		UCWWorldSimulation* R5Sim = Owner ? Owner->WorldSimulation : nullptr;
		UCWKnowledgePropagationSubsystem* R5Bus = World ? World->GetSubsystem<UCWKnowledgePropagationSubsystem>() : nullptr;
		if (!R5Sim || !R5Bus)
		{
			UE_LOG(LogCWDev, Error, TEXT("[R5 FAIL] 世界模拟器或知识传播子系统缺失"));
			return false;
		}

		const FGameplayTag AssaultTag = FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Assault"), false);
		const FCWWorldEvent NightAssault = R5Sim->EmitEvent(
			AssaultTag,
			/*InstigatorID*/ NAME_None,
			/*TargetID*/ FName(TEXT("NPC_SmugglerRolf")),
			TEXT("{}"),
			/*bInstigatorUnidentified*/ true,
			/*FactionInstigator*/ FName(TEXT("Faction.Lordship")));

		if (!NightAssault.bInstigatorUnidentified || NightAssault.FactionInstigator != FName(TEXT("Faction.Lordship")))
		{
			UE_LOG(LogCWDev, Error, TEXT("[R5 FAIL] 事件未携带结构化归因字段 (Unidentified=%d Faction=%s)"),
				NightAssault.bInstigatorUnidentified ? 1 : 0, *NightAssault.FactionInstigator.ToString());
			return false;
		}

		FName BeliefKey;
		FString BeliefValue;
		R5Bus->ResolveDefaultBeliefForEvent(NightAssault, BeliefKey, BeliefValue);
		const FName ExpectedKey(TEXT("Belief.Witnessed.Act_Crime_Assault.Unknown@Faction.Lordship"));
		if (BeliefKey != ExpectedKey)
		{
			UE_LOG(LogCWDev, Error, TEXT("[R5 FAIL] 信念键非派系归因形态: 期望 %s 实为 %s"),
				*ExpectedKey.ToString(), *BeliefKey.ToString());
			return false;
		}

		const FCWStructuredPredicate Pred =
			UCWKnowledgePropagationSubsystem::ResolveDefaultPredicateForEvent(NightAssault, BeliefKey);
		if (Pred.SubjectID != FName(TEXT("Faction.Lordship")))
		{
			UE_LOG(LogCWDev, Error, TEXT("[R5 FAIL] 信念 Subject 未路由到派系实体: %s"), *Pred.SubjectID.ToString());
			return false;
		}

		UE_LOG(LogCWDev, Display, TEXT("[R5 PASS] Unknown@Faction.Lordship 归因路由（事件字段 + 信念键 + Subject 三验）"));
	}

	// =========================================================================
	// Part 9 [Stage 2]: RumorPolicy 实机消费闭环（Withhold 抑制 / Distort 扭曲 / 私有记忆保留）
	// =========================================================================
	{
		UCWNPCCognitiveComponent* SeraCog = Sera ? Sera->GetCognitiveComponent() : nullptr;
		ACWNPCCharacter* Lina = CWBenchmarkWP06Detail::FindNPC(World, FName(TEXT("NPC_ApprenticeLina")));
		if (!WS || !SeraCog || !Lina)
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] Sera 认知组件或同派系近邻 Lina 缺失"));
			return false;
		}

		ACWNPCCharacter* NearestAuthority = KnowledgeBus->FindNearestAuthorityNPC(Sera->GetActorLocation(), Sera->NPCID);
		if (!NearestAuthority)
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] 未找到可用于断言的目标权威 NPC"));
			return false;
		}

		Lina->SetActorLocation(Sera->GetActorLocation() + FVector(120.0f, 0.0f, 0.0f));

		const FGameplayTag RumorTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Crime.Trespass")), false);
		const FName WithholdKey(TEXT("Belief.Test.Rumor.Withhold"));
		SeraCog->ActiveRumorStrategy = ECWRumorStrategy::Withhold;
		if (!KnowledgeBus->RecordWitnessedStimulus(
			Sera->NPCID, RumorTag, FName(TEXT("Player")), FName(TEXT("Gate_RiverBridge")),
			Sera->GetActorLocation(), WithholdKey, TEXT("true")) ||
			WS->HasIsolatedBelief(NearestAuthority->NPCID, WithholdKey) ||
			WS->HasIsolatedBelief(Lina->NPCID, WithholdKey) ||
			!SeraMem->HasMatchingPredicateMemory(
				ECWPredicateOp::EntityStateEquals, FName(TEXT("Player")), WithholdKey))
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] Withhold 未同时满足「抑制权威/近邻上报 + 保留私有情景记忆」"));
			return false;
		}
		if (KnowledgeBus->GetWithheldReportCount() < 1)
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] Withhold 压制的上报计数未递增"));
			return false;
		}

		const FName DistortKey(TEXT("Belief.Test.Rumor.Distort"));
		const FGameplayTag DistortTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Crime.Intrusion")), false);
		SeraCog->ActiveRumorStrategy = ECWRumorStrategy::Distort;
		if (!KnowledgeBus->RecordWitnessedStimulus(
			Sera->NPCID, DistortTag, FName(TEXT("Player")), FName(TEXT("Gate_RiverBridge")),
			Sera->GetActorLocation(), DistortKey, TEXT("true")))
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] Distort 目击注入失败"));
			return false;
		}

		const FCWBeliefEntry* AuthorityBelief = WS->FindIsolatedBeliefEntry(NearestAuthority->NPCID, DistortKey);
		const FCWBeliefEntry* PeerBelief = WS->FindIsolatedBeliefEntry(Lina->NPCID, DistortKey);
		if (!AuthorityBelief || !PeerBelief ||
			!AuthorityBelief->Value.StartsWith(TEXT("Distorted_")) ||
			!PeerBelief->Value.StartsWith(TEXT("Distorted_")) ||
			AuthorityBelief->Confidence >= 0.9f ||
			PeerBelief->Confidence >= 0.9f)
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] Distort 未写入衰减置信度的扭曲认知 (Auth=%s/%.2f Peer=%s/%.2f)"),
				AuthorityBelief ? *AuthorityBelief->Value : TEXT("None"),
				AuthorityBelief ? AuthorityBelief->Confidence : -1.0f,
				PeerBelief ? *PeerBelief->Value : TEXT("None"),
				PeerBelief ? PeerBelief->Confidence : -1.0f);
			return false;
		}
		if (KnowledgeBus->GetDistortedRumorCount() < 1 ||
			KnowledgeBus->GetSocialPropagationCount() < 1)
		{
			UE_LOG(LogCWDev, Error, TEXT("[Stage2 Rumor FAIL] Distort/社交转述计数未递增 (%d/%d)"),
				KnowledgeBus->GetDistortedRumorCount(), KnowledgeBus->GetSocialPropagationCount());
			return false;
		}
		SeraCog->ActiveRumorStrategy = ECWRumorStrategy::None;

		UE_LOG(LogCWDev, Display, TEXT("  ✔ Stage 2 RumorPolicy: Withhold 抑制 + Distort 扭曲/衰减 + 单跳社交转述 PASS"));
	}

	UE_LOG(LogCWDev, Display, TEXT("[WP06 PASS] Three-Tier Memory, 72h Relevance Retrieval, Closed Predicate Propagation & Lossless Save/Load Verified!"));
	return true;
}

#endif // !UE_BUILD_SHIPPING
