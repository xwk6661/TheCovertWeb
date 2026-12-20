// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Engine/World.h"
#include "Core/CWLog.h"

TWeakObjectPtr<UCWQuestWebSubsystem> UCWQuestWebSubsystem::ActiveQuestWebWeak = nullptr;

namespace CWQuestWebHelper
{
	static int32 EvaluateSkillScore(const UCWSpecialStatsComponent* Stats, FName SkillName)
	{
		if (!Stats || SkillName.IsNone())
		{
			return 0;
		}
		const FString S = SkillName.ToString();
		if (S.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) return Stats->Strength * 10;
		if (S.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) return Stats->Perception * 10;
		if (S.Equals(TEXT("Endurance"), ESearchCase::IgnoreCase)) return Stats->Endurance * 10;
		if (S.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) return Stats->Charisma * 10;
		if (S.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) return Stats->Intelligence * 10;
		if (S.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) return Stats->Agility * 10;
		if (S.Equals(TEXT("Luck"), ESearchCase::IgnoreCase)) return Stats->Luck * 10;
		return Stats->GetDerivedSkill(SkillName);
	}

	static FName ParseDealCompletedFactKey(FName HookOrDealID)
	{
		return FName(*FString::Printf(TEXT("Fact.DealCompleted.%s"), *HookOrDealID.ToString()));
	}
}

void UCWQuestWebSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ActiveQuestWebWeak = this;
}

void UCWQuestWebSubsystem::Deinitialize()
{
	if (ActiveQuestWebWeak.Get() == this)
	{
		ActiveQuestWebWeak = nullptr;
	}
	EntityToQuestIndex.Empty();
	QuestFramesByID.Empty();
	PendingEscalations.Empty();
	Super::Deinitialize();
}

UCWQuestWebSubsystem* UCWQuestWebSubsystem::Get(const UObject* WorldContext)
{
	if (WorldContext)
	{
		if (UWorld* World = WorldContext->GetWorld())
		{
			if (UCWQuestWebSubsystem* Sub = World->GetSubsystem<UCWQuestWebSubsystem>())
			{
				return Sub;
			}
		}
	}
	return ActiveQuestWebWeak.Get();
}

ECWQuestLifecycle UCWQuestWebSubsystem::ParseLifecycle(FName LifecycleName)
{
	const FString S = LifecycleName.ToString();
	if (S.Equals(TEXT("Active"), ESearchCase::IgnoreCase)) return ECWQuestLifecycle::Active;
	if (S.Equals(TEXT("Resolved"), ESearchCase::IgnoreCase)) return ECWQuestLifecycle::Resolved;
	if (S.Equals(TEXT("Failed"), ESearchCase::IgnoreCase)) return ECWQuestLifecycle::Failed;
	return ECWQuestLifecycle::Latent;
}

ECWJumpablePolicy UCWQuestWebSubsystem::ParseJumpablePolicy(FName PolicyName)
{
	const FString S = PolicyName.ToString();
	if (S.Equals(TEXT("Forbidden"), ESearchCase::IgnoreCase)) return ECWJumpablePolicy::Forbidden;
	if (S.Equals(TEXT("Partial"), ESearchCase::IgnoreCase)) return ECWJumpablePolicy::Partial;
	return ECWJumpablePolicy::Full;
}

bool UCWQuestWebSubsystem::IsHighSalienceBoundaryEvent(const FCWWorldEvent& Event)
{
	const FString Tag = Event.EventTag.ToString();
	return Tag.StartsWith(TEXT("Act.Combat.Eliminated"))
		|| Tag.StartsWith(TEXT("Act.Crime."))
		|| Tag.StartsWith(TEXT("Act.Item.Destroyed"))
		|| Tag.StartsWith(TEXT("Act.Faction."))
		|| Tag.StartsWith(TEXT("Act.Zone."));
}

void UCWQuestWebSubsystem::AddIndexEntry(FName Key, FName QuestID)
{
	if (Key.IsNone() || QuestID.IsNone())
	{
		return;
	}
	EntityToQuestIndex.FindOrAdd(Key).Add(QuestID);
}

