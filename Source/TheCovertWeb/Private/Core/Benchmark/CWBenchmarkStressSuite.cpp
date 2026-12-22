// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkStressSuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWQuestArbiterService.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformMemory.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/CWProfiling.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace CWBenchmarkWP09Detail
{
	static void SetCognitiveModeConsole(int32 Mode)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("cw.Cognitive.Mode")))
		{
			CVar->Set(Mode, ECVF_SetByCode);
		}
	}
}

bool UCWBenchmarkStressSuite::RunStressSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !World)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCW, Display, TEXT(">>> [WP-09] 空间分区、距离 Tick 降频与 36-NPC 多区域 72 小时连续压测 <<<"));

	CWBenchmarkWP09Detail::SetCognitiveModeConsole(1);
	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));

	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	UCWSpatialRegistrySubsystem* Spatial = World->GetSubsystem<UCWSpatialRegistrySubsystem>();
	UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>();
	UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>();
	UCWQuestArbiterService* Arbiter = World->GetSubsystem<UCWQuestArbiterService>();
	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (!WS || !Sim || !Spatial || !Clock || !StrategySvc || !Arbiter || !QuestWeb || !Registry)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL] 关键子系统缺失"));
		return false;
	}

	StrategySvc->BindToWorldSimulation(Sim);
	StrategySvc->ResetSessionCountersForTest();
	Arbiter->BindToWorldSimulation(Sim);
	Arbiter->ResetStateForTest();

	// =========================================================================
	// Part A: 生成 36 个多区域分布的 NPC（使总 NPC 规模达到 40 具身个体，满足 30~50 规模）
	// =========================================================================
	TArray<FVector> ZoneAnchors;
	TArray<FName> ZoneNames;
	for (const FCWContentZoneSpec& Z : Registry->GetAllZones())
	{
		ZoneAnchors.Add(Z.Center);
		ZoneNames.Add(Z.ZoneID);
	}
	if (ZoneAnchors.Num() == 0)
	{
		ZoneAnchors.Add(FVector::ZeroVector);
		ZoneNames.Add(FName(TEXT("Zone_Default")));
	}

	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	const FVector PlayerOrigin = PlayerPawn ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;

	TArray<ACWNPCCharacter*> CrowdNPCs;
	const int32 SpawnCount = 36;
	for (int32 i = 0; i < SpawnCount; ++i)
	{
		FVector SpawnPos;
		if (i < 12)
		{
			// 近景 NPC (<= 1600cm)
			SpawnPos = PlayerOrigin + FVector(600.0f + (i % 4) * 180.0f, (i / 4) * 220.0f, 0.0f);
		}
		else if (i < 24)
		{
			// 中景 NPC (2600~3800cm)
			SpawnPos = PlayerOrigin + FVector(3100.0f + ((i - 12) % 4) * 140.0f, ((i - 12) / 4) * 200.0f, 0.0f);
		}
		else
		{
			// 远景跨区域 NPC (> 5200cm, 对齐内容包各 Zone 或偏移点)
			const FVector ZoneBase = ZoneAnchors[i % ZoneAnchors.Num()];
			SpawnPos = PlayerOrigin + FVector(5600.0f + (i - 24) * 120.0f, ZoneBase.Y * 0.1f, 0.0f);
		}

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACWNPCCharacter* NPC = World->SpawnActor<ACWNPCCharacter>(ACWNPCCharacter::StaticClass(), SpawnPos, FRotator::ZeroRotator, Params);
		if (NPC)
		{
			NPC->NPCID = FName(*FString::Printf(TEXT("NPC_Stress_%02d"), i + 1));
			NPC->DisplayName = FText::FromString(FString::Printf(TEXT("行人#%02d"), i + 1));
			NPC->Capabilities.Add(FName(TEXT("TradeTools")));
			Spatial->RegisterNPC(NPC);
			CrowdNPCs.Add(NPC);
		}
	}

	if (CrowdNPCs.Num() != SpawnCount || Spatial->GetRegisteredNPCCount() < 36)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL A] 36 NPC 生成或空间注册数量不足 (Spawned=%d Spatial=%d)"),
			CrowdNPCs.Num(), Spatial->GetRegisteredNPCCount());
		return false;
	}

	// 验证 O(1) ID 查找与网格裁剪半径查询准确性
	ACWNPCCharacter* SampleNear = CrowdNPCs[0];
	ACWNPCCharacter* SampleMid  = CrowdNPCs[12];
	ACWNPCCharacter* SampleFar  = CrowdNPCs[28];

	if (Spatial->FindNPCByID(SampleMid->NPCID, true) != SampleMid)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL A2] Spatial FindNPCByID 查找失败"));
		return false;
	}

	// 验证基于玩家距离的 Tick 降频 (近景 0.0s / 中景 0.2s / 远景 0.5s / 敌对交战 1x 覆盖)
	if (PlayerPawn)
	{
		const float NearInterval = Spatial->ComputeRecommendedTickInterval(SampleNear);
		const float MidInterval  = Spatial->ComputeRecommendedTickInterval(SampleMid);
		const float FarInterval  = Spatial->ComputeRecommendedTickInterval(SampleFar);
		if (!FMath::IsNearlyEqual(NearInterval, 0.0f, 0.005f) ||
			!FMath::IsNearlyEqual(MidInterval, 0.2f, 0.005f) ||
			!FMath::IsNearlyEqual(FarInterval, 0.5f, 0.005f))
		{
			UE_LOG(LogCW, Error, TEXT("[WP09 FAIL A3] 距离 Tick 降频档位异常 (Near=%.2f Mid=%.2f Far=%.2f)"),
				NearInterval, MidInterval, FarInterval);
			return false;
		}
		if (ACWAIController* FarAI = SampleFar->GetCWAIController())
		{
			FarAI->UpdateDistanceTickThrottling();
			if (!FMath::IsNearlyEqual(FarAI->GetCurrentAITickInterval(), 0.5f, 0.005f))
			{
				UE_LOG(LogCW, Error, TEXT("[WP09 FAIL A4] 远景 AIController TickInterval 未应用到 0.5s (%.2f)"),
					FarAI->GetCurrentAITickInterval());
				return false;
			}
			FarAI->SetAlertLevel(ECWAlertLevel::Hostile);
			FarAI->UpdateDistanceTickThrottling();
			if (!FMath::IsNearlyEqual(FarAI->GetCurrentAITickInterval(), 0.0f, 0.005f))
			{
				UE_LOG(LogCW, Error, TEXT("[WP09 FAIL A5] Hostile 状态未解除远景降频恢复 1x (%.2f)"),
					FarAI->GetCurrentAITickInterval());
				return false;
			}
			FarAI->SetAlertLevel(ECWAlertLevel::Normal);
			FarAI->UpdateDistanceTickThrottling();
		}
	}

	// 测试跨 Cell 移动后网格增量迁移
	const FVector OldFarPos = SampleFar->GetActorLocation();
	SampleFar->SetActorLocation(PlayerOrigin + FVector(300.0f, 0.0f, 0.0f));
	Spatial->UpdateNPCLocation(SampleFar);
	TArray<ACWNPCCharacter*> NearQueryList;
	Spatial->QueryNPCsInRadius(PlayerOrigin + FVector(300.0f, 0.0f, 0.0f), 450.0f, NearQueryList, true);
	if (!NearQueryList.Contains(SampleFar))
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL A6] 跨格移动后 QueryNPCsInRadius 未命中新网格位置"));
		return false;
	}
	SampleFar->SetActorLocation(OldFarPos);
	Spatial->UpdateNPCLocation(SampleFar);

	// =========================================================================
	// Part B: 72 游戏小时连续压测 + EventLog 环形窗驱逐 + 三层记忆有界性 + 性能统计
	// =========================================================================
	const double StartWallSec = FPlatformTime::Seconds();
	const int64 SeqStart = WS->GetCurrentSeqID();

	const FGameplayTag PatrolTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Patrol.Checked")), false);
	const FGameplayTag CrimeTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Crime.Assault")), false);

	for (int32 Hour = 0; Hour < 72; ++Hour)
	{
		Clock->AdvanceHours(1.0f);

		// 每小时在多个 NPC 与区域上触发约 36 条世界事件 -> 72h 总计 ~2600 事件（真实突破 2048 EventLog 上限！）
		for (int32 idx = 0; idx < CrowdNPCs.Num(); ++idx)
		{
			ACWNPCCharacter* ActorNPC = CrowdNPCs[idx];
			const bool bHeavyCrime = ((Hour % 12 == 0) && (idx == 0));
			Sim->EmitEvent(
				bHeavyCrime ? CrimeTag : PatrolTag,
				ActorNPC->NPCID,
				ZoneNames[idx % ZoneNames.Num()],
				TEXT("{\"StressHour\":true}"));

			// 更新记忆条目与周期性 HTN 评估
			if (idx % 4 == Hour % 4)
			{
				if (UCWNPCMemoryComponent* Mem = ActorNPC->GetMemoryComponent())
				{
					FCWNPCMemoryRecord Rec;
					Rec.MemoryID = FName(*FString::Printf(TEXT("Mem_Stress_H%d_N%d"), Hour, idx));
					Rec.Tier = ECWNPCMemoryTier::Episodic;
					Rec.Predicate.Op = ECWPredicateOp::GlobalFactPresent;
					Rec.Predicate.TagOrKey = FName(TEXT("Fact.Stress.Routine"));
					Rec.Summary = TEXT("Routine hour tick");
					Rec.InitialSalience = 0.4f;
					Rec.Severity = 20;
					Rec.Source = ECWBeliefSource::DirectWitness;
					Mem->RecordEpisodicMemory(Rec, Sim);
				}
				if (UCWNPCPlannerComponent* Planner = ActorNPC->GetPlannerComponent())
				{
					Planner->EvaluateAndPlan(false);
				}
			}
		}

		// 验证随机热点邻域查询与 Controller Tick 在多小时推演下保持流畅
		TArray<ACWNPCCharacter*> SpotQuery;
		Spatial->QueryNPCsInRadius(SampleNear->GetActorLocation(), 1000.0f, SpotQuery, true);
		for (int32 k = 0; k < 6; ++k)
		{
			if (ACWAIController* AI = CrowdNPCs[(Hour + k * 6) % CrowdNPCs.Num()]->GetCWAIController())
			{
				AI->UpdateDistanceTickThrottling();
			}
		}
	}

	const double ElapsedWallMs = (FPlatformTime::Seconds() - StartWallSec) * 1000.0;
	const int64 EventsEmitted = WS->GetCurrentSeqID() - SeqStart;
	const int32 FinalEventLogCount = WS->GetEventLog().Num();

	bool bEvictedOldSeq = false;
	WS->GetEventsSinceSeqID(SeqStart, bEvictedOldSeq);
	if (EventsEmitted < 2500 || FinalEventLogCount > 2048 || !bEvictedOldSeq)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL B1] 72h 事件窗有界性校验失败 (Emitted=%lld Buffer=%d Evicted=%d)"),
			EventsEmitted, FinalEventLogCount, bEvictedOldSeq ? 1 : 0);
		return false;
	}

	// 验证全部 36 个压测 NPC 的三层记忆严格有界（Working<=16, Episodic<=64）
	for (ACWNPCCharacter* N : CrowdNPCs)
	{
		if (const UCWNPCMemoryComponent* Mem = N->GetMemoryComponent())
		{
			if (Mem->GetWorkingMemoryCount() > 16 || Mem->GetEpisodicMemoryCount() > 64)
			{
				UE_LOG(LogCW, Error, TEXT("[WP09 FAIL B2] NPC %s 记忆数量越界 (W=%d E=%d)"),
					*N->NPCID.ToString(), Mem->GetWorkingMemoryCount(), Mem->GetEpisodicMemoryCount());
				return false;
			}
		}
	}

	// =========================================================================
	// Part C: 双管线软预算上限验证 + 超限优先弃策优雅降级（严禁整局永久熔断）
	// =========================================================================
	const int32 SoftBudgetCap = UCWNPCStrategyService::GetSessionSoftBudgetCap(World);
	// 验证 40 个 NPC 场景下预算自适应至 3 * NPCCount (>= 24)
	if (SoftBudgetCap < 24)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL C1] SessionSoftBudgetCap 异常 (%d)"), SoftBudgetCap);
		return false;
	}

	// 推进模拟到预算边界后触发一次非紧急重规划 -> 验证真实触发 PriorityDropFallback 且熔断器保持 Closed（无整局永久锁死）
	CWBenchmarkWP09Detail::SetCognitiveModeConsole(0);
	StrategySvc->ResetSessionCountersForTest();
	Arbiter->ResetStateForTest();
	StrategySvc->RecordSyntheticLLMCallsForBudgetTest(SoftBudgetCap);

	const int32 CombinedCallsAtCap = StrategySvc->GetCombinedSessionLLMCalls();
	const bool bDropTriggered = StrategySvc->RequestReplanForNPC(
		SampleNear, 0.78f, TEXT("StressNonEmergencyBudgetProbe"), false);

	if (!bDropTriggered ||
		StrategySvc->GetPriorityDropFallbackCount() < 1 ||
		StrategySvc->GetCircuitBreakerState() != ECWCircuitBreakerState::Closed ||
		CombinedCallsAtCap > SoftBudgetCap)
	{
		UE_LOG(LogCW, Error, TEXT("[WP09 FAIL C2] 软预算优先弃策优雅降级未按预期触发或误触熔断器 (Triggered=%d Drops=%d Breaker=%d Calls=%d/%d)"),
			bDropTriggered ? 1 : 0,
			StrategySvc->GetPriorityDropFallbackCount(),
			static_cast<int32>(StrategySvc->GetCircuitBreakerState()),
			CombinedCallsAtCap,
			SoftBudgetCap);
		return false;
	}

	CWBenchmarkWP09Detail::SetCognitiveModeConsole(1);

	const FString MetricsJson = FString::Printf(TEXT(
		"{\n"
		"  \"Scenario\": \"wp09_stress\",\n"
		"  \"Status\": \"PASS\",\n"
		"  \"WP09_SpatialThrottlingAnd72hStress\": true,\n"
		"  \"Metrics\": {\n"
		"    \"TotalRegisteredNPCs\": %d,\n"
		"    \"SimulatedGameHours\": 72,\n"
		"    \"WallTimeMs\": %.2f,\n"
		"    \"TotalEventsEmitted\": %lld,\n"
		"    \"BoundedEventLogSize\": %d,\n"
		"    \"WindowEvictedAsExpected\": %s,\n"
		"    \"SessionSoftBudgetCap\": %d,\n"
		"    \"PriorityDropFallbackCount\": %d,\n"
		"    \"CircuitBreakerRemainedClosed\": true\n"
		"  }\n"
		"}\n"),
		Spatial->GetRegisteredNPCCount(),
		ElapsedWallMs,
		EventsEmitted,
		FinalEventLogCount,
		bEvictedOldSeq ? TEXT("true") : TEXT("false"),
		SoftBudgetCap,
		StrategySvc->GetPriorityDropFallbackCount());

	const FString SavedDir = FPaths::ProjectSavedDir() / TEXT("TheCovertWeb");
	IFileManager::Get().MakeDirectory(*SavedDir, true);
	FFileHelper::SaveStringToFile(MetricsJson, *(SavedDir / TEXT("Regression_Summary_WP09_Metrics.json")));

	const int32 DropCountForReport = StrategySvc->GetPriorityDropFallbackCount();

	// =========================================================================
	// Part D [WP09-P0-1]: Arbiter 主闸门三断言组
	// 旧实现里裸 bBudgetTight 排在 bPriorityDropFallback 之前，预算一紧就恒真短路，
	// 导致高优事件被一并降级；本组用遥测 Summary 直接校验修复后的分级语义。
	// =========================================================================
	{
		const FName ProbeQuest = FName(TEXT("Q1_TradeDispute"));
		auto MakeProbeEscalation = [](FName QuestID, bool bHighPriority)
		{
			FCWQuestArbiterEscalation Esc;
			Esc.QuestID = QuestID;
			Esc.TriggerReason = FName(TEXT("WP09BudgetProbe"));
			Esc.CascadeDepth = 0;
			Esc.TriggeringEvent.EventTag = FGameplayTag::RequestGameplayTag(
				bHighPriority ? FName(TEXT("Act.Combat.Eliminated")) : FName(TEXT("Act.Faction.Reputation")), false);
			Esc.TriggeringEvent.InstigatorID = FName(TEXT("Player"));
			Esc.TriggeringEvent.TargetID = FName(TEXT("NPC_CaptainVance"));
			return Esc;
		};
		auto LastArbiterSummary = [Arbiter]() -> FString
		{
			const TArray<FCWQuestArbiterTelemetryRecord>& Hist = Arbiter->GetTelemetryHistory();
			return Hist.Num() > 0 ? Hist.Last().Summary : FString();
		};

		// 组 A：预算顶格 (=cap) 但未越 2×cap —— 高优事件不得被「优先弃策」降级
		StrategySvc->ResetSessionCountersForTest();
		Arbiter->ResetStateForTest();
		StrategySvc->RecordSyntheticLLMCallsForBudgetTest(SoftBudgetCap);
		Arbiter->ClearDispatchCooldownForTest();
		Arbiter->DispatchEscalationForTest(MakeProbeEscalation(ProbeQuest, /*bHighPriority*/ true));
		const FString HighPrioAtCap = LastArbiterSummary();
		if (HighPrioAtCap.Contains(TEXT("PriorityDrop")) || HighPrioAtCap.Contains(TEXT("HardBudgetExhausted")))
		{
			UE_LOG(LogCW, Error, TEXT("[WP09 FAIL D1] 预算顶格时高优事件被降级 (Summary=%s) —— 主闸门短路 Bug 未修复"), *HighPrioAtCap);
			return false;
		}

		// 组 B：预算顶格时低优事件必须仍被优先弃策降级
		Arbiter->ClearDispatchCooldownForTest();
		Arbiter->DispatchEscalationForTest(MakeProbeEscalation(ProbeQuest, /*bHighPriority*/ false));
		const FString LowPrioAtCap = LastArbiterSummary();
		if (!LowPrioAtCap.Contains(TEXT("PriorityDrop")))
		{
			UE_LOG(LogCW, Error, TEXT("[WP09 FAIL D2] 预算顶格时低优事件未被优先弃策降级 (Summary=%s)"), *LowPrioAtCap);
			return false;
		}

		// 组 C：越过 2×cap 硬上限 —— 高优事件也必须一视同仁停发
		StrategySvc->RecordSyntheticLLMCallsForBudgetTest(SoftBudgetCap);
		Arbiter->ClearDispatchCooldownForTest();
		Arbiter->DispatchEscalationForTest(MakeProbeEscalation(ProbeQuest, /*bHighPriority*/ true));
		const FString HighPrioAtHardCap = LastArbiterSummary();
		if (!HighPrioAtHardCap.Contains(TEXT("HardBudgetExhausted")))
		{
			UE_LOG(LogCW, Error, TEXT("[WP09 FAIL D3] 越过 2×cap 后高优事件未被硬上限拦停 (Summary=%s)"), *HighPrioAtHardCap);
			return false;
		}

		UE_LOG(LogCW, Display, TEXT("[WP09-P0-1] 预算分级语义校验 PASS (cap=%d | 高优@cap=%s | 低优@cap=%s | 高优@2cap=%s)"),
			SoftBudgetCap, *HighPrioAtCap, *LowPrioAtCap, *HighPrioAtHardCap);
	}

	// =========================================================================
	// Part E [Client P0/P1]: ParallelFor 多线程五维效用确定性校验 + 内存/流式遥测
	// =========================================================================
	{
		CW_PROFILE_SCOPE(CW_Bench_ParallelMotiveVerify);
		TArray<ACWNPCCharacter*> AllRegisteredNPCs;
		Spatial->GetAllRegisteredNPCs(AllRegisteredNPCs, /*bAliveOnly*/ false);

		TArray<FCWNPCMotiveEvalInput> EvalInputs;
		EvalInputs.Reserve(AllRegisteredNPCs.Num());
		for (ACWNPCCharacter* NPC : AllRegisteredNPCs)
		{
			if (UCWNPCPlannerComponent* Planner = NPC ? NPC->FindComponentByClass<UCWNPCPlannerComponent>() : nullptr)
			{
				FCWNPCMotiveEvalInput Snapshot;
				if (Planner->CaptureMotiveEvalInput(WS, Registry, Snapshot))
				{
					EvalInputs.Add(Snapshot);
				}
			}
		}

		TArray<FCWMotiveScoreBreakdown> SerialResults;
		TArray<FCWMotiveScoreBreakdown> ParallelResults;
		const double TSerialStart = FPlatformTime::Seconds();
		UCWNPCPlannerComponent::EvaluateFiveMotivesBatchParallel(EvalInputs, SerialResults, /*bForceSerial*/ true);
		const double SerialMs = (FPlatformTime::Seconds() - TSerialStart) * 1000.0;

		const double TParStart = FPlatformTime::Seconds();
		UCWNPCPlannerComponent::EvaluateFiveMotivesBatchParallel(EvalInputs, ParallelResults, /*bForceSerial*/ false);
		const double ParallelMs = (FPlatformTime::Seconds() - TParStart) * 1000.0;

		if (SerialResults.Num() != ParallelResults.Num())
		{
			UE_LOG(LogCW, Error, TEXT("[WP09 FAIL E1] ParallelFor 批量输出数量不一致 (%d vs %d)"), SerialResults.Num(), ParallelResults.Num());
			return false;
		}
		for (int32 i = 0; i < SerialResults.Num(); ++i)
		{
			const FCWMotiveScoreBreakdown& A = SerialResults[i];
			const FCWMotiveScoreBreakdown& B = ParallelResults[i];
			if (A.SurvivalRoutineScore != B.SurvivalRoutineScore
				|| A.OccupationEconomyScore != B.OccupationEconomyScore
				|| A.TerritoryOrderScore != B.TerritoryOrderScore
				|| A.FactionLongTermScore != B.FactionLongTermScore
				|| A.QuestStakesScore != B.QuestStakesScore
				|| A.DominantMotive != B.DominantMotive
				|| A.TotalScore != B.TotalScore)
			{
				UE_LOG(LogCW, Error, TEXT("[WP09 FAIL E2] ParallelFor 确定性校验失败 @ Index=%d"), i);
				return false;
			}
		}

		const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
		const double UsedPhysicalMB = static_cast<double>(MemStats.UsedPhysical) / (1024.0 * 1024.0);
		const UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(World);
		UE_LOG(LogCW, Display,
			TEXT("[WP09-P1] ParallelFor Determinism PASS (N=%d | Serial=%.3fms | Parallel=%.3fms) | PhysMem=%.1fMB | ItemsInGrid=%d | StreamSyncFallbacks=%d"),
			EvalInputs.Num(),
			SerialMs,
			ParallelMs,
			UsedPhysicalMB,
			Spatial->GetRegisteredItemCount(),
			Streaming ? Streaming->GetSyncFallbackCount() : -1);
	}

	// 口径说明：StressNPCs=36 动态生成，Registered=注册表实时总数（含场景具身与装配前遗留实体）
	UE_LOG(LogCW, Display, TEXT("[WP09 PASS] StressNPCs=%d (Registered=%d) | 72h Stress in %.2fms | Events=%lld (Buffer=%d) | BudgetDrops=%d (Breaker=Closed)"),
		SpawnCount, Spatial->GetRegisteredNPCCount(), ElapsedWallMs, EventsEmitted, FinalEventLogCount, DropCountForReport);
	return true;
}
