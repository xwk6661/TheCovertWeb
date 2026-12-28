// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldStateSerializer.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Core/CWHUD.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/CWActionValidator.h"
#include "Core/CWLog.h"
#include "Core/CWProfiling.h"
#include "Templates/UnrealTemplate.h"

UCWWorldSimulation::UCWWorldSimulation() { AuthoritativeState = nullptr; }
void UCWWorldSimulation::Initialize(UCWWorldState* InState) { AuthoritativeState = InState; }

bool UCWWorldSimulation::MoveItem(FName SourceContainerID, FName DestContainerID, FName ItemID, int32 Quantity, bool bWitnessPresent, FName ActorID, bool bAuthorizedTransfer)
{
	CW_PROFILE_SCOPE(CW_WorldSimulation_MoveItem);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_WorldSimTransaction);
	if (!AuthoritativeState)
	{
		UE_LOG(LogCW, Error, TEXT("WorldSimulation::MoveItem: AuthoritativeState 为空，事务中止！"));
		return false;
	}

	FString Reason;
	if (!UCWActionValidator::ValidateMoveItem(AuthoritativeState, SourceContainerID, DestContainerID, ItemID, Quantity, Reason))
	{
		UE_LOG(LogCW, Warning, TEXT("WorldSimulation::MoveItem 事务被拦截: %s"), *Reason);
		return false;
	}

	FCWItemStackContainer* SourceContainer = AuthoritativeState->Containers.Find(SourceContainerID);
	if (!SourceContainer)
	{
		UE_LOG(LogCW, Warning, TEXT("WorldSimulation::MoveItem: 源容器不存在 (%s)"), *SourceContainerID.ToString());
		return false;
	}
	TArray<FCWItemStack>& SourceStacks = SourceContainer->Stacks;
	int32 EligibleSourceCount = 0;
	for (const FCWItemStack& Stack : SourceStacks)
	{
		if (Stack.ItemID == ItemID && Stack.Count > 0 && (!bAuthorizedTransfer || !Stack.bIsPlanted))
		{
			EligibleSourceCount += Stack.Count;
		}
	}
	if (EligibleSourceCount < Quantity)
	{
		UE_LOG(LogCW, Warning, TEXT("WorldSimulation::MoveItem: 可授权转移的未栽赃库存不足 (%s 需 %d, 当前仅有 %d)"),
			*ItemID.ToString(), Quantity, EligibleSourceCount);
		return false;
	}
	int32 RemainingToDeduct = Quantity;
	bool bWasStolenInSource = false;
	bool bCanPlantInSource = false;
	bool bHasCapturedMeta = false;
	FName OriginalOwner = NAME_None;
	float SourceUnitWeight = 1.0f;
	int32 SourceUnitValue = 10;

	for (int32 i = SourceStacks.Num() - 1; i >= 0 && RemainingToDeduct > 0; --i)
	{
		if (SourceStacks[i].ItemID == ItemID && (!bAuthorizedTransfer || !SourceStacks[i].bIsPlanted))
		{
			// 合并多堆移动时保持脏标记单调不降（任一来源为赃物/可栽赃则整批保留），避免干净堆叠覆盖赃物实现“洗白”
			bWasStolenInSource = bWasStolenInSource || SourceStacks[i].bIsStolen;
			bCanPlantInSource = bCanPlantInSource || SourceStacks[i].bCanPlant;
			if (!bHasCapturedMeta)
			{
				SourceUnitWeight = SourceStacks[i].UnitWeight;
				SourceUnitValue = SourceStacks[i].UnitValue;
				bHasCapturedMeta = true;
			}
			const FName StackOwner = SourceStacks[i].OriginalOwnerID;
			if (StackOwner != NAME_None)
			{
				if (OriginalOwner == NAME_None || (ActorID != NAME_None && OriginalOwner == ActorID && StackOwner != ActorID))
				{
					OriginalOwner = StackOwner;
				}
			}

			if (SourceStacks[i].Count <= RemainingToDeduct)
			{
				RemainingToDeduct -= SourceStacks[i].Count;
				SourceStacks.RemoveAt(i);
			}
			else
			{
				SourceStacks[i].Count -= RemainingToDeduct;
				RemainingToDeduct = 0;
			}
		}
	}
	if (OriginalOwner == NAME_None)
	{
		OriginalOwner = SourceContainerID;
	}

	const bool bIsTheft = (!bAuthorizedTransfer && ActorID != NAME_None && OriginalOwner != NAME_None && ActorID != OriginalOwner);
	const bool bNowStolen = bWasStolenInSource || bIsTheft;
	if (bAuthorizedTransfer && !bNowStolen)
	{
		if (DestContainerID == FName(TEXT("Player_Inventory")))
		{
			OriginalOwner = FName(TEXT("Player"));
		}
		else if (DestContainerID.ToString().StartsWith(TEXT("Pocket_")))
		{
			OriginalOwner = FName(*DestContainerID.ToString().RightChop(7));
		}
		else
		{
			OriginalOwner = DestContainerID;
		}
	}

	TArray<FCWItemStack>& DestStacks = AuthoritativeState->Containers.FindOrAdd(DestContainerID).Stacks;
	bool bMerged = false;
	for (FCWItemStack& Stack : DestStacks)
	{
		if (Stack.ItemID == ItemID && Stack.bIsStolen == bNowStolen && Stack.OriginalOwnerID == OriginalOwner && Stack.bCanPlant == bCanPlantInSource && !Stack.bIsPlanted)
		{
			Stack.Count = static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(Stack.Count) + static_cast<int64>(Quantity), 1, MAX_int32));
			bMerged = true;
			break;
		}
	}

	if (!bMerged)
	{
		FCWItemStack NewStack;
		NewStack.ItemID = ItemID;
		NewStack.Count = Quantity;
		NewStack.UnitWeight = SourceUnitWeight;
		NewStack.UnitValue = SourceUnitValue;
		NewStack.bIsStolen = bNowStolen;
		NewStack.OriginalOwnerID = OriginalOwner;
		NewStack.bCanPlant = bCanPlantInSource;
		DestStacks.Add(NewStack);
	}

	// 先完成目标容器入账，再广播悬赏与犯罪事件，确保监听器绝不会观察到半成品状态
	if (bIsTheft && bWitnessPresent)
	{
		AddBounty(ActorID, 50);
		EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Theft"), false), ActorID, SourceContainerID, TEXT("{\"Reason\":\"TheftWitnessed\"}"));
	}

	const FString PayloadJSON = FString::Printf(TEXT("{\"Item\":\"%s\",\"Qty\":%d,\"From\":\"%s\",\"To\":\"%s\",\"Stolen\":%s}"),
		*ItemID.ToString(), Quantity, *SourceContainerID.ToString(), *DestContainerID.ToString(), bNowStolen ? TEXT("true") : TEXT("false"));
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Transferred"), false), ActorID, DestContainerID, PayloadJSON);

	return true;
}

