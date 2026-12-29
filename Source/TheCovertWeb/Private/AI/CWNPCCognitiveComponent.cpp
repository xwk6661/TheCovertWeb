// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "Core/CWLog.h"

UCWNPCCognitiveComponent::UCWNPCCognitiveComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

int32 UCWNPCCognitiveComponent::IncrementEpoch(const FString& Reason)
{
	++CognitiveEpoch;
	InvalidateCachedBrief();
	if (!Reason.IsEmpty())
	{
		const ACWNPCCharacter* OwnerNPC = Cast<ACWNPCCharacter>(GetOwner());
		const FString OwnerLabel = OwnerNPC
			? FString::Printf(TEXT("%s(%s)"), *OwnerNPC->NPCID.ToString(), *OwnerNPC->DisplayName.ToString())
			: (GetOwner() ? GetOwner()->GetName() : TEXT("NPC"));
		UE_LOG(LogCW, Log, TEXT("[CognitiveEpoch] %s Epoch -> %u (%s)"),
			*OwnerLabel, CognitiveEpoch, *Reason);
	}
	return static_cast<int32>(CognitiveEpoch);
}

void UCWNPCCognitiveComponent::PushRecentPerceivedEvent(const FString& EventDesc)
{
	if (EventDesc.IsEmpty())
	{
		return;
	}
	if (RecentPerceivedEvents.Num() >= 3)
	{
		RecentPerceivedEvents.RemoveAt(0);
	}
	RecentPerceivedEvents.Add(EventDesc);
}

void UCWNPCCognitiveComponent::CacheCognitiveLines(
	const FString& InBarkLine,
	const FString& InGreetingBrief,
	uint32 ForEpoch,
	const FString& InSituationComment,
	uint32 InQuestSignature)
{
	if (ForEpoch != CognitiveEpoch)
	{
		return;
	}
	CachedBarkLine = InBarkLine;
	CachedGreetingBrief = InGreetingBrief;
	CachedSituationComment = InSituationComment;
	CachedQuestStateSignature = InQuestSignature;
	CachedBriefEpoch = static_cast<int32>(ForEpoch);
	bHasValidGreetingBrief = !CachedGreetingBrief.IsEmpty();
}

FString UCWNPCCognitiveComponent::GetValidGreetingBrief() const
{
	if (bHasValidGreetingBrief && static_cast<uint32>(CachedBriefEpoch) == CognitiveEpoch && !CachedGreetingBrief.IsEmpty())
	{
		return CachedGreetingBrief;
	}
	return FString();
}

FString UCWNPCCognitiveComponent::GetValidGreetingBriefForState(uint32 CurrentQuestSignature) const
{
	if (!bHasValidGreetingBrief || static_cast<uint32>(CachedBriefEpoch) != CognitiveEpoch || CachedGreetingBrief.IsEmpty())
	{
		return FString();
	}
	if (CurrentQuestSignature != 0 && CachedQuestStateSignature != CurrentQuestSignature)
	{
		return FString();
	}
	return CachedGreetingBrief;
}

FString UCWNPCCognitiveComponent::GetValidSituationComment() const
{
	if (static_cast<uint32>(CachedBriefEpoch) == CognitiveEpoch && !CachedSituationComment.IsEmpty())
	{
		return CachedSituationComment;
	}
	return FString();
}

FString UCWNPCCognitiveComponent::GetValidSituationCommentForState(uint32 CurrentQuestSignature) const
{
	if (static_cast<uint32>(CachedBriefEpoch) != CognitiveEpoch || CachedSituationComment.IsEmpty())
	{
		return FString();
	}
	if (CurrentQuestSignature != 0 && CachedQuestStateSignature != CurrentQuestSignature)
	{
		return FString();
	}
	return CachedSituationComment;
}

