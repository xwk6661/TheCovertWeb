// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Simulation/Quest/CWQuestWebInternal.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Engine/World.h"
#include "Core/CWLog.h"

bool UCWQuestWebSubsystem::EvaluatePredicate(
	const FCWStructuredPredicate& Pred,
	const UCWWorldState* WS,
	FName OwnerContextID,
	const UCWContentRegistrySubsystem* Registry)
{
	if (!WS)
	{
		return false;
	}

	const UCWContentRegistrySubsystem* EffectiveReg = Registry ? Registry : UCWContentRegistrySubsystem::Get();
	const FName Subject = !Pred.SubjectID.IsNone() ? Pred.SubjectID : OwnerContextID;
	bool bMatched = false;

	switch (Pred.Op)
	{
	case ECWPredicateOp::EntityDead:
		bMatched = !Subject.IsNone() && WS->IsEntityDead(Subject);
		break;

	case ECWPredicateOp::ContainerHasItem:
	{
		const FName ContainerID = Subject.IsNone() ? FName(TEXT("Player_Inventory")) : Subject;
		const int32 MinCount = FMath::Max(1, Pred.Threshold);
		bMatched = !Pred.TagOrKey.IsNone() && (WS->GetItemCount(ContainerID, Pred.TagOrKey) >= MinCount);
		break;
	}

	case ECWPredicateOp::ContainerHasTag:
	{
		const FName ContainerID = Subject.IsNone() ? FName(TEXT("Player_Inventory")) : Subject;
		const int32 MinCount = FMath::Max(1, Pred.Threshold);
		int32 TagCount = 0;
		if (const FCWItemStackContainer* Container = WS->FindContainer(ContainerID))
		{
			for (const FCWItemStack& Stack : Container->Stacks)
			{
				if (Stack.Count > 0 && EffectiveReg && EffectiveReg->ItemHasCausalTag(Stack.ItemID, Pred.TagOrKey.ToString()))
				{
					TagCount += Stack.Count;
				}
			}
		}
		bMatched = (TagCount >= MinCount);
		break;
	}

	case ECWPredicateOp::FactionRelationGE:
		bMatched = Pred.TargetID.IsNone()
			? (WS->GetFactionReputation(Subject) >= Pred.Threshold)
			: (WS->GetFactionRelation(Subject, Pred.TargetID) >= Pred.Threshold);
		break;

	case ECWPredicateOp::FactionRelationLE:
		bMatched = Pred.TargetID.IsNone()
			? (WS->GetFactionReputation(Subject) <= Pred.Threshold)
			: (WS->GetFactionRelation(Subject, Pred.TargetID) <= Pred.Threshold);
		break;

	case ECWPredicateOp::EntityRelationGE:
		bMatched = !Subject.IsNone() && !Pred.TargetID.IsNone() && (WS->GetRelation(Subject, Pred.TargetID) >= Pred.Threshold);
		break;

	case ECWPredicateOp::NPCBeliefMatches:
	{
		// 严格 NPC 范围化：缺少主体身份绝不回退全仓扫描
		if (Subject.IsNone() || Pred.TagOrKey.IsNone())
		{
			bMatched = false;
			break;
		}
		FString BeliefVal;
		if (WS->GetNPCBelief(Subject, Pred.TagOrKey, BeliefVal))
		{
			bMatched = Pred.ExpectedValue.IsEmpty()
				? WS->IsNPCBeliefTrue(Subject, Pred.TagOrKey)
				: BeliefVal.Equals(Pred.ExpectedValue, ESearchCase::IgnoreCase);
		}
		break;
	}

	case ECWPredicateOp::ZoneControlledBy:
	{
		const FName ExpectedFaction = !Pred.TargetID.IsNone() ? Pred.TargetID : Pred.TagOrKey;
		bMatched = !Subject.IsNone() && !ExpectedFaction.IsNone() && (WS->GetZoneControllingFaction(Subject) == ExpectedFaction);
		break;
	}

	case ECWPredicateOp::ZoneFlagEquals:
	{
		const FString Val = WS->GetZoneFlag(Subject, Pred.TagOrKey);
		bMatched = Pred.ExpectedValue.IsEmpty() ? !Val.IsEmpty() : Val.Equals(Pred.ExpectedValue, ESearchCase::IgnoreCase);
		break;
	}

	case ECWPredicateOp::EntityStateEquals:
	{
		const FString Val = WS->GetEntityStateFlag(Subject, Pred.TagOrKey);
		bMatched = Pred.ExpectedValue.IsEmpty()
			? Val.Equals(TEXT("true"), ESearchCase::IgnoreCase)
			: Val.Equals(Pred.ExpectedValue, ESearchCase::IgnoreCase);
		break;
	}

	case ECWPredicateOp::SkillCheckPassed:
	{
		const FName Who = Subject.IsNone() ? FName(TEXT("Player")) : Subject;
		bMatched = !Pred.TagOrKey.IsNone() && WS->HasSkillCheckPassed(Who, Pred.TagOrKey);
		break;
	}

	case ECWPredicateOp::DealCompleted:
	{
		const FName DealKey = CWQuestWebHelper::ParseDealCompletedFactKey(Pred.TagOrKey);
		bMatched = !Pred.TagOrKey.IsNone() && (WS->HasGlobalFact(DealKey) || WS->HasGlobalFact(Pred.TagOrKey) || WS->IsWorldTruthTrue(Pred.TagOrKey));
		break;
	}

	case ECWPredicateOp::GlobalFactPresent:
	default:
		bMatched = !Pred.TagOrKey.IsNone() && (WS->HasGlobalFact(Pred.TagOrKey) || WS->IsWorldTruthTrue(Pred.TagOrKey));
		break;
	}

	return Pred.bNegate ? !bMatched : bMatched;
}

