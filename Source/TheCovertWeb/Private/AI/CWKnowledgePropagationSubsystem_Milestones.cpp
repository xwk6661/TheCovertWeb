// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWKnowledgePropagationSubsystem_Milestones.cpp
 * @brief v2 统一里程碑事件传播总线（收口已退役的 CWNPCStrategyServiceRipple）
 *
 * 职责边界：
 * - 单向无重入、纯确定性地沿 RelationNotes 与同阵营传播一级世界里程碑（任务解决/失败、毁物、击杀、开门、易主）；
 * - 严格过滤敌对关系（RelVal < 0 || RevRelVal < 0），不向敌对角色泄密；
 * - 写入权威局部认知（Belief.Ripple.<EventKey>），置脏受影响 NPC 的双通道微树缓存；
 * - 仅在正向非隐蔽任务解决时，为具备未持有消耗品授权的当事 NPC 预置一次性 0 银币感谢赠礼。
 */

#include "AI/CWKnowledgePropagationSubsystem.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Engine/World.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"

namespace CWMilestoneBusDetail
{
	constexpr int32 MaxMilestoneTargets = 4;
	constexpr int32 MaxSocialNeighbors = 2;

	struct FMilestoneTarget
	{
		FName NPCID = NAME_None;
		bool bIsDirect = false;
		FName HeardFromNPCID = NAME_None;
	};

	static bool IsPairHostile(const UCWWorldState* WS, FName A, FName B)
	{
		if (!WS || A.IsNone() || B.IsNone())
		{
			return false;
		}
		return WS->GetRelation(A, B, 0) < 0 || WS->GetRelation(B, A, 0) < 0;
	}

	static bool TryPrepareProactiveGratitudeGift(
		ACWNPCCharacter* PrimaryNPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (!PrimaryNPC || PrimaryNPC->IsDead() || !WS || !Reg)
		{
			return false;
		}
		UCWNPCCognitiveComponent* Cog = PrimaryNPC->GetCognitiveComponent();
		const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(PrimaryNPC->NPCID);
		if (!Cog || !Spec || Spec->NegotiableGrants.Num() == 0)
		{
			return false;
		}
		if (Cog->ActiveDealProposal.IsValidProposal())
		{
			return false;
		}
		for (const FName& GrantID : Spec->NegotiableGrants)
		{
			const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(GrantID);
			if (!ItemSpec || ItemSpec->Category != ECWItemCategory::Consumable)
			{
				continue;
			}
			FCWDealProposal Gift;
			Gift.Summary = FString::Printf(TEXT("收下%s赠予的「%s」"),
				*PrimaryNPC->DisplayName.ToString(), *ItemSpec->DisplayName);
			FCWContentInteractionEffect Offer;
			Offer.EffectType = FName(TEXT("AddItem"));
			Offer.TargetID = GrantID;
			Offer.KeyOrItemID = GrantID;
			Offer.IntValue = 1;
			Gift.NPCOffers.Add(Offer);
			Cog->ActiveDealProposal = MoveTemp(Gift);
			return true;
		}
		return false;
	}
}

bool UCWKnowledgePropagationSubsystem::HasPropagatedMilestone(FName EventKey) const
{
	return !EventKey.IsNone() && PropagatedMilestoneKeys.Contains(EventKey);
}

void UCWKnowledgePropagationSubsystem::ClearSessionMilestoneState()
{
	PropagatedMilestoneKeys.Reset();
}

