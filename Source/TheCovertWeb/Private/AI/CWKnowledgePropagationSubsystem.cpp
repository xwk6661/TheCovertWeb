// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWKnowledgePropagationSubsystem.h"
#include "Core/CWProjectSettings.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWNPCAIDataAsset.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"

void UCWKnowledgePropagationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	WitnessMemories.Reset();
	TWeakObjectPtr<UCWKnowledgePropagationSubsystem> WeakThis(this);
	DelayedReportTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([WeakThis](float /*DeltaTime*/) -> bool
		{
			if (!WeakThis.IsValid())
			{
				return false;
			}
			WeakThis->TickDelayedWitnessReports();
			return true;
		}),
		2.0f);
}

void UCWKnowledgePropagationSubsystem::Deinitialize()
{
	if (DelayedReportTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DelayedReportTickerHandle);
		DelayedReportTickerHandle.Reset();
	}
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWKnowledgePropagationSubsystem::HandleWorldEventEmitted);
		BoundSimulation.Reset();
	}
	WitnessMemories.Reset();
	Super::Deinitialize();
}

void UCWKnowledgePropagationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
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

void UCWKnowledgePropagationSubsystem::BindToWorldSimulation(UCWWorldSimulation* Simulation)
{
	if (!Simulation || BoundSimulation.Get() == Simulation)
	{
		return;
	}
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWKnowledgePropagationSubsystem::HandleWorldEventEmitted);
	}
	BoundSimulation = Simulation;
	Simulation->OnWorldEventEmitted.AddUniqueDynamic(this, &UCWKnowledgePropagationSubsystem::HandleWorldEventEmitted);
}

bool UCWKnowledgePropagationSubsystem::IsPropagatableEventTag(const FGameplayTag& EventTag) const
{
	if (!EventTag.IsValid())
	{
		return false;
	}
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		return Registry->IsPropagatableEventTag(EventTag);
	}
	const FString TagStr = EventTag.ToString();
	return TagStr.StartsWith(TEXT("Act.Crime")) ||
		TagStr.StartsWith(TEXT("Act.Combat.Eliminated")) ||
		TagStr.StartsWith(TEXT("Act.Combat.Death")) ||
		TagStr.StartsWith(TEXT("Act.Item.Planted"));
}

void UCWKnowledgePropagationSubsystem::ResolveDefaultBeliefForEvent(const FCWWorldEvent& Event, FName& OutBeliefKey, FString& OutBeliefValue) const
{
	// [P2-5] 结构化未识别施害者：不再把 InstigatorID 伪造成 "Unknown"，
	// 而是区分「身份未识别但有派系归因」(Unknown@Faction.X) 与「明确实体」
	const FString InstigatorStr = Event.bInstigatorUnidentified
		? FString::Printf(TEXT("Unknown@%s"), *Event.FactionInstigator.ToString())
		: (Event.InstigatorID.IsNone() ? TEXT("Unknown@None") : Event.InstigatorID.ToString());
	const FString CleanEventName = Event.EventTag.ToString().Replace(TEXT("."), TEXT("_"));
	OutBeliefKey = FName(*FString::Printf(TEXT("Belief.Witnessed.%s.%s"), *CleanEventName, *InstigatorStr));
	OutBeliefValue = TEXT("true");
}