void UCWQuestWebSubsystem::IndexQuestFrame(const FCWContentQuestFrameSpec& Frame)
{
	if (Frame.QuestID.IsNone())
	{
		return;
	}
	for (const FName& NPC : Frame.InvolvedNPCs) { AddIndexEntry(NPC, Frame.QuestID); }
	for (const FName& Fac : Frame.InvolvedFactions) { AddIndexEntry(Fac, Frame.QuestID); }
	for (const FName& Item : Frame.KeyItemTags) { AddIndexEntry(Item, Frame.QuestID); }
	for (const FName& Zone : Frame.KeyZones) { AddIndexEntry(Zone, Frame.QuestID); }
	for (const FName& Fact : Frame.WatchedFacts) { AddIndexEntry(Fact, Frame.QuestID); }

	auto IndexGroups = [this, &Frame](const TArray<FCWPredicateGroup>& Groups)
	{
		for (const FCWPredicateGroup& G : Groups)
		{
			for (const FCWStructuredPredicate& P : G.Predicates)
			{
				AddIndexEntry(P.SubjectID, Frame.QuestID);
				AddIndexEntry(P.TargetID, Frame.QuestID);
				AddIndexEntry(P.TagOrKey, Frame.QuestID);
			}
		}
	};
	IndexGroups(Frame.ResolutionPredicateGroups);
	for (const FCWContentQuestObjectiveSpec& Obj : Frame.Objectives)
	{
		IndexGroups(Obj.CompletionPredicateGroups);
		IndexGroups(Obj.InvalidationPredicateGroups);
		for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
		{
			AddIndexEntry(Hook.TargetNPCOrPropID, Frame.QuestID);
			AddIndexEntry(Hook.RequiredItemOrFactID, Frame.QuestID);
			IndexGroups(Hook.InvalidationPredicateGroups);
		}
	}
}

void UCWQuestWebSubsystem::IndexQuestRuntime(const FCWQuestRuntimeState& State)
{
	if (State.QuestID.IsNone())
	{
		return;
	}
	auto IndexGroups = [this, &State](const TArray<FCWPredicateGroup>& Groups)
	{
		for (const FCWPredicateGroup& G : Groups)
		{
			for (const FCWStructuredPredicate& P : G.Predicates)
			{
				AddIndexEntry(P.SubjectID, State.QuestID);
				AddIndexEntry(P.TargetID, State.QuestID);
				AddIndexEntry(P.TagOrKey, State.QuestID);
			}
		}
	};
	for (const FCWQuestObjectiveRecord& Obj : State.Objectives)
	{
		IndexGroups(Obj.CompletionPredicateGroups);
		IndexGroups(Obj.InvalidationPredicateGroups);
		for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
		{
			AddIndexEntry(Hook.TargetNPCOrPropID, State.QuestID);
			AddIndexEntry(Hook.RequiredItemOrFactID, State.QuestID);
			IndexGroups(Hook.InvalidationPredicateGroups);
		}
	}
}

const UCWWorldState* UCWQuestWebSubsystem::ResolveWorldState(const UCWWorldState* ExplicitWS) const
{
	if (ExplicitWS)
	{
		return ExplicitWS;
	}
	return BoundSimulation.IsValid() ? BoundSimulation->AuthoritativeState : nullptr;
}

const UCWContentRegistrySubsystem* UCWQuestWebSubsystem::ResolveRegistry(const UCWContentRegistrySubsystem* ExplicitReg) const
{
	if (ExplicitReg)
	{
		return ExplicitReg;
	}
	if (BoundRegistry.IsValid())
	{
		return BoundRegistry.Get();
	}
	return UCWContentRegistrySubsystem::Get(this);
}

void UCWQuestWebSubsystem::BindToWorldSimulation(UCWWorldSimulation* Sim)
{
	if (BoundSimulation.IsValid() && BoundSimulation.Get() != Sim)
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWQuestWebSubsystem::HandleWorldEvent);
	}
	BoundSimulation = Sim;
	if (Sim)
	{
		Sim->OnWorldEventEmitted.AddUniqueDynamic(this, &UCWQuestWebSubsystem::HandleWorldEvent);
	}
}

