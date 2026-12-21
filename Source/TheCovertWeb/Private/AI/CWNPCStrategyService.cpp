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
#include "AI/CWQuestArbiterService.h"
#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWAIPackageTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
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
	bSuppressEventReentrancy = false;
}
void UCWNPCStrategyService::Deinitialize()
{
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
	int32 Combined = TotalLLMCallsThisSession;
	if (const UWorld* World = GetWorld())
	{
		if (const UCWQuestArbiterService* Arbiter = World->GetSubsystem<UCWQuestArbiterService>())
		{
			Combined += Arbiter->GetTotalLLMCallsThisSession();
		}
	}
	return Combined;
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
	if (TagStr.StartsWith(TEXT("Act.Crime")) || TagStr.StartsWith(TEXT("Act.Combat.Eliminated")) || TagStr.StartsWith(TEXT("Act.Combat.Attack")))
	{
		return 1.0f;
	}
	if (TagStr.StartsWith(TEXT("Act.Inspection")) || TagStr.StartsWith(TEXT("Act.Dialogue.Claim")) || TagStr.StartsWith(TEXT("Act.Quest.Mutated")))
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
				auto ResolveTier = [](int32 Score) -> int32
				{
					if (Score <= -50) { return -2; }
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
void UCWNPCStrategyService::HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent)
{
	if (bSuppressEventReentrancy)
	{
		return;
	}

	const float Salience = EvaluateEventSalience(EmittedEvent);
	if (Salience < 0.55f)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FString EventDesc = FString::Printf(TEXT("%s:%s->%s"),
		*EmittedEvent.EventTag.ToString(), *EmittedEvent.InstigatorID.ToString(), *EmittedEvent.TargetID.ToString());
	const FString TagStr = EmittedEvent.EventTag.ToString();

	// 因果对话预烘焙路由：任务变迁 / 阵营声望变化 / 关系跨档位时，非紧急异步唤醒相关 NPC 刷新 GreetingBrief 与 SituationComment
	if (const UCWSpatialRegistrySubsystem* CausalSpatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		auto ResolveNPCFactionID = [World](const ACWNPCCharacter* InNPC) -> FName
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
		};

		if (TagStr.StartsWith(TEXT("Act.Quest.Mutated")))
		{
			if (const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
			{
				if (const FCWContentQuestFrameSpec* QSpec = QuestWeb->FindQuestFrameSpec(EmittedEvent.TargetID))
				{
					TArray<ACWNPCCharacter*> ImpactedNPCs;
					for (const FName& InvolvedID : QSpec->InvolvedNPCs)
					{
						if (ACWNPCCharacter* InvolvedNPC = CausalSpatial->FindNPCByID(InvolvedID, true))
						{
							ImpactedNPCs.AddUnique(InvolvedNPC);
						}
					}
					if (QSpec->InvolvedFactions.Num() > 0)
					{
						TArray<ACWNPCCharacter*> AllAlive;
						CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
						for (ACWNPCCharacter* AliveNPC : AllAlive)
						{
							const FName FactionID = ResolveNPCFactionID(AliveNPC);
							if (!FactionID.IsNone() && QSpec->InvolvedFactions.Contains(FactionID))
							{
								ImpactedNPCs.AddUnique(AliveNPC);
							}
						}
					}
					for (ACWNPCCharacter* TargetNPC : ImpactedNPCs)
					{
						RequestReplanForNPC(TargetNPC, Salience, EventDesc, false);
					}
					return;
				}
			}
		}
		else if (TagStr.StartsWith(TEXT("Act.Faction.ReputationChanged")) || TagStr.StartsWith(TEXT("Act.Faction.RelationChanged")))
		{
			TArray<ACWNPCCharacter*> AllAlive;
			CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
			for (ACWNPCCharacter* AliveNPC : AllAlive)
			{
				const FName FactionID = ResolveNPCFactionID(AliveNPC);
				if (!FactionID.IsNone() && (FactionID == EmittedEvent.TargetID || FactionID == EmittedEvent.InstigatorID))
				{
					RequestReplanForNPC(AliveNPC, Salience, EventDesc, false);
				}
			}
			return;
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
				RequestReplanForNPC(RelNPC, Salience, EventDesc, false);
			}
			return;
		}
	}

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
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState || SpeakerNPCID.IsNone() || ListenerNPCID.IsNone() || BeliefKey.IsNone())
	{
		return false;
	}
	if (SpeakerNPCID == ListenerNPCID || GM->WorldState->IsEntityDead(SpeakerNPCID) || GM->WorldState->IsEntityDead(ListenerNPCID))
	{
		return false;
	}

	const FCWBeliefSlice* SpeakerSlice = GM->WorldState->FindNPCBeliefSlice(SpeakerNPCID);
	const FCWBeliefEntry* SourceBelief = SpeakerSlice ? SpeakerSlice->Entries.Find(BeliefKey) : nullptr;
	if (!SourceBelief)
	{
		return false;
	}

	if (Policy == ECWRumorStrategy::Withhold || Policy == ECWRumorStrategy::None)
	{
		// 主动隐瞒：绝不向听者写入该信念，仅在说话者记忆写入“已隐瞒”痕迹
		if (ACWNPCCharacter* Speaker = FindNPCByID(SpeakerNPCID))
		{
			if (UCWNPCMemoryComponent* SpeakerMem = Speaker->GetMemoryComponent())
			{
				FCWNPCMemoryRecord ConcealRec;
				ConcealRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Withheld_%s_%s"),
					*ListenerNPCID.ToString(), *BeliefKey.ToString()));
				ConcealRec.Tier = ECWNPCMemoryTier::Episodic;
				ConcealRec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
				ConcealRec.Predicate.SubjectID = SpeakerNPCID;
				ConcealRec.Predicate.TagOrKey = BeliefKey;
				ConcealRec.Predicate.ExpectedValue = TEXT("Withheld");
				ConcealRec.Summary = FString::Printf(TEXT("Withheld %s from %s"), *BeliefKey.ToString(), *ListenerNPCID.ToString());
				ConcealRec.InitialSalience = 0.65f;
				ConcealRec.Severity = 40;
				ConcealRec.Source = ECWBeliefSource::DirectWitness;
				ConcealRec.SourceActorID = SpeakerNPCID;
				ConcealRec.ContextTags.AddUnique(ListenerNPCID);
				SpeakerMem->RecordEpisodicMemory(ConcealRec, GM->WorldSimulation);
			}
		}
		return true;
	}

	const FString PropagatedValue = (Policy == ECWRumorStrategy::Distort && !DistortedClaimValue.IsEmpty())
		? DistortedClaimValue
		: (Policy == ECWRumorStrategy::Distort ? FString::Printf(TEXT("Distorted_%s"), *SourceBelief->Value) : SourceBelief->Value);
	const float PropagatedConf = (Policy == ECWRumorStrategy::Distort)
		? FMath::Max(0.25f, SourceBelief->Confidence * 0.65f)
		: FMath::Max(0.45f, SourceBelief->Confidence * 0.85f);

	bSuppressEventReentrancy = true;
	GM->WorldSimulation->SetIsolatedNPCBelief(
		ListenerNPCID, BeliefKey, PropagatedValue, PropagatedConf, ECWBeliefSource::HeardFromNPC, SpeakerNPCID);
	bSuppressEventReentrancy = false;

	if (ACWNPCCharacter* Listener = FindNPCByID(ListenerNPCID))
	{
		if (UCWNPCMemoryComponent* ListenerMem = Listener->GetMemoryComponent())
		{
			FCWNPCMemoryRecord RumorRec;
			RumorRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Rumor_%s_%s"),
				*SpeakerNPCID.ToString(), *BeliefKey.ToString()));
			RumorRec.Tier = ECWNPCMemoryTier::Episodic;
			RumorRec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
			RumorRec.Predicate.SubjectID = ListenerNPCID;
			RumorRec.Predicate.TagOrKey = BeliefKey;
			RumorRec.Predicate.ExpectedValue = PropagatedValue;
			RumorRec.Summary = PropagatedValue;
			RumorRec.InitialSalience = 0.72f;
			RumorRec.Severity = 55;
			RumorRec.Confidence = PropagatedConf;
			RumorRec.Source = ECWBeliefSource::HeardFromNPC;
			RumorRec.SourceActorID = SpeakerNPCID;
			RumorRec.ContextTags.AddUnique(SpeakerNPCID);
			ListenerMem->RecordEpisodicMemory(RumorRec, GM->WorldSimulation);
		}
	}
	return true;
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
	bSuppressEventReentrancy = false;
}