void UCWWorldSimulation::AddItemStack(FName ContainerID, const FCWItemStack& NewStack)
{
	if (!AuthoritativeState || ContainerID.IsNone() || NewStack.ItemID.IsNone() || NewStack.Count <= 0) { return; }
	TArray<FCWItemStack>& Stacks = AuthoritativeState->Containers.FindOrAdd(ContainerID).Stacks;
	for (FCWItemStack& Stack : Stacks)
	{
		if (Stack.ItemID == NewStack.ItemID && Stack.bIsStolen == NewStack.bIsStolen && Stack.OriginalOwnerID == NewStack.OriginalOwnerID && Stack.bCanPlant == NewStack.bCanPlant && Stack.bIsPlanted == NewStack.bIsPlanted)
		{
			Stack.Count = static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(Stack.Count) + static_cast<int64>(NewStack.Count), 1, MAX_int32));
			return;
		}
	}
	Stacks.Add(NewStack);
}

bool UCWWorldSimulation::RemoveItemStack(FName ContainerID, FName ItemID, int32 Quantity, bool bStolenOnly)
{
	if (!AuthoritativeState || Quantity <= 0) { return false; }
	FCWItemStackContainer* Container = AuthoritativeState->Containers.Find(ContainerID);
	if (!Container) { return false; }

	int64 AvailableCount = 0;
	for (const FCWItemStack& Stack : Container->Stacks)
	{
		if (Stack.ItemID == ItemID && (!bStolenOnly || Stack.bIsStolen))
		{
			AvailableCount += static_cast<int64>(Stack.Count);
		}
	}
	if (AvailableCount < static_cast<int64>(Quantity)) { return false; }

	int32 RemainingToDeduct = Quantity;
	for (int32 i = Container->Stacks.Num() - 1; i >= 0 && RemainingToDeduct > 0; --i)
	{
		if (Container->Stacks[i].ItemID != ItemID || (bStolenOnly && !Container->Stacks[i].bIsStolen)) { continue; }
		if (Container->Stacks[i].Count <= RemainingToDeduct) { RemainingToDeduct -= Container->Stacks[i].Count; Container->Stacks.RemoveAt(i); }
		else { Container->Stacks[i].Count -= RemainingToDeduct; RemainingToDeduct = 0; }
	}

	const FString PayloadJSON = FString::Printf(TEXT("{\"Item\":\"%s\",\"Qty\":%d,\"Container\":\"%s\"}"), *ItemID.ToString(), Quantity, *ContainerID.ToString());
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Consumed"), false), ContainerID, ContainerID, PayloadJSON);
	return true;
}

void UCWWorldSimulation::AddGlobalFact(const FCWSemanticEntry& Fact)
{
	if (!AuthoritativeState || Fact.EntryID.IsNone()) { return; }
	AuthoritativeState->GlobalFacts.Add(Fact.EntryID, Fact);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Cat.Fact.WorldAction"), false), FName(TEXT("System")), Fact.EntryID, Fact.DisplayName.ToString());
}

void UCWWorldSimulation::SetWorldTruth(FName TruthKey, const FString& Value)
{
	if (!AuthoritativeState || TruthKey.IsNone()) { return; }
	AuthoritativeState->WorldTruth.Add(TruthKey, Value);
	UE_LOG(LogCW, Log, TEXT("[WorldTruth] %s = %s"), *TruthKey.ToString(), *Value);
}

void UCWWorldSimulation::SetIsolatedNPCBelief(FName NPCID, FName BeliefKey, const FString& Value, float Confidence, ECWBeliefSource Source, FName SourceActorID)
{
	if (!AuthoritativeState || NPCID.IsNone() || BeliefKey.IsNone()) { return; }
	FCWBeliefEntry Entry;
	Entry.Key = BeliefKey; Entry.Value = Value;
	Entry.Confidence = FMath::Clamp(Confidence, 0.0f, 1.0f);
	Entry.Source = Source; Entry.SourceActorID = SourceActorID;
	Entry.LastUpdatedSeqID = AuthoritativeState->NextEventSeqID;
	AuthoritativeState->IsolatedNPCBeliefs.FindOrAdd(NPCID).Entries.Add(BeliefKey, Entry);

	const FString Payload = FString::Printf(TEXT("{\"NPC\":\"%s\",\"Key\":\"%s\",\"Value\":\"%s\",\"Conf\":%.2f,\"Source\":%d}"),
		*NPCID.ToString(), *BeliefKey.ToString(), *Value, Entry.Confidence, static_cast<int32>(Source));
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Belief.Updated"), false), NPCID, BeliefKey, Payload);
}

bool UCWWorldSimulation::UpsertPlayerKnowledge(
	FName FactKey,
	const FString& Summary,
	ECWBeliefSource SourceType,
	FName SourceEntityID,
	const TArray<FName>& AnchorEntityIDs,
	ECWPlayerKnowledgeState State)
{
	if (!AuthoritativeState || FactKey.IsNone())
	{
		return false;
	}

	const int64 CurrentSeq = AuthoritativeState->NextEventSeqID;
	FCWPlayerKnowledgeEntry* Existing = AuthoritativeState->PlayerKnowledge.Entries.Find(FactKey);
	if (Existing)
	{
		if (!Summary.IsEmpty())
		{
			Existing->Summary = Summary;
		}
		Existing->SourceType = SourceType;
		if (!SourceEntityID.IsNone())
		{
			Existing->SourceEntityID = SourceEntityID;
		}
		for (const FName& AnchorID : AnchorEntityIDs)
		{
			if (!AnchorID.IsNone())
			{
				Existing->AnchorEntityIDs.AddUnique(AnchorID);
			}
		}
		Existing->State = State;
		Existing->LastUpdatedSeqID = CurrentSeq;
	}
	else
	{
		FCWPlayerKnowledgeEntry Entry;
		Entry.FactKey = FactKey;
		Entry.Summary = Summary;
		Entry.SourceType = SourceType;
		Entry.SourceEntityID = SourceEntityID;
		for (const FName& AnchorID : AnchorEntityIDs)
		{
			if (!AnchorID.IsNone())
			{
				Entry.AnchorEntityIDs.AddUnique(AnchorID);
			}
		}
		Entry.State = State;
		Entry.FirstAcquiredSeqID = CurrentSeq;
		Entry.LastUpdatedSeqID = CurrentSeq;
		AuthoritativeState->PlayerKnowledge.Entries.Add(FactKey, MoveTemp(Entry));
	}

	const FString Payload = FString::Printf(
		TEXT("{\"FactKey\":\"%s\",\"Source\":%d,\"State\":%d}"),
		*FactKey.ToString(),
		static_cast<int32>(SourceType),
		static_cast<int32>(State));
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.PlayerKnowledge.Updated"), false), FName(TEXT("Player")), FactKey, Payload);
	return true;
}

