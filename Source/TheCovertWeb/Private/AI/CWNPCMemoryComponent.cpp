// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Engine/World.h"

UCWNPCMemoryComponent::UCWNPCMemoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

FName UCWNPCMemoryComponent::ResolveOwnerNPCID() const
{
	if (const ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(GetOwner()))
	{
		return NPC->NPCID;
	}
	return NAME_None;
}

double UCWNPCMemoryComponent::ResolveCurrentGameHours(double OverrideHours) const
{
	if (OverrideHours >= 0.0)
	{
		return OverrideHours;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
		{
			return static_cast<double>(Clock->GetTotalElapsedHours());
		}
		return World->GetTimeSeconds() / 3600.0;
	}
	return 0.0;
}

UCWWorldSimulation* UCWNPCMemoryComponent::ResolveWorldSimulation(UCWWorldSimulation* ExplicitSim) const
{
	if (ExplicitSim)
	{
		return ExplicitSim;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			return GM->WorldSimulation;
		}
	}
	return nullptr;
}

int64 UCWNPCMemoryComponent::ResolveCurrentWorldSeqID(const UCWWorldSimulation* Sim) const
{
	if (Sim && Sim->AuthoritativeState)
	{
		return Sim->AuthoritativeState->GetCurrentSeqID();
	}
	return 0;
}

FName UCWNPCMemoryComponent::EnsureUniqueMemoryID(FName CandidateID, FName NPCID, int64 SeqID)
{
	if (!CandidateID.IsNone())
	{
		return CandidateID;
	}
	++LocalMemorySerial;
	const FString Prefix = NPCID.IsNone() ? TEXT("Mem") : FString::Printf(TEXT("Mem_%s"), *NPCID.ToString());
	return FName(*FString::Printf(TEXT("%s_%lld_%d"), *Prefix, SeqID, LocalMemorySerial));
}

float UCWNPCMemoryComponent::ComputeEffectiveSalience(const FCWNPCMemoryRecord& Record, double CurrentGameHours)
{
	const double AgeHours = FMath::Max(0.0, CurrentGameHours - Record.CreatedGameHours);
	const float EffectiveDecay = FMath::Max(0.0f, Record.DecayRatePerGameHour);
	const float Decayed = FMath::Clamp(Record.InitialSalience, 0.0f, 1.0f)
		* static_cast<float>(FMath::Exp(-static_cast<double>(EffectiveDecay) * AgeHours));

	// 未结案关键任务恩怨与高严重度目击证据享保护底线，防止多日模拟中被琐碎流水挤出检索窗
	float ProtectedFloor = 0.0f;
	if (!Record.LinkedQuestID.IsNone() && !Record.bSettled)
	{
		ProtectedFloor = 0.48f;
	}
	else if (Record.Severity >= 70)
	{
		ProtectedFloor = 0.36f;
	}
	return FMath::Max(Decayed, ProtectedFloor);
}

FName UCWNPCMemoryComponent::PushWorkingMemory(const FCWNPCMemoryRecord& Entry, UCWWorldSimulation* ExplicitSim)
{
	UCWWorldSimulation* Sim = ResolveWorldSimulation(ExplicitSim);
	const FName NPCID = ResolveOwnerNPCID();

	FCWNPCMemoryRecord Copy = Entry;
	Copy.Tier = ECWNPCMemoryTier::Working;
	if (Copy.CreatedSeqID == 0)
	{
		Copy.CreatedSeqID = ResolveCurrentWorldSeqID(Sim);
	}
	if (Copy.CreatedGameHours <= 0.0)
	{
		Copy.CreatedGameHours = ResolveCurrentGameHours(-1.0);
	}
	Copy.MemoryID = EnsureUniqueMemoryID(Copy.MemoryID, NPCID, Copy.CreatedSeqID);

	const int32 ExistingIdx = WorkingMemories.IndexOfByPredicate([&](const FCWNPCMemoryRecord& R)
	{
		return R.MemoryID == Copy.MemoryID;
	});
	if (ExistingIdx != INDEX_NONE)
	{
		WorkingMemories[ExistingIdx] = Copy;
	}
	else
	{
		if (WorkingMemories.Num() >= MaxWorkingMemoryCapacity)
		{
			WorkingMemories.RemoveAt(0);
		}
		WorkingMemories.Add(Copy);
	}

	SyncToWorldState(Sim);
	return Copy.MemoryID;
}