bool UCWKnowledgePropagationSubsystem::PropagateWorldMilestoneEvent(
	FName EventKey,
	const FString& EventCategory,
	const FString& EventSummary,
	FName PrimaryNPCID,
	const TArray<FName>& HintInvolvedNPCs,
	FName RelatedQuestID,
	bool bAllowPositiveRewards,
	bool bHasEventLocation,
	const FVector& EventLocation)
{
	(void)RelatedQuestID;
	if (EventKey.IsNone() || PropagatedMilestoneKeys.Contains(EventKey))
	{
		return false;
	}

	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World);
	if (!World || !GM || !GM->WorldState || !GM->WorldSimulation || !Reg || !Spatial)
	{
		return false;
	}

	const UCWWorldState* WS = GM->WorldState;
	UCWWorldSimulation* Sim = GM->WorldSimulation;
	PropagatedMilestoneKeys.Add(EventKey);

	auto IsAliveValidNPC = [&](FName ID) -> bool
	{
		return !ID.IsNone() && !WS->IsEntityDead(ID) && Spatial->FindNPCByID(ID, true) != nullptr;
	};

	// 1. 选定第一当事方/第一目击者
	FName DirectPrimary = NAME_None;
	if (bHasEventLocation && (EventCategory == TEXT("KeyItemDestroyed") || EventCategory == TEXT("NPCKilled")))
	{
		float BestD2 = FMath::Square(1800.0f);
		for (const FName& HintID : HintInvolvedNPCs)
		{
			if (ACWNPCCharacter* Cand = Spatial->FindNPCByID(HintID, true))
			{
				const float D2 = FVector::DistSquared2D(Cand->GetActorLocation(), EventLocation);
				if (D2 < BestD2)
				{
					BestD2 = D2;
					DirectPrimary = HintID;
				}
			}
		}
	}
	if (DirectPrimary.IsNone() && IsAliveValidNPC(PrimaryNPCID))
	{
		DirectPrimary = PrimaryNPCID;
	}
	if (DirectPrimary.IsNone())
	{
		for (const FName& HintID : HintInvolvedNPCs)
		{
			if (IsAliveValidNPC(HintID))
			{
				DirectPrimary = HintID;
				break;
			}
		}
	}
	if (DirectPrimary.IsNone())
	{
		return false;
	}

	TArray<CWMilestoneBusDetail::FMilestoneTarget> Targets;
	auto AlreadyPicked = [&](FName ID) -> bool
	{
		return Targets.ContainsByPredicate([ID](const CWMilestoneBusDetail::FMilestoneTarget& T) { return T.NPCID == ID; });
	};

	const FCWSceneNPCSpec* PrimarySpec = Reg->FindNPCSpec(DirectPrimary);
	const FName PrimaryFaction = PrimarySpec ? PrimarySpec->FactionTag : NAME_None;
	Targets.Add({ DirectPrimary, true, NAME_None });

	// 2. 同阵营近亲/同僚（优先 RelationNotes 同派系成员）
	if (PrimarySpec)
	{
		for (const TPair<FName, FString>& RelPair : PrimarySpec->RelationNotes)
		{
			if (Targets.Num() >= CWMilestoneBusDetail::MaxMilestoneTargets) { break; }
			if (AlreadyPicked(RelPair.Key) || !IsAliveValidNPC(RelPair.Key)) { continue; }
			if (CWMilestoneBusDetail::IsPairHostile(WS, DirectPrimary, RelPair.Key)) { continue; }
			const FCWSceneNPCSpec* PeerSpec = Reg->FindNPCSpec(RelPair.Key);
			if (PeerSpec && !PrimaryFaction.IsNone() && PeerSpec->FactionTag == PrimaryFaction)
			{
				Targets.Add({ RelPair.Key, true, DirectPrimary });
				break;
			}
		}
	}

	// 3. 沿 RelationNotes（正向或反向登记）向最多 2 名非敌对 1 跳熟人传播（严格过滤敌对关系）
	int32 SocialAdded = 0;
	auto TryAddSocialNeighbor = [&](FName SourceID, FName CandidateID)
	{
		if (SocialAdded >= CWMilestoneBusDetail::MaxSocialNeighbors ||
			Targets.Num() >= CWMilestoneBusDetail::MaxMilestoneTargets)
		{
			return;
		}
		if (AlreadyPicked(CandidateID) || !IsAliveValidNPC(CandidateID))
		{
			return;
		}
		if (CWMilestoneBusDetail::IsPairHostile(WS, SourceID, CandidateID))
		{
			return;
		}
		Targets.Add({ CandidateID, false, SourceID });
		++SocialAdded;
	};

	if (PrimarySpec)
	{
		for (const TPair<FName, FString>& RelPair : PrimarySpec->RelationNotes)
		{
			TryAddSocialNeighbor(DirectPrimary, RelPair.Key);
		}
	}
	for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : Reg->GetNPCSpecMap())
	{
		if (SocialAdded >= CWMilestoneBusDetail::MaxSocialNeighbors) { break; }
		if (NPCPair.Key == DirectPrimary || AlreadyPicked(NPCPair.Key)) { continue; }
		if (NPCPair.Value.RelationNotes.Contains(DirectPrimary))
		{
			TryAddSocialNeighbor(DirectPrimary, NPCPair.Key);
		}
	}

	// 4. 统一单写者落账局部认知 + 置脏双通道微树（交由通道 1 LLM 基于局部认知生成拟真台词，严禁以双层引号系统摘要高优覆写开场白）
	const FName RippleBeliefKey(*FString::Printf(TEXT("Belief.Ripple.%s"), *EventKey.ToString()));
	FString CleanSummary = EventSummary.Left(96);
	CleanSummary.ReplaceInline(TEXT("「"), TEXT(""));
	CleanSummary.ReplaceInline(TEXT("」"), TEXT(""));

	for (const CWMilestoneBusDetail::FMilestoneTarget& Target : Targets)
	{
		ACWNPCCharacter* TargetNPC = Spatial->FindNPCByID(Target.NPCID, true);
		if (!TargetNPC) { continue; }

		const ECWBeliefSource SrcType = Target.bIsDirect ? ECWBeliefSource::DirectWitness : ECWBeliefSource::HeardFromNPC;
		const FName SrcActor = Target.HeardFromNPCID.IsNone() ? DirectPrimary : Target.HeardFromNPCID;
		const FString BeliefVal = Target.bIsDirect
			? CleanSummary
			: FString::Printf(TEXT("听说%s"), *CleanSummary);

		Sim->SetIsolatedNPCBelief(Target.NPCID, RippleBeliefKey, BeliefVal, Target.bIsDirect ? 1.0f : 0.78f, SrcType, SrcActor);

		if (UCWNPCCognitiveComponent* Cog = TargetNPC->GetCognitiveComponent())
		{
			Cog->MarkDialogueDirty();
			// 高危突变（毁证/命案）绝不以系统摘要覆写开场白，交由通道 1 LLM 基于局部认知自然开口；
			// 非高危的常规口碑传闻仅落一条无嵌套引号、低优先级的离线兜底句，线上仍会被通道 1 LLM 替换
			Cog->InvalidateCachedBrief();
			if (EventCategory != TEXT("KeyItemDestroyed") && EventCategory != TEXT("NPCKilled"))
			{
				const FCWSceneNPCSpec* TargetSpec = Reg->FindNPCSpec(Target.NPCID);
				const uint32 Sig = CWDialogueHelper::BuildQuestStateSignature(WS, Reg, Target.NPCID, TargetSpec ? TargetSpec->FactionTag : NAME_None);
				const FString OfflineLine = Target.bIsDirect
					? CleanSummary.Left(54)
					: FString::Printf(TEXT("听说%s，这河湾总算有了新动静。"), *CleanSummary.Left(42));
				Cog->CacheDynamicDialogue(OfflineLine, {}, Cog->GetCognitiveEpochUnsigned(), NAME_None, FString(), Sig, /*bHighPrio=*/false);
			}
		}
	}

	// 5. 正向非隐蔽任务解决时，为第一当事方预置 0 银币主动感谢赠礼（非正向事件绝不赠礼）
	if (bAllowPositiveRewards && EventCategory == TEXT("QuestResolved"))
	{
		if (ACWNPCCharacter* PrimaryNPC = Spatial->FindNPCByID(DirectPrimary, true))
		{
			CWMilestoneBusDetail::TryPrepareProactiveGratitudeGift(PrimaryNPC, WS, Reg);
		}
	}

	UE_LOG(LogCW, Log, TEXT("[KnowledgeBus] 统一传播里程碑 %s (%s): 覆盖 %d 名角色 (第一当事方=%s)。"),
		*EventKey.ToString(), *EventCategory, Targets.Num(), *DirectPrimary.ToString());
	return true;
}