bool UCWWorldSimulation::SetPlayerKnowledgeState(FName FactKey, ECWPlayerKnowledgeState NewState)
{
	if (!AuthoritativeState || FactKey.IsNone())
	{
		return false;
	}
	FCWPlayerKnowledgeEntry* Entry = AuthoritativeState->PlayerKnowledge.Entries.Find(FactKey);
	if (!Entry || Entry->State == NewState)
	{
		return false;
	}
	Entry->State = NewState;
	Entry->LastUpdatedSeqID = AuthoritativeState->NextEventSeqID;
	const FString Payload = FString::Printf(
		TEXT("{\"FactKey\":\"%s\",\"State\":%d}"),
		*FactKey.ToString(),
		static_cast<int32>(NewState));
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.PlayerKnowledge.Updated"), false), FName(TEXT("Player")), FactKey, Payload);
	return true;
}

bool UCWWorldSimulation::EnqueuePendingWitnessReport(const FCWPendingWitnessReport& Report)
{
	if (!AuthoritativeState || Report.WitnessNPCID.IsNone() || Report.BeliefKey.IsNone())
	{
		return false;
	}
	if (AuthoritativeState->IsEntityDead(Report.WitnessNPCID))
	{
		return false;
	}

	FCWPendingWitnessReport Copy = Report;
	Copy.bCommitted = false;
	if (Copy.ReportID.IsNone())
	{
		Copy.ReportID = FName(*FString::Printf(
			TEXT("WitRep_%s_%lld_%s"),
			*Copy.WitnessNPCID.ToString(),
			Copy.EventSeqID,
			*FGuid::NewGuid().ToString(EGuidFormats::Short)));
	}

	// 同证人同信念键未提交的记录做原地刷新去重，避免短时间刷屏
	for (FCWPendingWitnessReport& Existing : AuthoritativeState->PendingWitnessReports)
	{
		if (!Existing.bCommitted &&
			Existing.WitnessNPCID == Copy.WitnessNPCID &&
			Existing.BeliefKey == Copy.BeliefKey)
		{
			Existing.ReadyWorldTime = FMath::Min(Existing.ReadyWorldTime, Copy.ReadyWorldTime);
			Existing.BeliefValue = Copy.BeliefValue;
			for (const FName& Tgt : Copy.TargetNPCIDs)
			{
				if (!Tgt.IsNone())
				{
					Existing.TargetNPCIDs.AddUnique(Tgt);
				}
			}
			return true;
		}
	}

	AuthoritativeState->PendingWitnessReports.Add(Copy);
	const FString Payload = FString::Printf(
		TEXT("{\"ReportID\":\"%s\",\"Witness\":\"%s\",\"BeliefKey\":\"%s\",\"ReadyTime\":%.2f}"),
		*Copy.ReportID.ToString(),
		*Copy.WitnessNPCID.ToString(),
		*Copy.BeliefKey.ToString(),
		Copy.ReadyWorldTime);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Witness.ReportQueued"), false), Copy.WitnessNPCID, Copy.BeliefKey, Payload);
	return true;
}

int32 UCWWorldSimulation::CancelPendingWitnessReportsByWitness(FName WitnessNPCID)
{
	if (!AuthoritativeState || WitnessNPCID.IsNone())
	{
		return 0;
	}
	// 仅移除尚未正式提交的在途报告；已送达至目标 NPC 认知账本的信念绝不回滚
	return AuthoritativeState->PendingWitnessReports.RemoveAll([WitnessNPCID](const FCWPendingWitnessReport& R)
	{
		return !R.bCommitted && R.WitnessNPCID == WitnessNPCID;
	});
}

int32 UCWWorldSimulation::FlushDueWitnessReports(double CurrentWorldTime, FName PlayerCurrentZoneID, bool bAccelerateOnZoneExit)
{
	if (!AuthoritativeState || AuthoritativeState->PendingWitnessReports.Num() == 0)
	{
		return 0;
	}

	TArray<FCWPendingWitnessReport> DueReports;
	for (int32 i = AuthoritativeState->PendingWitnessReports.Num() - 1; i >= 0; --i)
	{
		const FCWPendingWitnessReport& Rep = AuthoritativeState->PendingWitnessReports[i];
		if (Rep.bCommitted)
		{
			AuthoritativeState->PendingWitnessReports.RemoveAt(i);
			continue;
		}
		// 到期前目击者已死亡：彻底截断该条未送达通报
		if (AuthoritativeState->IsEntityDead(Rep.WitnessNPCID))
		{
			AuthoritativeState->PendingWitnessReports.RemoveAt(i);
			continue;
		}
		const bool bTimeReached = (CurrentWorldTime >= Rep.ReadyWorldTime);
		const bool bZoneExited = bAccelerateOnZoneExit &&
			!Rep.EventZoneID.IsNone() &&
			!PlayerCurrentZoneID.IsNone() &&
			(PlayerCurrentZoneID != Rep.EventZoneID);
		if (bTimeReached || bZoneExited)
		{
			DueReports.Add(Rep);
			AuthoritativeState->PendingWitnessReports.RemoveAt(i);
		}
	}

	if (DueReports.Num() == 0)
	{
		return 0;
	}

	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(this);
	int32 CommittedCount = 0;
	for (const FCWPendingWitnessReport& Rep : DueReports)
	{
		TArray<FName> Recipients;
		for (const FName& Tgt : Rep.TargetNPCIDs)
		{
			if (!Tgt.IsNone() && Tgt != Rep.WitnessNPCID && !AuthoritativeState->IsEntityDead(Tgt))
			{
				Recipients.AddUnique(Tgt);
			}
		}
		if (Recipients.Num() == 0 && !Rep.TargetFactionID.IsNone() && Reg)
		{
			for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : Reg->GetNPCSpecMap())
			{
				const FName CandID = NPCPair.Key;
				if (CandID.IsNone() || CandID == Rep.WitnessNPCID || AuthoritativeState->IsEntityDead(CandID))
				{
					continue;
				}
				if (NPCPair.Value.FactionTag == Rep.TargetFactionID)
				{
					Recipients.AddUnique(CandID);
				}
			}
		}

		for (const FName& RecipientID : Recipients)
		{
			SetIsolatedNPCBelief(
				RecipientID,
				Rep.BeliefKey,
				Rep.BeliefValue.IsEmpty() ? TEXT("true") : Rep.BeliefValue,
				0.85f,
				ECWBeliefSource::HeardFromNPC,
				Rep.WitnessNPCID);
		}

		if (Recipients.Num() > 0)
		{
			++CommittedCount;
			const FString Payload = FString::Printf(
				TEXT("{\"ReportID\":\"%s\",\"Witness\":\"%s\",\"BeliefKey\":\"%s\",\"Recipients\":%d}"),
				*Rep.ReportID.ToString(),
				*Rep.WitnessNPCID.ToString(),
				*Rep.BeliefKey.ToString(),
				Recipients.Num());
			EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Witness.ReportCommitted"), false), Rep.WitnessNPCID, Rep.BeliefKey, Payload);
		}
	}
	return CommittedCount;
}

