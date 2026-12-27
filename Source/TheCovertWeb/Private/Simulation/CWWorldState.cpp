// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWWorldState.h"

UCWWorldState::UCWWorldState()
{
}

bool UCWWorldState::HasItem(FName ContainerID, FName ItemID, int32 RequiredCount) const
{
	return GetItemCount(ContainerID, ItemID) >= RequiredCount;
}

int32 UCWWorldState::GetItemCount(FName ContainerID, FName ItemID) const
{
	const FCWItemStackContainer* ContainerPtr = Containers.Find(ContainerID);
	if (!ContainerPtr)
	{
		return 0;
	}

	int32 Total = 0;
	for (const FCWItemStack& Stack : ContainerPtr->Stacks)
	{
		if (Stack.ItemID == ItemID)
		{
			Total += Stack.Count;
		}
	}
	return Total;
}

bool UCWWorldState::HasGlobalFact(FName FactID) const
{
	return GlobalFacts.Contains(FactID);
}

FName UCWWorldState::MakeRelationKey(FName SubjectID, FName TargetID)
{
	return FName(*FString::Printf(TEXT("%s->%s"), *SubjectID.ToString(), *TargetID.ToString()));
}

FString UCWWorldState::GetWorldTruth(FName TruthKey, const FString& DefaultValue) const
{
	if (const FString* Found = WorldTruth.Find(TruthKey))
	{
		return *Found;
	}
	return DefaultValue;
}

bool UCWWorldState::IsWorldTruthTrue(FName TruthKey) const
{
	const FString Val = GetWorldTruth(TruthKey, TEXT("false"));
	return Val.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Val == TEXT("1");
}

bool UCWWorldState::GetNPCBelief(FName NPCID, FName BeliefKey, FString& OutValue) const
{
	OutValue.Reset();
	if (NPCID.IsNone() || BeliefKey.IsNone())
	{
		return false;
	}
	if (const FCWBeliefSlice* Slice = IsolatedNPCBeliefs.Find(NPCID))
	{
		if (const FCWBeliefEntry* Entry = Slice->Entries.Find(BeliefKey))
		{
			OutValue = Entry->Value;
			return true;
		}
	}
	return false;
}

bool UCWWorldState::IsNPCBeliefTrue(FName NPCID, FName BeliefKey) const
{
	FString Val;
	if (!GetNPCBelief(NPCID, BeliefKey, Val))
	{
		return false;
	}
	return Val.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Val == TEXT("1");
}

bool UCWWorldState::HasIsolatedBelief(FName NPCID, FName BeliefKey) const
{
	if (NPCID.IsNone() || BeliefKey.IsNone())
	{
		return false;
	}
	if (const FCWBeliefSlice* Slice = IsolatedNPCBeliefs.Find(NPCID))
	{
		return Slice->Entries.Contains(BeliefKey);
	}
	return false;
}

FString UCWWorldState::GetIsolatedBeliefValue(FName NPCID, FName BeliefKey, const FString& DefaultValue) const
{
	FString FoundVal;
	return GetNPCBelief(NPCID, BeliefKey, FoundVal) ? FoundVal : DefaultValue;
}

const FCWBeliefEntry* UCWWorldState::FindIsolatedBeliefEntry(FName NPCID, FName BeliefKey) const
{
	if (NPCID.IsNone() || BeliefKey.IsNone())
	{
		return nullptr;
	}
	if (const FCWBeliefSlice* Slice = IsolatedNPCBeliefs.Find(NPCID))
	{
		return Slice->Entries.Find(BeliefKey);
	}
	return nullptr;
}

bool UCWWorldState::HasPlayerKnowledge(FName FactKey) const
{
	return !FactKey.IsNone() && PlayerKnowledge.Entries.Contains(FactKey);
}

bool UCWWorldState::IsPlayerKnowledgeActive(FName FactKey) const
{
	const FCWPlayerKnowledgeEntry* Entry = FindPlayerKnowledgeEntry(FactKey);
	return Entry && Entry->State == ECWPlayerKnowledgeState::Active;
}

const FCWPlayerKnowledgeEntry* UCWWorldState::FindPlayerKnowledgeEntry(FName FactKey) const
{
	return FactKey.IsNone() ? nullptr : PlayerKnowledge.Entries.Find(FactKey);
}

int32 UCWWorldState::GetRelation(FName SubjectID, FName TargetID, int32 DefaultValue) const
{
	if (const int32* Found = RelationMatrix.Find(MakeRelationKey(SubjectID, TargetID)))
	{
		return *Found;
	}
	return DefaultValue;
}