FName UCWNPCMemoryComponent::RecordEpisodicMemory(
	const FCWNPCMemoryRecord& Entry,
	UCWWorldSimulation* ExplicitSim,
	double OverrideGameHours)
{
	UCWWorldSimulation* Sim = ResolveWorldSimulation(ExplicitSim);
	const FName NPCID = ResolveOwnerNPCID();
	const double NowHours = ResolveCurrentGameHours(OverrideGameHours);

	FCWNPCMemoryRecord Copy = Entry;
	Copy.Tier = ECWNPCMemoryTier::Episodic;
	if (Copy.CreatedSeqID == 0)
	{
		Copy.CreatedSeqID = ResolveCurrentWorldSeqID(Sim);
	}
	if (Copy.CreatedGameHours < 0.0 || Copy.CreatedGameHours == 0.0)
	{
		Copy.CreatedGameHours = NowHours;
	}
	Copy.MemoryID = EnsureUniqueMemoryID(Copy.MemoryID, NPCID, Copy.CreatedSeqID);

	// 补齐上下文标签以便相关性检索命中 Subject / Target / Quest / Faction
	if (!Copy.Predicate.SubjectID.IsNone()) { Copy.ContextTags.AddUnique(Copy.Predicate.SubjectID); }
	if (!Copy.Predicate.TargetID.IsNone())  { Copy.ContextTags.AddUnique(Copy.Predicate.TargetID); }
	if (!Copy.LinkedQuestID.IsNone())       { Copy.ContextTags.AddUnique(Copy.LinkedQuestID); }
	if (!Copy.LinkedFactionID.IsNone())     { Copy.ContextTags.AddUnique(Copy.LinkedFactionID); }

	const int32 ExistingIdx = EpisodicMemories.IndexOfByPredicate([&](const FCWNPCMemoryRecord& R)
	{
		return R.MemoryID == Copy.MemoryID;
	});
	if (ExistingIdx != INDEX_NONE)
	{
		EpisodicMemories[ExistingIdx] = Copy;
	}
	else
	{
		if (EpisodicMemories.Num() >= MaxEpisodicMemoryCapacity)
		{
			int32 EvictIdx = 0;
			float LowestSalience = ComputeEffectiveSalience(EpisodicMemories[0], NowHours);
			for (int32 i = 1; i < EpisodicMemories.Num(); ++i)
			{
				const float Eff = ComputeEffectiveSalience(EpisodicMemories[i], NowHours);
				if (Eff < LowestSalience)
				{
					LowestSalience = Eff;
					EvictIdx = i;
				}
			}
			EpisodicMemories.RemoveAt(EvictIdx);
		}
		EpisodicMemories.Add(Copy);
	}

	SyncToWorldState(Sim);
	return Copy.MemoryID;
}