void UCWWorldSimulation::UpsertNPCMemoryBank(FName NPCID, const FCWNPCMemoryBankSnapshot& Snapshot)
{
	if (!AuthoritativeState || NPCID.IsNone())
	{
		return;
	}
	AuthoritativeState->NPCMemoryBanks.Add(NPCID, Snapshot);
}

int32 UCWWorldSimulation::ModifyFactionReputation(FName FactionID, int32 Delta)
{
	if (!AuthoritativeState || FactionID.IsNone()) { return 0; }
	const int32 OldVal = AuthoritativeState->FactionLedger.PlayerReputation.FindRef(FactionID);
	const int32 NewVal = static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(OldVal) + static_cast<int64>(Delta), -100, 100));
	AuthoritativeState->FactionLedger.PlayerReputation.Add(FactionID, NewVal);
	const FString Payload = FString::Printf(TEXT("{\"Faction\":\"%s\",\"Old\":%d,\"New\":%d}"), *FactionID.ToString(), OldVal, NewVal);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Faction.ReputationChanged"), false), FName(TEXT("Player")), FactionID, Payload);
	return NewVal;
}

int32 UCWWorldSimulation::ModifyFactionRelation(FName FactionA, FName FactionB, int32 Delta)
{
	if (!AuthoritativeState || FactionA.IsNone() || FactionB.IsNone()) { return 0; }
	const FName Key = UCWWorldState::MakeRelationKey(FactionA, FactionB);
	const int32 OldVal = AuthoritativeState->FactionLedger.FactionMatrix.FindRef(Key);
	const int32 NewVal = static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(OldVal) + static_cast<int64>(Delta), -100, 100));
	AuthoritativeState->FactionLedger.FactionMatrix.Add(Key, NewVal);
	const FString Payload = FString::Printf(TEXT("{\"FactionA\":\"%s\",\"FactionB\":\"%s\",\"Old\":%d,\"New\":%d}"), *FactionA.ToString(), *FactionB.ToString(), OldVal, NewVal);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Faction.RelationChanged"), false), FactionA, FactionB, Payload);
	return NewVal;
}

void UCWWorldSimulation::SetZoneControl(FName ZoneID, FName ControllingFactionID)
{
	if (!AuthoritativeState || ZoneID.IsNone()) { return; }
	FCWZoneStateRecord& Record = AuthoritativeState->ZoneStateLedger.FindOrAdd(ZoneID);
	Record.ZoneID = ZoneID; Record.ControllingFactionID = ControllingFactionID;
	const FString Payload = FString::Printf(TEXT("{\"Zone\":\"%s\",\"Faction\":\"%s\"}"), *ZoneID.ToString(), *ControllingFactionID.ToString());
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Zone.ControlChanged"), false), ControllingFactionID, ZoneID, Payload);
}

void UCWWorldSimulation::SetZoneAlertState(FName ZoneID, FName AlertStateTag)
{
	if (!AuthoritativeState || ZoneID.IsNone() || AlertStateTag.IsNone()) { return; }
	FCWZoneStateRecord& Record = AuthoritativeState->ZoneStateLedger.FindOrAdd(ZoneID);
	Record.ZoneID = ZoneID; Record.AlertStateTag = AlertStateTag;
	const FString Payload = FString::Printf(TEXT("{\"Zone\":\"%s\",\"Alert\":\"%s\"}"), *ZoneID.ToString(), *AlertStateTag.ToString());
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Zone.AlertChanged"), false), FName(TEXT("System")), ZoneID, Payload);
}

bool UCWWorldSimulation::SetZoneFlag(FName ZoneID, FName FlagKey, const FString& Value)
{
	if (!AuthoritativeState || ZoneID.IsNone() || !UCWWorldState::IsAllowedZoneFlagKey(FlagKey))
	{
		UE_LOG(LogCW, Warning, TEXT("[WorldSimulation::SetZoneFlag] 非法 ZoneFlag 键被拒: %s"), *FlagKey.ToString());
		return false;
	}
	FCWZoneStateRecord& Record = AuthoritativeState->ZoneStateLedger.FindOrAdd(ZoneID);
	Record.ZoneID = ZoneID; Record.ZoneFlags.Add(FlagKey, Value);
	const FString Payload = FString::Printf(TEXT("{\"Zone\":\"%s\",\"Flag\":\"%s\",\"Value\":\"%s\"}"), *ZoneID.ToString(), *FlagKey.ToString(), *Value);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Zone.FlagChanged"), false), FName(TEXT("System")), ZoneID, Payload);
	return true;
}

void UCWWorldSimulation::SetEntityStateFlag(FName EntityID, FName StateKey, const FString& Value)
{
	if (!AuthoritativeState || EntityID.IsNone() || StateKey.IsNone()) { return; }
	AuthoritativeState->EntityStateFlags.Add(UCWWorldState::MakeEntityStateFlagKey(EntityID, StateKey), Value);
	const FString Payload = FString::Printf(TEXT("{\"Entity\":\"%s\",\"StateKey\":\"%s\",\"Value\":\"%s\"}"), *EntityID.ToString(), *StateKey.ToString(), *Value);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Entity.StateChanged"), false), EntityID, StateKey, Payload);
}