void UCWQuestWebSubsystem::InitializeFromContentRegistry(const UCWContentRegistrySubsystem* Registry, UCWWorldSimulation* Sim)
{
	ActiveQuestWebWeak = this;
	BoundRegistry = Registry;
	BindToWorldSimulation(Sim);

	EntityToQuestIndex.Empty();
	QuestFramesByID.Empty();
	PendingEscalations.Empty();

	if (!Registry || !Sim)
	{
		return;
	}

	for (const FCWContentQuestFrameSpec& Frame : Registry->GetQuestFrames())
	{
		if (Frame.QuestID.IsNone())
		{
			continue;
		}
		QuestFramesByID.Add(Frame.QuestID, Frame);
		IndexQuestFrame(Frame);

		FCWQuestRuntimeState State;
		State.QuestID = Frame.QuestID;
		State.Lifecycle = ParseLifecycle(Frame.InitialLifecycle);
		State.QuestEpoch = 1;

		for (const FCWContentQuestObjectiveSpec& ObjSpec : Frame.Objectives)
		{
			if (ObjSpec.ObjectiveID.IsNone())
			{
				continue;
			}
			FCWQuestObjectiveRecord Obj;
			Obj.ObjectiveID = ObjSpec.ObjectiveID;
			Obj.LogSummary = FText::FromString(ObjSpec.LogSummary);
			Obj.bIsDynamic = false;
			Obj.JumpablePolicy = ParseJumpablePolicy(ObjSpec.JumpablePolicy);
			Obj.State = (State.Lifecycle == ECWQuestLifecycle::Active)
				? ECWQuestObjectiveState::Active
				: ECWQuestObjectiveState::Inactive;
			Obj.CompletionPredicateGroups = ObjSpec.CompletionPredicateGroups;
			Obj.InvalidationPredicateGroups = ObjSpec.InvalidationPredicateGroups;
			Obj.InteractionHooks = ObjSpec.InteractionHooks;
			for (FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
			{
				if (Hook.QuestID.IsNone())
				{
					Hook.QuestID = Frame.QuestID;
				}
			}
			Obj.OnSkippedDefaultFacts = ObjSpec.OnSkippedDefaultFacts;
			State.Objectives.Add(Obj);
		}

		Sim->UpsertQuestRuntimeState(State);
	}

	UE_LOG(LogCW, Display, TEXT("[QuestWeb] 已从内容包装载 %d 条任务框架，反向索引键=%d。"),
		QuestFramesByID.Num(), EntityToQuestIndex.Num());
	OnQuestWebUpdated.Broadcast();
}

void UCWQuestWebSubsystem::RebuildIndexFromWorldState(const UCWWorldState* WS, const UCWContentRegistrySubsystem* Registry, UCWWorldSimulation* Sim)
{
	ActiveQuestWebWeak = this;
	if (Registry)
	{
		BoundRegistry = Registry;
	}
	if (Sim)
	{
		BindToWorldSimulation(Sim);
	}

	EntityToQuestIndex.Empty();
	QuestFramesByID.Empty();
	PendingEscalations.Empty();
	DeferredReentrancyEvents.Empty();
	bIsDrainingDeferredEvents = false;

	const UCWContentRegistrySubsystem* EffectiveReg = ResolveRegistry(Registry);
	if (EffectiveReg)
	{
		for (const FCWContentQuestFrameSpec& Frame : EffectiveReg->GetQuestFrames())
		{
			if (!Frame.QuestID.IsNone())
			{
				QuestFramesByID.Add(Frame.QuestID, Frame);
				IndexQuestFrame(Frame);
			}
		}
	}

	if (WS)
	{
		for (const TPair<FName, FCWQuestRuntimeState>& Pair : WS->GetQuestWebLedger())
		{
			IndexQuestRuntime(Pair.Value);
		}
	}

	OnQuestWebUpdated.Broadcast();
}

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

void UCWQuestWebSubsystem::HandleWorldEvent(const FCWWorldEvent& EmittedEvent)
{
	if (!BoundSimulation.IsValid() || !BoundSimulation->AuthoritativeState)
	{
		return;
	}
	if (bIsEvaluatingImpact)
	{
		static constexpr int32 MaxDeferredEvents = 64;
		if (DeferredReentrancyEvents.Num() < MaxDeferredEvents)
		{
			DeferredReentrancyEvents.Add(EmittedEvent);
		}
		return;
	}

	TSet<FName> ImpactedQuests;
	auto CollectFromKey = [this, &ImpactedQuests](FName Key)
	{
		if (Key.IsNone()) { return; }
		if (const TSet<FName>* SetPtr = EntityToQuestIndex.Find(Key))
		{
			ImpactedQuests.Append(*SetPtr);
		}
	};

	CollectFromKey(EmittedEvent.InstigatorID);
	CollectFromKey(EmittedEvent.TargetID);
	CollectFromKey(EmittedEvent.EventTag.GetTagName());

	// 扫描 PayloadJSON 内包含的已知实体或事实键（如 ItemID / ZoneID / FactID）
	if (!EmittedEvent.PayloadJSON.IsEmpty() && EmittedEvent.PayloadJSON.Len() > 2)
	{
		for (const TPair<FName, TSet<FName>>& Pair : EntityToQuestIndex)
		{
			if (EmittedEvent.PayloadJSON.Contains(Pair.Key.ToString()))
			{
				ImpactedQuests.Append(Pair.Value);
			}
		}
	}

	// 若尚未通过精确键命中，但属于高显著越界事件，也扫描当前 Active 任务的关键 NPC/Zone/Resolution 是否被直接击中
	if (ImpactedQuests.Num() == 0 && IsHighSalienceBoundaryEvent(EmittedEvent))
	{
		for (const TPair<FName, FCWQuestRuntimeState>& QPair : BoundSimulation->AuthoritativeState->GetQuestWebLedger())
		{
			if (QPair.Value.Lifecycle == ECWQuestLifecycle::Active)
			{
				ImpactedQuests.Add(QPair.Key);
			}
		}
	}

	if (ImpactedQuests.Num() == 0)
	{
		return;
	}

	EvaluateImpactedQuests(ImpactedQuests, 0, &EmittedEvent);

	// 仅最外层排空重入事件（最多 MaxDrainPasses 轮），防止嵌套递归重置 DrainPasses。
	if (!bIsDrainingDeferredEvents)
	{
		bIsDrainingDeferredEvents = true;
		int32 DrainPasses = 0;
		static constexpr int32 MaxDrainPasses = 3;
		while (!bIsEvaluatingImpact && DeferredReentrancyEvents.Num() > 0 && DrainPasses < MaxDrainPasses)
		{
			++DrainPasses;
			TArray<FCWWorldEvent> Batch = MoveTemp(DeferredReentrancyEvents);
			DeferredReentrancyEvents.Reset();
			for (const FCWWorldEvent& Deferred : Batch)
			{
				HandleWorldEvent(Deferred);
			}
		}
		bIsDrainingDeferredEvents = false;
	}
}

void UCWQuestWebSubsystem::EvaluateAllActiveQuests()
{
	const UCWWorldState* WS = ResolveWorldState();
	if (!WS)
	{
		return;
	}

	TSet<FName> QuestIDs;
	for (const TPair<FName, FCWQuestRuntimeState>& Pair : WS->GetQuestWebLedger())
	{
		if (Pair.Value.Lifecycle == ECWQuestLifecycle::Active || Pair.Value.Lifecycle == ECWQuestLifecycle::Latent)
		{
			QuestIDs.Add(Pair.Key);
		}
	}
	EvaluateImpactedQuests(QuestIDs, 0, nullptr);
}

void UCWQuestWebSubsystem::EvaluateImpactedQuests(
	const TSet<FName>& QuestIDs,
	int32 CascadeDepth,
	const FCWWorldEvent* TriggeringEvent)
{
	if (!BoundSimulation.IsValid() || !BoundSimulation->AuthoritativeState || QuestIDs.Num() == 0)
	{
		return;
	}
	if (bIsEvaluatingImpact)
	{
		return;
	}

	bIsEvaluatingImpact = true;
	const UCWWorldState* WS = BoundSimulation->AuthoritativeState;
	const UCWContentRegistrySubsystem* Reg = ResolveRegistry();

	bool bAnyMutation = false;
	TArray<FName> MultiQuestImpacted;
	for (const FName& QID : QuestIDs)
	{
		const FCWQuestRuntimeState* RuntimePtr = WS->FindQuestState(QID);
		if (!RuntimePtr || RuntimePtr->Lifecycle == ECWQuestLifecycle::Resolved || RuntimePtr->Lifecycle == ECWQuestLifecycle::Failed)
		{
			continue;
		}
		MultiQuestImpacted.Add(QID);

		FCWQuestMutationBatch Batch;
		Batch.PrimaryQuestID = QID;
		Batch.ExpectedQuestEpoch = RuntimePtr->QuestEpoch;

		bool bHasInvalidatedObjective = false;
		bool bAnyObjectiveCompletedThisPass = false;
		int32 HighestCompletedIdx = INDEX_NONE;

		// 1. 先检查各个活跃目标的破坏条件与达成条件
		for (int32 Idx = 0; Idx < RuntimePtr->Objectives.Num(); ++Idx)
		{
			const FCWQuestObjectiveRecord& Obj = RuntimePtr->Objectives[Idx];
			if (Obj.State != ECWQuestObjectiveState::Active &&
				Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
			{
				continue;
			}

			if (Obj.InvalidationPredicateGroups.Num() > 0 &&
				EvaluatePredicateGroups(Obj.InvalidationPredicateGroups, WS, QID, Reg))
			{
				FCWQuestMutationAction Act;
				Act.ActionType = ECWQuestMutationActionType::InvalidateObjective;
				Act.QuestID = QID;
				Act.ObjectiveID = Obj.ObjectiveID;
				Act.ReasonOrSummary = TEXT("Deterministic InvalidationPredicateGroups matched");
				Batch.Actions.Add(Act);
				bHasInvalidatedObjective = true;
				continue;
			}

			if (Obj.CompletionPredicateGroups.Num() > 0 &&
				EvaluatePredicateGroups(Obj.CompletionPredicateGroups, WS, QID, Reg))
			{
				FCWQuestMutationAction Act;
				Act.ActionType = ECWQuestMutationActionType::SatisfyObjective;
				Act.QuestID = QID;
				Act.ObjectiveID = Obj.ObjectiveID;
				Act.ReasonOrSummary = TEXT("Deterministic CompletionPredicateGroups matched (0ms)");
				Batch.Actions.Add(Act);
				bAnyObjectiveCompletedThisPass = true;
				HighestCompletedIdx = FMath::Max(HighestCompletedIdx, Idx);
			}
		}

		// 2. 抢占式跳步收束（受 JumpablePolicy 约束：Full 整段跳过 + 补全默认事实；Partial 标记；Forbidden 绝不跳过）
		if (bAnyObjectiveCompletedThisPass && HighestCompletedIdx > 0)
		{
			for (int32 PrevIdx = 0; PrevIdx < HighestCompletedIdx; ++PrevIdx)
			{
				const FCWQuestObjectiveRecord& PrevObj = RuntimePtr->Objectives[PrevIdx];
				if (PrevObj.State != ECWQuestObjectiveState::Active)
				{
					continue;
				}
				const bool bAlreadyHandled = Batch.Actions.ContainsByPredicate([&](const FCWQuestMutationAction& A)
				{
					return A.ObjectiveID == PrevObj.ObjectiveID;
				});
				if (bAlreadyHandled)
				{
					continue;
				}
				if (PrevObj.JumpablePolicy == ECWJumpablePolicy::Full)
				{
					FCWQuestMutationAction SkipAct;
					SkipAct.ActionType = ECWQuestMutationActionType::SkipObjective;
					SkipAct.QuestID = QID;
					SkipAct.ObjectiveID = PrevObj.ObjectiveID;
					SkipAct.ReasonOrSummary = TEXT("Preemptive downstream jump (Policy=Full)");
					Batch.Actions.Add(SkipAct);
				}
			}
		}

		// 3. 若未发现未完成的 Forbidden 硬阻断节点，评估任务终局条件（析取范式 PredicateGroups）
		if (const FCWContentQuestFrameSpec* Frame = QuestFramesByID.Find(QID))
		{
			bool bBlockedByForbidden = false;
			for (const FCWQuestObjectiveRecord& Obj : RuntimePtr->Objectives)
			{
				if (Obj.JumpablePolicy == ECWJumpablePolicy::Forbidden &&
					Obj.State != ECWQuestObjectiveState::Completed &&
					Obj.State != ECWQuestObjectiveState::SkippedResolved)
				{
					const bool bCompletedNow = Batch.Actions.ContainsByPredicate([&](const FCWQuestMutationAction& A)
					{
						return A.ObjectiveID == Obj.ObjectiveID && A.ActionType == ECWQuestMutationActionType::SatisfyObjective;
					});
					if (!bCompletedNow)
					{
						bBlockedByForbidden = true;
						break;
					}
				}
			}

			if (!bBlockedByForbidden &&
				Frame->ResolutionPredicateGroups.Num() > 0 &&
				EvaluatePredicateGroups(Frame->ResolutionPredicateGroups, WS, QID, Reg))
			{
				FCWQuestMutationAction ResAct;
				ResAct.ActionType = ECWQuestMutationActionType::ResolveQuest;
				ResAct.QuestID = QID;
				ResAct.ResolutionOutcomeTag = FName(TEXT("Outcome.ResolvedByPredicate"));
				ResAct.ReasonOrSummary = TEXT("ResolutionPredicateGroups matched deterministically");
				Batch.Actions.Add(ResAct);
			}
		}

		if (Batch.Actions.Num() > 0)
		{
			if (BoundSimulation->CommitQuestMutationBatch(Batch))
			{
				bAnyMutation = true;
			}
		}

		// 4. 检测条件破坏或越界冲击，若允许级联则入队供 WP-05 管线 A 仲裁
		if (CascadeDepth <= MaxCascadeDepth && TriggeringEvent)
		{
			if (bHasInvalidatedObjective || (Batch.Actions.Num() == 0 && IsHighSalienceBoundaryEvent(*TriggeringEvent)))
			{
				FCWQuestArbiterEscalation Esc;
				Esc.QuestID = QID;
				Esc.TriggerReason = bHasInvalidatedObjective ? FName(TEXT("Invalidated")) : FName(TEXT("AnomalyHighSalience"));
				Esc.TriggeringEvent = *TriggeringEvent;
				Esc.CascadeDepth = CascadeDepth + 1;
				Esc.ImpactedQuestIDs = QuestIDs.Array();
				PendingEscalations.Add(Esc);
			}
		}
	}

	// 单事件跨任务共振（>=2 关联任务受到非预设冲击）入队跨任务因果传导信号
	if (CascadeDepth <= MaxCascadeDepth && TriggeringEvent && MultiQuestImpacted.Num() >= 2 && IsHighSalienceBoundaryEvent(*TriggeringEvent))
	{
		FCWQuestArbiterEscalation CrossEsc;
		CrossEsc.QuestID = MultiQuestImpacted[0];
		CrossEsc.TriggerReason = FName(TEXT("CrossQuestResonance"));
		CrossEsc.TriggeringEvent = *TriggeringEvent;
		CrossEsc.CascadeDepth = CascadeDepth + 1;
		CrossEsc.ImpactedQuestIDs = MultiQuestImpacted;
		PendingEscalations.Add(CrossEsc);
	}

	bIsEvaluatingImpact = false;
	if (bAnyMutation)
	{
		OnQuestWebUpdated.Broadcast();
	}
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

	// 1. 可选 SPECIAL 技能检定
	if (!MatchedHook.RequiredSkillName.IsNone() && MatchedHook.SkillCheckDC > 0)
	{
		const int32 Score = CWQuestWebHelper::EvaluateSkillScore(InstigatorStats, MatchedHook.RequiredSkillName);
		bOutSkillCheckPassed = (Score >= MatchedHook.SkillCheckDC);
		EffectiveSim->RecordSkillCheckResult(HookID, Who, bOutSkillCheckPassed);
		if (!bOutSkillCheckPassed)
		{
			OutReactionText = TEXT("你的说辞尚未能打动对方，或许还需要更有分量的依据或更高话术。");
			return true;
		}
	}

	// 2. 通过单写者落地效果谓词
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
			EffectiveSim->ModifyFactionReputation(Eff.SubjectID, Eff.Threshold != 0 ? Eff.Threshold : 15);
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

	// 3. 原子提交 ConsumeHook 并广播任务状态重估
	FCWQuestMutationBatch Batch;
	Batch.PrimaryQuestID = FoundQuestID;
	Batch.ExpectedQuestEpoch = FoundEpoch;
	FCWQuestMutationAction ConsumeAct;
	ConsumeAct.ActionType = ECWQuestMutationActionType::ConsumeHook;
	ConsumeAct.QuestID = FoundQuestID;
	ConsumeAct.HookID = HookID;
	ConsumeAct.ReasonOrSummary = FString::Printf(TEXT("Hook executed by %s"), *Who.ToString());
	Batch.Actions.Add(ConsumeAct);
	EffectiveSim->CommitQuestMutationBatch(Batch);

	OutReactionText = MatchedHook.ImmediateNPCReaction.ToString();
	EvaluateAllActiveQuests();
	OnQuestWebUpdated.Broadcast();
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
		if (Obj.JumpablePolicy == ECWJumpablePolicy::Forbidden)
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

TArray<FCWQuestRuntimeState> UCWQuestWebSubsystem::GetAllQuestsSnapshot(const UCWWorldState* ExplicitWS) const
{
	TArray<FCWQuestRuntimeState> Out;
	if (const UCWWorldState* WS = ResolveWorldState(ExplicitWS))
	{
		WS->GetQuestWebLedger().GenerateValueArray(Out);
	}
	return Out;
}

TArray<FCWQuestRuntimeState> UCWQuestWebSubsystem::GetActiveQuestsSnapshot(const UCWWorldState* ExplicitWS) const
{
	TArray<FCWQuestRuntimeState> Out;
	if (const UCWWorldState* WS = ResolveWorldState(ExplicitWS))
	{
		for (const TPair<FName, FCWQuestRuntimeState>& Pair : WS->GetQuestWebLedger())
		{
			if (Pair.Value.Lifecycle == ECWQuestLifecycle::Active)
			{
				Out.Add(Pair.Value);
			}
		}
	}
	return Out;
}

const FCWContentQuestFrameSpec* UCWQuestWebSubsystem::FindQuestFrameSpec(FName QuestID) const
{
	return QuestFramesByID.Find(QuestID);
}

FString UCWQuestWebSubsystem::GetQuestTitle(FName QuestID) const
{
	if (const FCWContentQuestFrameSpec* Spec = QuestFramesByID.Find(QuestID))
	{
		if (!Spec->Title.IsEmpty())
		{
			return Spec->Title;
		}
	}
	return QuestID.ToString();
}

FString UCWQuestWebSubsystem::GetQuestSummary(FName QuestID) const
{
	if (const FCWContentQuestFrameSpec* Spec = QuestFramesByID.Find(QuestID))
	{
		return Spec->Summary;
	}
	return FString();
}

TSet<FName> UCWQuestWebSubsystem::GetQuestsImpactedByEntity(FName EntityID) const
{
	if (const TSet<FName>* Found = EntityToQuestIndex.Find(EntityID))
	{
		return *Found;
	}
	return TSet<FName>();
}

TArray<FCWQuestArbiterEscalation> UCWQuestWebSubsystem::ConsumePendingEscalations()
{
	TArray<FCWQuestArbiterEscalation> Out = MoveTemp(PendingEscalations);
	PendingEscalations.Empty();
	return Out;
}
