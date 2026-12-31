// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWNPCStrategyService.cpp
 * @brief 管线 B（UCWNPCStrategyService）生命周期、事件监听、流言策略、熔断器与遥测实现
 *
 * 领域拆分结构：
 * - CWNPCStrategyService.cpp：子系统生命周期、世界事件显著性路由、流言传播、熔断与遥测；
 * - CWNPCStrategyServiceSnapshot.cpp：零 WorldTruth 隔离快照构建、泄露审计与确定性 Utility 兜底；
 * - CWNPCStrategyServicePipeline.cpp：并发调度、异步 LLM 请求派发、时序漂移检验与单写者提案提交。
 */

#include "AI/CWNPCStrategyService.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWAIPackageTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWInteractableActor.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "TimerManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"
#include "AI/CWNPCStrategyServiceInternal.h"

static TAutoConsoleVariable<int32> CVarCognitiveMode(
	TEXT("cw.Cognitive.Mode"),
	0,
	TEXT("0 = LiveLLM (管线A+B全链路); 1 = DeterministicUtility (纯本地效用规则); 2 = RecordedReplay (录制回放)"),
	ECVF_Default);

void UCWNPCStrategyService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
	TotalLLMCallsThisSession = 0;
	InFlightRequestMeta.Reset();
	TelemetryHistory.Reset();
	RecordedReplayCache.Reset();
	RecordedReplayOrder.Reset();
	PerNPCCorrectionRejects.Reset();
	InFlightDialoguePrebakes.Reset();
	LastMilestoneActorNPCID = NAME_None;
	bSuppressEventReentrancy = false;
	EventSuppressDepth = 0;
}
void UCWNPCStrategyService::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ProximityPrebakeTimerHandle);
	}
	CancelAllInFlightForLoad();
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWNPCStrategyService::HandleWorldEventEmitted);
	}
	BoundSimulation.Reset();
	Super::Deinitialize();
}
void UCWNPCStrategyService::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (ACWGameModeBase* GM = InWorld.GetAuthGameMode<ACWGameModeBase>())
	{
		if (GM->WorldSimulation)
		{
			BindToWorldSimulation(GM->WorldSimulation);
		}
	}

	// 仅在交互式游玩世界开启靠近预热定时器（无头基准/探针/自动化会话跳过以保持确定性）
	const TCHAR* Cmd = FCommandLine::Get();
	bool bIsAutomated = IsRunningCommandlet() || GIsAutomationTesting || FApp::IsUnattended();
#if !UE_BUILD_SHIPPING
	if (FParse::Param(Cmd, TEXT("cwbench")) || FParse::Param(Cmd, TEXT("aiwbench")) ||
		FParse::Param(Cmd, TEXT("cwsceneprobe")) || FParse::Param(Cmd, TEXT("cwcombatprobe")) ||
		FParse::Param(Cmd, TEXT("cwsandboxprobe")) || FParse::Param(Cmd, TEXT("cwminimalprobe")))
	{
		bIsAutomated = true;
	}
#endif
	if (!bIsAutomated && InWorld.IsGameWorld())
	{
		InWorld.GetTimerManager().SetTimer(
			ProximityPrebakeTimerHandle,
			this,
			&UCWNPCStrategyService::TickProximityMicroTreePrewarm,
			1.25f,
			true,
			1.0f);
	}
}

void UCWNPCStrategyService::TickProximityMicroTreePrewarm()
{
	UWorld* World = GetWorld();
	if (!World || EventSuppressDepth > 0 || GetCognitiveMode() != ECWCognitiveMode::LiveLLM)
	{
		return;
	}
	// 预留至少 2 个并发槽给高优先级的按 E 刷新与策略重规划
	if (InFlightDialoguePrebakes.Num() >= 2)
	{
		return;
	}
	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	UCWLLMTransportClient* Transport = (GM && GM->SemanticProvider) ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	if (!Transport || !Transport->HasConfiguredApiKey() || IsCircuitOpenForNewRequests(World->GetTimeSeconds()))
	{
		return;
	}
	const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this);
	if (!PlayerPawn || !Spatial)
	{
		return;
	}

	const FVector PlayerLoc = PlayerPawn->GetActorLocation();
	TArray<ACWNPCCharacter*> NearbyNPCs;
	Spatial->QueryNPCsInRadius(PlayerLoc, 1200.0f, NearbyNPCs, true);
	if (NearbyNPCs.Num() == 0)
	{
		return;
	}

	// 若玩家当前正在和某位 NPC 对话，不打扰后台带宽
	for (ACWNPCCharacter* N : NearbyNPCs)
	{
		if (N && N->DialogueSession && !N->DialogueSession->bIsEnded)
		{
			return;
		}
	}

	NearbyNPCs.Sort([&PlayerLoc](const ACWNPCCharacter& A, const ACWNPCCharacter& B)
	{
		return FVector::DistSquared2D(A.GetActorLocation(), PlayerLoc) <
			FVector::DistSquared2D(B.GetActorLocation(), PlayerLoc);
	});

	for (ACWNPCCharacter* Cand : NearbyNPCs)
	{
		if (!Cand || Cand->IsDead() || Cand->IsCombatActive())
		{
			continue;
		}
		const UCWNPCCognitiveComponent* Cog = Cand->GetCognitiveComponent();
		if (!Cog)
		{
			continue;
		}
		const bool bNeedsWarm = Cog->IsDialogueDirty()
			|| !Cog->GetCachedMicroTree().HasValidOpening()
			|| !Cog->GetCachedMicroTree().HasNodes();
		if (!bNeedsWarm)
		{
			continue;
		}
		if (RequestDualChannelMicroTreeForNPC(Cand, TEXT("ProximityPrewarm"), 5))
		{
			// 每次定时器仅预热距离最近的 1 名待刷新 NPC，平滑分摊并发
			break;
		}
	}
}
void UCWNPCStrategyService::BindToWorldSimulation(UCWWorldSimulation* Simulation)
{
	if (!Simulation)
	{
		return;
	}
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWNPCStrategyService::HandleWorldEventEmitted);
	}
	BoundSimulation = Simulation;
	Simulation->OnWorldEventEmitted.AddUniqueDynamic(this, &UCWNPCStrategyService::HandleWorldEventEmitted);
}
ECWCognitiveMode UCWNPCStrategyService::GetCognitiveMode()
{
	const int32 Raw = FMath::Clamp(CVarCognitiveMode.GetValueOnGameThread(), 0, 2);
	return static_cast<ECWCognitiveMode>(Raw);
}
ECWCircuitBreakerState UCWNPCStrategyService::GetCircuitBreakerState() const
{
	if (CircuitState == ECWCircuitBreakerState::Open)
	{
		const double NowTime = GetWorld() ? GetWorld()->GetTimeSeconds() : FPlatformTime::Seconds();
		if ((NowTime - CircuitOpenedWorldTime) >= CWNPCStrategyDetail::CircuitOpenCooldownSeconds)
		{
			return ECWCircuitBreakerState::HalfOpen;
		}
	}
	return CircuitState;
}
int32 UCWNPCStrategyService::GetCombinedSessionLLMCalls() const
{
	return TotalLLMCallsThisSession;
}