void UCWWorldSimulation::RecordSkillCheckResult(FName CheckID, FName InstigatorID, bool bPassed)
{
	if (!AuthoritativeState || CheckID.IsNone() || InstigatorID.IsNone()) { return; }
	AuthoritativeState->SkillCheckResults.Add(UCWWorldState::MakeSkillCheckKey(InstigatorID, CheckID), bPassed);
	const FString Payload = FString::Printf(TEXT("{\"CheckID\":\"%s\",\"Passed\":%s}"), *CheckID.ToString(), bPassed ? TEXT("true") : TEXT("false"));
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.SkillCheck.Resolved"), false), InstigatorID, CheckID, Payload);
}

void UCWWorldSimulation::UpsertQuestRuntimeState(const FCWQuestRuntimeState& QuestState) { if (AuthoritativeState && !QuestState.QuestID.IsNone()) { AuthoritativeState->QuestWebLedger.Add(QuestState.QuestID, QuestState); } }

bool UCWWorldSimulation::CommitQuestMutationBatch(const FCWQuestMutationBatch& ApprovedBatch)
{
	TArray<FCWQuestMutationBatch> SingleBatch;
	SingleBatch.Add(ApprovedBatch);
	return CommitQuestMutationBatches(SingleBatch);
}

bool UCWWorldSimulation::CommitQuestMutationBatches(const TArray<FCWQuestMutationBatch>& ApprovedBatches)
{
	if (!AuthoritativeState || ApprovedBatches.Num() == 0)
	{
		return false;
	}

	// Phase 1：先完成全部批次的 QuestWebLedger 状态写入，保证后续广播时所有监听器看到一致终态
	TArray<FCWSemanticEntry> DeferredFacts;
	TSet<FName> MutatedQuestIDs;
	TArray<TPair<FName, int32>> CommittedEvents;

	for (const FCWQuestMutationBatch& ApprovedBatch : ApprovedBatches)
	{
		if (ApprovedBatch.PrimaryQuestID.IsNone())
		{
			continue;
		}
		if (ApprovedBatch.ExpectedQuestEpoch > 0)
		{
			if (const FCWQuestRuntimeState* Existing = AuthoritativeState->QuestWebLedger.Find(ApprovedBatch.PrimaryQuestID))
			{
				if (Existing->QuestEpoch != ApprovedBatch.ExpectedQuestEpoch)
				{
					UE_LOG(LogCW, Warning, TEXT("[CommitQuestMutationBatch] QuestEpoch 失配 (%d != %d), 放弃提交 %s"),
						Existing->QuestEpoch, ApprovedBatch.ExpectedQuestEpoch, *ApprovedBatch.PrimaryQuestID.ToString());
					continue;
				}
			}
		}

		DeferredFacts.Append(ApprovedBatch.FactsToCommit);
		for (const FCWQuestMutationAction& Act : ApprovedBatch.Actions)
		{
			const FName QID = Act.QuestID.IsNone() ? ApprovedBatch.PrimaryQuestID : Act.QuestID;
			FCWQuestRuntimeState& QState = AuthoritativeState->QuestWebLedger.FindOrAdd(QID);
			QState.QuestID = QID;
			bool bApplied = false;

			switch (Act.ActionType)
			{
			case ECWQuestMutationActionType::ActivateQuest:
				QState.Lifecycle = ECWQuestLifecycle::Active;
				bApplied = true;
				break;
			case ECWQuestMutationActionType::ResolveQuest:
				QState.Lifecycle = ECWQuestLifecycle::Resolved;
				if (!Act.ResolutionOutcomeTag.IsNone()) { QState.ResolutionOutcomeTag = Act.ResolutionOutcomeTag; }
				bApplied = true;
				break;
			case ECWQuestMutationActionType::FailQuest:
				QState.Lifecycle = ECWQuestLifecycle::Failed;
				if (!Act.ResolutionOutcomeTag.IsNone()) { QState.ResolutionOutcomeTag = Act.ResolutionOutcomeTag; }
				bApplied = true;
				break;
			case ECWQuestMutationActionType::SatisfyObjective:
			case ECWQuestMutationActionType::InvalidateObjective:
			case ECWQuestMutationActionType::SkipObjective:
				for (FCWQuestObjectiveRecord& Obj : QState.Objectives)
				{
					if (Obj.ObjectiveID != Act.ObjectiveID) { continue; }
					Obj.State = (Act.ActionType == ECWQuestMutationActionType::SatisfyObjective) ? ECWQuestObjectiveState::Completed
						: (Act.ActionType == ECWQuestMutationActionType::SkipObjective ? ECWQuestObjectiveState::SkippedResolved : ECWQuestObjectiveState::Invalidated);
					if (Act.ActionType == ECWQuestMutationActionType::SkipObjective)
					{
						for (const FCWSemanticEntry& DefaultFact : Obj.OnSkippedDefaultFacts) { DeferredFacts.Add(DefaultFact); }
					}
					bApplied = true;
					break;
				}
				break;
			case ECWQuestMutationActionType::AddDynamicObjective:
			{
				FCWQuestObjectiveRecord NewObj = Act.NewObjective;
				NewObj.bIsDynamic = true;
				if (NewObj.ObjectiveID.IsNone()) { NewObj.ObjectiveID = Act.ObjectiveID; }
				const int32 ExistingIdx = QState.Objectives.IndexOfByPredicate([&](const FCWQuestObjectiveRecord& R) { return R.ObjectiveID == NewObj.ObjectiveID; });
				if (ExistingIdx != INDEX_NONE) { QState.Objectives[ExistingIdx] = NewObj; } else { QState.Objectives.Add(NewObj); }
				bApplied = true;
				break;
			}
			case ECWQuestMutationActionType::ConsumeHook:
				for (FCWQuestObjectiveRecord& Obj : QState.Objectives)
				{
					for (FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
					{
						if (Hook.HookID == Act.HookID && Hook.bOneShot && !Hook.bConsumed)
						{
							Hook.bConsumed = true;
							bApplied = true;
						}
					}
				}
				break;
			}
			if (bApplied)
			{
				MutatedQuestIDs.Add(QID);
				if (!Act.ReasonOrSummary.IsEmpty()) { QState.DecisionHistory.Add(Act.ReasonOrSummary); }
			}
		}
		CommittedEvents.Emplace(ApprovedBatch.PrimaryQuestID, ApprovedBatch.Actions.Num());
	}

	if (CommittedEvents.Num() == 0)
	{
		return false;
	}

	// Phase 2：统一递增 QuestEpoch
	for (const FName& QID : MutatedQuestIDs)
	{
		if (FCWQuestRuntimeState* QState = AuthoritativeState->QuestWebLedger.Find(QID))
		{
			QState->QuestEpoch++;
		}
	}

	// Phase 3：全部状态落定后逐条广播 Act.Quest.Mutated 与附带事实
	static const FGameplayTag TagQuestMutated = FGameplayTag::RequestGameplayTag(TEXT("Act.Quest.Mutated"), false);
	for (const TPair<FName, int32>& Ev : CommittedEvents)
	{
		const FString Payload = FString::Printf(TEXT("{\"QuestID\":\"%s\",\"ActionCount\":%d}"),
			*Ev.Key.ToString(), Ev.Value);
		EmitEvent(TagQuestMutated, FName(TEXT("QuestWeb")), Ev.Key, Payload);
	}

	for (const FCWSemanticEntry& Fact : DeferredFacts)
	{
		AddGlobalFact(Fact);
	}
	return true;
}

void UCWWorldSimulation::ResetWorldState() { if (AuthoritativeState) { AuthoritativeState->ResetState(); } }
void UCWWorldSimulation::SetSaveGameSeed(int64 NewSeed) { if (AuthoritativeState) { AuthoritativeState->SaveGameSeed = NewSeed; } }
void UCWWorldSimulation::EnsureContainerExists(FName ContainerID) { if (AuthoritativeState && !ContainerID.IsNone()) { AuthoritativeState->Containers.FindOrAdd(ContainerID); } }
void UCWWorldSimulation::ClearContainer(FName ContainerID) { if (AuthoritativeState && !ContainerID.IsNone()) { AuthoritativeState->Containers.FindOrAdd(ContainerID).Stacks.Empty(); } }
void UCWWorldSimulation::SetContainerStacks(FName ContainerID, const TArray<FCWItemStack>& InStacks) { if (AuthoritativeState && !ContainerID.IsNone()) { AuthoritativeState->Containers.FindOrAdd(ContainerID).Stacks = InStacks; } }

bool UCWWorldSimulation::TransferAllContainerItems(FName SourceContainerID, FName DestContainerID, bool bClearSource)
{
	if (!AuthoritativeState || SourceContainerID.IsNone() || DestContainerID.IsNone() || SourceContainerID == DestContainerID)
	{
		return false;
	}

	FCWItemStackContainer* SourceCont = AuthoritativeState->Containers.Find(SourceContainerID);
	if (!SourceCont)
	{
		return false;
	}

	// 先拷贝再 FindOrAdd，防止 TMap 扩容/rehash 使 SourceCont 指针悬空 (UAF)
	TArray<FCWItemStack> SourceStacksCopy = SourceCont->Stacks;
	if (bClearSource)
	{
		SourceCont->Stacks.Empty();
	}
	FCWItemStackContainer& DestCont = AuthoritativeState->Containers.FindOrAdd(DestContainerID);
	DestCont.Stacks.Append(SourceStacksCopy);
	return true;
}

void UCWWorldSimulation::MarkEntityDead(FName TargetID, FName KillerID)
{
	if (AuthoritativeState && !TargetID.IsNone() && !AuthoritativeState->IsEntityDead(TargetID))
	{
		CancelPendingWitnessReportsByWitness(TargetID);
		AuthoritativeState->MarkEntityDead(TargetID);
		EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.Death"), false), KillerID, TargetID, TEXT("{\"Status\":\"Killed\"}"));
	}
}

