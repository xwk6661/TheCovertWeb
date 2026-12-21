// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWNPCCognitiveComponent.h"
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
		UE_LOG(LogCW, Log, TEXT("[CognitiveEpoch] %s Epoch -> %u (%s)"),
			GetOwner() ? *GetOwner()->GetName() : TEXT("NPC"), CognitiveEpoch, *Reason);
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
	const FString& InSituationComment)
{
	if (ForEpoch != CognitiveEpoch)
	{
		return;
	}
	CachedBarkLine = InBarkLine;
	CachedGreetingBrief = InGreetingBrief;
	CachedSituationComment = InSituationComment;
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

FString UCWNPCCognitiveComponent::GetValidSituationComment() const
{
	if (static_cast<uint32>(CachedBriefEpoch) == CognitiveEpoch && !CachedSituationComment.IsEmpty())
	{
		return CachedSituationComment;
	}
	return FString();
}

void UCWNPCCognitiveComponent::InvalidateCachedBrief()
{
	bHasValidGreetingBrief = false;
	CachedGreetingBrief.Empty();
	CachedSituationComment.Empty();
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
	ActiveRumorStrategy = ECWRumorStrategy::None;
	ActiveDealTerms.Empty();
	ActiveDealProposal = FCWDealProposal();
	RecentPerceivedEvents.Reset();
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
