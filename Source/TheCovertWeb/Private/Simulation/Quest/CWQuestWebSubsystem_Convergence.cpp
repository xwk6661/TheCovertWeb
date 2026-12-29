// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWQuestWebSubsystem_Convergence.cpp
 * @brief v2 任务收敛、通用不可达公理与锚点化 PlayerKnowledge 实时同步
 *
 * 职责边界：
 * - GetQuestMainObjectiveText：稳定一句主目标投影（供任务栏 Epoch 槽位使用）；
 * - CommitOnConvergeWorldFacts：任务收敛至 Resolved 时经单写者自动沉淀标准世界事实；
 * - IsQuestUniversallyUnreachable：显式失败条件 + 唯一受益人死亡 + 必需因果标签全图灭绝 + 全部收敛路死锁判定；
 * - SyncAnchoredPlayerKnowledge / SyncAllAnchoredPlayerKnowledgeNow：锚点人物身亡/物毁自动划叉（Invalidated），锚点物品入包自动打勾（Resolved）。
 */

#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Core/CWLog.h"

namespace CWQuestConvergenceDetail
{
	static int32 CountItemAcrossAllContainers(const UCWWorldState* WS, FName ItemID)
	{
		if (!WS || ItemID.IsNone())
		{
			return 0;
		}
		int32 Total = 0;
		for (const TPair<FName, FCWItemStackContainer>& Pair : WS->GetContainers())
		{
			for (const FCWItemStack& Stack : Pair.Value.Stacks)
			{
				if (Stack.ItemID == ItemID && Stack.Count > 0)
				{
					Total += Stack.Count;
				}
			}
		}
		return Total;
	}

	static bool IsItemDestroyedOrExtinct(
		FName ItemID,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (!WS || !Reg || ItemID.IsNone())
		{
			return false;
		}
		const FCWContentItemSpec* Spec = Reg->FindItemSpec(ItemID);
		if (!Spec || Spec->OnDestroyTruthKey.IsNone())
		{
			return false;
		}
		if (!WS->IsWorldTruthTrue(Spec->OnDestroyTruthKey))
		{
			return false;
		}
		return CountItemAcrossAllContainers(WS, ItemID) == 0;
	}

	static bool IsCausalTagExtinctInWorld(
		const FString& CausalTag,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (CausalTag.IsEmpty() || !WS || !Reg)
		{
			return false;
		}
		int32 MatchingOntologies = 0;
		for (const TPair<FName, FCWContentItemSpec>& Pair : Reg->GetItemSpecMap())
		{
			if (!Reg->ItemHasCausalTag(Pair.Key, CausalTag))
			{
				continue;
			}
			++MatchingOntologies;
			if (!IsItemDestroyedOrExtinct(Pair.Key, WS, Reg))
			{
				return false;
			}
		}
		return MatchingOntologies > 0;
	}

	static bool IsPredicateProvablyImpossible(
		const FCWStructuredPredicate& Pred,
		const UCWWorldState* WS,
		FName OwnerContextID,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (!WS)
		{
			return false;
		}
		// 若该单条谓词当下已经为真，则不可能处于死锁
		if (UCWQuestWebSubsystem::EvaluatePredicate(Pred, WS, OwnerContextID, Reg))
		{
			return false;
		}
		const FName Subject = !Pred.SubjectID.IsNone() ? Pred.SubjectID : OwnerContextID;
		switch (Pred.Op)
		{
		case ECWPredicateOp::EntityDead:
			// bNegate == true 表示要求存活；若已死亡则永不可达
			return Pred.bNegate && !Subject.IsNone() && WS->IsEntityDead(Subject);

		case ECWPredicateOp::EntityStateEquals:
			// 要求存活 NPC 达到某个未达成的实体状态（且该 NPC 已死）
			return !Pred.bNegate && !Subject.IsNone() && WS->IsEntityDead(Subject)
				&& Reg && Reg->FindNPCSpec(Subject) != nullptr;

		case ECWPredicateOp::DealCompleted:
			return !Pred.bNegate && !Subject.IsNone() && WS->IsEntityDead(Subject)
				&& Reg && Reg->FindNPCSpec(Subject) != nullptr;

		case ECWPredicateOp::ContainerHasItem:
			return !Pred.bNegate && IsItemDestroyedOrExtinct(Pred.TagOrKey, WS, Reg);

		case ECWPredicateOp::ContainerHasTag:
			return !Pred.bNegate && IsCausalTagExtinctInWorld(Pred.TagOrKey.ToString(), WS, Reg);

		default:
			return false;
		}
	}
}