void UCWNPCStrategyService::ClearAllDialogueCaches()
{
	InFlightDialoguePrebakes.Reset();
	RecordedReplayCache.Reset();
	RecordedReplayOrder.Reset();
	LastMilestoneActorNPCID = NAME_None;
	LastMilestoneOutcomeSummary.Empty();

	if (UWorld* World = GetWorld())
	{
		if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
		{
			KnowledgeBus->ClearSessionMilestoneState();
		}
	}

	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		TArray<ACWNPCCharacter*> AllNPCs;
		Spatial->GetAllRegisteredNPCs(AllNPCs, false);
		for (ACWNPCCharacter* NPC : AllNPCs)
		{
			if (!NPC) { continue; }
			if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
			{
				Cog->InvalidateCachedBrief();
				Cog->ClearSerializedMicroTreeJson();
				Cog->CachedBarkLine.Empty();
				Cog->ActiveDealTerms.Empty();
				Cog->ActiveDealProposal = FCWDealProposal();
			}
		}
	}
	UE_LOG(LogCW, Log, TEXT("[NPCStrategy] 已清空本局全部 AI 台词、微树缓存、回放与挂起条款。"));
}
int32 UCWNPCStrategyService::GetSessionSoftBudgetCap(const UWorld* World)
{
	if (World)
	{
		if (const UCWContentRegistrySubsystem* Registry = World->GetSubsystem<UCWContentRegistrySubsystem>())
		{
			const int32 NPCCount = Registry->GetNPCSpecMap().Num();
			if (NPCCount > 0)
			{
				return FMath::Max(CWNPCStrategyDetail::BaseSessionSoftBudgetCap, 3 * NPCCount);
			}
		}
	}
	return CWNPCStrategyDetail::BaseSessionSoftBudgetCap;
}
void UCWNPCStrategyService::ResetCircuitBreakerForTest()
{
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
	PerNPCCorrectionRejects.Reset();
}
void UCWNPCStrategyService::ResetSessionCountersForTest()
{
	TotalLLMCallsThisSession = 0;
	PriorityDropFallbackCount = 0;
	InFlightRequestMeta.Reset();
	TelemetryHistory.Reset();
	PerNPCCorrectionRejects.Reset();
	LastMilestoneActorNPCID = NAME_None;
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
}
void UCWNPCStrategyService::RecordSyntheticLLMCallsForBudgetTest(int32 DeltaCalls)
{
	TotalLLMCallsThisSession = FMath::Max(0, TotalLLMCallsThisSession + DeltaCalls);
}
float UCWNPCStrategyService::EvaluateEventSalience(const FCWWorldEvent& Event)
{
	const FString TagStr = Event.EventTag.ToString();
	if (TagStr.StartsWith(TEXT("Act.Crime")) || TagStr.StartsWith(TEXT("Act.Combat.Eliminated"))
		|| TagStr.StartsWith(TEXT("Act.Combat.Death")) || TagStr.StartsWith(TEXT("Act.Combat.Attack")))
	{
		return 1.0f;
	}
	if (TagStr.StartsWith(TEXT("Act.Inspection")) || TagStr.StartsWith(TEXT("Act.Dialogue.Claim"))
		|| TagStr.StartsWith(TEXT("Act.Quest.Mutated")) || TagStr.StartsWith(TEXT("Act.Zone.ControlChanged")))
	{
		return 0.8f;
	}
	if (TagStr.StartsWith(TEXT("Act.Gate.Open")) || TagStr.StartsWith(TEXT("Act.Item.Planted")) || TagStr.StartsWith(TEXT("Act.Item.Destroyed")))
	{
		return 0.6f;
	}
	if (TagStr.StartsWith(TEXT("Act.Item.Transferred")) && Event.PayloadJSON.Contains(TEXT("\"Stolen\":true")))
	{
		return 0.6f;
	}
	if (TagStr.StartsWith(TEXT("Act.Faction.ReputationChanged")) || TagStr.StartsWith(TEXT("Act.Faction.RelationChanged")))
	{
		return 0.65f;
	}
	if (TagStr.StartsWith(TEXT("Act.Relation.Modified")))
	{
		// 个体关系跨档位（敌对<=-50 / 戒备<=-10 / 友善>=20）或单次跳变 >=15 时，触发异步局势台词刷新
		TSharedPtr<FJsonObject> RelObj;
		TSharedRef<TJsonReader<>> RelReader = TJsonReaderFactory<>::Create(Event.PayloadJSON);
		if (FJsonSerializer::Deserialize(RelReader, RelObj) && RelObj.IsValid())
		{
			double OldVal = 0.0;
			double NewVal = 0.0;
			if (RelObj->TryGetNumberField(TEXT("Old"), OldVal) && RelObj->TryGetNumberField(TEXT("New"), NewVal))
			{
				const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get();
				const int32 HostileThreshold = Reg ? Reg->GetHostileRelationThreshold(Event.InstigatorID) : -50;
				auto ResolveTier = [HostileThreshold](int32 Score) -> int32
				{
					if (Score <= HostileThreshold) { return -2; }
					if (Score <= -10) { return -1; }
					if (Score >= 20)  { return 1; }
					return 0;
				};
				const int32 OldInt = FMath::RoundToInt(OldVal);
				const int32 NewInt = FMath::RoundToInt(NewVal);
				if (ResolveTier(OldInt) != ResolveTier(NewInt) || FMath::Abs(NewInt - OldInt) >= 15)
				{
					return 0.65f;
				}
			}
		}
		return 0.35f;
	}
	if (TagStr.StartsWith(TEXT("Act.Belief.Updated")))
	{
		return 0.35f;
	}
	return 0.2f;
}
ACWNPCCharacter* UCWNPCStrategyService::FindNPCByID(FName TargetNPCID) const
{
	if (TargetNPCID.IsNone())
	{
		return nullptr;
	}
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		return Spatial->FindNPCByID(TargetNPCID, false);
	}
	return nullptr;
}

bool UCWNPCStrategyService::IsSafeDynamicDialogueOption(const FString& InOption)
{
	const FString Trimmed = InOption.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Len() > 28)
	{
		return false;
	}
	if (CWDialogueHelper::ContainsInternalIdentifierToken(Trimmed))
	{
		return false;
	}
	return true;
}

void UCWNPCStrategyService::PrebakeDialogueForNPC(ACWNPCCharacter* NPC, FName VisibleItemID, const FString& TriggerReason)
{
	(void)VisibleItemID;
	RequestDualChannelMicroTreeForNPC(NPC, TriggerReason, 10);
}