FCWStructuredPredicate UCWKnowledgePropagationSubsystem::ResolveDefaultPredicateForEvent(const FCWWorldEvent& Event, FName BeliefKey)
{
	FCWStructuredPredicate Pred;
	const FString TagStr = Event.EventTag.ToString();
	if (TagStr.StartsWith(TEXT("Act.Combat.Eliminated")) || TagStr.StartsWith(TEXT("Act.Combat.Death")))
	{
		Pred.Op = ECWPredicateOp::EntityDead;
		Pred.SubjectID = Event.TargetID;
	}
	else if (TagStr.StartsWith(TEXT("Act.Crime")) || TagStr.StartsWith(TEXT("Act.Item.")))
	{
		Pred.Op = ECWPredicateOp::EntityStateEquals;
		// [P2-5] 派系路由：未识别个人但有派系归因 → 信念 Subject 落到派系实体，
		// 后续派系好感/传闻扩散按派系走，而非一个名为 Unknown 的伪实体
		Pred.SubjectID = Event.bInstigatorUnidentified ? Event.FactionInstigator : Event.InstigatorID;
		Pred.TargetID = Event.TargetID;
		Pred.TagOrKey = BeliefKey;
		Pred.ExpectedValue = TEXT("true");
	}
	else
	{
		Pred.Op = ECWPredicateOp::GlobalFactPresent;
		Pred.TagOrKey = BeliefKey;
		Pred.ExpectedValue = TEXT("true");
	}
	return Pred;
}

FVector UCWKnowledgePropagationSubsystem::ResolveEventWorldLocation(const FCWWorldEvent& Event) const
{
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		if (const ACWNPCCharacter* TargetNPC = Spatial->FindNPCByID(Event.TargetID, /*bAliveOnly=*/false))
		{
			return TargetNPC->GetActorLocation();
		}
	}
	if (Event.InstigatorID == FName(TEXT("Player")))
	{
		if (const UWorld* World = GetWorld())
		{
			if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
			{
				return PlayerPawn->GetActorLocation();
			}
		}
	}
	return FVector::ZeroVector;
}

ACWNPCCharacter* UCWKnowledgePropagationSubsystem::FindNPCByID(FName TargetNPCID) const
{
	if (TargetNPCID.IsNone())
	{
		return nullptr;
	}
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		return Spatial->FindNPCByID(TargetNPCID, true);
	}
	return nullptr;
}

bool UCWKnowledgePropagationSubsystem::IsAuthorityNPC(const ACWNPCCharacter* NPC)
{
	if (!NPC || NPC->IsDead())
	{
		return false;
	}
	static const FGameplayTag GuardFaction = FGameplayTag::RequestGameplayTag(FName(TEXT("Faction.Guard")), false);
	static const FGameplayTag AuthorityFaction = FGameplayTag::RequestGameplayTag(FName(TEXT("Faction.Authority")), false);
	static const FGameplayTag ClergyFaction = FGameplayTag::RequestGameplayTag(FName(TEXT("Faction.Clergy")), false);

	if (NPC->SpecialStats &&
		(NPC->SpecialStats->FactionTag == GuardFaction ||
		 NPC->SpecialStats->FactionTag == AuthorityFaction ||
		 NPC->SpecialStats->FactionTag == ClergyFaction))
	{
		return true;
	}
	const FName RoleTag = NPC->SpecialStats ? NPC->SpecialStats->RoleName : NAME_None;
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(NPC))
	{
		if (Registry->IsNPCAuthority(NPC->NPCID, RoleTag, NPC->Capabilities))
		{
			return true;
		}
	}
	// [P2-5] 删除字符串兜底：权威判定唯一入口为 Registry->IsAuthorityRole / IsNPCAuthority
	//（上方已查询；无注册表时按「非权威」处理，避免按 ActorID 猜身份的双轨判定）
	return false;
}

ACWNPCCharacter* UCWKnowledgePropagationSubsystem::FindNearestAuthorityNPC(const FVector& NearLocation, FName ExcludeNPCID, FName PreferredID) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	if (!PreferredID.IsNone() && PreferredID != ExcludeNPCID)
	{
		if (ACWNPCCharacter* Preferred = FindNPCByID(PreferredID))
		{
			if (IsAuthorityNPC(Preferred))
			{
				return Preferred;
			}
		}
	}

	ACWNPCCharacter* Best = nullptr;
	float BestDistSq = FLT_MAX;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		TArray<ACWNPCCharacter*> AllNPCs;
		Spatial->GetAllRegisteredNPCs(AllNPCs, true);
		for (ACWNPCCharacter* Candidate : AllNPCs)
		{
			if (!Candidate || Candidate->IsDead() || Candidate->NPCID == ExcludeNPCID)
			{
				continue;
			}
			if (!IsAuthorityNPC(Candidate))
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(NearLocation, Candidate->GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Best = Candidate;
			}
		}
	}
	return Best;
}