int32 UCWWorldState::GetFactionRelation(FName FactionA, FName FactionB) const
{
	if (FactionA == FName(TEXT("Player")))
	{
		return FactionLedger.PlayerReputation.FindRef(FactionB);
	}
	if (FactionB == FName(TEXT("Player")))
	{
		return FactionLedger.PlayerReputation.FindRef(FactionA);
	}
	if (const int32* Found = FactionLedger.FactionMatrix.Find(MakeRelationKey(FactionA, FactionB)))
	{
		return *Found;
	}
	return 0;
}

FName UCWWorldState::GetZoneControllingFaction(FName ZoneID) const
{
	if (const FCWZoneStateRecord* Record = ZoneStateLedger.Find(ZoneID))
	{
		return Record->ControllingFactionID;
	}
	return NAME_None;
}

FString UCWWorldState::GetZoneFlag(FName ZoneID, FName FlagKey, const FString& DefaultValue) const
{
	if (const FCWZoneStateRecord* Record = ZoneStateLedger.Find(ZoneID))
	{
		if (const FString* Found = Record->ZoneFlags.Find(FlagKey))
		{
			return *Found;
		}
	}
	return DefaultValue;
}

bool UCWWorldState::IsAllowedZoneFlagKey(FName FlagKey)
{
	return FlagKey == FName(TEXT("SupplyStatus")) ||
		FlagKey == FName(TEXT("PriceMultiplier")) ||
		FlagKey == FName(TEXT("GateAccess")) ||
		FlagKey == FName(TEXT("PatrolLevel")) ||
		FlagKey == FName(TEXT("LockdownReason"));
}

FName UCWWorldState::MakeEntityStateFlagKey(FName EntityID, FName StateKey)
{
	return FName(*FString::Printf(TEXT("%s::%s"), *EntityID.ToString(), *StateKey.ToString()));
}

FString UCWWorldState::GetEntityStateFlag(FName EntityID, FName StateKey, const FString& DefaultValue) const
{
	if (const FString* Found = EntityStateFlags.Find(MakeEntityStateFlagKey(EntityID, StateKey)))
	{
		return *Found;
	}
	return DefaultValue;
}

FName UCWWorldState::MakeSkillCheckKey(FName InstigatorID, FName CheckID)
{
	return FName(*FString::Printf(TEXT("%s::%s"), *InstigatorID.ToString(), *CheckID.ToString()));
}

bool UCWWorldState::HasSkillCheckPassed(FName InstigatorID, FName CheckID) const
{
	if (const bool* Passed = SkillCheckResults.Find(MakeSkillCheckKey(InstigatorID, CheckID)))
	{
		return *Passed;
	}
	return false;
}

TArray<FCWWorldEvent> UCWWorldState::GetEventsSinceSeqID(int64 SinceSeqID, bool& bOutWindowEvicted) const
{
	bOutWindowEvicted = (SinceSeqID > 0 && SinceSeqID < EarliestRetainedSeqID - 1);
	TArray<FCWWorldEvent> OutEvents;
	for (const FCWWorldEvent& Evt : EventLog)
	{
		if (Evt.EventSeqID > SinceSeqID)
		{
			OutEvents.Add(Evt);
		}
	}
	return OutEvents;
}

float UCWWorldState::GetEntityHealth(FName EntityID, float DefaultMaxHealth) const
{
	const float* Found = EntityHealth.Find(EntityID);
	return Found ? *Found : DefaultMaxHealth;
}

void UCWWorldState::SetEntityHealth(FName EntityID, float NewHealth)
{
	EntityHealth.Add(EntityID, NewHealth);
	if (NewHealth <= 0.0f)
	{
		DeadEntities.Add(EntityID);
	}
}

void UCWWorldState::MarkEntityDead(FName EntityID)
{
	DeadEntities.Add(EntityID);
	EntityHealth.Add(EntityID, 0.0f);
}

void UCWWorldState::ResetState()
{
	Containers.Empty();
	GlobalFacts.Empty();
	WorldTruth.Empty();
	IsolatedNPCBeliefs.Empty();
	PlayerKnowledge.Entries.Empty();
	PendingWitnessReports.Empty();
	NPCMemoryBanks.Empty();
	RelationMatrix.Empty();
	FactionLedger.PlayerReputation.Empty();
	FactionLedger.FactionMatrix.Empty();
	ZoneStateLedger.Empty();
	EntityStateFlags.Empty();
	SkillCheckResults.Empty();
	QuestWebLedger.Empty();
	BountyLedger.Empty();
	EntityHealth.Empty();
	DeadEntities.Empty();
	ActorDeltas.Empty();
	EventLog.Empty();
	NextEventSeqID = 1;
	EarliestRetainedSeqID = 1;
}