bool UCWNPCStrategyService::RequestDualChannelMicroTreeForNPC(ACWNPCCharacter* NPC, const FString& TriggerReason, int32 Priority)
{
	if (!NPC || NPC->IsDead())
	{
		return false;
	}
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();
	if (!World || !GM || !WS || !Reg || !Cog)
	{
		return false;
	}

	// 第 1 道防抖：实时计算双通道指纹；若与已缓存微树完全一致（如原地反复拿放道具 100 次），直接清脏并 0 请求返回
	const uint32 CurrentOpeningHash = FCWMicroTreeEngine::ComputeChannel1OpeningHash(NPC, WS, Reg);
	const uint32 CurrentStateHash = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(CurrentOpeningHash, NPC, WS, Reg);
	const uint32 CapturedEpoch = Cog->GetCognitiveEpochUnsigned();
	if (Cog->HasValidMicroTree() &&
		Cog->GetCachedMicroTree().SnapshotEpoch == CapturedEpoch &&
		Cog->GetCachedMicroTree().SourceStateHash == CurrentStateHash)
	{
		Cog->ClearDialogueDirty();
		return false;
	}

	if (GetCognitiveMode() != ECWCognitiveMode::LiveLLM)
	{
		return false;
	}
	UCWLLMTransportClient* Transport = GM->SemanticProvider ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	if (!Transport || !Transport->HasConfiguredApiKey())
	{
		return false;
	}
	const double NowTime = World->GetTimeSeconds();
	if (IsCircuitOpenForNewRequests(NowTime))
	{
		return false;
	}
	// 第 2 道防抖：单 NPC 8 秒冷却锁
	constexpr double PerNPCMicroTreeCooldownSec = 8.0;
	if ((NowTime - Cog->LastMicroTreeRequestWorldTime) < PerNPCMicroTreeCooldownSec)
	{
		return false;
	}
	const int32 BudgetCap = GetSessionSoftBudgetCap(World);
	if (GetCombinedSessionLLMCalls() >= (BudgetCap * 2) || InFlightDialoguePrebakes.Num() >= 4)
	{
		return false;
	}

	const FString DedupKey = FString::Printf(TEXT("%s:%u:%u"), *NPC->NPCID.ToString(), CurrentStateHash, CapturedEpoch);
	if (InFlightDialoguePrebakes.Contains(DedupKey))
	{
		return false;
	}

	InFlightDialoguePrebakes.Add(DedupKey);
	Cog->LastMicroTreeRequestWorldTime = NowTime;

	TWeakObjectPtr<UCWNPCStrategyService> WeakSvc(this);
	TWeakObjectPtr<ACWNPCCharacter> WeakNPC(NPC);
	TWeakObjectPtr<UCWNPCCognitiveComponent> WeakCog(Cog);
	const FName CapturedNPCID = NPC->NPCID;

	auto LaunchChannel2 = [WeakSvc, WeakNPC, WeakCog, DedupKey, CapturedNPCID, Priority, TriggerReason](
		const FString& FrozenOpening, ECWEmotion FrozenMood)
	{
		if (!WeakSvc.IsValid() || !WeakNPC.IsValid() || !WeakCog.IsValid())
		{
			if (WeakSvc.IsValid()) { WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey); }
			return;
		}
		UWorld* W = WeakSvc->GetWorld();
		ACWGameModeBase* InnerGM = W ? W->GetAuthGameMode<ACWGameModeBase>() : nullptr;
		const UCWWorldState* InnerWS = InnerGM ? InnerGM->WorldState : nullptr;
		const UCWContentRegistrySubsystem* InnerReg = UCWContentRegistrySubsystem::Get(W);
		UCWLLMTransportClient* InnerTransport = (InnerGM && InnerGM->SemanticProvider) ? InnerGM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
		if (!InnerWS || !InnerReg || !InnerTransport)
		{
			WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey);
			return;
		}

		// 发起通道 2 前即时采样最新状态指纹与 Epoch，避免通道 1 耗时期间悬赏/关系并发落地引发无谓的 state_hash_drifted
		const uint32 Ch2OpeningHash = FCWMicroTreeEngine::ComputeChannel1OpeningHash(WeakNPC.Get(), InnerWS, InnerReg);
		const uint32 Ch2StateHash = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(Ch2OpeningHash, WeakNPC.Get(), InnerWS, InnerReg);
		const uint32 Ch2Epoch = WeakCog->GetCognitiveEpochUnsigned();

		FCWMicroTreeDynamicAllowlist Allowlist;
		FString SysPrompt2, UserPrompt2;
		TSharedPtr<FJsonObject> Schema2;
		if (!FCWMicroTreeEngine::BuildChannel2MicroTreeRequest(WeakNPC.Get(), FrozenOpening, InnerWS, InnerReg, Allowlist, SysPrompt2, UserPrompt2, Schema2))
		{
			WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey);
			return;
		}

		++WeakSvc->TotalLLMCallsThisSession;
		FCWLLMCompletionOptions Opts2;
		Opts2.TimeoutSecOverride = 12.0f;
		Opts2.MaxTokensOverride = 2048;
		Opts2.TemperatureOverride = 0.25f;
		Opts2.TraceTag = FString::Printf(TEXT("MT-CH2-%s"), *CapturedNPCID.ToString());
		Opts2.ResponseSchemaName = TEXT("cw_micro_tree_v2");
		Opts2.ResponseJsonSchema = Schema2;
		Opts2.bStrictSchema = true;
		Opts2.Priority = Priority;
		Opts2.MaxRetries = 2;

		InnerTransport->SendChatCompletionWithOptionsAsync(
			SysPrompt2,
			UserPrompt2,
			Opts2,
			[WeakSvc, WeakNPC, WeakCog, DedupKey, Allowlist, FrozenOpening, FrozenMood, Ch2OpeningHash, Ch2StateHash, Ch2Epoch](
				const FGuid&, bool bHttpOk, int32, int32, const FString& RawContent)
			{
				if (WeakSvc.IsValid())
				{
					WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey);
				}
				if (!bHttpOk || !WeakSvc.IsValid() || !WeakNPC.IsValid() || !WeakCog.IsValid())
				{
					return;
				}
				UWorld* W2 = WeakSvc->GetWorld();
				ACWGameModeBase* GM2 = W2 ? W2->GetAuthGameMode<ACWGameModeBase>() : nullptr;
				const UCWWorldState* WS2 = GM2 ? GM2->WorldState : nullptr;
				const UCWContentRegistrySubsystem* Reg2 = UCWContentRegistrySubsystem::Get(W2);
				if (!WS2 || !Reg2)
				{
					return;
				}
				const uint32 LiveOpeningHash = FCWMicroTreeEngine::ComputeChannel1OpeningHash(WeakNPC.Get(), WS2, Reg2);
				const uint32 LiveStateHash = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(LiveOpeningHash, WeakNPC.Get(), WS2, Reg2);
				const FCWMicroTreeVerifyResult Verdict = FCWMicroTreeEngine::VerifyAndCompileMicroTree(
					RawContent,
					FrozenOpening,
					FrozenMood,
					Ch2OpeningHash,
					Ch2StateHash,
					LiveStateHash,
					Ch2Epoch,
					WeakCog->GetCognitiveEpochUnsigned(),
					W2->GetTimeSeconds(),
					Allowlist,
					WS2,
					Reg2);
				if (Verdict.bAccepted)
				{
					// 若玩家正在与该 NPC 对话且当前已有活跃微树节点，不从后台中途覆写（避免已问状态被静默重置）；
					// 仅当会话未开启或节点为空（冷启动/刚完成任务收敛后清空）时直接热装填。
					const bool bSessionHasLiveNodes = WeakNPC->DialogueSession
						&& !WeakNPC->DialogueSession->bIsEnded
						&& WeakCog->GetCachedMicroTree().HasNodes();
					if (!bSessionHasLiveNodes)
					{
						WeakCog->SetCachedMicroTree(Verdict.CompiledTree);
					}
					else
					{
						WeakCog->MarkDialogueDirty();
					}
					WeakSvc->RecordLLMSuccess();
					UE_LOG(LogCW, Log, TEXT("[MicroTree] 通道 2 编译通过 NPC=%s (Nodes=%d, Degraded=%d, Deferred=%d)"),
						*Allowlist.NPCID.ToString(), Verdict.AcceptedNodeCount, Verdict.DegradedBadLeafCount, bSessionHasLiveNodes ? 1 : 0);
					if (WeakNPC->DialogueSession)
					{
						WeakNPC->DialogueSession->TryRefreshFromLiveMicroTree();
					}
				}
				else
				{
					UE_LOG(LogCW, Warning, TEXT("[MicroTree] 通道 2 安检门拦截 NPC=%s (%s)"),
						*Allowlist.NPCID.ToString(), *FString::Join(Verdict.RejectReasons, TEXT(", ")));
				}
			});
	};

	// 若通道 1 NPC 自身视角未变，直接复用已固化的干净开场白，跳过通道 1，仅发通道 2 增量微树请求！
	if (Cog->GetCachedMicroTree().HasValidOpening() &&
		Cog->GetCachedMicroTree().OpeningBeliefHash == CurrentOpeningHash)
	{
		LaunchChannel2(Cog->GetCachedMicroTree().OpeningLine, Cog->GetCachedMicroTree().OpeningMood);
		return true;
	}

	// 通道 1：物理隔离纯 NPC 视角开场白（不含任何玩家隐蔽物与未公开 PlayerKnowledge）
	FString SysPrompt1, UserPrompt1;
	TSharedPtr<FJsonObject> Schema1;
	if (!FCWMicroTreeEngine::BuildChannel1OpeningRequest(NPC, WS, Reg, SysPrompt1, UserPrompt1, Schema1))
	{
		InFlightDialoguePrebakes.Remove(DedupKey);
		return false;
	}
	const FCWMicroTreeDynamicAllowlist PreAllowlist = FCWMicroTreeEngine::BuildDynamicAllowlist(NPC, WS, Reg);
	const TArray<FString> ConcealedNames = PreAllowlist.ConcealedSecretNames;
	const bool bBlockadeActive = FCWMicroTreeEngine::HasActivePublicBlockade(WS, Reg);

	++TotalLLMCallsThisSession;
	FCWLLMCompletionOptions Opts1;
	Opts1.TimeoutSecOverride = 8.0f;
	Opts1.MaxTokensOverride = 512;
	Opts1.TemperatureOverride = 0.3f;
	Opts1.TraceTag = FString::Printf(TEXT("MT-CH1-%s"), *CapturedNPCID.ToString());
	Opts1.ResponseSchemaName = TEXT("cw_npc_opening_v2");
	Opts1.ResponseJsonSchema = Schema1;
	Opts1.bStrictSchema = true;
	Opts1.Priority = Priority + 1;
	Opts1.MaxRetries = 2;

	Transport->SendChatCompletionWithOptionsAsync(
		SysPrompt1,
		UserPrompt1,
		Opts1,
		[WeakSvc, WeakNPC, WeakCog, DedupKey, CapturedNPCID, CurrentOpeningHash, CapturedEpoch, ConcealedNames, bBlockadeActive, LaunchChannel2](
			const FGuid&, bool bHttpOk, int32, int32, const FString& RawContent)
		{
			if (!bHttpOk || !WeakSvc.IsValid() || !WeakNPC.IsValid() || !WeakCog.IsValid() || WeakCog->GetCognitiveEpochUnsigned() != CapturedEpoch)
			{
				if (WeakSvc.IsValid()) { WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey); }
				return;
			}
			FString CleanOpening;
			ECWEmotion CleanMood = ECWEmotion::Calm;
			FString RejectReason;
			if (!FCWMicroTreeEngine::VerifyChannel1OpeningResponse(RawContent, ConcealedNames, CleanOpening, CleanMood, RejectReason, bBlockadeActive))
			{
				UE_LOG(LogCW, Warning, TEXT("[MicroTree] 通道 1 防读心安检拦截: %s"), *RejectReason);
				WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey);
				return;
			}

			// 通道 1 校验通过即刻独立落盘，绝不因通道 2 失败而连坐作废；并热刷新正在打开的冷启动对话
			const double NowWTime = WeakSvc->GetWorld() ? WeakSvc->GetWorld()->GetTimeSeconds() : 0.0;
			WeakCog->SetCachedMicroTreeOpening(CapturedNPCID, CleanOpening, CleanMood, CurrentOpeningHash, CapturedEpoch, NowWTime);
			WeakSvc->RecordLLMSuccess();
			UE_LOG(LogCW, Log, TEXT("[MicroTree] 通道 1 开场白就绪 NPC=%s"), *CapturedNPCID.ToString());
			if (WeakNPC->DialogueSession)
			{
				WeakNPC->DialogueSession->TryRefreshFromLiveMicroTree();
			}

			LaunchChannel2(CleanOpening, CleanMood);
		});
	return true;
}
FName UCWNPCStrategyService::ResolveNPCFactionIDForWorld(UWorld* World, const ACWNPCCharacter* InNPC)
{
	if (!InNPC) { return NAME_None; }
	if (InNPC->SpecialStats && InNPC->SpecialStats->FactionTag.IsValid())
	{
		return InNPC->SpecialStats->FactionTag.GetTagName();
	}
	if (const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World))
	{
		if (const FCWSceneNPCSpec* NSpec = CReg->FindNPCSpec(InNPC->NPCID))
		{
			return NSpec->FactionTag;
		}
	}
	return NAME_None;
}