FString UCWQuestWebSubsystem::GetQuestMainObjectiveText(FName QuestID) const
{
	if (const FCWContentQuestFrameSpec* Spec = QuestFramesByID.Find(QuestID))
	{
		if (!Spec->MainObjectiveText.IsEmpty())
		{
			return Spec->MainObjectiveText;
		}
		return Spec->Summary;
	}
	return FString();
}

void UCWQuestWebSubsystem::CommitOnConvergeWorldFacts(const FCWContentQuestFrameSpec& Frame)
{
	if (!BoundSimulation.IsValid() || Frame.OnConvergeWorldFacts.Num() == 0)
	{
		return;
	}
	for (const FCWSemanticEntry& Fact : Frame.OnConvergeWorldFacts)
	{
		if (Fact.EntryID.IsNone())
		{
			continue;
		}
		FCWSemanticEntry Entry = Fact;
		Entry.PayloadType = ECWPayloadType::WorldFact;
		BoundSimulation->AddGlobalFact(Entry);
	}
}

bool UCWQuestWebSubsystem::IsQuestUniversallyUnreachable(
	FName QuestID,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Registry,
	FString& OutReason) const
{
	OutReason.Empty();
	if (!WS || QuestID.IsNone())
	{
		return false;
	}
	const FCWContentQuestFrameSpec* Frame = QuestFramesByID.Find(QuestID);
	if (!Frame)
	{
		return false;
	}
	const UCWContentRegistrySubsystem* Reg = ResolveRegistry(Registry);

	// 1. 显式失败条件组
	if (Frame->FailConditionGroups.Num() > 0 &&
		EvaluatePredicateGroups(Frame->FailConditionGroups, WS, QuestID, Reg))
	{
		OutReason = TEXT("Explicit FailConditionGroups matched");
		return true;
	}

	// 2. 唯一/必需受益人全部身亡
	if (Frame->RequiredBeneficiaryNPCs.Num() > 0)
	{
		bool bAnyBeneficiaryAlive = false;
		for (const FName& BenNPC : Frame->RequiredBeneficiaryNPCs)
		{
			if (!BenNPC.IsNone() && !WS->IsEntityDead(BenNPC))
			{
				bAnyBeneficiaryAlive = true;
				break;
			}
		}
		if (!bAnyBeneficiaryAlive)
		{
			OutReason = TEXT("All RequiredBeneficiaryNPCs are dead");
			return true;
		}
	}

	// 3. 必需因果标签全图灭绝（如 KeyItemTags 中声明了因果标签 FeverCure，且全图具备该标签的所有物品本体已全数销毁归零）
	if (Reg)
	{
		for (const FName& KeyTag : Frame->KeyItemTags)
		{
			const FString TagStr = KeyTag.ToString();
			if (!TagStr.StartsWith(TEXT("Item_")) &&
				CWQuestConvergenceDetail::IsCausalTagExtinctInWorld(TagStr, WS, Reg))
			{
				OutReason = FString::Printf(TEXT("Required causal tag '%s' extinct across world"), *TagStr);
				return true;
			}
		}
	}

	// 4. 所有终局收敛路径均被证明不可达（每个 OR 分支里至少存在一条已死锁的 AND 谓词）
	if (Frame->ResolutionPredicateGroups.Num() > 0)
	{
		bool bAllGroupsDeadEnded = true;
		for (const FCWPredicateGroup& Group : Frame->ResolutionPredicateGroups)
		{
			if (Group.Predicates.Num() == 0)
			{
				bAllGroupsDeadEnded = false;
				break;
			}
			bool bThisGroupImpossible = false;
			for (const FCWStructuredPredicate& Pred : Group.Predicates)
			{
				if (CWQuestConvergenceDetail::IsPredicateProvablyImpossible(Pred, WS, QuestID, Reg))
				{
					bThisGroupImpossible = true;
					break;
				}
			}
			if (!bThisGroupImpossible)
			{
				bAllGroupsDeadEnded = false;
				break;
			}
		}
		if (bAllGroupsDeadEnded)
		{
			OutReason = TEXT("All ResolutionPredicateGroups provably unreachable");
			return true;
		}
	}

	return false;
}