void UCWWorldSimulation::UpsertActorDelta(const FCWActorDeltaRecord& DeltaRecord)
{
	if (!AuthoritativeState || DeltaRecord.ActorPersistentID.IsNone())
	{
		return;
	}
	const int32 FoundIdx = AuthoritativeState->ActorDeltas.IndexOfByPredicate([&](const FCWActorDeltaRecord& R)
	{
		return R.ActorPersistentID == DeltaRecord.ActorPersistentID;
	});
	if (FoundIdx != INDEX_NONE)
	{
		AuthoritativeState->ActorDeltas[FoundIdx] = DeltaRecord;
	}
	else
	{
		AuthoritativeState->ActorDeltas.Add(DeltaRecord);
	}
}

int32 UCWWorldSimulation::ModifyRelation(FName SubjectID, FName TargetID, int32 DeltaOrAbsolute, bool bIsAbsolute)
{
	if (!AuthoritativeState || SubjectID.IsNone() || TargetID.IsNone()) { return 0; }
	const FName RelKey = UCWWorldState::MakeRelationKey(SubjectID, TargetID);
	const int32 OldVal = AuthoritativeState->GetRelation(SubjectID, TargetID, 0);
	const int64 RawVal = bIsAbsolute ? static_cast<int64>(DeltaOrAbsolute) : (static_cast<int64>(OldVal) + static_cast<int64>(DeltaOrAbsolute));
	const int32 NewVal = static_cast<int32>(FMath::Clamp<int64>(RawVal, -100, 100));
	AuthoritativeState->RelationMatrix.Add(RelKey, NewVal);
	const FString Payload = FString::Printf(TEXT("{\"Subject\":\"%s\",\"Target\":\"%s\",\"Old\":%d,\"New\":%d}"), *SubjectID.ToString(), *TargetID.ToString(), OldVal, NewVal);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Relation.Modified"), false), SubjectID, TargetID, Payload);
	return NewVal;
}