bool UCWNPCStrategyService::HandleQuestMutatedCausalEvent(
	UWorld* World, const UCWSpatialRegistrySubsystem* CausalSpatial, const FCWWorldEvent& EmittedEvent)
{
	const FString TagStr = EmittedEvent.EventTag.ToString();
	if (TagStr.StartsWith(TEXT("Act.Quest.Mutated")))
	{
		if (const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
		{
			const ACWGameModeBase* QGM = World->GetAuthGameMode<ACWGameModeBase>();
			const UCWWorldState* QWS = QGM ? QGM->WorldState : nullptr;
			if (const FCWContentQuestFrameSpec* QSpec = QuestWeb->FindQuestFrameSpec(EmittedEvent.TargetID))
			{
				// 仅使签名过期的旧缓存失效；高危事件开场白在任务仍为 Active 的中途子目标推进期间保留有效，避免拾物/勘验冲掉目击记忆
				const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
				const FCWQuestRuntimeState* QState = QWS ? QWS->FindQuestState(QSpec->QuestID) : nullptr;
				const bool bMidQuestTick = QState && QState->Lifecycle == ECWQuestLifecycle::Active;
				for (const FName& InvolvedID : QSpec->InvolvedNPCs)
				{
					if (ACWNPCCharacter* InvolvedNPC = CausalSpatial->FindNPCByID(InvolvedID, true))
					{
						if (UCWNPCCognitiveComponent* TargetCog = InvolvedNPC->GetCognitiveComponent())
						{
							if (bMidQuestTick && TargetCog->IsHighPriorityEventGreeting())
							{
								continue;
							}
							const uint32 CurSig = (CReg && QWS)
								? CWDialogueHelper::BuildQuestStateSignature(QWS, CReg, InvolvedID, ResolveNPCFactionIDForWorld(World, InvolvedNPC))
								: 0;
							if (CurSig == 0 || TargetCog->GetValidGreetingBriefForState(CurSig).IsEmpty())
							{
								TargetCog->InvalidateCachedBrief();
							}
						}
					}
				}

				// 仅当任务进入 Resolved / Failed 终局时，触发 1 次单向因果扩散（1 次请求替代全图 16 次并发风暴）
				if (QState && (QState->Lifecycle == ECWQuestLifecycle::Resolved || QState->Lifecycle == ECWQuestLifecycle::Failed))
				{
					const bool bResolved = (QState->Lifecycle == ECWQuestLifecycle::Resolved);
					const FString EventCat = bResolved ? TEXT("QuestResolved") : TEXT("QuestFailed");
					const FName PrimaryNPC = (!LastMilestoneActorNPCID.IsNone() && QSpec->InvolvedNPCs.Contains(LastMilestoneActorNPCID))
						? LastMilestoneActorNPCID
						: (QSpec->InvolvedNPCs.Num() > 0 ? QSpec->InvolvedNPCs[0] : NAME_None);
					const FString ConsumedOutcome = LastMilestoneOutcomeSummary.TrimStartAndEnd();
					LastMilestoneActorNPCID = NAME_None;
					LastMilestoneOutcomeSummary.Empty();
					// 按权威匹配谓词判定公开解决 vs 私下交易/贿赂（零关卡硬编码）
					// 注：DealCompleted 命中的同时可能因获得目标物而兼中 ContainerHasItem，故以任意 DealCompleted 组命中即视为交易/暗盘路径
					bool bCovertDeal = false;
					TArray<FString> OutcomeFacts;
					if (bResolved && QWS)
					{
						for (const FCWPredicateGroup& G : QSpec->ResolutionPredicateGroups)
						{
							TArray<FCWPredicateGroup> Single; Single.Add(G);
							if (UCWQuestWebSubsystem::EvaluatePredicateGroups(Single, QWS, QSpec->QuestID, CReg))
							{
								for (const FCWStructuredPredicate& P : G.Predicates)
								{
									if (P.Op == ECWPredicateOp::DealCompleted)
									{
										bCovertDeal = true;
										OutcomeFacts.AddUnique(TEXT("通过私下交易或要挟达成协议"));
									}
									else if (P.Op == ECWPredicateOp::ZoneControlledBy && CReg)
									{
										OutcomeFacts.AddUnique(FString::Printf(TEXT("「%s」现由「%s」接管控制"),
											*CReg->ResolveEntityDisplayName(P.SubjectID),
											*CReg->ResolveEntityDisplayName(P.TargetID)));
									}
									else if (P.Op == ECWPredicateOp::EntityStateEquals && CReg)
									{
										OutcomeFacts.AddUnique(FString::Printf(TEXT("「%s」状态已变更为「%s=%s」"),
											*CReg->ResolveEntityDisplayName(P.SubjectID),
											*P.TagOrKey.ToString(), *P.ExpectedValue));
									}
								}
							}
						}
					}
					if (!ConsumedOutcome.IsEmpty() && !ConsumedOutcome.StartsWith(TEXT("[")))
					{
						OutcomeFacts.Insert(ConsumedOutcome.Left(72), 0);
					}
					if (bResolved && !PrimaryNPC.IsNone())
					{
						if (const FString* ResolvedHint = QSpec->ResolvedNPCStakeHints.Find(PrimaryNPC))
						{
							if (!ResolvedHint->IsEmpty()) { OutcomeFacts.AddUnique(*ResolvedHint); }
						}
					}
					FString FailedHintSummary;
					if (!bResolved && !PrimaryNPC.IsNone())
					{
						if (const FString* FailedHint = QSpec->FailedNPCStakeHints.Find(PrimaryNPC))
						{
							FailedHintSummary = *FailedHint;
						}
					}
					const FString EventSummary = bResolved
						? (OutcomeFacts.Num() > 0
							? FString::Printf(TEXT("%s的事已有眉目：%s"), *QSpec->Title, *OutcomeFacts[0])
							: FString::Printf(TEXT("%s的事已经妥善了结"), *QSpec->Title))
						: (!FailedHintSummary.IsEmpty()
							? FailedHintSummary
							: TEXT("这桩事体已经彻底告吹，原先的路子都断了"));
					const APawn* FailPawn = (!bResolved) ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
					if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
					{
						KnowledgeBus->PropagateWorldMilestoneEvent(
							QSpec->QuestID,
							EventCat,
							EventSummary,
							PrimaryNPC,
							QSpec->InvolvedNPCs,
							QSpec->QuestID,
							bResolved && !bCovertDeal,
							FailPawn != nullptr,
							FailPawn ? FailPawn->GetActorLocation() : FVector::ZeroVector);
					}
				}
				return true;
			}
		}
	}
	return false;
}

bool UCWNPCStrategyService::HandleFactionOrItemDestroyedCausalEvent(
	UWorld* World, const UCWSpatialRegistrySubsystem* CausalSpatial, const FCWWorldEvent& EmittedEvent, const FString& TagStr, float Salience, const FString& EventDesc)
{
	if (TagStr.StartsWith(TEXT("Act.Faction.ReputationChanged")) || TagStr.StartsWith(TEXT("Act.Faction.RelationChanged")))
	{
		TArray<ACWNPCCharacter*> AllAlive;
		CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
		for (ACWNPCCharacter* AliveNPC : AllAlive)
		{
			const FName FactionID = ResolveNPCFactionIDForWorld(World, AliveNPC);
			if (!FactionID.IsNone() && (FactionID == EmittedEvent.TargetID || FactionID == EmittedEvent.InstigatorID))
			{
				RequestReplanForNPC(AliveNPC, Salience, EventDesc, false);
			}
		}
		return true;
	}
	else if (TagStr.StartsWith(TEXT("Act.Item.Destroyed")))
	{
		const FName DestroyedItemID = EmittedEvent.TargetID;
		const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
		const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
		const ACWGameModeBase* QGM = World->GetAuthGameMode<ACWGameModeBase>();
		const UCWWorldState* QWS = QGM ? QGM->WorldState : nullptr;
		if (!DestroyedItemID.IsNone() && QuestWeb && CReg && QWS)
		{
			const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
			const FVector RefLoc = PlayerPawn ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;
			const FString ItemDisplay = CReg->ResolveEntityDisplayName(DestroyedItemID);

			for (const FCWContentQuestFrameSpec& QSpec : CReg->GetQuestFrames())
			{
				if (!QSpec.KeyItemTags.Contains(DestroyedItemID)) { continue; }
				const FCWQuestRuntimeState* QState = QWS->FindQuestState(QSpec.QuestID);
				if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active) { continue; }

				// 若本次销毁会导致该任务所有剩余目标全部失效（QuestWeb 紧随其后会判 Failed），让位给 QuestFailed 单向扩散，不重复发两次
				int32 SurvivingActive = 0;
				for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
				{
					if (Obj.State != ECWQuestObjectiveState::Active && Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
					{
						continue;
					}
					const bool bNowInvalid = Obj.InvalidationPredicateGroups.Num() > 0 &&
						UCWQuestWebSubsystem::EvaluatePredicateGroups(Obj.InvalidationPredicateGroups, QWS, QSpec.QuestID, CReg);
					if (!bNowInvalid) { ++SurvivingActive; }
				}
				if (SurvivingActive == 0)
				{
					continue;
				}

				// 优先选事发火盆附近（18m 内）且与该任务相关的存活目击 NPC 作为第一当事方，保证真实空间目击感
				FName WitnessPrimary = NAME_None;
				float BestDistSq = FMath::Square(1800.0f);
				for (const FName& InvID : QSpec.InvolvedNPCs)
				{
					if (ACWNPCCharacter* InvNPC = CausalSpatial->FindNPCByID(InvID, true))
					{
						if (UCWNPCCognitiveComponent* TargetCog = InvNPC->GetCognitiveComponent())
						{
							TargetCog->InvalidateCachedBrief();
						}
						if (!RefLoc.IsNearlyZero())
						{
							const float D2 = FVector::DistSquared2D(InvNPC->GetActorLocation(), RefLoc);
							if (D2 < BestDistSq)
							{
								BestDistSq = D2;
								WitnessPrimary = InvID;
							}
						}
					}
				}
				if (WitnessPrimary.IsNone() && QSpec.InvolvedNPCs.Num() > 0)
				{
					WitnessPrimary = QSpec.InvolvedNPCs[0];
				}

				const FName RippleEventKey(*FString::Printf(TEXT("Destroyed_%s"), *DestroyedItemID.ToString()));
				const FString Summary = FString::Printf(
					TEXT("%s已被烧毁，原先指望的路子断了，未必没有别的门路"),
					*ItemDisplay);
				if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
				{
					KnowledgeBus->PropagateWorldMilestoneEvent(
						RippleEventKey,
						TEXT("KeyItemDestroyed"),
						Summary,
						WitnessPrimary,
						QSpec.InvolvedNPCs,
						QSpec.QuestID,
						false,
						!RefLoc.IsNearlyZero(),
						RefLoc);
				}
				return true;
			}
		}
	}
	return false;
}

void UCWNPCStrategyService::HandleCombatDeathCausalEvent(
	UWorld* World, const UCWSpatialRegistrySubsystem* CausalSpatial, const FCWWorldEvent& EmittedEvent)
{
	const FString TagStr = EmittedEvent.EventTag.ToString();
	if (TagStr.StartsWith(TEXT("Act.Combat.Death")))
	{
		const FName VictimID = EmittedEvent.TargetID;
		const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
		ACWGameModeBase* QGM = World->GetAuthGameMode<ACWGameModeBase>();
		const UCWWorldState* QWS = QGM ? QGM->WorldState : nullptr;
		const FCWSceneNPCSpec* VictimSpec = (!VictimID.IsNone() && CReg) ? CReg->FindNPCSpec(VictimID) : nullptr;
		if (VictimSpec && QWS)
		{
			// 区分"现场叙事目击者"(WitnessIDs) 与 "向官府报案目击者"(ReportingWitnessIDs)：
			// 保护阶层受害、权威角色在场，或非敌对保护阶层平民目击，才触发官方通缉；非保护帮派内部火拼不替官府报警
			TArray<ACWNPCCharacter*> NearbyWitnesses;
			const ACWNPCCharacter* VictimActor = CausalSpatial->FindNPCByID(VictimID, false);
			const FVector CrimeLoc = VictimActor ? VictimActor->GetActorLocation() : VictimSpec->Location;
			CausalSpatial->QueryNPCsInRadius(CrimeLoc, 1800.0f, NearbyWitnesses, true);
			const FCWContentFactionSpec* VictimFaction = CReg->FindFactionOfEntity(VictimID);
			const bool bVictimProtected = VictimFaction && VictimFaction->bProtectedClass;
			TArray<FName> WitnessIDs;
			bool bHasReportingWitness = false;
			for (ACWNPCCharacter* W : NearbyWitnesses)
			{
				if (!W || W->NPCID == VictimID || W->IsDead()) { continue; }
				WitnessIDs.AddUnique(W->NPCID);
				bool bIsAuth = false;
				for (const FName& RTag : W->RoleTags)
				{
					if (RTag == FName(TEXT("Role.Authority")) || CReg->IsAuthorityRole(RTag)) { bIsAuth = true; break; }
				}
				const FCWContentFactionSpec* WFaction = CReg->FindFactionOfEntity(W->NPCID);
				const bool bCivicBystander = WFaction && WFaction->bProtectedClass && (QWS->GetRelation(W->NPCID, VictimID, 0) >= 0);
				if (bVictimProtected || bIsAuth || bCivicBystander)
				{
					bHasReportingWitness = true;
				}
			}
			const bool bPlayerWitnessedMurder = (EmittedEvent.InstigatorID == FName(TEXT("Player")) && WitnessIDs.Num() > 0);
			const bool bPlayerReportedMurder = bPlayerWitnessedMurder && bHasReportingWitness;
			if (bPlayerWitnessedMurder && QGM && QGM->WorldSimulation)
			{
				// 当场目击命案后立即同步下调目击者对玩家的好感度；若系非保护帮派同伙当场目击，立即转入帮派敌对反击（不惊动官府通缉）
				for (ACWNPCCharacter* W : NearbyWitnesses)
				{
					if (!W || W->NPCID == VictimID || W->IsDead()) { continue; }
					const bool bSameFac = ResolveNPCFactionIDForWorld(World, W) == VictimSpec->FactionTag;
					const bool bIsAuthW = CWDialogueHelper::IsNPCAuthorityRole(CReg, W->RoleTags);
					if (bIsAuthW && bPlayerReportedMurder)
					{
						QGM->WorldSimulation->ModifyRelation(W->NPCID, FName(TEXT("Player")), -50, false);
					}
					else if (bSameFac || (bPlayerReportedMurder && QWS->GetRelation(W->NPCID, VictimID, 0) >= 0))
					{
						QGM->WorldSimulation->ModifyRelation(W->NPCID, FName(TEXT("Player")), bSameFac ? -60 : -40, false);
						if (bSameFac && !bPlayerReportedMurder)
						{
							if (ACWAIController* WAI = W->GetCWAIController())
							{
								if (APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
								{
									WAI->TriggerHostileCombat(PlayerPawn);
								}
							}
						}
					}
				}
			}
			if (bPlayerReportedMurder && QGM && QGM->WorldSimulation)
			{
				FCWSemanticEntry CrimeFact;
				CrimeFact.EntryID = FName(TEXT("Fact.Crime.MurderWitnessed"));
				CrimeFact.PayloadType = ECWPayloadType::WorldFact;
				CrimeFact.DisplayName = FText::FromString(FString::Printf(
					TEXT("有人当场目击玩家杀害「%s」并已报官通缉"), *CReg->ResolveEntityDisplayName(VictimID)));
				QGM->WorldSimulation->AddGlobalFact(CrimeFact);
				QGM->WorldSimulation->AddBounty(FName(TEXT("Player")), 60);
			}

			// 若该 NPC 死亡将立刻令某个活跃任务全部目标失效（QuestWeb 紧随其后会判 Failed），让位给 QuestFailed 扩散，避免重复
			bool bWillTriggerQuestFail = false;
			for (const FCWContentQuestFrameSpec& QSpec : CReg->GetQuestFrames())
			{
				const FCWQuestRuntimeState* QState = QWS->FindQuestState(QSpec.QuestID);
				if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active || QState->Objectives.Num() == 0) { continue; }
				int32 SurvivingActive = 0;
				bool bAnyInv = false;
				for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
				{
					if (Obj.State != ECWQuestObjectiveState::Active && Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup) { continue; }
					const bool bNowInvalid = Obj.InvalidationPredicateGroups.Num() > 0
						&& UCWQuestWebSubsystem::EvaluatePredicateGroups(Obj.InvalidationPredicateGroups, QWS, QSpec.QuestID, CReg);
					if (bNowInvalid) { bAnyInv = true; } else { ++SurvivingActive; }
				}
				if (SurvivingActive == 0 && bAnyInv) { bWillTriggerQuestFail = true; break; }
			}
			if (!bWillTriggerQuestFail)
			{
				TArray<FName> Hints;
				FName PrimaryPeer = NAME_None;
				for (const FName& WID : WitnessIDs)
				{
					Hints.AddUnique(WID);
					if (PrimaryPeer.IsNone()) { PrimaryPeer = WID; }
				}
				for (const TPair<FName, FString>& RelPair : VictimSpec->RelationNotes)
				{
					if (CausalSpatial->FindNPCByID(RelPair.Key, true))
					{
						Hints.AddUnique(RelPair.Key);
						if (PrimaryPeer.IsNone()) { PrimaryPeer = RelPair.Key; }
					}
				}
				if (PrimaryPeer.IsNone())
				{
					TArray<ACWNPCCharacter*> AllAlive;
					CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
					for (ACWNPCCharacter* AliveNPC : AllAlive)
					{
						if (AliveNPC && AliveNPC->NPCID != VictimID && ResolveNPCFactionIDForWorld(World, AliveNPC) == VictimSpec->FactionTag)
						{
							PrimaryPeer = AliveNPC->NPCID;
							Hints.AddUnique(AliveNPC->NPCID);
							break;
						}
					}
				}
				if (!PrimaryPeer.IsNone())
				{
					const FString VictimName = CReg->ResolveEntityDisplayName(VictimID);
					const FString DeathSummary = bPlayerReportedMurder
						? FString::Printf(TEXT("%s刚当场遇害身亡，目击者指认是外来的闯关者下的手，哨卡已发下通缉"), *VictimName)
						: (bPlayerWitnessedMurder
							? FString::Printf(TEXT("%s刚当场遇害身亡，在场同伙亲眼认出了动手的来客"), *VictimName)
							: FString::Printf(TEXT("%s遇害身亡，当地局势骤然紧张"), *VictimName));
					if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
					{
						KnowledgeBus->PropagateWorldMilestoneEvent(
							FName(*FString::Printf(TEXT("Killed_%s"), *VictimID.ToString())),
							TEXT("NPCKilled"),
							DeathSummary,
							PrimaryPeer,
							Hints,
							NAME_None,
							false,
							true,
							CrimeLoc);
					}
				}
			}
		}
	}
}

bool UCWNPCStrategyService::HandleGateZoneOrRelationCausalEvent(
	UWorld* World, const UCWSpatialRegistrySubsystem* CausalSpatial, const FCWWorldEvent& EmittedEvent, const FString& TagStr, float Salience, const FString& EventDesc)
{
	if (TagStr.StartsWith(TEXT("Act.Gate.Open")))
	{
		const FName GateID = EmittedEvent.TargetID;
		const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
		const FCWScenePropSpec* GateSpec = (!GateID.IsNone() && CReg) ? CReg->FindPropSpec(GateID) : nullptr;
		if (GateSpec)
		{
			TArray<ACWNPCCharacter*> Nearby;
			CausalSpatial->QueryNPCsInRadius(GateSpec->Location, 2400.0f, Nearby, true);
			TArray<FName> Hints;
			FName PrimaryGuard = NAME_None;
			float BestD2 = TNumericLimits<float>::Max();
			for (ACWNPCCharacter* N : Nearby)
			{
				if (!N || N->IsDead()) { continue; }
				Hints.AddUnique(N->NPCID);
				const float D2 = FVector::DistSquared2D(N->GetActorLocation(), GateSpec->Location);
				if (D2 < BestD2) { BestD2 = D2; PrimaryGuard = N->NPCID; }
			}
			if (!PrimaryGuard.IsNone())
			{
				const FString GateName = CReg->ResolveEntityDisplayName(GateID);
				if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
				{
					KnowledgeBus->PropagateWorldMilestoneEvent(
						FName(*FString::Printf(TEXT("GateOpened_%s"), *GateID.ToString())),
						TEXT("GateOpened"),
						FString::Printf(TEXT("封锁关口「%s」已被打开，各方通行格局生变"), *GateName),
						PrimaryGuard,
						Hints,
						NAME_None);
				}
			}
		}
	}
	else if (TagStr.StartsWith(TEXT("Act.Zone.ControlChanged")))
	{
		const FName ZoneID = EmittedEvent.TargetID;
		const FName NewFaction = EmittedEvent.InstigatorID;
		const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
		if (!ZoneID.IsNone() && !NewFaction.IsNone() && CReg)
		{
			TArray<ACWNPCCharacter*> AllAlive;
			CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
			TArray<FName> Hints;
			FName PrimaryNPC = NAME_None;
			for (ACWNPCCharacter* N : AllAlive)
			{
				if (!N || N->IsDead()) { continue; }
				if (ResolveNPCFactionIDForWorld(World, N) == NewFaction)
				{
					Hints.AddUnique(N->NPCID);
					if (PrimaryNPC.IsNone()) { PrimaryNPC = N->NPCID; }
				}
			}
			if (!PrimaryNPC.IsNone())
			{
				const FString ZoneName = CReg->ResolveEntityDisplayName(ZoneID);
				const FString FactionName = CReg->ResolveEntityDisplayName(NewFaction);
				if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
				{
					KnowledgeBus->PropagateWorldMilestoneEvent(
						FName(*FString::Printf(TEXT("ZoneControl_%s_%s"), *ZoneID.ToString(), *NewFaction.ToString())),
						TEXT("ZoneControlChanged"),
						FString::Printf(TEXT("「%s」现已由%s接管控制"), *ZoneName, *FactionName),
						PrimaryNPC,
						Hints,
						NAME_None);
				}
			}
		}
		return true;
	}
	else if (TagStr.StartsWith(TEXT("Act.Relation.Modified")))
	{
		ACWNPCCharacter* RelNPC = CausalSpatial->FindNPCByID(EmittedEvent.InstigatorID, true);
		if (!RelNPC)
		{
			RelNPC = CausalSpatial->FindNPCByID(EmittedEvent.TargetID, true);
		}
		if (RelNPC)
		{
			const bool bInActiveDialogue = RelNPC->DialogueSession && !RelNPC->DialogueSession->bIsEnded;
			if (bInActiveDialogue)
			{
				// 对话进行中仅标脏不抢跑发请求，防止抢在 QuestWeb->EvaluateAllActiveQuests() 收敛前烘焙出过期缺药/旧态台词
				if (UCWNPCCognitiveComponent* RelCog = RelNPC->GetCognitiveComponent())
				{
					RelCog->MarkDialogueDirty();
				}
			}
			else
			{
				PrebakeDialogueForNPC(RelNPC, NAME_None, EventDesc);
				RequestReplanForNPC(RelNPC, Salience, EventDesc, false);
			}
		}
		return true;
	}
	return false;
}

void UCWNPCStrategyService::DispatchEventWitnessReplan(
	UWorld* World, const FCWWorldEvent& EmittedEvent, const FString& EventDesc, float Salience)
{
	FVector EventLocation = FVector::ZeroVector;
	if (const ACWNPCCharacter* TargetNPC = FindNPCByID(EmittedEvent.TargetID))
	{
		EventLocation = TargetNPC->GetActorLocation();
	}
	else if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		EventLocation = PlayerPawn->GetActorLocation();
	}

	TArray<ACWNPCCharacter*> CandidateNPCs;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		if (!EventLocation.IsNearlyZero())
		{
			Spatial->QueryNPCsInRadius(EventLocation, 1100.0f, CandidateNPCs, true);
		}
		if (ACWNPCCharacter* DirectTarget = Spatial->FindNPCByID(EmittedEvent.TargetID, true))
		{
			CandidateNPCs.AddUnique(DirectTarget);
		}
	}
	for (ACWNPCCharacter* NPC : CandidateNPCs)
	{
		if (!NPC || NPC->IsDead() || NPC->NPCID == EmittedEvent.InstigatorID)
		{
			continue;
		}
		const bool bIsDirectTarget = (NPC->NPCID == EmittedEvent.TargetID);
		if (bIsDirectTarget && EmittedEvent.EventTag.ToString().StartsWith(TEXT("Act.Combat.Death")))
		{
			continue;
		}
		const bool bCanWitness = !EventLocation.IsNearlyZero() &&
			FVector::DistSquared2D(NPC->GetActorLocation(), EventLocation) <= FMath::Square(1000.0f) &&
			(!NPC->PerceptionComponent || NPC->PerceptionComponent->CanSeeLocation(EventLocation, 1000.0f, 150.0f));

		if (bIsDirectTarget || bCanWitness)
		{
			if (bCanWitness && BoundSimulation.IsValid())
			{
				const FName WitnessKey(*FString::Printf(TEXT("Belief.%s.Witnessed_%s"),
					*NPC->NPCID.ToString(), *EmittedEvent.EventTag.ToString().Replace(TEXT("."), TEXT("_"))));
				bSuppressEventReentrancy = true;
				BoundSimulation->SetIsolatedNPCBelief(
					NPC->NPCID, WitnessKey, TEXT("true"), 1.0f,
					ECWBeliefSource::DirectWitness, EmittedEvent.InstigatorID);
				bSuppressEventReentrancy = false;
			}
			const bool bEmergency = (Salience >= 1.0f);
			RequestReplanForNPC(NPC, Salience, EventDesc, bEmergency);
		}
	}
}