void UCWNPCCognitiveComponent::CacheDynamicDialogue(
	const FString& InGreeting,
	const TArray<FString>& InOptions,
	uint32 ForEpoch,
	FName ForVisibleItemID,
	const FString& InSituationComment,
	uint32 InQuestSignature,
	bool bIsHighPriorityEvent)
{
	if (ForEpoch != CognitiveEpoch)
	{
		return;
	}
	if (!ForVisibleItemID.IsNone())
	{
		CachedVisibleItemID = ForVisibleItemID;
		CachedVisibleItemGreeting = InGreeting;
		CachedVisibleItemOptions = InOptions;
		CachedVisibleItemEpoch = ForEpoch;
		return;
	}
	if (!InGreeting.IsEmpty())
	{
		CachedGreetingBrief = InGreeting;
		bHasValidGreetingBrief = true;
		bCachedBriefIsHighPriorityEvent = bIsHighPriorityEvent;
	}
	if (!InSituationComment.IsEmpty())
	{
		CachedSituationComment = InSituationComment;
	}
	CachedQuestStateSignature = InQuestSignature;
	CachedDynamicOptions = InOptions;
	CachedBriefEpoch = static_cast<int32>(ForEpoch);
}

TArray<FString> UCWNPCCognitiveComponent::GetValidDynamicOptions() const
{
	if (static_cast<uint32>(CachedBriefEpoch) == CognitiveEpoch)
	{
		return CachedDynamicOptions;
	}
	return TArray<FString>();
}

TArray<FString> UCWNPCCognitiveComponent::GetValidDynamicOptionsForState(uint32 CurrentQuestSignature) const
{
	if (static_cast<uint32>(CachedBriefEpoch) != CognitiveEpoch)
	{
		return TArray<FString>();
	}
	if (CurrentQuestSignature != 0 && CachedQuestStateSignature != CurrentQuestSignature)
	{
		return TArray<FString>();
	}
	return CachedDynamicOptions;
}

bool UCWNPCCognitiveComponent::GetValidVisibleItemDialogue(
	FName ItemID,
	FString& OutGreeting,
	TArray<FString>& OutOptions) const
{
	OutGreeting.Empty();
	OutOptions.Reset();
	if (ItemID.IsNone() || CachedVisibleItemID != ItemID || CachedVisibleItemEpoch != CognitiveEpoch)
	{
		return false;
	}
	if (CachedVisibleItemGreeting.IsEmpty() && CachedVisibleItemOptions.Num() == 0)
	{
		return false;
	}
	OutGreeting = CachedVisibleItemGreeting;
	OutOptions = CachedVisibleItemOptions;
	return true;
}

void UCWNPCCognitiveComponent::InvalidateCachedBrief()
{
	bHasValidGreetingBrief = false;
	bCachedBriefIsHighPriorityEvent = false;
	CachedGreetingBrief.Empty();
	CachedSituationComment.Empty();
	CachedQuestStateSignature = 0;
	CachedDynamicOptions.Reset();
	CachedVisibleItemID = NAME_None;
	CachedVisibleItemGreeting.Empty();
	CachedVisibleItemOptions.Reset();
	CachedVisibleItemEpoch = 0;
}

void UCWNPCCognitiveComponent::ResetRuntimeStateForLoad()
{
	IncrementEpoch(TEXT("LoadGame"));
	InFlightRequestId.Invalidate();
	bHasInFlightRequest = false;
	InFlightStartWorldTime = 0.0;
	InFlightSnapshotSeqID = 0;
	bHasPendingDirtyBeliefs = false;
	LastPlanCompletedWorldTime = -100.0;
	AccumulatedSalience = 0.0f;

	ActiveGoal = ECWCognitiveGoal::MaintainRoutine;
	ActiveGoalTargetID = FName(TEXT("None"));
	ActiveGoalPriority = GetGoalPriority(ECWCognitiveGoal::MaintainRoutine);
	CommitmentUntilWorldTime = 0.0;
	TwoBeatStage = ECWTwoBeatStage::Idle;

	CachedBarkLine.Empty();
	InvalidateCachedBrief();
	ClearSerializedMicroTreeJson();
	bDialogueDirty = false;
	LastMicroTreeRequestWorldTime = -100.0;
	ActiveRumorStrategy = ECWRumorStrategy::None;
	ActiveDealTerms.Empty();
	ActiveDealProposal = FCWDealProposal();
	RecentPerceivedEvents.Reset();
}