namespace
{
	static bool IsSameOrNeutralFactionForRumor(const ACWNPCCharacter* Speaker, const ACWNPCCharacter* Listener)
	{
		if (!Speaker || !Listener)
		{
			return false;
		}
		const FName SpeakerFaction = Speaker->SpecialStats ? Speaker->SpecialStats->FactionTag.GetTagName() : NAME_None;
		const FName ListenerFaction = Listener->SpecialStats ? Listener->SpecialStats->FactionTag.GetTagName() : NAME_None;
		if (SpeakerFaction.IsNone() || ListenerFaction.IsNone() || SpeakerFaction == ListenerFaction)
		{
			return true;
		}
		if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(Speaker))
		{
			if (const FCWSceneNPCSpec* SpeakerSpec = Reg->FindNPCSpec(Speaker->NPCID))
			{
				if (SpeakerSpec->RelationNotes.Contains(Listener->NPCID))
				{
					return true;
				}
			}
			if (const FCWSceneNPCSpec* ListenerSpec = Reg->FindNPCSpec(Listener->NPCID))
			{
				if (ListenerSpec->RelationNotes.Contains(Speaker->NPCID))
				{
					return true;
				}
			}
		}
		return false;
	}
}

void UCWKnowledgePropagationSubsystem::TrySocialPropagation(
	ACWNPCCharacter* Witness,
	FName BeliefKey,
	ECWRumorStrategy Policy)
{
	if (!Witness || BeliefKey.IsNone() ||
		(Policy != ECWRumorStrategy::Truthful && Policy != ECWRumorStrategy::Distort))
	{
		return;
	}

	UWorld* World = GetWorld();
	UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr;
	const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this);
	if (!StrategySvc || !Spatial)
	{
		return;
	}

	const float NowTime = World->GetTimeSeconds();
	constexpr float PropagationCooldownSeconds = 12.0f;
	if (const float* LastTime = LastSocialPropagationTime.Find(Witness->NPCID))
	{
		if ((NowTime - *LastTime) < PropagationCooldownSeconds)
		{
			return;
		}
	}

	TArray<ACWNPCCharacter*> NearbyNPCs;
	Spatial->QueryNPCsInRadius(Witness->GetActorLocation(), 450.0f, NearbyNPCs, true);

	int32 PropagatedCount = 0;
	for (ACWNPCCharacter* Listener : NearbyNPCs)
	{
		if (!Listener || Listener == Witness || Listener->IsDead() ||
			Listener->NPCID == Witness->NPCID || IsAuthorityNPC(Listener))
		{
			continue;
		}
		if (!IsSameOrNeutralFactionForRumor(Witness, Listener))
		{
			continue;
		}
		if (DispatchRumorWithPolicy(Witness->NPCID, Listener->NPCID, BeliefKey, Policy))
		{
			++PropagatedCount;
		}
	}

	if (PropagatedCount > 0)
	{
		LastSocialPropagationTime.Add(Witness->NPCID, NowTime);
		SocialPropagationCount += PropagatedCount;
		UE_LOG(LogCW, Display,
			TEXT("[KnowledgeBus] %s 按 RumorPolicy=%s 向 %d 名近邻单跳转述 %s"),
			*Witness->NPCID.ToString(),
			Policy == ECWRumorStrategy::Distort ? TEXT("Distort") : TEXT("Truthful"),
			PropagatedCount,
			*BeliefKey.ToString());
	}
}

