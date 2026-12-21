// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkCognitiveSuite.h"

#include "AI/CWNPCStrategyService.h"
#include "AI/CWCognitiveTypes.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWAIController.h"
#include "Blueprint/UserWidget.h"
#include "Character/CWActionPresentationDataAsset.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWLog.h"
#include "Core/Scene/CWSceneSetupSubsystem.h"
#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Dialogue/CWTextAssembler.h"
#include "EngineUtils.h"
#include "GameplayTagContainer.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWWorldActionService.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWCausalTelemetryWidget.h"

namespace
{
	ACWNPCCharacter* FindMirehavenNPC(UWorld* World, FName NPCID)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if ((*It)->NPCID == NPCID)
			{
				return *It;
			}
		}
		return nullptr;
	}
}

bool UCWBenchmarkCognitiveSuite::RunCognitiveSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner)
	{
		return false;
	}

	ACWGameModeBase* GM = Runner->GetOwnerGameMode();
	UWorld* World = GM ? GM->GetWorld() : nullptr;
	UCWWorldState* WS = Runner->GetWorldState();
	UCWWorldSimulation* Sim = Runner->GetWorldSimulation();
	if (!GM || !World || !WS || !Sim)
	{
		UE_LOG(LogCW, Error, TEXT("[Step3-Cognitive] GameMode/World/WorldState/WorldSimulation 缺失"));
		return false;
	}

	UCWNPCStrategyService* Scheduler = World->GetSubsystem<UCWNPCStrategyService>();
	if (!Scheduler)
	{
		UE_LOG(LogCW, Error, TEXT("[Step3-Cognitive] UCWNPCStrategyService 子系统未初始化"));
		return false;
	}

	UE_LOG(LogCW, Display, TEXT(">>> [Step 3 Cognitive Refactor] 运行 Suite A (时序竞态) + Suite B (认识论与门禁) + Suite C (熔断/遥测/动态对话)..."));

	auto ResetMirehavenFresh = [&]() -> bool
	{
		Sim->ResetWorldState();
		if (UCWSceneSetupSubsystem* SceneSetup = World->GetSubsystem<UCWSceneSetupSubsystem>())
		{
			SceneSetup->SetupContentPackScene(GM, TEXT("Data/ContentPacks/MirehavenAbbey.json"));
		}
		Scheduler->BindToWorldSimulation(Sim);
		Scheduler->ResetCircuitBreakerForTest();
		return FindMirehavenNPC(World, FName(TEXT("NPC_InquisitorVael"))) != nullptr
			&& FindMirehavenNPC(World, FName(TEXT("NPC_AbbotCorvus"))) != nullptr
			&& FindMirehavenNPC(World, FName(TEXT("NPC_ApothecaryNera"))) != nullptr
			&& FindMirehavenNPC(World, FName(TEXT("NPC_CaravanMasterDorn"))) != nullptr;
	};

	if (!ResetMirehavenFresh())
	{
		UE_LOG(LogCW, Error, TEXT("[Step3-Cognitive] 装配黑盐修道院 NPC 失败"));
		return false;
	}

	// =========================================================================
	// Suite A: 时序竞态与一致性压测 (Temporal Race & Consistency)
	// =========================================================================

	// A1: 在途窗口内 NPC 死亡 -> CognitiveEpoch 递增 -> STALE_EPOCH_DROPPED
	{
		ACWNPCCharacter* Vael = FindMirehavenNPC(World, FName(TEXT("NPC_InquisitorVael")));
		UCWNPCCognitiveComponent* VaelCog = Vael ? Vael->GetCognitiveComponent() : nullptr;
		if (!Vael || !VaelCog)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite A1] Vael 或 CognitiveComponent 缺失"));
			return false;
		}

		const FCWCognitiveSnapshot Snap = Scheduler->BuildNPCSnapshot(Vael, TEXT("MidFlightDeathRace"));
		const uint32 CapturedEpoch = VaelCog->GetCognitiveEpochUnsigned();
		const int64 CapturedSeq = Snap.SnapshotSeqID;
		const ECWCognitiveGoal GoalBefore = VaelCog->ActiveGoal;

		// 模拟 HTTP 飞在半空中时，目标 NPC 阵亡并递增 Epoch
		Sim->MarkEntityDead(Vael->NPCID);
		VaelCog->IncrementEpoch(TEXT("DiedInCombat"));

		const FString ValidJson = TEXT(
			"{\"goal\":\"LockOrGuardZone\",\"target_id\":\"Gate_StudyDoor\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"封锁院长书房门。\",\"greeting_brief\":\"此地已戒严。\"}");

		const FCWCognitiveVerdict Verdict = Scheduler->SimulateAsyncProposalResponseForTest(
			Vael->NPCID, FGuid::NewGuid(), CapturedEpoch, CapturedSeq, Snap, ValidJson, false, 410);

		if (Verdict.bApproved || Verdict.RejectReason != ECWCognitiveRejectReason::StaleEpochDropped || VaelCog->ActiveGoal != GoalBefore)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite A1 FAIL] 未拦截过期 Epoch 提案! Approved=%d Reason=%d"),
				Verdict.bApproved ? 1 : 0, static_cast<int32>(Verdict.RejectReason));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite A1 PASS] 死亡竞态触发 STALE_EPOCH_DROPPED，脏计划零写入"));
	}

	// A2: SnapshotSeqID 增量漂移重验 -> STALE_WORLD_DRIFT & 死亡目标拦截
	if (!ResetMirehavenFresh())
	{
		return false;
	}
	{
		ACWNPCCharacter* Vael = FindMirehavenNPC(World, FName(TEXT("NPC_InquisitorVael")));
		ACWNPCCharacter* Dorn = FindMirehavenNPC(World, FName(TEXT("NPC_CaravanMasterDorn")));
		UCWNPCCognitiveComponent* VaelCog = Vael ? Vael->GetCognitiveComponent() : nullptr;
		if (!Vael || !Dorn || !VaelCog)
		{
			return false;
		}

		// Case A2a: Vael 正准备去核查书房密柜 (InspectTarget Chest_AbbotStudyBox)，在途窗口内另一事件提前完成核查 -> STALE_WORLD_DRIFT
		const FCWCognitiveSnapshot SnapInspect = Scheduler->BuildNPCSnapshot(Vael, TEXT("InspectRace"));
		const uint32 CapturedEpoch = VaelCog->GetCognitiveEpochUnsigned();
		const int64 CapturedSeq = SnapInspect.SnapshotSeqID;

		Sim->EmitEvent(
			FGameplayTag::RequestGameplayTag(TEXT("Act.Inspection.AnomalyFound"), false),
			FName(TEXT("NPC_ApothecaryNera")),
			FName(TEXT("Chest_AbbotStudyBox")),
			TEXT("{\"Reason\":\"CompletedElsewhere\"}"));

		const FString InspectJson = TEXT(
			"{\"goal\":\"InspectTarget\",\"target_id\":\"Chest_AbbotStudyBox\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"我亲自核验那个铁柜。\",\"greeting_brief\":\"别碰那箱子。\"}");

		const FCWCognitiveVerdict DriftVerdict = Scheduler->SimulateAsyncProposalResponseForTest(
			Vael->NPCID, FGuid::NewGuid(), CapturedEpoch, CapturedSeq, SnapInspect, InspectJson, false, 380);

		if (DriftVerdict.bApproved || DriftVerdict.RejectReason != ECWCognitiveRejectReason::StaleWorldDrift)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite A2a FAIL] 未检出 SeqID 增量漂移 STALE_WORLD_DRIFT! Reason=%d"),
				static_cast<int32>(DriftVerdict.RejectReason));
			return false;
		}

		// Case A2b: Dorn 在异步窗口期死亡 -> ConfrontNPC Dorn 严禁生效
		const FCWCognitiveSnapshot SnapConfront = Scheduler->BuildNPCSnapshot(Vael, TEXT("TargetDeathRace"));
		const int64 SeqBeforeDornDeath = SnapConfront.SnapshotSeqID;
		Sim->MarkEntityDead(Dorn->NPCID);

		const FString ConfrontJson = TEXT(
			"{\"goal\":\"ConfrontNPC\",\"target_id\":\"NPC_CaravanMasterDorn\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"站住，多恩！\",\"greeting_brief\":\"商队首领有重大嫌疑。\"}");

		const FCWCognitiveVerdict DeadTargetVerdict = Scheduler->SimulateAsyncProposalResponseForTest(
			Vael->NPCID, FGuid::NewGuid(), VaelCog->GetCognitiveEpochUnsigned(), SeqBeforeDornDeath, SnapConfront, ConfrontJson, false, 320);

		if (DeadTargetVerdict.bApproved ||
			(DeadTargetVerdict.RejectReason != ECWCognitiveRejectReason::HardGateTargetInvalid &&
			 DeadTargetVerdict.RejectReason != ECWCognitiveRejectReason::StaleWorldDrift))
		{
			UE_LOG(LogCW, Error, TEXT("[Suite A2b FAIL] 死亡目标提案未拦截! Approved=%d Reason=%d"),
				DeadTargetVerdict.bApproved ? 1 : 0, static_cast<int32>(DeadTargetVerdict.RejectReason));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite A2 PASS] SeqID 增量漂移重验 (STALE_WORLD_DRIFT) 与在途目标死亡拦截通过"));
	}

	// A3: Single-Flight 并发合并与紧急中断 Epoch 抢占
	if (!ResetMirehavenFresh())
	{
		return false;
	}
	{
		ACWNPCCharacter* Vael = FindMirehavenNPC(World, FName(TEXT("NPC_InquisitorVael")));
		UCWNPCCognitiveComponent* VaelCog = Vael ? Vael->GetCognitiveComponent() : nullptr;
		if (!Vael || !VaelCog)
		{
			return false;
		}

		const FGuid FirstReqId = FGuid::NewGuid();
		VaelCog->bHasInFlightRequest = true;
		VaelCog->InFlightRequestId = FirstReqId;
		VaelCog->LastPlanCompletedWorldTime = -100.0;

		const uint32 EpochBefore = VaelCog->GetCognitiveEpochUnsigned();
		const bool bNonEmergencyTriggered = Scheduler->RequestReplanForNPC(Vael, 0.9f, TEXT("BackgroundNoise"), false);
		if (bNonEmergencyTriggered || !VaelCog->bHasPendingDirtyBeliefs || VaelCog->InFlightRequestId != FirstReqId)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite A3 FAIL] Single-Flight 并发合并失效!"));
			return false;
		}

		Scheduler->RequestReplanForNPC(Vael, 1.0f, TEXT("EmergencyAttack"), true);
		if (VaelCog->GetCognitiveEpochUnsigned() <= EpochBefore)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite A3 FAIL] 紧急中断未递增 CognitiveEpoch 废弃旧请求!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite A3 PASS] Per-NPC Single-Flight 合并与紧急打断 Epoch 抢占通过"));
	}

	// =========================================================================
	// Suite B: 认识论隔离与三层门禁压测 (Epistemic Isolation & Triple Gate)
	// =========================================================================
	if (!ResetMirehavenFresh())
	{
		return false;
	}
	{
		ACWNPCCharacter* Vael = FindMirehavenNPC(World, FName(TEXT("NPC_InquisitorVael")));
		ACWNPCCharacter* Nera = FindMirehavenNPC(World, FName(TEXT("NPC_ApothecaryNera")));
		ACWNPCCharacter* Dorn = FindMirehavenNPC(World, FName(TEXT("NPC_CaravanMasterDorn")));
		if (!Vael || !Nera || !Dorn)
		{
			return false;
		}

		// B1: 零上帝视角验证 + REJECT_EPISTEMIC_LEAK
		const FCWCognitiveSnapshot VaelSnap = Scheduler->BuildNPCSnapshot(Vael, TEXT("EpistemicCheck"));
		for (const FCWBeliefEntry& Entry : VaelSnap.LocalBeliefs)
		{
			const FString K = Entry.Key.ToString();
			if (K.StartsWith(TEXT("Truth.")) || Entry.Value.Contains(TEXT("NPC_CaravanMasterDorn")))
			{
				UE_LOG(LogCW, Error, TEXT("[Suite B1 FAIL] SnapShot 泄露客观 WorldTruth: %s"), *K);
				return false;
			}
		}

		const FString LeakJson = TEXT(
			"{\"goal\":\"ConfrontNPC\",\"target_id\":\"NPC_CaravanMasterDorn\",\"evidence_tag\":\"Truth.Culprit\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"我知道凶手是多恩！\",\"greeting_brief\":\"证据直指多恩。\"}");

		const FCWCognitiveVerdict LeakVerdict = Scheduler->SimulateAsyncProposalResponseForTest(
			Vael->NPCID, FGuid::NewGuid(), VaelSnap.CognitiveEpoch, VaelSnap.SnapshotSeqID, VaelSnap, LeakJson, false, 290);

		if (LeakVerdict.bApproved || LeakVerdict.RejectReason != ECWCognitiveRejectReason::EpistemicLeak)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite B1 FAIL] 偷看 WorldTruth 提案未被 REJECT_EPISTEMIC_LEAK 拦截! Reason=%d"),
				static_cast<int32>(LeakVerdict.RejectReason));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite B1 PASS] Zero Omniscience 隔离与 REJECT_EPISTEMIC_LEAK 拦截通过"));

		// B2: 越权硬件拦截 (Hard Gate Unauthorized)
		FCWCognitiveSnapshot NeraSnap = Scheduler->BuildNPCSnapshot(Nera, TEXT("CapabilityAudit"));
		// 即使白名单被污染允许了 LockOrGuardZone，L2 职能门禁仍必须硬拒绝药师锁门
		NeraSnap.AllowedGoals.AddUnique(ECWCognitiveGoal::LockOrGuardZone);
		NeraSnap.AllowedActionIDs.AddUnique(FName(TEXT("LockOrGuardZone")));
		const FString NeraLockJson = TEXT(
			"{\"goal\":\"LockOrGuardZone\",\"target_id\":\"Gate_StudyDoor\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"我要封锁整个修道院。\",\"greeting_brief\":\"任何人不得离开。\"}");
		const FCWCognitiveVerdict NeraLockVerdict = UCWActionValidator::ValidateCognitiveProposal(WS, NeraSnap, NeraLockJson);
		if (NeraLockVerdict.bApproved || NeraLockVerdict.RejectReason != ECWCognitiveRejectReason::HardGateUnauthorized)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite B2a FAIL] 药师越权 LockOrGuardZone 未拦截!"));
			return false;
		}

		// 关系 > -50 且无重罪目击禁止 EngageHostile
		FCWCognitiveSnapshot DornSnap = Scheduler->BuildNPCSnapshot(Dorn, TEXT("HostileThresholdAudit"));
		DornSnap.AllowedGoals.AddUnique(ECWCognitiveGoal::EngageHostile);
		DornSnap.AllowedActionIDs.AddUnique(FName(TEXT("EngageHostile")));
		const FString DornAttackJson = TEXT(
			"{\"goal\":\"EngageHostile\",\"target_id\":\"Player\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[],\"relation_deltas\":[],\"bark_line\":\"去死吧！\",\"greeting_brief\":\"亮兵器吧！\"}");
		const FCWCognitiveVerdict DornAttackVerdict = UCWActionValidator::ValidateCognitiveProposal(WS, DornSnap, DornAttackJson);
		if (DornAttackVerdict.bApproved || DornAttackVerdict.RejectReason != ECWCognitiveRejectReason::HardGateUnauthorized)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite B2b FAIL] 低敌意/无目击越权 EngageHostile 未拦截!"));
			return false;
		}

		// 越权命名空间 / WhitelistViolation
		const FString BadBeliefKeyJson = TEXT(
			"{\"goal\":\"MaintainRoutine\",\"target_id\":\"None\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[{\"key\":\"Truth.FakeWrite\",\"value\":\"true\",\"confidence\":1.0}],\"relation_deltas\":[],\"bark_line\":\"如常巡视。\",\"greeting_brief\":\"无事。\"}");
		const FCWCognitiveVerdict BadNamespaceVerdict = UCWActionValidator::ValidateCognitiveProposal(WS, VaelSnap, BadBeliefKeyJson);
		if (BadNamespaceVerdict.bApproved || BadNamespaceVerdict.RejectReason != ECWCognitiveRejectReason::WhitelistViolation)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite B2c FAIL] 非法写入 Truth.* 命名空间未拒绝!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite B2 PASS] 职能越权/攻击阈值/Truth写保护硬门禁拦截通过"));

		// B3: L1 Relation [-40, +40] 钳位 & L3 台词防出戏清洗
		const FString DirtyLineExtremeRelJson = TEXT(
			"{\"goal\":\"InspectTarget\",\"target_id\":\"Chest_DornSupplyCrate\",\"evidence_tag\":\"None\","
			"\"belief_updates\":[{\"key\":\"Suspect.Vael.CheckCrate\",\"value\":\"pending\",\"confidence\":0.8}],\"relation_deltas\":[{\"target_id\":\"Player\",\"delta\":-99}],\"bark_line\":\"我在系统[T:01]看到了NPC_Corvus面板\",\"greeting_brief\":\"有需要再说。\"}");

		const FCWCognitiveVerdict ClampAndSanitizeVerdict = Scheduler->SimulateAsyncProposalResponseForTest(
			Vael->NPCID, FGuid::NewGuid(), VaelSnap.CognitiveEpoch, VaelSnap.SnapshotSeqID, VaelSnap, DirtyLineExtremeRelJson, false, 260);

		if (!ClampAndSanitizeVerdict.bApproved ||
			ClampAndSanitizeVerdict.Proposal.RelationDeltas.Num() != 1 ||
			ClampAndSanitizeVerdict.Proposal.RelationDeltas[0].Delta != -40 ||
			!ClampAndSanitizeVerdict.bTextSanitizedFallback ||
			!ClampAndSanitizeVerdict.Proposal.BarkLine.IsEmpty())
		{
			UE_LOG(LogCW, Error, TEXT("[Suite B3 FAIL] 关系值 [-40,+40] 钳位或 L3 台词清洗兜底未生效!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite B3 PASS] L1 [-40,+40] 钳位与 L3 出戏台词安全剥离通过"));
	}

	// =========================================================================
	// Suite C: 熔断降级、0-Tick 遥测看板与动态对话/危机倒计时闭环
	// =========================================================================
	if (!ResetMirehavenFresh())
	{
		return false;
	}
	{
		ACWNPCCharacter* Vael = FindMirehavenNPC(World, FName(TEXT("NPC_InquisitorVael")));
		ACWNPCCharacter* Nera = FindMirehavenNPC(World, FName(TEXT("NPC_ApothecaryNera")));
		UCWNPCCognitiveComponent* VaelCog = Vael ? Vael->GetCognitiveComponent() : nullptr;
		if (!Vael || !Nera || !VaelCog)
		{
			return false;
		}

		// C1: 连续 3 次网络/超时失败 -> 全局熔断器开启 (Open) -> 0ms 确定性 Utility 兜底
		const FCWCognitiveSnapshot VaelSnap = Scheduler->BuildNPCSnapshot(Vael, TEXT("CircuitTest"));
		for (int32 i = 0; i < 3; ++i)
		{
			Scheduler->SimulateAsyncProposalResponseForTest(
				Vael->NPCID, FGuid::NewGuid(), VaelSnap.CognitiveEpoch, VaelSnap.SnapshotSeqID, VaelSnap, TEXT(""), true, 3500);
		}
		if (Scheduler->GetCircuitBreakerState() != ECWCircuitBreakerState::Open || Scheduler->GetConsecutiveFailures() < 3)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C1 FAIL] 连续 3 次超时未能触发熔断器 Open!"));
			return false;
		}

		VaelCog->LastPlanCompletedWorldTime = -100.0;
		Sim->SetIsolatedNPCBelief(
			Vael->NPCID,
			FName(TEXT("Belief.Vael.SuspectsPoison")),
			TEXT("true"),
			0.9f,
			ECWBeliefSource::PlayerClaim,
			FName(TEXT("Player")));
		const bool bFallbackPlanned = Scheduler->RequestReplanForNPC(Vael, 0.9f, TEXT("CircuitFallbackReplan"), false);
		if (!bFallbackPlanned)
		{
			UE_LOG(LogCW, Error,
				TEXT("[Suite C1 FAIL] 熔断 Open 期间 0ms Utility 兜底重规划未激活! (Dead=%d InFlight=%d Salience=%.2f Dirty=%d LastPlan=%.2f Now=%.2f Circuit=%d)"),
				Vael->IsDead() ? 1 : 0,
				VaelCog->bHasInFlightRequest ? 1 : 0,
				VaelCog->AccumulatedSalience,
				VaelCog->bHasPendingDirtyBeliefs ? 1 : 0,
				VaelCog->LastPlanCompletedWorldTime,
				World->GetTimeSeconds(),
				static_cast<int32>(Scheduler->GetCircuitBreakerState()));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite C1 PASS] 3 次故障自动熔断 (Open) 与 0ms 效用兜底接管通过"));

		// C2: UCWCausalTelemetryWidget (0-Tick 事件驱动 + UInvalidationBox 缓存)
		TSubclassOf<UCWCausalTelemetryWidget> TelemetryClass =
			UCWProjectSettings::Get()->ResolveCausalTelemetryWidgetClass();
		UCWCausalTelemetryWidget* TelemetryWidget = TelemetryClass
			? CreateWidget<UCWCausalTelemetryWidget>(World, TelemetryClass)
			: nullptr;
		if (!TelemetryWidget)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C2 FAIL] CreateWidget<UCWCausalTelemetryWidget> 返回空!"));
			return false;
		}
		TelemetryWidget->ActivateTelemetryOverlay();

		if (!TelemetryWidget->HasRootInvalidationBox() || !TelemetryWidget->IsEventDrivenBound())
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C2 FAIL] TelemetryWidget 缺少 RootInvalidationBox 或未绑定事件!"));
			TelemetryWidget->DeactivateTelemetryOverlay();
			return false;
		}

		const int32 RefreshBefore = TelemetryWidget->GetEventRefreshCount();
		const int32 InvalBefore = TelemetryWidget->GetInvalidatedCacheCount();

		Scheduler->NotifyPlayerClaimOrEvidence(
			Nera->NPCID,
			FName(TEXT("Belief.Nera.EvidencePresented")),
			TEXT("Item_SedativeVial"),
			0.85f,
			FName(TEXT("Item_SedativeVial")),
			TEXT("TelemetryEventProbe"));

		if (TelemetryWidget->GetEventRefreshCount() <= RefreshBefore ||
			TelemetryWidget->GetInvalidatedCacheCount() <= InvalBefore ||
			!TelemetryWidget->GetSyncMonitorSummary().Contains(TEXT("WorldSeqID:")) ||
			!TelemetryWidget->GetEpistemicDiffSummary().Contains(TEXT("NPC_ApothecaryNera")) ||
			TelemetryWidget->GetCachedProposalCount() == 0)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C2 FAIL] TelemetryWidget 未在离散事件下完成局部刷新或缺少 4 大视图内容!"));
			TelemetryWidget->DeactivateTelemetryOverlay();
			return false;
		}
		TelemetryWidget->DeactivateTelemetryOverlay();
		UE_LOG(LogCW, Display, TEXT("  [Suite C2 PASS] CWCausalTelemetryWidget (0-Tick + UInvalidationBox + 4视图) 验证通过"));

		// C3: 5 分钟危机倒计时 + Flat Rule DB + DynamicContextDialogue 统一模式
		UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>();
		if (!Clock || !Clock->IsCrisisActive() || Clock->GetCrisisRemainingSeconds() <= 290.0f)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C3a FAIL] 修道院 5 分钟危机倒计时未激活!"));
			return false;
		}

		UCWTextAssembler* Assembler = NewObject<UCWTextAssembler>(World);
		Assembler->LoadRuleDBFromCSV();
		FCWNPCDialogueState DlgState;
		const FString RuleLine = Assembler->QueryContextualRuleLine(FName(TEXT("NPC_InquisitorVael")), TEXT("Threat"), -30, DlgState);
		if (RuleLine.IsEmpty() || RuleLine.Contains(TEXT("NPC_")))
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C3b FAIL] CWDialogueRuleDB.csv 规则库查询失败或包含内部 ID: %s"), *RuleLine);
			return false;
		}

		UCWDialogueSession* DynSession = NewObject<UCWDialogueSession>(World);
		DynSession->StartSession(Vael, nullptr);
		const TArray<FCWDialogueChoice> DynChoices = DynSession->GetAvailableChoices();
		if (DynSession->bIsEnded || DynChoices.Num() < 2 || DynSession->GetCurrentDialogueFullText().IsEmpty())
		{
			UE_LOG(LogCW, Error, TEXT("[Suite C3c FAIL] DynamicContextDialogue 0分支树模式未正常生成选项或开场白! Choices=%d"), DynChoices.Num());
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  [Suite C3 PASS] 5 分钟倒计时 + CWDialogueRuleDB + 0分支树动态对话验证通过 (Line: %s)"), *RuleLine);
	}

	// =========================================================================
	// Suite D (WP-02): 有界 EventLog / 存档 SeqID 连续性 / NPC 范围信念隔离 / 两拍回执 Key 对齐
	// =========================================================================
	{
		UCWWorldState* WpState = NewObject<UCWWorldState>(World);
		UCWWorldSimulation* WpSim = NewObject<UCWWorldSimulation>(World);
		WpSim->Initialize(WpState);

		// D1: EventLog 2048 上限环形裁剪 + bOutWindowEvicted 检出
		const FGameplayTag TestEvtTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Item.Transferred")), false);
		for (int32 idx = 0; idx < UCWWorldState::MaxEventLogCapacity + 15; ++idx)
		{
			WpSim->EmitEvent(TestEvtTag, FName(TEXT("Player")), FName(TEXT("TestContainer")), TEXT("{}"));
		}
		bool bEvicted = false;
		const TArray<FCWWorldEvent> Retained = WpState->GetEventsSinceSeqID(1, bEvicted);
		if (WpState->GetEventLog().Num() > UCWWorldState::MaxEventLogCapacity || !bEvicted || Retained.Num() == 0)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite D1 FAIL] 有界 EventLog 溢出裁剪或窗口淘汰信号失败! Num=%d Evicted=%d"),
				WpState->GetEventLog().Num(), bEvicted ? 1 : 0);
			return false;
		}

		// D2: 存档往返 NextEventSeqID 连续性 + 派系/区域/EntityFlag/SkillCheck 往返
		WpSim->ModifyFactionReputation(FName(TEXT("Faction.Lord")), 25);
		WpSim->ModifyFactionRelation(FName(TEXT("Faction.Lord")), FName(TEXT("Faction.Gang")), -60);
		WpSim->SetZoneControl(FName(TEXT("Zone_Dock")), FName(TEXT("Faction.Gang")));
		WpSim->SetZoneFlag(FName(TEXT("Zone_Dock")), FName(TEXT("SupplyStatus")), TEXT("Disrupted"));
		WpSim->SetEntityStateFlag(FName(TEXT("NPC_Target")), FName(TEXT("Arrested")), TEXT("true"));
		WpSim->RecordSkillCheckResult(FName(TEXT("Check_Speech_01")), FName(TEXT("Player")), true);

		const int64 SeqBeforeSave = WpState->GetNextEventSeqID();
		FString SaveJson;
		if (!WpSim->ExportDeltaSave(SaveJson) || SaveJson.IsEmpty())
		{
			UE_LOG(LogCW, Error, TEXT("[Suite D2 FAIL] ExportDeltaSave 失败!"));
			return false;
		}
		WpSim->ResetWorldState();
		if (!WpSim->ImportDeltaSave(SaveJson) ||
			WpState->GetNextEventSeqID() != SeqBeforeSave + 1 || // ImportDeltaSave 自身会发射 1 条 Act.Save.Restored 事件
			WpState->GetFactionReputation(FName(TEXT("Faction.Lord"))) != 25 ||
			WpState->GetFactionRelation(FName(TEXT("Faction.Lord")), FName(TEXT("Faction.Gang"))) != -60 ||
			WpState->GetZoneControllingFaction(FName(TEXT("Zone_Dock"))) != FName(TEXT("Faction.Gang")) ||
			WpState->GetZoneFlag(FName(TEXT("Zone_Dock")), FName(TEXT("SupplyStatus"))) != TEXT("Disrupted") ||
			WpState->GetEntityStateFlag(FName(TEXT("NPC_Target")), FName(TEXT("Arrested"))) != TEXT("true") ||
			!WpState->HasSkillCheckPassed(FName(TEXT("Player")), FName(TEXT("Check_Speech_01"))))
		{
			UE_LOG(LogCW, Error, TEXT("[Suite D2 FAIL] 存档往返 NextEventSeqID 或新账本还原不一致! GotSeq=%lld Expected=%lld"),
				WpState->GetNextEventSeqID(), SeqBeforeSave + 1);
			return false;
		}

		// D3: 跨 NPC 信念读取负例（未传 NPCID 或跨 NPC 一律返回 Not Found）
		WpSim->SetIsolatedNPCBelief(FName(TEXT("NPC_Alpha")), FName(TEXT("Belief.Alpha.Secret")), TEXT("true"), 1.0f, ECWBeliefSource::DirectWitness);
		FString ReadVal;
		if (WpState->GetNPCBelief(NAME_None, FName(TEXT("Belief.Alpha.Secret")), ReadVal) ||
			WpState->GetNPCBelief(FName(TEXT("NPC_Beta")), FName(TEXT("Belief.Alpha.Secret")), ReadVal) ||
			!WpState->GetNPCBelief(FName(TEXT("NPC_Alpha")), FName(TEXT("Belief.Alpha.Secret")), ReadVal) ||
			ReadVal != TEXT("true"))
		{
			UE_LOG(LogCW, Error, TEXT("[Suite D3 FAIL] 信念读取未严格执行 NPC 范围隔离!"));
			return false;
		}

		// D4: 两拍回执 Key 对齐回归（4 组 Key 均命中非兜底文案）
		UCWTextAssembler* ReceiptAssembler = NewObject<UCWTextAssembler>(World);
		FCWNPCDialogueState TmpDlg;
		const TArray<FName> ReceiptKeys = {
			FName(TEXT("Beat2_Inspect_FoundCipher")),
			FName(TEXT("Beat2_Inspect_Clean")),
			FName(TEXT("Beat2_Dispatch_InCellar")),
			FName(TEXT("Beat2_Engage_Arrest"))
		};
		for (const FName& RKey : ReceiptKeys)
		{
			const FString ReceiptText = ReceiptAssembler->AssembleBeat2Receipt(FName(TEXT("NPC_InquisitorVael")), RKey, FName(TEXT("NPC_AbbotCorvus")), TmpDlg);
			if (ReceiptText.IsEmpty() || ReceiptText == TEXT("查验完毕，按规矩办事。"))
			{
				UE_LOG(LogCW, Error, TEXT("[Suite D4 FAIL] 两拍回执 Key 失配仍落兜底文案: %s -> %s"), *RKey.ToString(), *ReceiptText);
				return false;
			}
		}

		UE_LOG(LogCW, Display, TEXT("  [Suite D PASS] WP-02 有界EventLog / SeqID存档连续性 / NPC信念隔离 / 两拍回执Key对齐全部通过!"));
	}

	// =========================================================================
	// Suite E (Handoff): 结构化交易动作门禁与单写者原子交割
	// =========================================================================
	{
		ACWNPCCharacter* Hale = nullptr;
		auto ResetBlackRiver = [&]() -> bool
		{
			if (!GM->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json")))
			{
				return false;
			}
			Scheduler->BindToWorldSimulation(Sim);
			Hale = FindMirehavenNPC(World, FName(TEXT("NPC_ClerkHale")));
			return Hale != nullptr;
		};
		auto MakeItemEffect = [](FName EffectType, FName ItemID, int32 Quantity)
		{
			FCWContentInteractionEffect Effect;
			Effect.EffectType = EffectType;
			Effect.KeyOrItemID = ItemID;
			Effect.IntValue = Quantity;
			return Effect;
		};

		if (!ResetBlackRiver())
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E FAIL] 无法装配黑河商路交易回归场景"));
			return false;
		}

		const FCWCognitiveSnapshot HaleSnap = Scheduler->BuildNPCSnapshot(Hale, TEXT("HandoffDealGateAudit"));
		const FName TaxSealCopy(TEXT("Item_TaxSealCopy"));
		const int32* TaxSealCount = HaleSnap.PocketItemCounts.Find(TaxSealCopy);
		const FString SystemPrompt = UCWHttpSemanticProvider::BuildCognitiveSystemPrompt();
		const FString UserPrompt = UCWHttpSemanticProvider::BuildCognitiveUserPrompt(HaleSnap);
		const FString KeyPrecedence = FString::Printf(
			TEXT("%s|%s|%s"),
			*UCWLLMTransportClient::SelectEffectiveApiKey(TEXT("project-env"), TEXT("project-config"), TEXT("openai-env")),
			*UCWLLMTransportClient::SelectEffectiveApiKey(TEXT(""), TEXT("project-config"), TEXT("openai-env")),
			*UCWLLMTransportClient::SelectEffectiveApiKey(TEXT(""), TEXT(""), TEXT("openai-env")));
		if (!HaleSnap.AllowedDealActionIDs.Contains(FName(TEXT("NegotiateBackroom"))) ||
			!TaxSealCount || *TaxSealCount != 1 ||
			!SystemPrompt.Contains(TEXT("\"deal_proposal\"")) ||
			!SystemPrompt.Contains(TEXT("\"npc_offers\"")) ||
			!SystemPrompt.Contains(TEXT("\"player_gives\"")) ||
			!UserPrompt.Contains(TEXT("\"AllowedDealActions\"")) ||
			!UserPrompt.Contains(TEXT("NegotiateBackroom")) ||
			!UserPrompt.Contains(TEXT("\"PocketItems\"")) ||
			!UserPrompt.Contains(TEXT("Item_TaxSealCopy")) ||
			KeyPrecedence != TEXT("project-env|project-config|openai-env"))
		{
			UE_LOG(LogCW, Error,
				TEXT("[Suite E0 FAIL] 真实 LLM 快照/交易 Prompt 契约或 API Key 优先级不正确"));
			return false;
		}

		const FString UnauthorizedOfferJson = TEXT(
			"{\"goal\":\"NegotiateBackroom\",\"target_id\":\"Player\",\"evidence_tag\":\"None\","
			"\"bark_line\":\"这笔买卖谈不成。\",\"greeting_brief\":\"你想拿什么来换？\","
			"\"deal_proposal\":{\"summary\":\"以银币换取一封密信。\","
			"\"npc_offers\":[{\"EffectType\":\"GiveItem\",\"KeyOrItemID\":\"Item_DockBribeNote\",\"IntValue\":1}],"
			"\"player_gives\":[{\"EffectType\":\"RemoveItem\",\"KeyOrItemID\":\"Item_PlayerCoins\",\"IntValue\":10}]}}");
		const FCWCognitiveVerdict UnauthorizedOfferVerdict =
			UCWActionValidator::ValidateCognitiveProposal(WS, HaleSnap, UnauthorizedOfferJson);
		if (UnauthorizedOfferVerdict.bApproved ||
			UnauthorizedOfferVerdict.RejectReason != ECWCognitiveRejectReason::HardGateUnauthorized)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E1 FAIL] 未持有且未授权的交易标的未被拒绝 (%s)"),
				*UnauthorizedOfferVerdict.RejectDetail);
			return false;
		}

		const FString NonDealActionJson = TEXT(
			"{\"goal\":\"ConfrontNPC\",\"target_id\":\"NPC_CaptainVance\",\"evidence_tag\":\"None\","
			"\"bark_line\":\"把话说清楚。\",\"greeting_brief\":\"你最好给我一个解释。\","
			"\"deal_proposal\":{\"summary\":\"交出特许状换取银币。\","
			"\"npc_offers\":[{\"EffectType\":\"GiveItem\",\"KeyOrItemID\":\"Item_TradeCharter\",\"IntValue\":1}],"
			"\"player_gives\":[{\"EffectType\":\"RemoveItem\",\"KeyOrItemID\":\"Item_PlayerCoins\",\"IntValue\":20}]}}");
		const FCWCognitiveVerdict NonDealActionVerdict =
			UCWActionValidator::ValidateCognitiveProposal(WS, HaleSnap, NonDealActionJson);
		if (NonDealActionVerdict.bApproved ||
			NonDealActionVerdict.RejectReason != ECWCognitiveRejectReason::HardGateUnauthorized)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E2 FAIL] 非交易动作携带 deal_proposal 未被拒绝 (%s)"),
				*NonDealActionVerdict.RejectDetail);
			return false;
		}

		const FString GrantedOfferJson = TEXT(
			"{\"goal\":\"NegotiateBackroom\",\"target_id\":\"Player\",\"evidence_tag\":\"None\","
			"\"bark_line\":\"银货两讫。\",\"greeting_brief\":\"这份文书可以谈。\","
			"\"deal_proposal\":{\"summary\":\"以二十银币换取商路特许状。\","
			"\"npc_offers\":[{\"EffectType\":\"GiveItem\",\"KeyOrItemID\":\"Item_TradeCharter\",\"IntValue\":1}],"
			"\"player_gives\":[{\"EffectType\":\"RemoveItem\",\"KeyOrItemID\":\"Item_PlayerCoins\",\"IntValue\":20}]}}");
		const FCWCognitiveVerdict GrantedOfferVerdict =
			UCWActionValidator::ValidateCognitiveProposal(WS, HaleSnap, GrantedOfferJson);
		if (!GrantedOfferVerdict.bApproved)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E3 FAIL] NegotiableGrants 授权交易被误拒 (%s)"),
				*GrantedOfferVerdict.RejectDetail);
			return false;
		}

		const FString PocketOfferJson = TEXT(
			"{\"goal\":\"NegotiateBackroom\",\"target_id\":\"Player\",\"evidence_tag\":\"None\","
			"\"bark_line\":\"银货两讫。\",\"greeting_brief\":\"我手里有件东西可以谈。\","
			"\"deal_proposal\":{\"summary\":\"以密信换取书吏私藏的副印鉴。\","
			"\"npc_offers\":[{\"EffectType\":\"GiveItem\",\"KeyOrItemID\":\"Item_TaxSealCopy\",\"IntValue\":1}],"
			"\"player_gives\":[{\"EffectType\":\"RemoveItem\",\"KeyOrItemID\":\"Item_DockBribeNote\",\"IntValue\":1}]}}");
		const FCWCognitiveVerdict PocketOfferVerdict =
			UCWActionValidator::ValidateCognitiveProposal(WS, HaleSnap, PocketOfferJson);
		if (!PocketOfferVerdict.bApproved)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E3b FAIL] 按契约生成的 NPC 口袋交易被误拒 (%s)"),
				*PocketOfferVerdict.RejectDetail);
			return false;
		}

		const FName PlayerInventory(TEXT("Player_Inventory"));
		const FName DockBribeNote(TEXT("Item_DockBribeNote"));
		const FName TradeCharter(TEXT("Item_TradeCharter"));

		if (!ResetBlackRiver())
		{
			return false;
		}
		Sim->AddItemStack(PlayerInventory, FCWItemStack(DockBribeNote, 1, false, FName(TEXT("Player")), 0.1f, 100));
		FCWDealProposal AtomicFailureProposal;
		AtomicFailureProposal.Summary = TEXT("以密信和特许状换取副印鉴。");
		AtomicFailureProposal.PlayerGives.Add(MakeItemEffect(FName(TEXT("RemoveItem")), DockBribeNote, 1));
		AtomicFailureProposal.PlayerGives.Add(MakeItemEffect(FName(TEXT("RemoveItem")), TradeCharter, 1));
		AtomicFailureProposal.NPCOffers.Add(MakeItemEffect(FName(TEXT("GiveItem")), TaxSealCopy, 1));
		FString FailReason;
		const bool bAtomicFailureExecuted =
			UCWWorldActionService::ExecuteDealProposal(World, AtomicFailureProposal, Hale, FailReason);
		if (bAtomicFailureExecuted ||
			WS->GetItemCount(PlayerInventory, DockBribeNote) != 1 ||
			WS->GetItemCount(Hale->GetPocketContainerID(), TaxSealCopy) != 1)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E4 FAIL] 交易付款不足时仍发生部分扣款或交付 (%s)"), *FailReason);
			return false;
		}

		if (!ResetBlackRiver())
		{
			return false;
		}
		Sim->AddItemStack(PlayerInventory, FCWItemStack(DockBribeNote, 1, false, FName(TEXT("Player")), 0.1f, 100));
		FCWDealProposal SwapProposal;
		SwapProposal.Summary = TEXT("以密信换取商路特许状。");
		SwapProposal.PlayerGives.Add(MakeItemEffect(FName(TEXT("RemoveItem")), DockBribeNote, 1));
		SwapProposal.NPCOffers.Add(MakeItemEffect(FName(TEXT("GiveItem")), TradeCharter, 1));
		if (!UCWWorldActionService::ExecuteDealProposal(World, SwapProposal, Hale, FailReason) ||
			WS->GetItemCount(PlayerInventory, DockBribeNote) != 0 ||
			WS->GetItemCount(PlayerInventory, TradeCharter) != 1)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E5 FAIL] 授权交易未完成密信与特许状交割 (%s)"), *FailReason);
			return false;
		}

		if (!ResetBlackRiver())
		{
			return false;
		}
		Sim->AddItemStack(PlayerInventory, FCWItemStack(DockBribeNote, 1, false, FName(TEXT("Player")), 0.1f, 100));
		const FName HalePocket = Hale->GetPocketContainerID();
		if (!UCWWorldActionService::ExecuteDealProposal(World, PocketOfferVerdict.Proposal.DealProposal, Hale, FailReason) ||
			WS->GetItemCount(PlayerInventory, TaxSealCopy) != 1 ||
			WS->GetItemCount(HalePocket, TaxSealCopy) != 0)
		{
			UE_LOG(LogCW, Error, TEXT("[Suite E6 FAIL] NPC 口袋道具交付未同步扣除实际库存 (%s)"), *FailReason);
			return false;
		}

		FCWActionPresentationRow HalePresentationRow;
		const bool bResolvedPresentation =
			Hale->ResolveActionPresentation(FName(TEXT("Pres.Social.WhisperDeal")), HalePresentationRow);
		const FCWCognitiveSnapshot CommitSnap = Scheduler->BuildNPCSnapshot(Hale, TEXT("PresentationContractAudit"));
		const FCWCognitiveVerdict CommittedDeal = Scheduler->SimulateAsyncProposalResponseForTest(
			Hale->NPCID, FGuid::NewGuid(), CommitSnap.CognitiveEpoch, CommitSnap.SnapshotSeqID,
			CommitSnap, GrantedOfferJson, false, 120);
		ACWAIController* HaleAI = Hale->GetCWAIController();
		if (!bResolvedPresentation || !CommittedDeal.bApproved || !HaleAI ||
			HalePresentationRow.PreferredDistance <= 0.0f ||
			HalePresentationRow.FallbackDuration <= 0.0f ||
			!FMath::IsNearlyEqual(HaleAI->TwoBeatPreferredDistance, HalePresentationRow.PreferredDistance) ||
			HaleAI->bTwoBeatFaceTarget != HalePresentationRow.bFaceTarget ||
			!FMath::IsNearlyEqual(HaleAI->GetTwoBeatHoldRemaining(), HalePresentationRow.FallbackDuration))
		{
			UE_LOG(LogCW, Error,
				TEXT("[Suite E7 FAIL] 动作演出行的停步距离/朝向/兜底时长未传入两拍运行时 (%s)"),
				*CommittedDeal.RejectDetail);
			return false;
		}

		UE_LOG(LogCW, Display, TEXT("  [Suite E PASS] 交易动作门禁 / 授权核验 / 原子失败 / 物品交换 / NPC 口袋扣减 / 演出时序参数全部通过!"));
	}

	UE_LOG(LogCW, Display, TEXT(">>> [Step 3 Cognitive Refactor] Suites A + B + C + D + E 全部通过 (PASS)!"));
	return true;
}