void UCWNPCCognitiveComponent::SetSerializedMicroTreeJson(const FString& InJson)
{
	SerializedDialogueMicroTreeJson = InJson;
	CachedMicroTree.Reset();
	if (!InJson.IsEmpty())
	{
		FCWMicroTreeEngine::DeserializeMicroTreeFromJson(InJson, CachedMicroTree);
		bDialogueDirty = false;
	}
}

void UCWNPCCognitiveComponent::ClearSerializedMicroTreeJson()
{
	SerializedDialogueMicroTreeJson.Reset();
	CachedMicroTree.Reset();
}

void UCWNPCCognitiveComponent::SetCachedMicroTreeOpening(
	FName NPCID,
	const FString& OpeningLine,
	ECWEmotion OpeningMood,
	uint32 OpeningBeliefHash,
	uint32 SnapshotEpoch,
	double WorldTime)
{
	if (OpeningLine.TrimStartAndEnd().IsEmpty())
	{
		return;
	}
	const bool bOpeningContextChanged =
		(CachedMicroTree.OpeningBeliefHash != 0 && CachedMicroTree.OpeningBeliefHash != OpeningBeliefHash) ||
		(CachedMicroTree.SnapshotEpoch != 0 && CachedMicroTree.SnapshotEpoch != SnapshotEpoch);
	if (bOpeningContextChanged)
	{
		CachedMicroTree.Nodes.Reset();
		CachedMicroTree.SourceStateHash = 0;
	}
	CachedMicroTree.NPCID = NPCID;
	CachedMicroTree.OpeningLine = OpeningLine.TrimStartAndEnd();
	CachedMicroTree.OpeningMood = OpeningMood;
	CachedMicroTree.OpeningBeliefHash = OpeningBeliefHash;
	CachedMicroTree.SnapshotEpoch = SnapshotEpoch;
	CachedMicroTree.GeneratedWorldTime = WorldTime;
	// 仅通道 1 落盘时保持 bDialogueDirty = true，直至通道 2 微树节点也编译落盘后再清脏
	SerializedDialogueMicroTreeJson = FCWMicroTreeEngine::SerializeMicroTreeToJson(CachedMicroTree);
}

void UCWNPCCognitiveComponent::SetCachedMicroTree(const FCWDialogueMicroTree& InTree)
{
	CachedMicroTree = InTree;
	bDialogueDirty = false;
	SerializedDialogueMicroTreeJson = FCWMicroTreeEngine::SerializeMicroTreeToJson(CachedMicroTree);
}

void UCWNPCCognitiveComponent::MarkMicroTreeNodeVisited(FName NodeID)
{
	if (NodeID.IsNone()) { return; }
	for (FCWMicroTreeNode& N : CachedMicroTree.Nodes)
	{
		if (N.NodeID == NodeID)
		{
			N.bVisited = true;
			SerializedDialogueMicroTreeJson = FCWMicroTreeEngine::SerializeMicroTreeToJson(CachedMicroTree);
			return;
		}
	}
}

void UCWNPCCognitiveComponent::MarkMicroTreeNodeConsumed(FName NodeID)
{
	if (NodeID.IsNone()) { return; }
	for (FCWMicroTreeNode& N : CachedMicroTree.Nodes)
	{
		if (N.NodeID == NodeID)
		{
			N.bConsumed = true;
			bDialogueDirty = true;
			SerializedDialogueMicroTreeJson = FCWMicroTreeEngine::SerializeMicroTreeToJson(CachedMicroTree);
			return;
		}
	}
}

int32 UCWNPCCognitiveComponent::GetGoalPriority(ECWCognitiveGoal Goal)
{
	switch (Goal)
	{
	case ECWCognitiveGoal::EngageHostile:       return 100;
	case ECWCognitiveGoal::ConfrontNPC:         return 85;
	case ECWCognitiveGoal::RevokeTrustAndAlert: return 80;
	case ECWCognitiveGoal::ReportToAuthority:   return 75;
	case ECWCognitiveGoal::InspectTarget:       return 70;
	case ECWCognitiveGoal::LockOrGuardZone:     return 65;
	case ECWCognitiveGoal::MaintainRoutine:
	default:                                    return 15;
	}
}