bool UCWKnowledgePropagationSubsystem::DispatchRumorWithPolicy(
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
		if (ACWNPCCharacter* Speaker = FindNPCByID(SpeakerNPCID))
		{
			if (UCWNPCMemoryComponent* SpeakerMem = Speaker->GetMemoryComponent())
			{
				FCWNPCMemoryRecord ConcealRec;
				ConcealRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Withheld_%s_%s"), *ListenerNPCID.ToString(), *BeliefKey.ToString()));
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

	GM->WorldSimulation->SetIsolatedNPCBelief(
		ListenerNPCID, BeliefKey, PropagatedValue, PropagatedConf, ECWBeliefSource::HeardFromNPC, SpeakerNPCID);

	if (ACWNPCCharacter* Listener = FindNPCByID(ListenerNPCID))
	{
		if (UCWNPCMemoryComponent* ListenerMem = Listener->GetMemoryComponent())
		{
			FCWNPCMemoryRecord RumorRec;
			RumorRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Rumor_%s_%s"), *SpeakerNPCID.ToString(), *BeliefKey.ToString()));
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

int32 UCWKnowledgePropagationSubsystem::TickDelayedWitnessReports(double ExplicitWorldTime, FName ExplicitPlayerZone)
{
	if (!BoundSimulation.IsValid())
	{
		return 0;
	}
	UWorld* World = GetWorld();
	const double NowTime = (ExplicitWorldTime >= 0.0) ? ExplicitWorldTime : (World ? World->GetTimeSeconds() : 0.0);
	FName PlayerZone = ExplicitPlayerZone;
	if (PlayerZone.IsNone() && World)
	{
		if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
		{
			if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World))
			{
				const FVector Loc = PlayerPawn->GetActorLocation();
				for (const FCWContentZoneSpec& Z : Reg->GetAllZones())
				{
					if (FMath::Abs(Loc.X - Z.Center.X) <= Z.Extent.X && FMath::Abs(Loc.Y - Z.Center.Y) <= Z.Extent.Y)
					{
						PlayerZone = Z.ZoneID;
						break;
					}
				}
			}
		}
	}
	return BoundSimulation->FlushDueWitnessReports(NowTime, PlayerZone, true);
}

void UCWKnowledgePropagationSubsystem::HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent)
{
	if (!IsPropagatableEventTag(EmittedEvent.EventTag))
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector EventLoc = ResolveEventWorldLocation(EmittedEvent);
	if (EventLoc.IsNearlyZero())
	{
		return;
	}

	FName BeliefKey;
	FString BeliefVal;
	ResolveDefaultBeliefForEvent(EmittedEvent, BeliefKey, BeliefVal);

	// 空间网格裁剪事件周边活体目击者（取代全图 TActorIterator）
	TArray<ACWNPCCharacter*> CandidateWitnesses;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->QueryNPCsInRadius(EventLoc, 1600.0f, CandidateWitnesses, true);
	}
	for (ACWNPCCharacter* Witness : CandidateWitnesses)
	{
		if (!Witness || Witness->IsDead() || Witness->NPCID == EmittedEvent.InstigatorID || Witness->NPCID == EmittedEvent.TargetID)
		{
			continue;
		}

		const float SightDist = Witness->AIDataAsset ? Witness->AIDataAsset->SightDistance : 950.0f;
		const float DistSq = FVector::DistSquared2D(Witness->GetActorLocation(), EventLoc);
		if (DistSq > SightDist * SightDist)
		{
			continue;
		}

		const bool bCanSee = !Witness->PerceptionComponent ||
			Witness->PerceptionComponent->CanSeeLocation(EventLoc, SightDist, 150.0f);
		if (!bCanSee)
		{
			continue;
		}

		if (IsAuthorityNPC(Witness))
		{
			// 权威人员直接目击：立即通过单写者更新局部认知并派发可疑侦察 + 唤醒认知调度器
			if (BoundSimulation.IsValid())
			{
				BoundSimulation->SetIsolatedNPCBelief(
					Witness->NPCID,
					BeliefKey,
					BeliefVal,
					1.0f,
					ECWBeliefSource::DirectWitness,
					EmittedEvent.InstigatorID);
			}
			if (UCWNPCMemoryComponent* MemComp = Witness->GetMemoryComponent())
			{
				FCWNPCMemoryRecord MemRec;
				MemRec.Predicate = ResolveDefaultPredicateForEvent(EmittedEvent, BeliefKey);
				MemRec.Summary = FString::Printf(TEXT("DirectWitness: %s by %s -> %s"),
					*EmittedEvent.EventTag.ToString(), *EmittedEvent.InstigatorID.ToString(), *EmittedEvent.TargetID.ToString());
				MemRec.InitialSalience = 0.92f;
				MemRec.DecayRatePerGameHour = 0.002f;
				MemRec.Severity = 85;
				MemRec.Source = ECWBeliefSource::DirectWitness;
				MemRec.SourceActorID = EmittedEvent.InstigatorID;
				MemRec.ContextTags.AddUnique(EmittedEvent.InstigatorID);
				MemRec.ContextTags.AddUnique(EmittedEvent.TargetID);
				MemComp->RecordEpisodicMemory(MemRec, BoundSimulation.Get());
				MemComp->PushWorkingMemory(MemRec, BoundSimulation.Get());
			}
			if (UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>())
			{
				StrategySvc->RequestReplanForNPC(
					Witness,
					0.95f,
					FString::Printf(TEXT("DirectWitness:%s"), *EmittedEvent.EventTag.ToString()),
					false);
			}
			if (ACWAIController* AuthAI = Witness->GetCWAIController())
			{
				if (AuthAI->GetAlertLevel() == ECWAlertLevel::Normal)
				{
					AuthAI->TriggerSuspiciousInvestigation(EventLoc);
				}
			}
		}
		else
		{
			RecordWitnessedStimulus(
				Witness->NPCID,
				EmittedEvent.EventTag,
				EmittedEvent.InstigatorID,
				EmittedEvent.TargetID,
				EventLoc,
				BeliefKey,
				BeliefVal);
		}
	}
}

bool UCWKnowledgePropagationSubsystem::RecordWitnessedStimulus(
	FName WitnessNPCID,
	FGameplayTag EventTag,
	FName InstigatorID,
	FName TargetID,
	const FVector& EventLocation,
	FName BeliefKey,
	const FString& BeliefValue,
	FName ExplicitAuthorityNPCID)
{
	UWorld* World = GetWorld();
	ACWNPCCharacter* Witness = FindNPCByID(WitnessNPCID);
	if (!World || !Witness)
	{
		return false;
	}

	const float NowTime = World->GetTimeSeconds();

	// 去重：同证人对同类事件 15 秒内不重复生成举报包
	for (const FCWWitnessMemory& Existing : WitnessMemories)
	{
		if (Existing.WitnessNPCID == WitnessNPCID &&
			Existing.EventTag == EventTag &&
			(NowTime - Existing.WitnessedWorldTime) < 15.0f)
		{
			return false;
		}
	}

	FCWWitnessMemory& Mem = WitnessMemories.AddDefaulted_GetRef();
	Mem.WitnessNPCID = WitnessNPCID;
	Mem.EventTag = EventTag;
	Mem.InstigatorID = InstigatorID;
	Mem.TargetID = TargetID;
	Mem.EventLocation = EventLocation;
	Mem.WitnessedWorldTime = NowTime;
	Mem.SuggestedBeliefKey = BeliefKey;
	Mem.SuggestedBeliefValue = BeliefValue;

	FCWWorldEvent SynthEvent;
	SynthEvent.EventTag = EventTag;
	SynthEvent.InstigatorID = InstigatorID;
	SynthEvent.TargetID = TargetID;
	Mem.WitnessPredicate = ResolveDefaultPredicateForEvent(SynthEvent, BeliefKey);

	if (UCWNPCMemoryComponent* WitnessMem = Witness->GetMemoryComponent())
	{
		FCWNPCMemoryRecord Ep;
		Ep.MemoryID = FName(*FString::Printf(TEXT("Mem_Wit_%s_%s"), *WitnessNPCID.ToString(), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
		Ep.Predicate = Mem.WitnessPredicate;
		Ep.Summary = FString::Printf(TEXT("Witnessed %s: %s -> %s"),
			*EventTag.ToString(), *InstigatorID.ToString(), *TargetID.ToString());
		Ep.InitialSalience = 0.88f;
		Ep.DecayRatePerGameHour = 0.002f;
		Ep.Severity = 80;
		Ep.Source = ECWBeliefSource::DirectWitness;
		Ep.SourceActorID = InstigatorID;
		Ep.ContextTags.AddUnique(InstigatorID);
		Ep.ContextTags.AddUnique(TargetID);
		WitnessMem->RecordEpisodicMemory(Ep, BoundSimulation.Get());
		WitnessMem->PushWorkingMemory(Ep, BoundSimulation.Get());
	}

	// [Stage 2] 管线 B 社会策略在目击 -> 上报链路的第一道闸门：
	// Withhold 仅保留私有记忆；Distort 走策略服务写入带衰减置信度的扭曲认知；
	// Truthful/None 维持既有真实上报。非权威目击者先持有私有信念，供转述服务作为源。
	UCWNPCCognitiveComponent* WitnessCog = Witness->GetCognitiveComponent();
	const ECWRumorStrategy RumorPolicy = WitnessCog
		? WitnessCog->ActiveRumorStrategy
		: ECWRumorStrategy::None;

	if (RumorPolicy != ECWRumorStrategy::Withhold && BoundSimulation.IsValid())
	{
		BoundSimulation->SetIsolatedNPCBelief(
			WitnessNPCID,
			BeliefKey,
			BeliefValue,
			0.9f,
			ECWBeliefSource::DirectWitness,
			InstigatorID);
	}

	if (RumorPolicy == ECWRumorStrategy::Withhold)
	{
		++WithheldReportCount;
		Mem.bDispatchedReport = false;
		UE_LOG(LogCW, Display,
			TEXT("[KnowledgeBus] %s 采用 RumorPolicy=Withhold，压制事件 %s 的权威上报（仅保留私有情景记忆）"),
			*WitnessNPCID.ToString(),
			*EventTag.ToString());
		return true;
	}

	ACWNPCCharacter* Authority = FindNearestAuthorityNPC(Witness->GetActorLocation(), WitnessNPCID, ExplicitAuthorityNPCID);
	if (!Authority)
	{
		return true;
	}

	if (RumorPolicy == ECWRumorStrategy::Distort)
	{
		if (DispatchRumorWithPolicy(WitnessNPCID, Authority->NPCID, BeliefKey, ECWRumorStrategy::Distort))
		{
			++DistortedRumorCount;
			Mem.bDispatchedReport = true;
			if (UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>())
			{
				StrategySvc->RequestReplanForNPC(
					Authority,
					0.75f,
					FString::Printf(TEXT("HeardDistortedRumor:%s"), *WitnessNPCID.ToString()),
					false);
			}
			if (ACWAIController* AuthAI = Authority->GetCWAIController())
			{
				if (AuthAI->GetAlertLevel() == ECWAlertLevel::Normal)
				{
					AuthAI->TriggerSuspiciousInvestigation(EventLocation);
				}
			}
			UE_LOG(LogCW, Display,
				TEXT("[KnowledgeBus] %s 以 Distort 口径向 %s 通报 %s（置信度低于直击）"),
				*WitnessNPCID.ToString(),
				*Authority->NPCID.ToString(),
				*BeliefKey.ToString());
		}
		TrySocialPropagation(Witness, BeliefKey, ECWRumorStrategy::Distort);
		return true;
	}

	// [v2] 统一向时间差目击传播队列登记延迟通报（35s 或玩家离区加速结算；到期前灭口可截断）
	if (BoundSimulation.IsValid())
	{
		FCWPendingWitnessReport DelayedRep;
		DelayedRep.WitnessNPCID = WitnessNPCID;
		DelayedRep.TargetNPCIDs.Add(Authority->NPCID);
		if (Authority->SpecialStats && Authority->SpecialStats->FactionTag.IsValid())
		{
			DelayedRep.TargetFactionID = Authority->SpecialStats->FactionTag.GetTagName();
		}
		DelayedRep.EventTag = EventTag;
		DelayedRep.InstigatorID = InstigatorID;
		DelayedRep.BeliefKey = BeliefKey;
		DelayedRep.BeliefValue = BeliefValue;
		if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(this))
		{
			for (const FCWContentZoneSpec& ZSpec : Reg->GetAllZones())
			{
				const FVector Delta = EventLocation - ZSpec.Center;
				if (FMath::Abs(Delta.X) <= ZSpec.Extent.X && FMath::Abs(Delta.Y) <= ZSpec.Extent.Y)
				{
					DelayedRep.EventZoneID = ZSpec.ZoneID;
					break;
				}
			}
		}
		DelayedRep.ReadyWorldTime = NowTime + 35.0;
		BoundSimulation->EnqueuePendingWitnessReport(DelayedRep);
	}

	const UCWProjectSettings* StationarySettings = UCWProjectSettings::Get();
	const bool bStationaryIdle = StationarySettings && StationarySettings->bEnableStationaryNPCIdle;
	if (!bStationaryIdle)
	{
		if (ACWAIController* WitnessAI = Witness->GetCWAIController())
		{
			FCWAIPackage ReportPkg;
			ReportPkg.PackageName = FName(*FString::Printf(TEXT("Dynamic_Report_%s"), *EventTag.GetTagName().ToString()));
			ReportPkg.PackageType = ECWAIPackageType::ReportEvent;
			ReportPkg.Priority = 72;
			ReportPkg.MovementSpeed = 230.0f;
			ReportPkg.AcceptanceRadius = 175.0f;
			ReportPkg.AnchorLocation = EventLocation;
			ReportPkg.TargetEntityID = Authority->NPCID;
			ReportPkg.ReportBeliefKey = BeliefKey;
			ReportPkg.ReportBeliefValue = BeliefValue;
			ReportPkg.DirectiveExpiryWorldTime = NowTime + 25.0f;
			ReportPkg.InterruptPolicy = ECWPackageInterruptPolicy::LockUntilComplete;
			ReportPkg.ActivationBark = FText::Format(
				FText::FromString(TEXT("糟了！我得赶紧向{0}禀报刚才发生的异常……")),
				Authority->DisplayName);

			WitnessAI->EnqueueDynamicPackage(ReportPkg);
			Mem.bDispatchedReport = true;

			UE_LOG(LogCW, Display, TEXT("[KnowledgeBus] %s 目击事件 %s -> 正在步向 %s 通报 (Belief=%s)"),
				*WitnessNPCID.ToString(),
				*EventTag.ToString(),
				*Authority->NPCID.ToString(),
				*BeliefKey.ToString());
		}
	}
	else if (BoundSimulation.IsValid())
	{
		Mem.bDispatchedReport = true;
	}

	if (RumorPolicy == ECWRumorStrategy::Truthful)
	{
		TrySocialPropagation(Witness, BeliefKey, ECWRumorStrategy::Truthful);
	}
	return true;
}

bool UCWKnowledgePropagationSubsystem::HasWitnessedEvent(FName WitnessNPCID, FGameplayTag EventTag) const
{
	for (const FCWWitnessMemory& Mem : WitnessMemories)
	{
		if (Mem.WitnessNPCID == WitnessNPCID && Mem.EventTag == EventTag)
		{
			return true;
		}
	}
	return false;
}