FName UCWNPCMemoryComponent::ConsolidateSemanticStance(
	FName StanceKey,
	const FCWStructuredPredicate& Predicate,
	float StandingDelta,
	const FString& Summary,
	FName LinkedFactionID,
	UCWWorldSimulation* ExplicitSim)
{
	UCWWorldSimulation* Sim = ResolveWorldSimulation(ExplicitSim);
	const FName NPCID = ResolveOwnerNPCID();
	const int64 CurSeq = ResolveCurrentWorldSeqID(Sim);
	const FName FinalID = EnsureUniqueMemoryID(StanceKey, NPCID, CurSeq);

	for (FCWNPCMemoryRecord& Existing : SemanticMemories)
	{
		if (Existing.MemoryID == FinalID ||
			(!LinkedFactionID.IsNone() && Existing.LinkedFactionID == LinkedFactionID && Existing.Predicate.Op == Predicate.Op))
		{
			Existing.StandingScore = FMath::Clamp(Existing.StandingScore + StandingDelta, -100.0f, 100.0f);
			Existing.Confidence = FMath::Clamp(Existing.Confidence + 0.1f, 0.0f, 1.0f);
			Existing.CreatedSeqID = CurSeq;
			if (!Summary.IsEmpty())
			{
				Existing.Summary = Summary;
			}
			Existing.Predicate = Predicate;
			SyncToWorldState(Sim);
			return Existing.MemoryID;
		}
	}

	FCWNPCMemoryRecord Sem;
	Sem.MemoryID = FinalID;
	Sem.Tier = ECWNPCMemoryTier::Semantic;
	Sem.Predicate = Predicate;
	Sem.Summary = Summary;
	Sem.LinkedFactionID = LinkedFactionID;
	Sem.InitialSalience = 0.9f;
	Sem.DecayRatePerGameHour = 0.0f;
	Sem.Severity = 60;
	Sem.CreatedGameHours = ResolveCurrentGameHours(-1.0);
	Sem.CreatedSeqID = CurSeq;
	Sem.Confidence = 0.85f;
	Sem.StandingScore = FMath::Clamp(StandingDelta, -100.0f, 100.0f);
	if (!LinkedFactionID.IsNone()) { Sem.ContextTags.AddUnique(LinkedFactionID); }
	if (!Predicate.SubjectID.IsNone()) { Sem.ContextTags.AddUnique(Predicate.SubjectID); }
	SemanticMemories.Add(MoveTemp(Sem));
	static constexpr int32 MaxSemanticMemoryCapacity = 128;
	if (SemanticMemories.Num() > MaxSemanticMemoryCapacity)
	{
		int32 DropIndex = 0;
		for (int32 i = 1; i < SemanticMemories.Num(); ++i)
		{
			const bool bLowerConf = SemanticMemories[i].Confidence < SemanticMemories[DropIndex].Confidence;
			const bool bOlderTie = FMath::IsNearlyEqual(SemanticMemories[i].Confidence, SemanticMemories[DropIndex].Confidence) &&
				SemanticMemories[i].CreatedSeqID < SemanticMemories[DropIndex].CreatedSeqID;
			if (bLowerConf || bOlderTie)
			{
				DropIndex = i;
			}
		}
		SemanticMemories.RemoveAt(DropIndex);
	}

	SyncToWorldState(Sim);
	return FinalID;
}

void UCWNPCMemoryComponent::IngestLegacyMemoryEntry(const FCWMemoryEntry& LegacyEntry, UCWWorldSimulation* ExplicitSim)
{
	FCWNPCMemoryRecord Rec;
	Rec.Tier = (LegacyEntry.Severity >= 60) ? ECWNPCMemoryTier::Episodic : ECWNPCMemoryTier::Working;
	Rec.Predicate.Op = ECWPredicateOp::EntityStateEquals;
	Rec.Predicate.SubjectID = LegacyEntry.SubjectID;
	Rec.Predicate.TagOrKey = LegacyEntry.EventTag.IsValid() ? LegacyEntry.EventTag.GetTagName() : FName(TEXT("Event.Legacy"));
	Rec.Predicate.ExpectedValue = TEXT("true");
	Rec.Summary = LegacyEntry.Description.ToString();
	Rec.LinkedQuestID = LegacyEntry.LinkedQuestID;
	Rec.Severity = LegacyEntry.Severity;
	Rec.InitialSalience = FMath::Clamp(static_cast<float>(LegacyEntry.Severity) / 100.0f, 0.15f, 1.0f);
	Rec.DecayRatePerGameHour = (LegacyEntry.Severity >= 60 || !LegacyEntry.LinkedQuestID.IsNone()) ? 0.002f : 0.06f;
	Rec.Source = ECWBeliefSource::DirectWitness;
	Rec.SourceActorID = LegacyEntry.SubjectID;

	RecordEpisodicMemory(Rec, ExplicitSim);
	if (LegacyEntry.Severity >= 60)
	{
		PushWorkingMemory(Rec, ExplicitSim);
	}
}