void UCWQuestWebSubsystem::SyncAnchoredPlayerKnowledge(const FCWWorldEvent& EmittedEvent)
{
	if (!BoundSimulation.IsValid() || !BoundSimulation->AuthoritativeState)
	{
		return;
	}
	const UCWWorldState* WS = BoundSimulation->AuthoritativeState;
	const FString TagStr = EmittedEvent.EventTag.ToString();
	const bool bDeathEvent = TagStr.StartsWith(TEXT("Act.Combat.Death")) || TagStr.StartsWith(TEXT("Act.Combat.Eliminated"));
	const bool bDestroyEvent = TagStr.StartsWith(TEXT("Act.Item.Destroyed"));
	const bool bTransferEvent = TagStr.StartsWith(TEXT("Act.Item.Transferred"));
	if (!bDeathEvent && !bDestroyEvent && !bTransferEvent)
	{
		return;
	}

	const TMap<FName, FCWPlayerKnowledgeEntry>& Entries = WS->GetPlayerKnowledge().Entries;
	if (Entries.Num() == 0)
	{
		return;
	}

	TArray<FName> KeysToInvalidate;
	TArray<FName> KeysToResolve;

	for (const TPair<FName, FCWPlayerKnowledgeEntry>& Pair : Entries)
	{
		const FCWPlayerKnowledgeEntry& Entry = Pair.Value;
		if (Entry.State != ECWPlayerKnowledgeState::Active || Entry.AnchorEntityIDs.Num() == 0)
		{
			continue;
		}
		if ((bDeathEvent || bDestroyEvent) && !EmittedEvent.TargetID.IsNone())
		{
			if (Entry.AnchorEntityIDs.Contains(EmittedEvent.TargetID))
			{
				KeysToInvalidate.Add(Pair.Key);
				continue;
			}
		}
		if (bTransferEvent)
		{
			const bool bToPlayer = EmittedEvent.TargetID == FName(TEXT("Player_Inventory"))
				|| EmittedEvent.PayloadJSON.Contains(TEXT("Player_Inventory"));
			// Do NOT auto-resolve HeardFromNPC / LeadCommit.* leads solely because an item entered the bag
			// (avoids premature checkmarks & duplicate Act.PlayerKnowledge.Updated when an NPC hands over a delivery item).
			const FString FactKeyStr = Pair.Key.ToString();
			const bool bIsDeliveryOrRumorLead = Entry.SourceType == ECWBeliefSource::HeardFromNPC
				|| FactKeyStr.StartsWith(TEXT("LeadCommit."));
			if (bToPlayer && !bIsDeliveryOrRumorLead)
			{
				for (const FName& AnchorID : Entry.AnchorEntityIDs)
				{
					if (AnchorID.ToString().StartsWith(TEXT("Item_")) &&
						WS->HasItem(FName(TEXT("Player_Inventory")), AnchorID, 1))
					{
						KeysToResolve.Add(Pair.Key);
						break;
					}
				}
			}
		}
	}

	bool bChanged = false;
	for (const FName& FactKey : KeysToInvalidate)
	{
		if (BoundSimulation->SetPlayerKnowledgeState(FactKey, ECWPlayerKnowledgeState::Invalidated))
		{
			bChanged = true;
		}
	}
	for (const FName& FactKey : KeysToResolve)
	{
		if (BoundSimulation->SetPlayerKnowledgeState(FactKey, ECWPlayerKnowledgeState::Resolved))
		{
			bChanged = true;
		}
	}
	if (bChanged)
	{
		OnQuestWebUpdated.Broadcast();
	}
}

