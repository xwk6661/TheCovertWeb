// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Engine/World.h"
#include "Core/CWLog.h"

TWeakObjectPtr<UCWQuestWebSubsystem> UCWQuestWebSubsystem::ActiveQuestWebWeak = nullptr;

#include "Simulation/Quest/CWQuestWebInternal.h"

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
		|| Tag.StartsWith(TEXT("Act.Combat.Death"))
		|| Tag.StartsWith(TEXT("Act.Crime."))
		|| Tag.StartsWith(TEXT("Act.Item.Destroyed"))
		|| Tag.StartsWith(TEXT("Act.Faction."))
		|| Tag.StartsWith(TEXT("Act.Zone.ControlChanged"))
		|| Tag.Equals(TEXT("Act.Zone"));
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
	TArray<FCWQuestMutationBatch> PendingBatches;
	for (const FName& QID : QuestIDs)
	{
		const FCWQuestRuntimeState* RuntimePtr = WS->FindQuestState(QID);
		if (!RuntimePtr || RuntimePtr->Lifecycle == ECWQuestLifecycle::Resolved || RuntimePtr->Lifecycle == ECWQuestLifecycle::Failed)
		{
			continue;
		}
		if (RuntimePtr->Lifecycle == ECWQuestLifecycle::Active)
		{
			MultiQuestImpacted.Add(QID);
		}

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
			const bool bEvaluateLatentCompletionOnly = (RuntimePtr->Lifecycle == ECWQuestLifecycle::Latent && Obj.State == ECWQuestObjectiveState::Inactive);
			if (!bEvaluateLatentCompletionOnly && Obj.State != ECWQuestObjectiveState::Active && Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
			{
				continue;
			}

			if (!bEvaluateLatentCompletionOnly && Obj.InvalidationPredicateGroups.Num() > 0 && EvaluatePredicateGroups(Obj.InvalidationPredicateGroups, WS, QID, Reg))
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
				else if (PrevObj.JumpablePolicy == ECWJumpablePolicy::Partial)
				{
					// Partial 跳步保留节点待叙事补全（避免与 Full 混淆或被静默忽略）
					UE_LOG(LogCW, Log, TEXT("[QuestWeb] 任务 %s 节点 %s 为 Partial 策略，保留供后续叙事补全。"),
						*QID.ToString(), *PrevObj.ObjectiveID.ToString());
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

		bool bWillResolve = Batch.Actions.ContainsByPredicate([](const FCWQuestMutationAction& A)
		{
			return A.ActionType == ECWQuestMutationActionType::ResolveQuest;
		});
		bool bWillFail = false;
		if (!bWillResolve && RuntimePtr->Lifecycle == ECWQuestLifecycle::Active && RuntimePtr->Objectives.Num() > 0)
		{
			int32 RemainingActive = 0;
			bool bAnyInvalidated = false;
			for (const FCWQuestObjectiveRecord& Obj : RuntimePtr->Objectives)
			{
				ECWQuestObjectiveState FinalState = Obj.State;
				for (const FCWQuestMutationAction& Act : Batch.Actions)
				{
					if (Act.ObjectiveID != Obj.ObjectiveID) { continue; }
					if (Act.ActionType == ECWQuestMutationActionType::SatisfyObjective) { FinalState = ECWQuestObjectiveState::Completed; }
					else if (Act.ActionType == ECWQuestMutationActionType::SkipObjective) { FinalState = ECWQuestObjectiveState::SkippedResolved; }
					else if (Act.ActionType == ECWQuestMutationActionType::InvalidateObjective) { FinalState = ECWQuestObjectiveState::Invalidated; }
				}
				if (FinalState == ECWQuestObjectiveState::Active || FinalState == ECWQuestObjectiveState::ActivePendingNarrativeCatchup) { ++RemainingActive; }
				else if (FinalState == ECWQuestObjectiveState::Invalidated) { bAnyInvalidated = true; }
			}
			if (RemainingActive == 0 && bAnyInvalidated)
			{
				FCWQuestMutationAction FailAct;
				FailAct.ActionType = ECWQuestMutationActionType::FailQuest;
				FailAct.QuestID = QID;
				FailAct.ResolutionOutcomeTag = FName(TEXT("Outcome.FailedByInvalidation"));
				FailAct.ReasonOrSummary = TEXT("All quest paths invalidated deterministically");
				Batch.Actions.Add(FailAct);
				bWillFail = true;
			}
		}

		if (Batch.Actions.Num() > 0)
		{
			if (bWillResolve && RuntimePtr->QuestEpoch == Batch.ExpectedQuestEpoch && RuntimePtr->Lifecycle != ECWQuestLifecycle::Resolved)
			{
				if (const FCWContentQuestFrameSpec* Frame = QuestFramesByID.Find(QID))
				{
					for (const FCWContentBeliefUpdate& Upd : Frame->BeliefUpdatesOnResolve)
					{
						if (Upd.BeliefKey.IsNone())
						{
							continue;
						}
						if (!Upd.NPCID.IsNone())
						{
							BoundSimulation->SetIsolatedNPCBelief(
								Upd.NPCID,
								Upd.BeliefKey,
								Upd.Value,
								1.0f,
								ECWBeliefSource::DirectWitness,
								QID);
						}
						if (Upd.bPropagateToFaction && Reg)
						{
							FName TargetFaction = NAME_None;
							if (!Upd.NPCID.IsNone())
							{
								if (const FCWSceneNPCSpec* SrcSpec = Reg->FindNPCSpec(Upd.NPCID))
								{
									TargetFaction = SrcSpec->FactionTag;
								}
								else if (const FCWContentFactionSpec* FacSpec = Reg->FindFactionOfEntity(Upd.NPCID))
								{
									TargetFaction = FacSpec->FactionID;
								}
							}
							if (!TargetFaction.IsNone())
							{
								for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : Reg->GetNPCSpecMap())
								{
									if (NPCPair.Key != Upd.NPCID && NPCPair.Value.FactionTag == TargetFaction)
									{
										BoundSimulation->SetIsolatedNPCBelief(
											NPCPair.Key,
											Upd.BeliefKey,
											Upd.Value,
											1.0f,
											ECWBeliefSource::HeardFromNPC,
											Upd.NPCID);
									}
								}
							}
						}
					}
				}
			}

			PendingBatches.Add(MoveTemp(Batch));
		}

		// 4. 检测条件破坏或越界冲击：终结任务不再仲裁；物品损毁若仍有现成替代路（无目标失效）交由因果扩散处理，不刷救场钩子
		if (CascadeDepth <= MaxCascadeDepth && TriggeringEvent && RuntimePtr->Lifecycle == ECWQuestLifecycle::Active && !bWillResolve && !bWillFail)
		{
			const bool bIsItemDestroyed = TriggeringEvent->EventTag.ToString().StartsWith(TEXT("Act.Item.Destroyed"));
			if (bHasInvalidatedObjective || (!bIsItemDestroyed && Batch.Actions.Num() == 0 && IsHighSalienceBoundaryEvent(*TriggeringEvent)))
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
	const bool bCrossItemDestroyed = TriggeringEvent && TriggeringEvent->EventTag.ToString().StartsWith(TEXT("Act.Item.Destroyed"));
	if (CascadeDepth <= MaxCascadeDepth && TriggeringEvent && !bCrossItemDestroyed && MultiQuestImpacted.Num() >= 2 && IsHighSalienceBoundaryEvent(*TriggeringEvent))
	{
		FCWQuestArbiterEscalation CrossEsc;
		CrossEsc.QuestID = MultiQuestImpacted[0];
		CrossEsc.TriggerReason = FName(TEXT("CrossQuestResonance"));
		CrossEsc.TriggeringEvent = *TriggeringEvent;
		CrossEsc.CascadeDepth = CascadeDepth + 1;
		CrossEsc.ImpactedQuestIDs = MultiQuestImpacted;
		PendingEscalations.Add(CrossEsc);
	}

	if (PendingBatches.Num() > 0 && BoundSimulation->CommitQuestMutationBatches(PendingBatches)) { bAnyMutation = true; }

	bIsEvaluatingImpact = false;
	if (bAnyMutation)
	{
		OnQuestWebUpdated.Broadcast();
	}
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