void UCWNPCMemoryComponent::MarkQuestMemoriesSettled(FName QuestID, UCWWorldSimulation* ExplicitSim)
{
	if (QuestID.IsNone())
	{
		return;
	}
	UCWWorldSimulation* Sim = ResolveWorldSimulation(ExplicitSim);
	bool bModified = false;
	for (FCWNPCMemoryRecord& Rec : WorkingMemories)
	{
		if (Rec.LinkedQuestID == QuestID && !Rec.bSettled)
		{
			Rec.bSettled = true;
			Rec.DecayRatePerGameHour = 0.03f;
			bModified = true;
		}
	}
	for (FCWNPCMemoryRecord& Rec : EpisodicMemories)
	{
		if (Rec.LinkedQuestID == QuestID && !Rec.bSettled)
		{
			Rec.bSettled = true;
			Rec.DecayRatePerGameHour = 0.03f;
			bModified = true;
		}
	}
	if (bModified)
	{
		FCWStructuredPredicate SettledPred;
		SettledPred.Op = ECWPredicateOp::GlobalFactPresent;
		SettledPred.TagOrKey = FName(*FString::Printf(TEXT("Fact.Settled.%s"), *QuestID.ToString()));
		SettledPred.ExpectedValue = TEXT("true");
		ConsolidateSemanticStance(
			FName(*FString::Printf(TEXT("Sem_Settled_%s"), *QuestID.ToString())),
			SettledPred,
			10.0f,
			FString::Printf(TEXT("Quest %s memories settled"), *QuestID.ToString()),
			NAME_None,
			Sim);
	}
}

TArray<FCWNPCMemoryRecord> UCWNPCMemoryComponent::RetrieveRelevantMemories(
	const TArray<FName>& FocusEntities,
	const TArray<FName>& FocusFactions,
	const TArray<FName>& FocusQuests,
	double CurrentGameHours,
	int32 MaxResults) const
{
	const double NowHours = ResolveCurrentGameHours(CurrentGameHours);
	struct FScoredRecord
	{
		float Score = 0.0f;
		const FCWNPCMemoryRecord* Record = nullptr;
	};

	TMap<FName, const FCWNPCMemoryRecord*> UniqueByID;
	auto AddPool = [&UniqueByID](const TArray<FCWNPCMemoryRecord>& Pool)
	{
		for (const FCWNPCMemoryRecord& R : Pool)
		{
			if (!R.MemoryID.IsNone())
			{
				UniqueByID.Add(R.MemoryID, &R);
			}
		}
	};
	AddPool(SemanticMemories);
	AddPool(EpisodicMemories);
	AddPool(WorkingMemories);

	TArray<FScoredRecord> Scored;
	Scored.Reserve(UniqueByID.Num());

	for (const TPair<FName, const FCWNPCMemoryRecord*>& Pair : UniqueByID)
	{
		const FCWNPCMemoryRecord* R = Pair.Value;
		float Score = ComputeEffectiveSalience(*R, NowHours) * 2.0f;

		if (R->Tier == ECWNPCMemoryTier::Working) { Score += 0.6f; }
		else if (R->Tier == ECWNPCMemoryTier::Semantic) { Score += 0.5f; }

		for (const FName& Ent : FocusEntities)
		{
			if (Ent.IsNone()) { continue; }
			if (R->Predicate.SubjectID == Ent || R->Predicate.TargetID == Ent ||
				R->SourceActorID == Ent || R->ContextTags.Contains(Ent))
			{
				Score += 3.5f;
			}
		}
		for (const FName& Fac : FocusFactions)
		{
			if (Fac.IsNone()) { continue; }
			if (R->LinkedFactionID == Fac || R->Predicate.SubjectID == Fac ||
				R->Predicate.TargetID == Fac || R->ContextTags.Contains(Fac))
			{
				Score += 2.5f;
			}
		}
		for (const FName& Q : FocusQuests)
		{
			if (Q.IsNone()) { continue; }
			if (R->LinkedQuestID == Q || R->ContextTags.Contains(Q))
			{
				Score += 3.5f;
			}
		}

		Scored.Add({ Score, R });
	}

	Scored.Sort([](const FScoredRecord& A, const FScoredRecord& B)
	{
		if (!FMath::IsNearlyEqual(A.Score, B.Score, 0.001f))
		{
			return A.Score > B.Score;
		}
		return A.Record->CreatedSeqID > B.Record->CreatedSeqID;
	});

	TArray<FCWNPCMemoryRecord> Out;
	const int32 Limit = (MaxResults > 0) ? FMath::Min(MaxResults, Scored.Num()) : Scored.Num();
	Out.Reserve(Limit);
	for (int32 i = 0; i < Limit; ++i)
	{
		Out.Add(*Scored[i].Record);
	}
	return Out;
}