bool UCWWorldSimulation::PlantItem(FName SourceContainerID, FName TargetNPCID, FName ItemID, int32 Quantity, FName ActorID, bool bWitnessPresent)
{
	if (!AuthoritativeState || TargetNPCID.IsNone() || Quantity <= 0)
	{
		return false;
	}

	const FName TargetPocketID(*FString::Printf(TEXT("Pocket_%s"), *TargetNPCID.ToString()));

	float UnitWeight = 0.2f;
	int32 UnitValue = 10;
	bool bCanPlant = false;
	bool bCapturedMeta = false;
	int64 TotalAvailable = 0;
	FName OriginalOwner = NAME_None;
	FCWItemStackContainer* SourceCont = AuthoritativeState->Containers.Find(SourceContainerID);
	if (!SourceCont)
	{
		return false;
	}
	for (const FCWItemStack& Stk : SourceCont->Stacks)
	{
		if (Stk.ItemID == ItemID)
		{
			TotalAvailable += static_cast<int64>(Stk.Count);
			bCanPlant = bCanPlant || Stk.bCanPlant;
			if (!bCapturedMeta)
			{
				UnitWeight = Stk.UnitWeight;
				UnitValue = Stk.UnitValue;
				bCapturedMeta = true;
			}
			if (OriginalOwner == NAME_None && Stk.OriginalOwnerID != NAME_None)
			{
				OriginalOwner = Stk.OriginalOwnerID;
			}
		}
	}
	if (TotalAvailable < static_cast<int64>(Quantity))
	{
		return false;
	}

	if (!bCanPlant)
	{
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
		{
			bCanPlant = Registry->CanPlantItem(ItemID);
		}
	}

	if (!bCanPlant)
	{
		UE_LOG(LogCW, Warning, TEXT("[WorldSimulation::PlantItem] 物品 %s 不支持反向栽赃塞入！"), *ItemID.ToString());
		return false;
	}

	// 原子扣除来源堆叠后再入目标口袋，避免中间态误广播 Act.Item.Consumed
	int32 RemainingToDeduct = Quantity;
	for (int32 i = SourceCont->Stacks.Num() - 1; i >= 0 && RemainingToDeduct > 0; --i)
	{
		if (SourceCont->Stacks[i].ItemID != ItemID) { continue; }
		if (SourceCont->Stacks[i].Count <= RemainingToDeduct)
		{
			RemainingToDeduct -= SourceCont->Stacks[i].Count;
			SourceCont->Stacks.RemoveAt(i);
		}
		else
		{
			SourceCont->Stacks[i].Count -= RemainingToDeduct;
			RemainingToDeduct = 0;
		}
	}

	FCWItemStack PlantedStack(ItemID, Quantity, true, OriginalOwner, UnitWeight, UnitValue, true, true);
	AddItemStack(TargetPocketID, PlantedStack);

	const FName TruthKey(*FString::Printf(TEXT("Truth.ItemPlanted.%s.%s"), *ItemID.ToString(), *TargetNPCID.ToString()));
	SetWorldTruth(TruthKey, TEXT("true"));

	if (bWitnessPresent && !ActorID.IsNone())
	{
		AddBounty(ActorID, 50);
	}

	const FString Payload = FString::Printf(TEXT("{\"Item\":\"%s\",\"TargetNPC\":\"%s\",\"Qty\":%d,\"Witness\":%s}"),
		*ItemID.ToString(), *TargetNPCID.ToString(), Quantity, bWitnessPresent ? TEXT("true") : TEXT("false"));
	static const FGameplayTag TagItemPlanted = FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Planted"), false);
	EmitEvent(TagItemPlanted, ActorID, TargetNPCID, Payload);
	return true;
}

bool UCWWorldSimulation::DestroyItemWithTruth(FName ContainerID, FName ItemID, int32 Quantity, FName TruthFlagKey, FName ActorID)
{
	if (!RemoveItemStack(ContainerID, ItemID, Quantity)) { return false; }
	if (!TruthFlagKey.IsNone()) { SetWorldTruth(TruthFlagKey, TEXT("true")); }
	const FString Payload = FString::Printf(TEXT("{\"Item\":\"%s\",\"Truth\":\"%s\"}"), *ItemID.ToString(), *TruthFlagKey.ToString());
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Destroyed"), false), ActorID, ItemID, Payload);
	return true;
}

void UCWWorldSimulation::AddBounty(FName EntityID, int32 BountyDelta)
{
	if (!AuthoritativeState || EntityID.IsNone() || BountyDelta == 0) { return; }
	int32& Current = AuthoritativeState->BountyLedger.FindOrAdd(EntityID);
	Current = static_cast<int32>(FMath::Clamp<int64>(static_cast<int64>(Current) + static_cast<int64>(BountyDelta), 0, MAX_int32));
	UE_LOG(LogCW, Log, TEXT("悬赏金额更新 [%s]: 当前 %d (+%d)"), *EntityID.ToString(), Current, BountyDelta);
	if (EntityID == FName(TEXT("Player")))
	{
		if (UWorld* World = GetWorld())
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					const FString Msg = (BountyDelta > 0)
						? FString::Printf(TEXT("【通缉悬赏】赏金 +%d（当前 %d 银币）"), BountyDelta, Current)
						: FString::Printf(TEXT("【通缉变更】当前赏金 %d 银币"), Current);
					HUD->ShowNotification(Msg, BountyDelta > 0 ? FLinearColor(1.0f, 0.30f, 0.22f) : FLinearColor(0.4f, 0.9f, 0.55f), 4.0f);
				}
			}
		}
	}
}

FCWWorldEvent UCWWorldSimulation::EmitEvent(
	FGameplayTag EventTag,
	FName InstigatorID,
	FName TargetID,
	const FString& PayloadJSON,
	bool bInstigatorUnidentified,
	FName FactionInstigator)
{
	static const TArray<FName> EmptyWitnesses;
	return EmitEventWithWitnesses(
		EventTag,
		InstigatorID,
		TargetID,
		PayloadJSON,
		ECWEventVisibility::PrivateUnwitnessed,
		EmptyWitnesses,
		bInstigatorUnidentified,
		FactionInstigator);
}