void UCWNPCStrategyService::HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent)
{
	if (bSuppressEventReentrancy || EventSuppressDepth > 0)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// [v2] 惰性标脏防刷屏：物品流转或玩家认知变更瞬间仅对关联 NPC 置 bDialogueDirty=true，
	// 绝不立即发起 HTTP 请求；待玩家走近或开启预热时再按 RelevantStateHash 比对决定是否请求。
	const FString PreTagStr = EmittedEvent.EventTag.ToString();
	if (PreTagStr.StartsWith(TEXT("Act.Item.Transferred")) || PreTagStr.StartsWith(TEXT("Act.PlayerKnowledge.Updated")))
	{
		if (const UCWSpatialRegistrySubsystem* ItemSpatial = UCWSpatialRegistrySubsystem::Get(this))
		{
			TArray<ACWNPCCharacter*> AllAlive;
			ItemSpatial->GetAllRegisteredNPCs(AllAlive, true);
			for (ACWNPCCharacter* AliveNPC : AllAlive)
			{
				if (AliveNPC && !AliveNPC->IsDead())
				{
					if (UCWNPCCognitiveComponent* TargetCog = AliveNPC->GetCognitiveComponent())
					{
						TargetCog->MarkDialogueDirty();
					}
				}
			}
		}
	}

	const float Salience = EvaluateEventSalience(EmittedEvent);
	if (Salience < 0.55f)
	{
		return;
	}

	const FString EventDesc = FString::Printf(TEXT("%s:%s->%s"),
		*EmittedEvent.EventTag.ToString(), *EmittedEvent.InstigatorID.ToString(), *EmittedEvent.TargetID.ToString());
	const FString TagStr = EmittedEvent.EventTag.ToString();

	// 因果对话预烘焙路由：任务变迁 / 阵营声望变化 / 关系跨档位时，非紧急异步唤醒相关 NPC 刷新 GreetingBrief 与 SituationComment
	bool bSkipWitnessReplan = false;
	if (const UCWSpatialRegistrySubsystem* CausalSpatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		if (TagStr.StartsWith(TEXT("Act.Quest.Mutated")))
		{
			bSkipWitnessReplan = HandleQuestMutatedCausalEvent(World, CausalSpatial, EmittedEvent);
		}
		else if (TagStr.StartsWith(TEXT("Act.Faction.ReputationChanged"))
			|| TagStr.StartsWith(TEXT("Act.Faction.RelationChanged"))
			|| TagStr.StartsWith(TEXT("Act.Item.Destroyed")))
		{
			bSkipWitnessReplan = HandleFactionOrItemDestroyedCausalEvent(World, CausalSpatial, EmittedEvent, TagStr, Salience, EventDesc);
		}
		else if (TagStr.StartsWith(TEXT("Act.Combat.Death")))
		{
			HandleCombatDeathCausalEvent(World, CausalSpatial, EmittedEvent);
		}
		else if (TagStr.StartsWith(TEXT("Act.Gate.Open"))
			|| TagStr.StartsWith(TEXT("Act.Zone.ControlChanged"))
			|| TagStr.StartsWith(TEXT("Act.Relation.Modified")))
		{
			bSkipWitnessReplan = HandleGateZoneOrRelationCausalEvent(World, CausalSpatial, EmittedEvent, TagStr, Salience, EventDesc);
		}
	}

	if (!bSkipWitnessReplan)
	{
		DispatchEventWitnessReplan(World, EmittedEvent, EventDesc, Salience);
	}
}
bool UCWNPCStrategyService::NotifyPlayerClaimOrEvidence(
	FName TargetNPCID,
	FName ClaimKey,
	const FString& ClaimValue,
	float Confidence,
	FName EvidenceItemID,
	const FString& EventDesc)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	ACWNPCCharacter* TargetNPC = FindNPCByID(TargetNPCID);
	if (!GM || !GM->WorldSimulation || !GM->WorldState || !TargetNPC || TargetNPC->IsDead())
	{
		return false;
	}

	const int32 RelToPlayer = GM->WorldState->GetRelation(TargetNPCID, FName(TEXT("Player")), 0);
	const float AdjustedConfidence = FMath::Clamp(Confidence + (RelToPlayer * 0.002f), 0.15f, 1.0f);

	bSuppressEventReentrancy = true;
	GM->WorldSimulation->SetIsolatedNPCBelief(
		TargetNPCID, ClaimKey, ClaimValue, AdjustedConfidence,
		EvidenceItemID.IsNone() ? ECWBeliefSource::PlayerClaim : ECWBeliefSource::PhysicalInspection,
		FName(TEXT("Player")));
	bSuppressEventReentrancy = false;

	if (UCWNPCCognitiveComponent* Cog = TargetNPC->GetCognitiveComponent())
	{
		Cog->IncrementEpoch(TEXT("PlayerPresentedClaimOrEvidence"));
	}

	const FString Desc = EventDesc.IsEmpty()
		? FString::Printf(TEXT("Player presented %s to %s"), *ClaimKey.ToString(), *TargetNPCID.ToString())
		: EventDesc;

	return RequestReplanForNPC(TargetNPC, 0.9f, Desc, true);
}
void UCWNPCStrategyService::NotifyTwoBeatInspectionSettled(
	ACWNPCCharacter* ActingNPC,
	FName TargetID,
	bool bAnomalyFound,
	const FString& DiscoverySummary)
{
	if (!ActingNPC || ActingNPC->IsDead())
	{
		return;
	}
	if (UCWNPCCognitiveComponent* Cog = ActingNPC->GetCognitiveComponent())
	{
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat2Resolving);
	}
	if (bAnomalyFound)
	{
		RequestReplanForNPC(ActingNPC, 0.95f, DiscoverySummary, true);
	}
	else if (UCWNPCCognitiveComponent* Cog = ActingNPC->GetCognitiveComponent())
	{
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Idle);
	}
}
bool UCWNPCStrategyService::DispatchRumorWithPolicy(
	FName SpeakerNPCID,
	FName ListenerNPCID,
	FName BeliefKey,
	ECWRumorStrategy Policy,
	const FString& DistortedClaimValue)
{
	// [v2] 统一收口至唯一权威传播总线 UCWKnowledgePropagationSubsystem
	UWorld* World = GetWorld();
	if (UCWKnowledgePropagationSubsystem* PropBus = World ? World->GetSubsystem<UCWKnowledgePropagationSubsystem>() : nullptr)
	{
		bSuppressEventReentrancy = true;
		const bool bOk = PropBus->DispatchRumorWithPolicy(SpeakerNPCID, ListenerNPCID, BeliefKey, Policy, DistortedClaimValue);
		bSuppressEventReentrancy = false;
		return bOk;
	}
	return false;
}
void UCWNPCStrategyService::RecordLLMSuccess()
{
	ConsecutiveFailures = 0;
	CircuitState = ECWCircuitBreakerState::Closed;
}
void UCWNPCStrategyService::RecordLLMFailure(double NowTime)
{
	++ConsecutiveFailures;
	if (CircuitState == ECWCircuitBreakerState::HalfOpen || ConsecutiveFailures >= CWNPCStrategyDetail::CircuitFailureThreshold)
	{
		CircuitState = ECWCircuitBreakerState::Open;
		CircuitOpenedWorldTime = NowTime;
		UE_LOG(LogCW, Warning, TEXT("[StrategyBreaker] 连续 %d 次网络/Schema 失败，熔断器开启 (Open 60s)，切换确定性策略兜底。"), ConsecutiveFailures);
	}
}
bool UCWNPCStrategyService::IsCircuitOpenForNewRequests(double NowTime)
{
	if (CircuitState == ECWCircuitBreakerState::Open)
	{
		if ((NowTime - CircuitOpenedWorldTime) >= CWNPCStrategyDetail::CircuitOpenCooldownSeconds)
		{
			CircuitState = ECWCircuitBreakerState::HalfOpen;
			return false;
		}
		return true;
	}
	return false;
}
void UCWNPCStrategyService::EmitTelemetryRecord(
	FName NPCID,
	int32 Epoch,
	int32 ElapsedMs,
	ECWCognitiveGoal Goal,
	FName TargetID,
	ECWCognitiveRejectReason VerdictCode,
	const FString& RawJson,
	const FString& Summary)
{
	FCWCognitiveTelemetryRecord Rec;
	if (BoundSimulation.IsValid() && BoundSimulation->AuthoritativeState)
	{
		Rec.SeqID = BoundSimulation->AuthoritativeState->GetCurrentSeqID();
	}
	Rec.WorldTimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : FPlatformTime::Seconds();
	Rec.NPCID = NPCID;
	Rec.Epoch = Epoch;
	Rec.ElapsedMs = ElapsedMs;
	Rec.Goal = Goal;
	Rec.TargetID = TargetID;
	Rec.VerdictCode = VerdictCode;
	Rec.RawProposalJson = RawJson;
	Rec.Summary = Summary;

	if (TelemetryHistory.Num() >= 64)
	{
		TelemetryHistory.RemoveAt(0);
	}
	TelemetryHistory.Add(Rec);

	if (OnTelemetryUpdated.IsBound())
	{
		OnTelemetryUpdated.Broadcast(Rec);
	}
}

void UCWNPCStrategyService::CancelAllInFlightForLoad()
{
	TArray<FGuid> ReqIds;
	InFlightRequestMeta.GetKeys(ReqIds);
	if (UWorld* World = GetWorld())
	{
		if (UCWSpatialRegistrySubsystem* SpatialReg = World->GetSubsystem<UCWSpatialRegistrySubsystem>())
		{
			for (const auto& Pair : InFlightRequestMeta)
			{
				if (ACWNPCCharacter* NPC = SpatialReg->FindNPCByID(Pair.Value.NPCID))
				{
					if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
					{
						Cog->bHasInFlightRequest = false;
					}
				}
			}
		}
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->SemanticProvider && ReqIds.Num() > 0)
			{
				for (const FGuid& ReqId : ReqIds)
				{
					GM->SemanticProvider->CancelRequest(ReqId);
				}
			}
		}
	}
	InFlightRequestMeta.Empty();
	InFlightDialoguePrebakes.Empty();
	LastMilestoneActorNPCID = NAME_None;
	bSuppressEventReentrancy = false;
}