bool UCWQuestWebSubsystem::EvaluatePredicateGroups(
	const TArray<FCWPredicateGroup>& Groups,
	const UCWWorldState* WS,
	FName OwnerContextID,
	const UCWContentRegistrySubsystem* Registry)
{
	if (!WS || Groups.Num() == 0)
	{
		return false;
	}

	for (const FCWPredicateGroup& Group : Groups)
	{
		if (Group.Predicates.Num() == 0)
		{
			continue;
		}
		bool bGroupAllTrue = true;
		for (const FCWStructuredPredicate& Pred : Group.Predicates)
		{
			if (!EvaluatePredicate(Pred, WS, OwnerContextID, Registry))
			{
				bGroupAllTrue = false;
				break;
			}
		}
		if (bGroupAllTrue)
		{
			return true;
		}
	}

	return false;
}


TArray<FCWDynamicInteractionHook> UCWQuestWebSubsystem::CollectActiveHooksForTarget(
	FName TargetNPCOrPropID,
	const UCWWorldState* ExplicitWS,
	const UCWContentRegistrySubsystem* ExplicitReg) const
{
	TArray<FCWDynamicInteractionHook> OutHooks;
	const UCWWorldState* WS = ResolveWorldState(ExplicitWS);
	const UCWContentRegistrySubsystem* Reg = ResolveRegistry(ExplicitReg);
	if (!WS || TargetNPCOrPropID.IsNone())
	{
		return OutHooks;
	}

	// 若目标实体已死亡，所有依赖其存活在场的交互钩子自动撤下
	if (WS->IsEntityDead(TargetNPCOrPropID))
	{
		return OutHooks;
	}

	for (const TPair<FName, FCWQuestRuntimeState>& QPair : WS->GetQuestWebLedger())
	{
		const FCWQuestRuntimeState& QState = QPair.Value;
		if (QState.Lifecycle != ECWQuestLifecycle::Active && QState.Lifecycle != ECWQuestLifecycle::Latent)
		{
			continue;
		}

		for (const FCWQuestObjectiveRecord& Obj : QState.Objectives)
		{
			if (Obj.State != ECWQuestObjectiveState::Active &&
				Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
			{
				continue;
			}

			for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
			{
				if (Hook.TargetNPCOrPropID != TargetNPCOrPropID)
				{
					continue;
				}
				if (Hook.bOneShot && Hook.bConsumed)
				{
					continue;
				}
				if (!Hook.RequiredItemOrFactID.IsNone())
				{
					const bool bHasReq = WS->HasItem(FName(TEXT("Player_Inventory")), Hook.RequiredItemOrFactID, 1)
						|| WS->HasGlobalFact(Hook.RequiredItemOrFactID)
						|| WS->IsWorldTruthTrue(Hook.RequiredItemOrFactID)
						|| WS->IsNPCBeliefTrue(FName(TEXT("Player")), Hook.RequiredItemOrFactID);
					if (!bHasReq)
					{
						continue;
					}
				}
				if (Hook.InvalidationPredicateGroups.Num() > 0 &&
					EvaluatePredicateGroups(Hook.InvalidationPredicateGroups, WS, QPair.Key, Reg))
				{
					continue;
				}

				FCWDynamicInteractionHook Copy = Hook;
				if (Copy.QuestID.IsNone())
				{
					Copy.QuestID = QPair.Key;
				}
				OutHooks.Add(Copy);
			}
		}
	}

	return OutHooks;
}

bool UCWQuestWebSubsystem::ExecuteHookSelection(
	FName HookID,
	FName InstigatorID,
	UCWWorldSimulation* Sim,
	UCWSpecialStatsComponent* InstigatorStats,
	FString& OutReactionText,
	bool& bOutSkillCheckPassed)
{
	OutReactionText.Empty();
	bOutSkillCheckPassed = true;

	UCWWorldSimulation* EffectiveSim = Sim ? Sim : BoundSimulation.Get();
	if (!EffectiveSim || !EffectiveSim->AuthoritativeState || HookID.IsNone())
	{
		return false;
	}

	const UCWWorldState* WS = EffectiveSim->AuthoritativeState;
	const UCWContentRegistrySubsystem* Reg = ResolveRegistry();

	FName FoundQuestID = NAME_None;
	int32 FoundEpoch = 0;
	FCWDynamicInteractionHook MatchedHook;
	bool bFound = false;

	for (const TPair<FName, FCWQuestRuntimeState>& QPair : WS->GetQuestWebLedger())
	{
		if (QPair.Value.Lifecycle != ECWQuestLifecycle::Active && QPair.Value.Lifecycle != ECWQuestLifecycle::Latent)
		{
			continue;
		}
		for (const FCWQuestObjectiveRecord& Obj : QPair.Value.Objectives)
		{
			if (Obj.State != ECWQuestObjectiveState::Active &&
				Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
			{
				continue;
			}
			for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
			{
				if (Hook.HookID == HookID)
				{
					FoundQuestID = QPair.Key;
					FoundEpoch = QPair.Value.QuestEpoch;
					MatchedHook = Hook;
					bFound = true;
					break;
				}
			}
			if (bFound) { break; }
		}
		if (bFound) { break; }
	}

	if (!bFound)
	{
		return false;
	}
	if ((MatchedHook.bOneShot && MatchedHook.bConsumed) || WS->IsEntityDead(MatchedHook.TargetNPCOrPropID))
	{
		return false;
	}
	if (MatchedHook.InvalidationPredicateGroups.Num() > 0 &&
		EvaluatePredicateGroups(MatchedHook.InvalidationPredicateGroups, WS, FoundQuestID, Reg))
	{
		return false;
	}

	const FName Who = InstigatorID.IsNone() ? FName(TEXT("Player")) : InstigatorID;

	// 1. 可选 SPECIAL 技能检定（含证据加成与明确数值反馈）
	if (!MatchedHook.RequiredSkillName.IsNone() && MatchedHook.SkillCheckDC > 0)
	{
		const int32 BaseScore = CWQuestWebHelper::EvaluateSkillScore(InstigatorStats, MatchedHook.RequiredSkillName);
		int32 EvidenceBonus = 0;
		for (const FName& FactID : MatchedHook.BonusFactIDs)
		{
			if (!FactID.IsNone() && WS->HasGlobalFact(FactID))
			{
				EvidenceBonus += FMath::Max(0, MatchedHook.EvidenceBonusPerFact);
			}
		}
		const int32 EffectiveScore = BaseScore + EvidenceBonus;
		const FString SkillStr = MatchedHook.RequiredSkillName.ToString();
		FString SkillCN = SkillStr;
		if (SkillStr.Equals(TEXT("Speech"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("口才"); }
		else if (SkillStr.Equals(TEXT("Barter"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("议价"); }
		else if (SkillStr.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("魅力"); }
		else if (SkillStr.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("力量"); }
		else if (SkillStr.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("智力"); }
		else if (SkillStr.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("感知"); }
		else if (SkillStr.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) { SkillCN = TEXT("敏捷"); }

		bOutSkillCheckPassed = (EffectiveScore >= MatchedHook.SkillCheckDC);
		EffectiveSim->RecordSkillCheckResult(HookID, Who, bOutSkillCheckPassed);
		if (!bOutSkillCheckPassed)
		{
			const int32 ShortBy = MatchedHook.SkillCheckDC - EffectiveScore;
			const FString BonusHint = (MatchedHook.BonusFactIDs.Num() > 0 && EvidenceBonus == 0)
				? TEXT("，搜集更多账货实据可提升说服力")
				: TEXT("");
			OutReactionText = FString::Printf(
				TEXT("【%s检定失败 %d/%d】你的说辞尚未能打动对方，还差 %d 点%s；或许需要更有分量的依据或提升该项能力后再试。"),
				*SkillCN, EffectiveScore, MatchedHook.SkillCheckDC, ShortBy, *BonusHint);
			return true;
		}
		if (EvidenceBonus > 0)
		{
			OutReactionText = FString::Printf(
				TEXT("【%s检定成功 %d/%d（基础 %d + 证据加成 %d）】\n"),
				*SkillCN, EffectiveScore, MatchedHook.SkillCheckDC, BaseScore, EvidenceBonus);
		}
		else
		{
			OutReactionText = FString::Printf(
				TEXT("【%s检定成功 %d/%d】\n"),
				*SkillCN, EffectiveScore, MatchedHook.SkillCheckDC);
		}
	}

	// 2. 先通过乐观锁原子提交 ConsumeHook（避免先发世界事件重入推进任务并自增 QuestEpoch，导致后续 ConsumeHook 因 Epoch 过期被拒）
	FCWQuestMutationBatch Batch;
	Batch.PrimaryQuestID = FoundQuestID;
	Batch.ExpectedQuestEpoch = FoundEpoch;
	FCWQuestMutationAction ConsumeAct;
	ConsumeAct.ActionType = ECWQuestMutationActionType::ConsumeHook;
	ConsumeAct.QuestID = FoundQuestID;
	ConsumeAct.HookID = HookID;
	ConsumeAct.ReasonOrSummary = FString::Printf(TEXT("Hook executed by %s"), *Who.ToString());
	Batch.Actions.Add(ConsumeAct);
	if (MatchedHook.bOneShot && !EffectiveSim->CommitQuestMutationBatch(Batch))
	{
		return false;
	}

	// 3. 通过单写者落地效果谓词
	const FCWStructuredPredicate& Eff = MatchedHook.OnSelectEffectPredicate;
	if (!Eff.TagOrKey.IsNone() || !Eff.SubjectID.IsNone())
	{
		switch (Eff.Op)
		{
		case ECWPredicateOp::GlobalFactPresent:
		{
			FCWSemanticEntry Fact;
			Fact.EntryID = Eff.TagOrKey;
			Fact.PayloadType = ECWPayloadType::WorldFact;
			Fact.DisplayName = FText::FromString(MatchedHook.PlayerOptionLabel.ToString());
			EffectiveSim->AddGlobalFact(Fact);
			break;
		}
		case ECWPredicateOp::DealCompleted:
		{
			FCWSemanticEntry DealFact;
			DealFact.EntryID = CWQuestWebHelper::ParseDealCompletedFactKey(Eff.TagOrKey);
			DealFact.PayloadType = ECWPayloadType::WorldFact;
			DealFact.DisplayName = FText::FromString(MatchedHook.PlayerOptionLabel.ToString());
			EffectiveSim->AddGlobalFact(DealFact);
			break;
		}
		case ECWPredicateOp::EntityStateEquals:
			EffectiveSim->SetEntityStateFlag(
				Eff.SubjectID.IsNone() ? MatchedHook.TargetNPCOrPropID : Eff.SubjectID,
				Eff.TagOrKey,
				Eff.ExpectedValue.IsEmpty() ? TEXT("true") : Eff.ExpectedValue);
			break;
		case ECWPredicateOp::ZoneControlledBy:
			EffectiveSim->SetZoneControl(Eff.SubjectID, !Eff.TargetID.IsNone() ? Eff.TargetID : Eff.TagOrKey);
			break;
		case ECWPredicateOp::ZoneFlagEquals:
			EffectiveSim->SetZoneFlag(Eff.SubjectID, Eff.TagOrKey, Eff.ExpectedValue);
			break;
		case ECWPredicateOp::FactionRelationGE:
			EffectiveSim->ModifyFactionReputation(
				Eff.TargetID.IsNone() ? Eff.SubjectID : Eff.TargetID,
				Eff.Threshold != 0 ? Eff.Threshold : 15);
			break;
		case ECWPredicateOp::NPCBeliefMatches:
			if (!Eff.SubjectID.IsNone())
			{
				EffectiveSim->SetIsolatedNPCBelief(
					Eff.SubjectID,
					Eff.TagOrKey,
					Eff.ExpectedValue.IsEmpty() ? TEXT("true") : Eff.ExpectedValue,
					0.9f,
					ECWBeliefSource::PlayerClaim,
					Who);
			}
			break;
		default:
			if (!Eff.TagOrKey.IsNone())
			{
				FCWSemanticEntry Fact;
				Fact.EntryID = Eff.TagOrKey;
				Fact.PayloadType = ECWPayloadType::WorldFact;
				EffectiveSim->AddGlobalFact(Fact);
			}
			break;
		}
	}

	if (!MatchedHook.bOneShot)
	{
		EffectiveSim->CommitQuestMutationBatch(Batch);
	}

	OutReactionText = MatchedHook.ImmediateNPCReaction.ToString();
	EvaluateAllActiveQuests();
	return true;
}

bool UCWQuestWebSubsystem::TryForceSkipObjective(FName QuestID, FName ObjectiveID, const FString& Reason, UCWWorldSimulation* Sim)
{
	UCWWorldSimulation* EffectiveSim = Sim ? Sim : BoundSimulation.Get();
	if (!EffectiveSim || !EffectiveSim->AuthoritativeState || QuestID.IsNone() || ObjectiveID.IsNone())
	{
		return false;
	}

	const FCWQuestRuntimeState* State = EffectiveSim->AuthoritativeState->FindQuestState(QuestID);
	if (!State)
	{
		return false;
	}

	for (const FCWQuestObjectiveRecord& Obj : State->Objectives)
	{
		if (Obj.ObjectiveID != ObjectiveID)
		{
			continue;
		}
		if (Obj.JumpablePolicy == ECWJumpablePolicy::Forbidden ||
			Obj.State == ECWQuestObjectiveState::Completed ||
			Obj.State == ECWQuestObjectiveState::SkippedResolved ||
			Obj.State == ECWQuestObjectiveState::Invalidated)
		{
			return false;
		}
		FCWQuestMutationBatch Batch;
		Batch.PrimaryQuestID = QuestID;
		Batch.ExpectedQuestEpoch = State->QuestEpoch;
		FCWQuestMutationAction Act;
		Act.ActionType = ECWQuestMutationActionType::SkipObjective;
		Act.QuestID = QuestID;
		Act.ObjectiveID = ObjectiveID;
		Act.ReasonOrSummary = Reason;
		Batch.Actions.Add(Act);
		const bool bOk = EffectiveSim->CommitQuestMutationBatch(Batch);
		if (bOk)
		{
			OnQuestWebUpdated.Broadcast();
		}
		return bOk;
	}

	return false;
}