void UCWQuestWebSubsystem::SyncAllAnchoredPlayerKnowledgeNow()
{
	if (!BoundSimulation.IsValid() || !BoundSimulation->AuthoritativeState)
	{
		return;
	}
	const UCWWorldState* WS = BoundSimulation->AuthoritativeState;
	const UCWContentRegistrySubsystem* Reg = ResolveRegistry();
	const TMap<FName, FCWPlayerKnowledgeEntry>& Entries = WS->GetPlayerKnowledge().Entries;
	if (Entries.Num() == 0)
	{
		return;
	}

	TArray<FName> KeysToInvalidate;
	TArray<FName> KeysToResolve;
	for (const TPair<FName, FCWPlayerKnowledgeEntry>& Pair : Entries)
	{
		const FCWPlayerKnowledgeEntry& Entry = Pair.Value;
		if (Entry.State != ECWPlayerKnowledgeState::Active || Entry.AnchorEntityIDs.Num() == 0)
		{
			continue;
		}
		bool bInvalidated = false;
		for (const FName& AnchorID : Entry.AnchorEntityIDs)
		{
			if (WS->IsEntityDead(AnchorID) || CWQuestConvergenceDetail::IsItemDestroyedOrExtinct(AnchorID, WS, Reg))
			{
				KeysToInvalidate.Add(Pair.Key);
				bInvalidated = true;
				break;
			}
		}
		if (bInvalidated)
		{
			continue;
		}
		const FString FactKeyStr = Pair.Key.ToString();
		const bool bIsDeliveryOrRumorLead = Entry.SourceType == ECWBeliefSource::HeardFromNPC
			|| FactKeyStr.StartsWith(TEXT("LeadCommit."));
		if (!bIsDeliveryOrRumorLead)
		{
			for (const FName& AnchorID : Entry.AnchorEntityIDs)
			{
				if (AnchorID.ToString().StartsWith(TEXT("Item_")) &&
					WS->HasItem(FName(TEXT("Player_Inventory")), AnchorID, 1))
				{
					KeysToResolve.Add(Pair.Key);
					break;
				}
			}
		}
	}

	bool bChanged = false;
	for (const FName& FactKey : KeysToInvalidate)
	{
		if (BoundSimulation->SetPlayerKnowledgeState(FactKey, ECWPlayerKnowledgeState::Invalidated))
		{
			bChanged = true;
		}
	}
	for (const FName& FactKey : KeysToResolve)
	{
		if (BoundSimulation->SetPlayerKnowledgeState(FactKey, ECWPlayerKnowledgeState::Resolved))
		{
			bChanged = true;
		}
	}
	if (bChanged)
	{
		OnQuestWebUpdated.Broadcast();
	}
}

TArray<FCWQuestRuntimeState> UCWQuestWebSubsystem::GetVisibleQuestsSnapshot(const UCWWorldState* ExplicitWS) const
{
	TArray<FCWQuestRuntimeState> Visible;
	for (const FCWQuestRuntimeState& Q : GetAllQuestsSnapshot(ExplicitWS))
	{
		if (Q.Lifecycle != ECWQuestLifecycle::Latent)
		{
			Visible.Add(Q);
		}
	}
	return Visible;
}

FString UCWQuestWebSubsystem::GetQuestCurrentObjectiveText(const FCWQuestRuntimeState& Quest) const
{
	for (const FCWQuestObjectiveRecord& Obj : Quest.Objectives)
	{
		if ((Obj.State == ECWQuestObjectiveState::Active ||
			Obj.State == ECWQuestObjectiveState::ActivePendingNarrativeCatchup) &&
			!Obj.LogSummary.IsEmpty())
		{
			return Obj.LogSummary.ToString();
		}
	}
	if (Quest.Lifecycle == ECWQuestLifecycle::Resolved)
	{
		return TEXT("此事已告一段落");
	}
	return GetQuestMainObjectiveText(Quest.QuestID);
}
