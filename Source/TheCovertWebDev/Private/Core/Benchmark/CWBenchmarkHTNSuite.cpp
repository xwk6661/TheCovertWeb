// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkHTNSuite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "TheCovertWebDevModule.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWHTNTypes.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/CWNPCCharacter.h"
#include "HAL/IConsoleManager.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "EngineUtils.h"

#if !UE_BUILD_SHIPPING

namespace CWBenchmarkWP07Detail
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

bool UCWBenchmarkHTNSuite::RunHTNSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UWorld* World = Runner->GetWorld();
	if (!Owner || !World)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL] Owner GameMode 或 World 为空"));
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT(">>> [WP-07] 纯确定性 HTN 规划 (Mode=1)、48h 无玩家介入推演、计划栈挂起/重规划与双向闭环验证 <<<"));

	// 强制纯确定性 Mode = 1，确认 0 次 LLM 调用也可自主完成多阶段演化与任务推动
	if (IConsoleVariable* ModeVar = IConsoleManager::Get().FindConsoleVariable(TEXT("cw.Cognitive.Mode")))
	{
		ModeVar->Set(1);
	}

	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	UCWQuestWebSubsystem* QuestWeb = World->GetSubsystem<UCWQuestWebSubsystem>();
	UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>();
	UCWNPCStrategyService* CogSched = World->GetSubsystem<UCWNPCStrategyService>();
	UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get();
	if (!WS || !Sim || !QuestWeb || !Clock || !CogSched || !Registry)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL] 核心子系统缺失"));
		return false;
	}
	CogSched->BindToWorldSimulation(Sim);
	CogSched->ResetCircuitBreakerForTest();
	const int32 CallsBefore = CogSched->GetTotalLLMCallsThisSession();

	ACWNPCCharacter* Vance = CWBenchmarkWP07Detail::FindNPC(World, FName(TEXT("NPC_CaptainVance")));
	ACWNPCCharacter* Orin = CWBenchmarkWP07Detail::FindNPC(World, FName(TEXT("NPC_MerchantOrin")));
	if (!Vance || !Orin || !Vance->GetPlannerComponent() || !Orin->GetPlannerComponent())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL] Vance/Orin 或 PlannerComponent 未装配"));
		return false;
	}

	UCWNPCPlannerComponent* VancePlanner = Vance->GetPlannerComponent();
	UCWNPCPlannerComponent* OrinPlanner = Orin->GetPlannerComponent();
	ACWAIController* VanceAI = Vance->GetCWAIController();
	if (!VanceAI || VancePlanner->GetRegisteredMethods().Num() < 2)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 1] BlackRiverTrade JSON HTNMethods 未注册到 NPC Planner (%d)"),
			VancePlanner->GetRegisteredMethods().Num());
		return false;
	}

	// =========================================================================
	// Part A: 验证 48 游戏小时无玩家干预模拟中：五维效用打分 + Orin TradeRun 自主推进
	// =========================================================================
	Clock->AdvanceHours(12.0f);
	if (!OrinPlanner->EvaluateAndPlan(true) || !OrinPlanner->HasActivePlan())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 2a] Orin HTN 自主规划 TradeRun 失败"));
		return false;
	}
	// 逐步推进 Orin 多阶段子任务直至完结
	for (int32 step = 0; step < 3 && OrinPlanner->HasActivePlan(); ++step)
	{
		OrinPlanner->CompleteActiveLeafStepForTest(ECWPackageCompletionStatus::Succeeded);
	}
	if (OrinPlanner->GetCompletedPlanCount() < 1 || !WS->HasGlobalFact(FName(TEXT("Fact.HTN.TradeCompleted.NPC_MerchantOrin"))))
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 2b] Orin 多阶段 TradeRun 未完成或未写出世界事实"));
		return false;
	}

	// =========================================================================
	// Part B: 死写清理 + LockOrGuardZone 真实落地为 ECWAIPackageType::GuardZone
	// =========================================================================
	{
		FCWCognitiveSnapshot VanceSnap = CogSched->BuildNPCSnapshot(Vance, TEXT("WP07GuardZoneTest"));
		const FString GuardJson = TEXT(
			"{\"goal\":\"LockOrGuardZone\",\"target_id\":\"Zone_CaravanCamp\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"封锁这片营地！\",\"greeting_brief\":\"此地已封控\"}");
		CogSched->SimulateAsyncProposalResponseForTest(
			Vance->NPCID, FGuid::NewGuid(),
			Vance->GetCognitiveComponent()->GetCognitiveEpochUnsigned(),
			VanceSnap.SnapshotSeqID, VanceSnap, GuardJson, false, 150);

		if (VanceAI->GetCurrentPackageType() != ECWAIPackageType::GuardZone)
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 3a] LockOrGuardZone 未落地为 GuardZone 行为包 (Actual=%d)"),
				static_cast<int32>(VanceAI->GetCurrentPackageType()));
			return false;
		}
		if (VanceAI->BlackboardComponent && !VanceAI->BlackboardComponent->GetValueAsString(FName(TEXT("CognitiveGoal"))).IsEmpty())
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 3b] 仍向 Blackboard 写入零消费者死键 CognitiveGoal"));
			return false;
		}
		// 执行 GuardZone 逻辑并验证 ZoneFlag 写入
		Vance->SetActorLocation(VanceAI->GetCurrentPackage().AnchorLocation);
		VanceAI->ExecuteCurrentPackage(0.2f);
		if (!WS->GetZoneFlag(FName(TEXT("Zone_CaravanCamp")), FName(TEXT("GateAccess"))).Equals(TEXT("Locked")))
		{
			UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 3c] GuardZone 执行包未将 GateAccess 设为 Locked"));
			return false;
		}
	}

	// =========================================================================
	// Part C: 中断挂起 + 弹栈重验恢复 (Valid Resume) vs 失效重规划 (Invalidated Replan)
	// =========================================================================
	Clock->AdvanceHours(18.0f); // 总计推进 30h
	// 先注入线索 Fact.BlackRiver.LedgerExamined 并拉高 QuestStakes -> 触发 SeizeCaravan ([Patrol_To_Camp, Guard_Camp, Arrest_Orin])
	FCWSemanticEntry LedgerFact;
	LedgerFact.EntryID = FName(TEXT("Fact.BlackRiver.LedgerExamined"));
	LedgerFact.PayloadType = ECWPayloadType::WorldFact;
	Sim->AddGlobalFact(LedgerFact);
	VancePlanner->NotifyQuestStakeSignal(FName(TEXT("Q1_TradeDispute")), 60);

	if (!VancePlanner->HasActivePlan() || !VancePlanner->GetTopPlanFrame() ||
		VancePlanner->GetTopPlanFrame()->CompoundTask != ECWHTNCompoundTask::SeizeCaravan)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 4a] 线索出现后 Vance 未选择 SeizeCaravan HTN 方法"));
		return false;
	}

	// 推进第 1 步 (Patrol_To_Camp -> Guard_Camp)
	VancePlanner->CompleteActiveLeafStepForTest(ECWPackageCompletionStatus::Succeeded);
	if (!VancePlanner->GetTopPlanFrame() || VancePlanner->GetTopPlanFrame()->CurrentStepIndex != 1)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 4b] 叶子包完成回调未推进 HTN CurrentStepIndex 到 1"));
		return false;
	}

	// C1: 玩家发起对话打断 -> 计划栈压栈挂起 -> 对话结束前置仍成立 -> 从第 1 步断点恢复
	VanceAI->NotifyDialogueStarted(nullptr);
	if (!VancePlanner->IsTopPlanSuspended())
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 4c] 对话打断未将 HTN 计划栈挂起"));
		return false;
	}
	VanceAI->NotifyDialogueEnded();
	if (VancePlanner->IsTopPlanSuspended() || !VancePlanner->GetTopPlanFrame() ||
		VancePlanner->GetTopPlanFrame()->CompoundTask != ECWHTNCompoundTask::SeizeCaravan ||
		VancePlanner->GetTopPlanFrame()->CurrentStepIndex != 1)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 4d] 对话结束后前条件仍成立但未从断点 StepIndex=1 恢复 SeizeCaravan"));
		return false;
	}

	// C2: 再打断，期间击杀 Orin 使 SeizeCaravan 前置条件 (EntityDead(NPC_MerchantOrin, bNegate=true)) 失效 -> 结束打断应重规划至 GuardZone!
	VanceAI->NotifyDialogueStarted(nullptr);
	Sim->MarkEntityDead(Orin->NPCID);
	VanceAI->NotifyDialogueEnded();
	if (VancePlanner->GetInvalidatedReplanCount() < 1 || !VancePlanner->HasActivePlan() ||
		VancePlanner->GetTopPlanFrame()->CompoundTask != ECWHTNCompoundTask::GuardZone)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 4e] Orin 死亡后旧计划未弹栈重规划为 GuardZone (ReplanCnt=%d Task=%d)"),
			VancePlanner->GetInvalidatedReplanCount(),
			VancePlanner->GetTopPlanFrame() ? static_cast<int32>(VancePlanner->GetTopPlanFrame()->CompoundTask) : -1);
		return false;
	}

	// =========================================================================
	// Part D: 双向闭环测试 (恢复 Orin 存活重跑 SeizeCaravan 全 3 步 -> 无玩家介入直接推动 Q1_TradeDispute 完成!)
	// =========================================================================
	Clock->AdvanceHours(18.0f); // 总计推进 48h!
	Sim->SyncEntityHealth(Orin->NPCID, 100.0f);
	Orin->Revive();
	VancePlanner->ResetPlannerState();
	VancePlanner->RegisterHTNMethods(Registry->FindNPCSpec(Vance->NPCID)->HTNMethods);
	VancePlanner->NotifyQuestStakeSignal(FName(TEXT("Q1_TradeDispute")), 60);

	for (int32 s = 0; s < 4 && VancePlanner->HasActivePlan(); ++s)
	{
		VancePlanner->CompleteActiveLeafStepForTest(ECWPackageCompletionStatus::Succeeded);
	}

	const FCWQuestRuntimeState* Q1After = WS->FindQuestState(FName(TEXT("Q1_TradeDispute")));
	const int32 CallsAfter = CogSched->GetTotalLLMCallsThisSession();
	if (!Q1After || WS->GetZoneControllingFaction(FName(TEXT("Zone_CaravanCamp"))) != FName(TEXT("Faction.Lordship")) ||
		Q1After->Lifecycle != ECWQuestLifecycle::Resolved ||
		CallsAfter != CallsBefore ||
		VancePlanner->GetPlanStackDepth() > UCWNPCPlannerComponent::MaxPlanStackDepth)
	{
		UE_LOG(LogCWDev, Error, TEXT("[WP07 FAIL 5] NPC HTN 完成 SeizeCaravan 后未反向推动 Q1_TradeDispute 结案或违规调用了 LLM (Q1=%d Zone=%s Calls=%d/%d)"),
			Q1After ? static_cast<int32>(Q1After->Lifecycle) : -1,
			*WS->GetZoneControllingFaction(FName(TEXT("Zone_CaravanCamp"))).ToString(),
			CallsBefore, CallsAfter);
		return false;
	}

	UE_LOG(LogCWDev, Display, TEXT("[WP07 PASS] 48h Deterministic HTN, Five-Motive Utility, GuardZone, PlanStack Suspend/Replan & Bidirectional QuestWeb Loop Passed! (LLMCalls=0)"));
	return true;
}

#endif // !UE_BUILD_SHIPPING