bool UCWNPCMemoryComponent::HasMatchingPredicateMemory(ECWPredicateOp Op, FName SubjectID, FName TagOrKey, const FString& ExpectedValue, int32 Threshold) const
{
	auto PoolHas = [&](const TArray<FCWNPCMemoryRecord>& Pool) -> bool
	{
		for (const FCWNPCMemoryRecord& R : Pool)
		{
			if (R.Predicate.Op != Op) { continue; }
			if (!SubjectID.IsNone() && R.Predicate.SubjectID != SubjectID) { continue; }
			if (!TagOrKey.IsNone() && R.Predicate.TagOrKey != TagOrKey) { continue; }
			if (!ExpectedValue.IsEmpty() && !R.Predicate.ExpectedValue.Equals(ExpectedValue, ESearchCase::IgnoreCase)) { continue; }
			if (Threshold != 0)
			{
				const bool bUpperBound = (Op == ECWPredicateOp::FactionRelationLE);
				if (bUpperBound ? (R.Predicate.Threshold > Threshold) : (R.Predicate.Threshold < Threshold)) { continue; }
			}
			return true;
		}
		return false;
	};
	return PoolHas(WorkingMemories) || PoolHas(EpisodicMemories) || PoolHas(SemanticMemories);
}

int32 UCWNPCMemoryComponent::GetMaxDeterrenceSeverity(FName SubjectID) const
{
	int32 Best = 0;
	for (const FCWNPCMemoryRecord& R : EpisodicMemories)
	{
		if (R.bSettled) { continue; }
		if (!SubjectID.IsNone() && R.Predicate.SubjectID != SubjectID && R.SourceActorID != SubjectID) { continue; }
		Best = FMath::Max(Best, R.Severity);
	}
	return Best;
}

float UCWNPCMemoryComponent::GetSemanticFactionImpression(FName FactionID) const
{
	for (const FCWNPCMemoryRecord& R : SemanticMemories)
	{
		if (R.LinkedFactionID == FactionID)
		{
			return R.StandingScore;
		}
	}
	return 0.0f;
}

FCWNPCMemoryBankSnapshot UCWNPCMemoryComponent::ExportSnapshot() const
{
	FCWNPCMemoryBankSnapshot Snap;
	Snap.WorkingMemories = WorkingMemories;
	Snap.EpisodicMemories = EpisodicMemories;
	Snap.SemanticMemories = SemanticMemories;
	return Snap;
}

void UCWNPCMemoryComponent::SyncToWorldState(UCWWorldSimulation* ExplicitSim)
{
	UCWWorldSimulation* Sim = ResolveWorldSimulation(ExplicitSim);
	const FName NPCID = ResolveOwnerNPCID();
	if (Sim && !NPCID.IsNone())
	{
		Sim->UpsertNPCMemoryBank(NPCID, ExportSnapshot());
	}
}

bool UCWNPCMemoryComponent::LoadFromWorldState(const UCWWorldState* State)
{
	const FName NPCID = ResolveOwnerNPCID();
	if (!State || NPCID.IsNone())
	{
		return false;
	}
	if (const FCWNPCMemoryBankSnapshot* Bank = State->FindNPCMemoryBank(NPCID))
	{
		WorkingMemories = Bank->WorkingMemories;
		EpisodicMemories = Bank->EpisodicMemories;
		SemanticMemories = Bank->SemanticMemories;

		// 读档后推进 LocalMemorySerial，防止新记忆 ID 与既有存档尾号冲突并覆盖旧记录
		auto AdvanceSerialFromPool = [this](const TArray<FCWNPCMemoryRecord>& Pool)
		{
			for (const FCWNPCMemoryRecord& Rec : Pool)
			{
				const FString IdStr = Rec.MemoryID.ToString();
				int32 LastUnderscore = INDEX_NONE;
				if (IdStr.FindLastChar(TEXT('_'), LastUnderscore))
				{
					const int32 Parsed = FCString::Atoi(*IdStr.Mid(LastUnderscore + 1));
					if (Parsed > LocalMemorySerial)
					{
						LocalMemorySerial = Parsed;
					}
				}
			}
		};
		AdvanceSerialFromPool(WorkingMemories);
		AdvanceSerialFromPool(EpisodicMemories);
		AdvanceSerialFromPool(SemanticMemories);
		return true;
	}
	ClearAllMemories();
	LocalMemorySerial = 0;
	return false;
}

void UCWNPCMemoryComponent::ClearAllMemories()
{
	WorkingMemories.Reset();
	EpisodicMemories.Reset();
	SemanticMemories.Reset();
}