FCWWorldEvent UCWWorldSimulation::EmitEventWithWitnesses(
	FGameplayTag EventTag,
	FName InstigatorID,
	FName TargetID,
	const FString& PayloadJSON,
	ECWEventVisibility Visibility,
	const TArray<FName>& WitnessNPCIDs,
	bool bInstigatorUnidentified,
	FName FactionInstigator)
{
	FCWWorldEvent Event;
	if (AuthoritativeState)
	{
		Event.EventSeqID = AuthoritativeState->NextEventSeqID++;
		Event.Timestamp = FPlatformTime::Seconds();
		Event.EventTag = EventTag; Event.InstigatorID = InstigatorID; Event.TargetID = TargetID; Event.PayloadJSON = PayloadJSON;
		Event.bInstigatorUnidentified = bInstigatorUnidentified;
		Event.FactionInstigator = FactionInstigator;
		Event.Visibility = Visibility;
		for (const FName& WId : WitnessNPCIDs)
		{
			if (!WId.IsNone())
			{
				Event.WitnessNPCIDs.AddUnique(WId);
			}
		}
		if (Event.WitnessNPCIDs.Num() > 0 && Event.Visibility == ECWEventVisibility::PrivateUnwitnessed)
		{
			Event.Visibility = ECWEventVisibility::WitnessedMicro;
		}
		if (AuthoritativeState->EventLog.Num() >= UCWWorldState::MaxEventLogCapacity)
		{
			const int32 OverflowCount = AuthoritativeState->EventLog.Num() - UCWWorldState::MaxEventLogCapacity + 1;
			AuthoritativeState->EventLog.RemoveAt(0, OverflowCount, EAllowShrinking::No);
		}
		AuthoritativeState->EventLog.Add(Event);
		if (AuthoritativeState->EventLog.Num() > 0) { AuthoritativeState->EarliestRetainedSeqID = AuthoritativeState->EventLog[0].EventSeqID; }
	}
	if (OnWorldEventEmitted.IsBound())
	{
		if (EventEmitDepth >= MaxEventEmitDepth)
		{
			UE_LOG(LogCW, Error, TEXT("WorldSimulation::EmitEvent: 超过最大重入深度 %d，中止同步广播 Tag=%s"),
				MaxEventEmitDepth, *EventTag.ToString());
			return Event;
		}
		TGuardValue<int32> DepthGuard(EventEmitDepth, EventEmitDepth + 1);
		OnWorldEventEmitted.Broadcast(Event);
	}
	return Event;
}

void UCWWorldSimulation::ClearBounty(FName EntityID)
{
	if (!AuthoritativeState) { return; }
	const bool bHadBounty = AuthoritativeState->BountyLedger.Remove(EntityID) > 0;
	const bool bClearedMurderFact = (EntityID == FName(TEXT("Player")))
		&& (AuthoritativeState->GlobalFacts.Remove(FName(TEXT("Fact.Crime.MurderWitnessed"))) > 0);
	if (!bHadBounty && !bClearedMurderFact) { return; }
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Pardoned"), false), EntityID, NAME_None, TEXT("{\"Reason\":\"PaidFine\"}"));
	UE_LOG(LogCW, Log, TEXT("通缉悬赏已赦免撤销 [%s] (Pardoned)."), *EntityID.ToString());
}

bool UCWWorldSimulation::ApplyDamage(FName AttackerID, FName TargetID, float DamageAmount, FGameplayTag DamageTypeTag, bool& bOutKilled)
{
	bOutKilled = false;
	if (!AuthoritativeState || TargetID.IsNone() || !FMath::IsFinite(DamageAmount) || DamageAmount <= 0.0f || AuthoritativeState->IsEntityDead(TargetID)) { return false; }

	const float CurrentHP = AuthoritativeState->GetEntityHealth(TargetID, 100.0f);
	const float NewHP = FMath::Max(0.0f, CurrentHP - DamageAmount);
	// 先写入生命数值但不提前标记 DeadEntities，确保 Hit / Assault 监听器仍能按存活态处理受击，随后再广播 Death
	AuthoritativeState->EntityHealth.Add(TargetID, NewHP);

	const FString HitPayload = FString::Printf(TEXT("{\"Damage\":%.1f,\"RemainingHP\":%.1f}"), DamageAmount, NewHP);
	static const FGameplayTag TagCombatHit = FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.Hit"), false);
	static const FGameplayTag TagCrimeAssault = FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Assault"), false);
	static const FGameplayTag TagCombatDeath = FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.Death"), false);
	EmitEvent(TagCombatHit, AttackerID, TargetID, HitPayload);

	// [P2-5] 赏金判定走内容包派系 ProtectedClass（结构化），不再按 ActorID 字符串猜身份
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this))
	{
		if (const FCWContentFactionSpec* TargetFaction = Registry->FindFactionOfEntity(TargetID))
		{
			if (TargetFaction->bProtectedClass)
			{
				AddBounty(AttackerID, TargetFaction->AssaultBounty);
				EmitEvent(TagCrimeAssault, AttackerID, TargetID,
					TEXT("{\"Reason\":\"AssaultOnProtectedClass\"}"));
			}
		}
	}

	if (NewHP <= 0.0f)
	{
		bOutKilled = true;
		CancelPendingWitnessReportsByWitness(TargetID);
		AuthoritativeState->MarkEntityDead(TargetID);
		EmitEvent(TagCombatDeath, AttackerID, TargetID, TEXT("{\"Status\":\"Killed\"}"));
	}
	return true;
}

void UCWWorldSimulation::SyncEntityHealth(FName TargetID, float NewHealth)
{
	if (!AuthoritativeState || TargetID.IsNone() || !FMath::IsFinite(NewHealth)) { return; }
	const float ClampedHP = FMath::Max(0.0f, NewHealth);
	if (ClampedHP > 0.0f) { AuthoritativeState->DeadEntities.Remove(TargetID); }
	AuthoritativeState->SetEntityHealth(TargetID, ClampedHP);
}

bool UCWWorldSimulation::HealEntity(FName TargetID, float HealAmount, float MaxHealth, float& OutNewHealth)
{
	OutNewHealth = 0.0f;
	if (!AuthoritativeState || TargetID.IsNone() || !FMath::IsFinite(HealAmount) || !FMath::IsFinite(MaxHealth) || HealAmount <= 0.0f || AuthoritativeState->IsEntityDead(TargetID)) { return false; }

	const float SafeMaxHealth = FMath::Max(1.0f, MaxHealth);
	OutNewHealth = FMath::Min(SafeMaxHealth, AuthoritativeState->GetEntityHealth(TargetID, SafeMaxHealth) + HealAmount);
	AuthoritativeState->SetEntityHealth(TargetID, OutNewHealth);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.Heal"), false), TargetID, TargetID, FString::Printf(TEXT("{\"HealAmount\":%.1f,\"NewHP\":%.1f}"), HealAmount, OutNewHealth));
	return true;
}

bool UCWWorldSimulation::ExportDeltaSave(FString& OutJsonString) const { return UCWWorldStateSerializer::ExportDeltaSave(AuthoritativeState, OutJsonString); }

bool UCWWorldSimulation::ImportDeltaSave(const FString& InJsonString)
{
	if (!UCWWorldStateSerializer::ImportDeltaSave(AuthoritativeState, InJsonString)) { return false; }
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Save.Restored"), false), FName(TEXT("System")), NAME_None, TEXT("{\"Status\":\"Success\"}"));
	return true;
}