FString UCWNPCCognitiveComponent::GoalToString(ECWCognitiveGoal Goal)
{
	switch (Goal)
	{
	case ECWCognitiveGoal::InspectTarget:       return TEXT("InspectTarget");
	case ECWCognitiveGoal::ConfrontNPC:         return TEXT("ConfrontNPC");
	case ECWCognitiveGoal::ReportToAuthority:   return TEXT("ReportToAuthority");
	case ECWCognitiveGoal::LockOrGuardZone:     return TEXT("LockOrGuardZone");
	case ECWCognitiveGoal::RevokeTrustAndAlert: return TEXT("RevokeTrustAndAlert");
	case ECWCognitiveGoal::EngageHostile:       return TEXT("EngageHostile");
	case ECWCognitiveGoal::MaintainRoutine:
	default:                                    return TEXT("MaintainRoutine");
	}
}

bool UCWNPCCognitiveComponent::ParseGoalFromString(const FString& Str, ECWCognitiveGoal& OutGoal)
{
	const FString Trimmed = Str.TrimStartAndEnd();
	if (Trimmed.Equals(TEXT("InspectTarget"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::InspectTarget; return true; }
	if (Trimmed.Equals(TEXT("ConfrontNPC"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::ConfrontNPC; return true; }
	if (Trimmed.Equals(TEXT("ReportToAuthority"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::ReportToAuthority; return true; }
	if (Trimmed.Equals(TEXT("LockOrGuardZone"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::LockOrGuardZone; return true; }
	if (Trimmed.Equals(TEXT("RevokeTrustAndAlert"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::RevokeTrustAndAlert; return true; }
	if (Trimmed.Equals(TEXT("EngageHostile"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::EngageHostile; return true; }
	if (Trimmed.Equals(TEXT("MaintainRoutine"), ESearchCase::IgnoreCase)) { OutGoal = ECWCognitiveGoal::MaintainRoutine; return true; }
	return false;
}

FString UCWNPCCognitiveComponent::RejectReasonToCode(ECWCognitiveRejectReason Reason)
{
	switch (Reason)
	{
	case ECWCognitiveRejectReason::Approved:               return TEXT("APPROVED");
	case ECWCognitiveRejectReason::StaleEpochDropped:      return TEXT("STALE_EPOCH_DROPPED");
	case ECWCognitiveRejectReason::StaleWorldDrift:        return TEXT("STALE_WORLD_DRIFT");
	case ECWCognitiveRejectReason::SchemaInvalid:          return TEXT("REJECT_SCHEMA_INVALID");
	case ECWCognitiveRejectReason::WhitelistViolation:     return TEXT("REJECT_WHITELIST_VIOLATION");
	case ECWCognitiveRejectReason::HardGateUnauthorized:   return TEXT("REJECT_HARD_GATE_UNAUTHORIZED");
	case ECWCognitiveRejectReason::HardGateTargetInvalid:  return TEXT("REJECT_HARD_GATE_TARGET_INVALID");
	case ECWCognitiveRejectReason::EpistemicLeak:          return TEXT("REJECT_EPISTEMIC_LEAK");
	case ECWCognitiveRejectReason::EpistemicUnanchored:    return TEXT("REJECT_EPISTEMIC_UNANCHORED");
	case ECWCognitiveRejectReason::HardInvariantViolation: return TEXT("REJECT_HARD_INVARIANT_VIOLATION");
	case ECWCognitiveRejectReason::ForbiddenNodeViolation: return TEXT("REJECT_FORBIDDEN_NODE_VIOLATION");
	case ECWCognitiveRejectReason::HookUnreachable:        return TEXT("REJECT_HOOK_UNREACHABLE");
	case ECWCognitiveRejectReason::SanitizerFallback:      return TEXT("SANITIZER_FALLBACK");
	case ECWCognitiveRejectReason::TimeoutFallback:        return TEXT("TIMEOUT_FALLBACK");
	case ECWCognitiveRejectReason::CircuitBreakerFallback: return TEXT("CIRCUIT_BREAKER_FALLBACK");
	default:                                               return TEXT("UNKNOWN");
	}
}
