// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/CWTwoBeatExecutionService.h"
#include "Interaction/CWWorldActionService.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

bool UCWDialogueSession::ExecuteAskStatus(
	ACWNPCCharacter* NPC,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg,
	const UCWQuestWebSubsystem* QuestWeb,
	int32 RelScore,
	FString& OutLine,
	ECWEmotion& OutMood) const
{
	const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
	const FCWSceneNPCSpec* StatusSpec = (Reg && NPC) ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const FName MyFaction = StatusSpec ? StatusSpec->FactionTag : FName();
	const uint32 QuestSig = (NPC && WS && Reg)
		? CWDialogueHelper::BuildQuestStateSignature(WS, Reg, NPC->NPCID, MyFaction)
		: 0;

	// 1. 优先消费管线 B 异步预烘焙的因果局势评论（0ms，按任务状态签名校验时效）
	if (NPC)
	{
		if (UCWNPCCognitiveComponent* StatusCog = NPC->GetCognitiveComponent())
		{
			const FString CachedComment = (QuestSig != 0)
				? StatusCog->GetValidSituationCommentForState(QuestSig)
				: StatusCog->GetValidSituationComment();
			if (!CachedComment.IsEmpty() && CachedComment != ActiveTopicResponseText)
			{
				OutLine = CachedComment;
			}
		}
	}
	// 2-3. 条件 AskStatus 规则优先；仅在关联任务未偏离初始态时才采用基线 AskStatus 规则
	if (OutLine.IsEmpty() && GM && GM->TextAssembler && NPC)
	{
		bool bMatchedConditional = false;
		const FString RuleStatus = GM->TextAssembler->QueryContextualRuleLine(
			NPC->NPCID, TEXT("AskStatus"), RelScore, NPC->DialogueState, false, &bMatchedConditional, WS);
		const bool bQuestMutated = (WS && Reg)
			? CWDialogueHelper::HasAnyRelatedQuestMutatedFromInitial(WS, Reg, NPC->NPCID, MyFaction)
			: false;
		if (!RuleStatus.IsEmpty() && RuleStatus != ActiveTopicResponseText && (bMatchedConditional || !bQuestMutated))
		{
			OutLine = RuleStatus;
		}
	}
	if (!OutLine.IsEmpty() && GM && NPC)
	{
		// 追加实时悬赏或动态谈判条款，兼顾角色人设台词与世界动态态势
		const FString BountySuffix = CWDialogueHelper::FormatBountyStatusSuffix(GM->WorldState, Reg, NPC);
		if (!BountySuffix.IsEmpty())
		{
			OutLine += BountySuffix;
			OutMood = ECWEmotion::Suspicious;
		}
		if (!SessionDealTerms.IsEmpty())
		{
			OutLine += FString::Printf(TEXT(" 至于刚才说的条件依旧作数：%s"), *SessionDealTerms);
		}
	}

	if (OutLine.IsEmpty() && NPC)
	{
		TArray<FString> Segments;

		const FName ZoneID = CWDialogueHelper::ResolveZoneIDForLocation(NPC->GetActorLocation(), Reg);
		FString ZoneLabel;
		if (Reg && !ZoneID.IsNone())
		{
			for (const FCWContentZoneSpec& Zone : Reg->GetAllZones())
			{
				if (Zone.ZoneID == ZoneID)
				{
					ZoneLabel = Zone.DisplayName.IsEmpty() ? Zone.ZoneID.ToString() : Zone.DisplayName;
					break;
				}
			}
		}
		if (!ZoneLabel.IsEmpty())
		{
			const FCWZoneStateRecord* ZoneRec = (GM && GM->WorldState) ? GM->WorldState->FindZoneState(ZoneID) : nullptr;
			const FName ZoneAlert = ZoneRec ? ZoneRec->AlertStateTag : NAME_None;
			const bool bTenseZone = ZoneAlert.ToString().Contains(TEXT("Lockdown")) || ZoneAlert.ToString().Contains(TEXT("Alert"));
			Segments.Add(bTenseZone
				? FString::Printf(TEXT("眼下%s盘查很严，各方都绷紧了神经。"), *ZoneLabel)
				: FString::Printf(TEXT("%s这边表面看着平静，私底下各方人马都在互相提防。"), *ZoneLabel));
		}

		const FString BountySuffix = CWDialogueHelper::FormatBountyStatusSuffix(GM ? GM->WorldState : nullptr, Reg, NPC);
		if (!BountySuffix.IsEmpty())
		{
			Segments.Add(BountySuffix.TrimStart());
			OutMood = ECWEmotion::Suspicious;
		}
		else if (RelScore >= 20)
		{
			Segments.Add(TEXT("你我算有些交情，若真查到什么眉目，尽可以拿来商量。"));
			OutMood = ECWEmotion::Cooperative;
		}
		else if (RelScore <= -15)
		{
			Segments.Add(TEXT("我对你的底细还不放心，别指望我把什么都往外说。"));
			OutMood = ECWEmotion::Suspicious;
		}

		if (WS && Reg)
		{
			bool bAddedQuestSegment = false;
			FString ActiveRelatedSeg;
			for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
			{
				if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction)) { continue; }
				const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
				if (!QState) { continue; }
				if (QState->Lifecycle == ECWQuestLifecycle::Resolved)
				{
					const FString Hint = CWDialogueHelper::ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
					Segments.Add(!Hint.IsEmpty() ? Hint : FString::Printf(TEXT("「%s」的事已经办妥了。"), *QSpec.Title));
					bAddedQuestSegment = true;
				}
				else if (QState->Lifecycle == ECWQuestLifecycle::Active && ActiveRelatedSeg.IsEmpty())
				{
					const FString Hint = CWDialogueHelper::ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
					const FString QSummary = QuestWeb ? QuestWeb->GetQuestSummary(QSpec.QuestID) : FString();
					if (!Hint.IsEmpty())
					{
						ActiveRelatedSeg = FString::Printf(TEXT("眼下牵挂的还是「%s」——%s"), *QSpec.Title, *Hint);
					}
					else if (!QSummary.IsEmpty())
					{
						ActiveRelatedSeg = FString::Printf(TEXT("眼下大伙儿最关心的还是「%s」——%s"), *QSpec.Title, *QSummary);
					}
					else
					{
						ActiveRelatedSeg = FString::Printf(TEXT("近来大家都在议论「%s」，你若想插手，可得先摸清实据。"), *QSpec.Title);
					}
				}
			}
			if (!ActiveRelatedSeg.IsEmpty())
			{
				Segments.Add(ActiveRelatedSeg);
				bAddedQuestSegment = true;
			}
			if (!bAddedQuestSegment && QuestWeb)
			{
				const TArray<FCWQuestRuntimeState> ActiveQuests = QuestWeb->GetActiveQuestsSnapshot(WS);
				if (ActiveQuests.Num() > 0)
				{
					const FName PickedQuestID = ActiveQuests[0].QuestID;
					const FString QTitle = QuestWeb->GetQuestTitle(PickedQuestID);
					const FString QSummary = QuestWeb->GetQuestSummary(PickedQuestID);
					if (!QTitle.IsEmpty() && !QSummary.IsEmpty())
					{
						Segments.Add(FString::Printf(TEXT("眼下大伙儿最关心的还是「%s」——%s"), *QTitle, *QSummary));
					}
					else if (!QTitle.IsEmpty())
					{
						Segments.Add(FString::Printf(TEXT("近来大家都在议论「%s」，你若想插手，可得先摸清实据。"), *QTitle));
					}
				}
			}
		}

		if (!SessionDealTerms.IsEmpty())
		{
			Segments.Add(FString::Printf(TEXT("至于刚才说的条件依旧作数：%s"), *SessionDealTerms));
		}

		if (Segments.Num() > 0)
		{
			OutLine = FString::Printf(TEXT("「%s」"), *FString::Join(Segments, TEXT(" ")));
		}
		else
		{
			OutLine = TEXT("「这一带近来风声不算太平，各方都在互相提防，有实据再细谈吧。」");
		}
	}
	return true;
}

bool UCWDialogueSession::ExecuteAnchorChoice(
	const FCWDialogueChoice& Choice,
	const FName& AnchorID,
	ACWNPCCharacter* NPC,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg,
	FString& OutLine,
	ECWEmotion& OutMood)
{
	if (!Reg || !NPC) { return false; }
	ChoicesTaken.Add(Choice.ChoiceID);
	if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPC->NPCID))
	{
		for (const FCWContentDialogueAnchorSpec& Anchor : Spec->KeyAnchors)
		{
			if (Anchor.AnchorID != AnchorID) { continue; }
			OutLine = Anchor.NPCLine;
			if (GM && GM->WorldSimulation)
			{
				for (const FCWStructuredPredicate& Eff : Anchor.OnSelectPredicates)
				{
					CWDialogueHelper::ApplyAnchorPredicateEffect(Eff, NPC->NPCID, GM->WorldSimulation);
				}
			}
			break;
		}
	}
	OutMood = ECWEmotion::Cooperative;
	return true;
}

bool UCWDialogueSession::ExecuteHookChoice(
	const FCWDialogueChoice& Choice,
	const FName& HookID,
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	UCWQuestWebSubsystem* QuestWeb,
	UCWSpecialStatsComponent* PlayerStats,
	FString& OutLine,
	ECWEmotion& OutMood)
{
	if (!QuestWeb || !GM || !GM->WorldSimulation) { return false; }
	UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr;
	if (StrategySvc && NPC) { StrategySvc->SetLastMilestoneActorNPC(NPC->NPCID, Choice.ChoiceText.ToString()); }
	bool bSkillPassed = true;
	if (!QuestWeb->ExecuteHookSelection(HookID, FName(TEXT("Player")), GM->WorldSimulation, PlayerStats, OutLine, bSkillPassed))
	{
		if (StrategySvc) { StrategySvc->SetLastMilestoneActorNPC(NAME_None, FString()); }
		return false;
	}
	if (StrategySvc && NPC)
	{
		if (bSkillPassed && !OutLine.IsEmpty())
		{
			StrategySvc->SetLastMilestoneActorNPC(NPC->NPCID, FString::Printf(TEXT("%s：%s"), *Choice.ChoiceText.ToString(), *OutLine));
		}
		else if (!bSkillPassed)
		{
			StrategySvc->SetLastMilestoneActorNPC(NAME_None, FString());
		}
	}
	OutMood = bSkillPassed ? ECWEmotion::Cooperative : ECWEmotion::Defensive;
	if (bSkillPassed)
	{
		FString RuleNotification;
		FLinearColor RuleColor = FLinearColor::White;
		float RuleDuration = 0.0f;
		UCWWorldActionService::HandleDialogueWorldEvent(
			World, HookID, NPC, CachedPlayer.Get(), NAME_None,
			RuleNotification, RuleColor, RuleDuration, Choice.EffectiveCoinCost);
		if (!RuleNotification.IsEmpty())
		{
			UE_LOG(LogCW, Display, TEXT("[DialogueSession] Hook %s 规则交割: %s"), *HookID.ToString(), *RuleNotification);
		}
		// 任务交互钩子办结后写入当事方与同阵营近邻的 HookCompleted 局部认知；
		// 终局任务已由单向因果扩散 1 次合并推理覆写，不再重复并发调用 PrebakeDialogueForNPC 引发风暴或竞态。
		if (NPC)
		{
			const FName HookBeliefKey(*FString::Printf(TEXT("Belief.HookCompleted.%s"), *HookID.ToString()));
			const FString BeliefVal = TEXT("completed");
			GM->WorldSimulation->SetIsolatedNPCBelief(NPC->NPCID, HookBeliefKey, BeliefVal, 1.0f, ECWBeliefSource::DirectWitness, FName(TEXT("Player")));
			const FGameplayTag MyFaction = NPC->SpecialStats ? NPC->SpecialStats->FactionTag : FGameplayTag();
			if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
			{
				TArray<ACWNPCCharacter*> Nearby;
				Spatial->QueryNPCsInRadius(NPC->GetActorLocation(), 950.0f, Nearby, true);
				for (ACWNPCCharacter* Ally : Nearby)
				{
					if (!Ally || Ally == NPC || Ally->IsDead()) { continue; }
					const bool bSameFaction = MyFaction.IsValid() && Ally->SpecialStats && Ally->SpecialStats->FactionTag == MyFaction;
					if (bSameFaction)
					{
						GM->WorldSimulation->SetIsolatedNPCBelief(Ally->NPCID, HookBeliefKey, BeliefVal, 1.0f, ECWBeliefSource::DirectWitness, NPC->NPCID);
					}
				}
			}
		}
	}
	return true;
}

bool UCWDialogueSession::ExecutePresentItem(
	const FCWDialogueChoice& Choice,
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg,
	int32 RelScore,
	FString& OutLine,
	ECWEmotion& OutMood)
{
	if (!NPC)
	{
		return false;
	}
	ChoicesTaken.Add(Choice.ChoiceID);
	const FName ItemID = Choice.RequiredItemID;
	const FName PlayerInv(TEXT("Player_Inventory"));

	const TArray<ECWNPCCapability> NPCCaps = UCWCausalOntologyLibrary::GetEffectiveNPCCapabilities(NPC->NPCID, NPC->ActionRuleSet);
	const bool bIsFake = Reg && Reg->ItemHasCausalTag(ItemID, TEXT("Fake"));
	const bool bIsOfficialSeal = Reg && Reg->ItemHasCausalTag(ItemID, TEXT("OfficialSeal"));
	const bool bIsHighValue = Reg && Reg->ItemHasCausalTag(ItemID, TEXT("HighValue"));
	const bool bIsSmugglingRecord = Reg && Reg->ItemHasCausalTag(ItemID, TEXT("SmugglingRecord"));
	const bool bIsDecoy = Reg && Reg->ItemHasCausalTag(ItemID, TEXT("Decoy"));

	auto ReadOptionalMetaName = [Reg](const TCHAR* Key) -> FName
	{
		if (!Reg) { return NAME_None; }
		const FString Val = Reg->GetMetadataString(Key);
		return Val.IsEmpty() ? NAME_None : FName(*Val);
	};
	const FName PassItemID = ReadOptionalMetaName(TEXT("OfficialPassItemID"));
	const FName BlackmailRewardID = ReadOptionalMetaName(TEXT("BlackmailRewardItemID"));
	const FName RivalRewardID = ReadOptionalMetaName(TEXT("RivalRewardItemID"));
	const FName InspectSuspicionKey = ReadOptionalMetaName(TEXT("InspectPoisonBeliefKey"));

	if (!PassItemID.IsNone() && NPCCaps.Contains(ECWNPCCapability::EnforceLaw) && bIsFake && GM && GM->WorldState && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->RemoveItemStack(PlayerInv, ItemID, 1))
		{
			OutLine = TEXT("你身上并没有这件物证。");
			return false;
		}
		const bool bSuspectsTampering = !InspectSuspicionKey.IsNone() && GM->WorldState->IsNPCBeliefTrue(NPC->NPCID, InspectSuspicionKey);
		if (bSuspectsTampering)
		{
			GM->WorldSimulation->AddBounty(FName(TEXT("Player")), 15);
			OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
				FString::Printf(TEXT("Present_%s_Suspect"), *ItemID.ToString()), RelScore, NPC->DialogueState,
				TEXT("这东西透着蹊跷，休想蒙混过关！"));
			OutMood = ECWEmotion::Hostile;
		}
		else
		{
			GM->WorldSimulation->AddItemStack(PlayerInv, FCWItemStack(PassItemID, 1, false, NPC->NPCID, 0.1f, 150));
			OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
				FString::Printf(TEXT("Present_%s_Clean"), *ItemID.ToString()), RelScore, NPC->DialogueState,
				TEXT("凭证无误，拿去通行手续吧。"));
			OutMood = ECWEmotion::Cooperative;
		}
	}
	else if (!PassItemID.IsNone() && NPCCaps.Contains(ECWNPCCapability::EnforceLaw) && bIsOfficialSeal && bIsHighValue && GM && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->MoveItem(PlayerInv, NPC->GetPocketContainerID(), ItemID, 1, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true))
		{
			OutLine = TEXT("你身上并没有这件物证。");
			return false;
		}
		GM->WorldSimulation->AddItemStack(PlayerInv, FCWItemStack(PassItemID, 1, false, NPC->NPCID, 0.1f, 150));
		OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
			FString::Printf(TEXT("Present_%s"), *ItemID.ToString()), RelScore, NPC->DialogueState,
			TEXT("物证已收妥，这是你应得的通行文书。"));
		OutMood = ECWEmotion::Cooperative;
	}
	else if (!BlackmailRewardID.IsNone() && NPCCaps.Contains(ECWNPCCapability::BlackmailTarget) && (bIsSmugglingRecord || (bIsOfficialSeal && bIsHighValue)) && GM && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->MoveItem(PlayerInv, NPC->GetPocketContainerID(), ItemID, 1, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true))
		{
			OutLine = TEXT("你拿不出足以要挟我的东西。");
			return false;
		}
		GM->WorldSimulation->AddItemStack(PlayerInv, FCWItemStack(BlackmailRewardID, 1, false, NPC->NPCID, 0.2f, 80));
		OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
			FString::Printf(TEXT("Present_%s"), *ItemID.ToString()), RelScore, NPC->DialogueState,
			TEXT("小声些！东西给你，别把此事张扬出去。"));
		OutMood = ECWEmotion::Fearful;
	}
	else if (!RivalRewardID.IsNone() && NPCCaps.Contains(ECWNPCCapability::HostileRival) && ((bIsOfficialSeal && bIsHighValue) || bIsDecoy) && GM && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->MoveItem(PlayerInv, NPC->GetPocketContainerID(), ItemID, 1, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true))
		{
			OutLine = TEXT("货呢？拿出来再谈买卖。");
			return false;
		}
		GM->WorldSimulation->AddItemStack(PlayerInv, FCWItemStack(RivalRewardID, 1, false, NPC->NPCID, 0.2f, 90));
		if (bIsDecoy && Reg)
		{
			const FString TimerTruthStr = Reg->GetMetadataString(FName(TEXT("DecoyTimerTruthKey")));
			if (!TimerTruthStr.IsEmpty())
			{
				GM->WorldSimulation->SetWorldTruth(FName(*TimerTruthStr), TEXT("Active"));
			}
		}
		OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
			FString::Printf(TEXT("Present_%s"), *ItemID.ToString()), RelScore, NPC->DialogueState,
			TEXT("爽快！这笔买卖算我们成交了。"));
		OutMood = ECWEmotion::Cooperative;
	}
	else
	{
		const FCWSceneNPCSpec* MySpec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
		const FName MyFaction = MySpec ? MySpec->FactionTag : FName();
		const CWDialogueHelper::FCWItemHandoffInfo Handoff = (GM && GM->WorldState && Reg)
			? CWDialogueHelper::ResolveActiveItemHandoff(GM->WorldState, Reg, NPC->NPCID, MyFaction, ItemID)
			: CWDialogueHelper::FCWItemHandoffInfo();
		if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient)
		{
			OutLine = FString::Printf(
				TEXT("这正是我急着要的「%s」！若你决定好了，就在上面的选项里正式交给我吧。"),
				*Handoff.ItemDisplayName);
			OutMood = ECWEmotion::Cooperative;
		}
		else if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient &&
			Handoff.bSpeakerIsAdverseToHandoff)
		{
			OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
				FString::Printf(TEXT("Present_%s"), *ItemID.ToString()), RelScore, NPC->DialogueState,
				TEXT("……这东西你从哪弄来的？少拿这种东西来试探我！"));
			OutMood = ECWEmotion::Defensive;
		}
		else if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient &&
			(Handoff.bRecipientSameFaction || Handoff.bSpeakerInSameQuest))
		{
			OutLine = FString::Printf(
				TEXT("这正是%s急着要的东西！我做不了主收下，你赶紧拿去交给%s吧。"),
				*Handoff.RecipientDisplayName, *Handoff.RecipientDisplayName);
			OutMood = ECWEmotion::Cooperative;
		}
		else
		{
			OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID,
				FString::Printf(TEXT("Present_%s"), *ItemID.ToString()), RelScore, NPC->DialogueState,
				TEXT("把东西拿来我仔细瞧瞧。"));
		}
	}

	if (UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr)
	{
		const FName EvClaimKey(*FString::Printf(TEXT("Belief.Presented.%s"), *ItemID.ToString()));
		StrategySvc->NotifyPlayerClaimOrEvidence(NPC->NPCID, EvClaimKey, TEXT("true"), 0.9f, ItemID,
			FString::Printf(TEXT("Player presented %s to %s"), *ItemID.ToString(), *NPC->NPCID.ToString()));
	}
	return true;
}

bool UCWDialogueSession::TryDeliverProactiveGiftOnOpen(
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg,
	FString& InOutOpeningLine)
{
	UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!NPC || !World || !GM || !GM->WorldSimulation || !Cog || !Cog->HasActiveDealProposal()) { return false; }
	const FCWDealProposal Proposal = Cog->ActiveDealProposal;
	if (Proposal.PlayerGives.Num() > 0 || Proposal.NPCOffers.Num() == 0) { return false; }
	FString FailReason;
	if (!UCWWorldActionService::ExecuteDealProposal(World, Proposal, NPC, FailReason)) { return false; }
	TArray<FString> GiftNames;
	for (const FCWContentInteractionEffect& Offer : Proposal.NPCOffers)
	{
		const FName ItemKey = Offer.KeyOrItemID.IsNone() ? Offer.TargetID : Offer.KeyOrItemID;
		if (!ItemKey.IsNone())
		{
			const FString Name = Reg ? Reg->ResolveEntityDisplayName(ItemKey) : ItemKey.ToString();
			GiftNames.Add(Offer.IntValue > 1 ? FString::Printf(TEXT("%s×%d"), *Name, Offer.IntValue) : Name);
		}
	}
	const FString GiftListStr = FString::Join(GiftNames, TEXT("、"));
	const FString Summary = Cog->ActiveDealTerms.TrimStartAndEnd();
	Cog->ActiveDealTerms.Empty();
	Cog->ActiveDealProposal = FCWDealProposal();
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();

	FCWSemanticEntry DealFact;
	DealFact.EntryID = FName(*FString::Printf(TEXT("Fact.DealCompleted.Gift_%s"), *NPC->NPCID.ToString()));
	DealFact.PayloadType = ECWPayloadType::WorldFact;
	DealFact.DisplayName = FText::FromString(Summary.IsEmpty() ? GiftListStr : Summary);
	GM->WorldSimulation->AddGlobalFact(DealFact);

	if (!GiftListStr.IsEmpty() && !InOutOpeningLine.Contains(GiftNames[0]))
	{
		const FString SpokenGift = !Summary.IsEmpty()
			? FString::Printf(TEXT("「%s，你收好。」"), *Summary)
			: FString::Printf(TEXT("「这份%s算是我的一点心意，你收好。」"), *GiftListStr);
		InOutOpeningLine = InOutOpeningLine.IsEmpty() ? SpokenGift : FString::Printf(TEXT("%s\n%s"), *InOutOpeningLine, *SpokenGift);
	}
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			const FString NPCDisplay = !NPC->DisplayName.IsEmpty() ? NPC->DisplayName.ToString() : NPC->NPCID.ToString();
			HUD->ShowNotification(FString::Printf(TEXT("【%s 主动赠予】%s"), *NPCDisplay, *GiftListStr), FLinearColor(0.96f, 0.84f, 0.35f), 4.0f);
		}
	}
	UE_LOG(LogCW, Display, TEXT("[DialogueSession] NPC 主动赠予已交付: %s -> %s"), *NPC->NPCID.ToString(), *GiftListStr);
	return true;
}

bool UCWDialogueSession::ExecuteDealTerms(
	const FCWDialogueChoice& Choice,
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg,
	FString& OutLine,
	ECWEmotion& OutMood)
{
	if (!NPC || !GM || !GM->WorldSimulation || !GM->WorldState) { return false; }
	UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();
	const FString AcceptedTerms = !SessionDealTerms.IsEmpty() ? SessionDealTerms : (Cog ? Cog->ActiveDealTerms : FString());
	const FCWDealProposal EffectiveProposal = SessionDealProposal.IsValidProposal() ? SessionDealProposal : (Cog ? Cog->ActiveDealProposal : FCWDealProposal());
	const int32 AgreedCost = Choice.EffectiveCoinCost;
	const FName PlayerInv(TEXT("Player_Inventory"));
	const bool bPaysCoins = AgreedCost > 0 || EffectiveProposal.PlayerGives.ContainsByPredicate([](const FCWContentInteractionEffect& E) { return E.KeyOrItemID == FName(TEXT("Item_PlayerCoins")) || E.TargetID == FName(TEXT("Item_PlayerCoins")); });
	FString DealTradeReject;
	if (bPaysCoins && CWDialogueHelper::IsBarterMerchantNPC(Reg, NPC->NPCID) && !GM->WorldSimulation->CanMerchantTradeWithPlayer(NPC->NPCID, DealTradeReject)) { OutLine = DealTradeReject; OutMood = ECWEmotion::Hostile; return true; }
	bool bDealSettled = true;
	const bool bIsFreeGift = EffectiveProposal.IsValidProposal() && EffectiveProposal.PlayerGives.Num() == 0;
	if (EffectiveProposal.IsValidProposal())
	{
		FString DealFailReason;
		if (!UCWWorldActionService::ExecuteDealProposal(World, EffectiveProposal, NPC, DealFailReason))
		{
			OutLine = DealFailReason.IsEmpty() ? TEXT("你手头缺约定的东西，这交易没法成。") : DealFailReason;
			OutMood = ECWEmotion::Defensive;
			bDealSettled = false;
		}
	}
	else if (AgreedCost > 0 &&
		!GM->WorldSimulation->RemoveItemStack(PlayerInv, FName(TEXT("Item_PlayerCoins")), AgreedCost))
	{
		OutLine = TEXT("银币不够，这条件没得谈。");
		OutMood = ECWEmotion::Defensive;
		bDealSettled = false;
	}

	if (bDealSettled)
	{
		FCWSemanticEntry DealFact;
		DealFact.EntryID = FName(*FString::Printf(
			TEXT("Fact.DealCompleted.Deal_Dynamic_%s"),
			*NPC->NPCID.ToString()));
		DealFact.PayloadType = ECWPayloadType::WorldFact;
		DealFact.DisplayName = FText::FromString(AcceptedTerms);
		GM->WorldSimulation->AddGlobalFact(DealFact);
		GM->WorldSimulation->SetEntityStateFlag(
			NPC->NPCID,
			FName(TEXT("DealTermsAccepted")),
			TEXT("true"));
		SessionDealTerms.Empty();
		SessionDealProposal = FCWDealProposal();
		if (Cog)
		{
			Cog->ActiveDealTerms.Empty();
			Cog->ActiveDealProposal = FCWDealProposal();
		}
		OutLine = bIsFreeGift
			? TEXT("【心意已收下】对方将这份回馈郑重交到了你手里。")
			: (Reg
				? Reg->GetMetadataString(FName(TEXT("Notify.DealAccepted")), TEXT("【条款达成】对方接受了你的回应，交易已由单写者落账。"))
				: TEXT("【条款达成】对方接受了你的回应，交易已由单写者落账。"));
		OutMood = ECWEmotion::Cooperative;
		UE_LOG(LogCW, Display, TEXT("[DialogueSession] 动态条款已落账: %s (NPC=%s, Cost=%d, Gift=%d)"),
			*DealFact.EntryID.ToString(), *NPC->NPCID.ToString(), AgreedCost, bIsFreeGift ? 1 : 0);
	}
	return bDealSettled;
}

bool UCWDialogueSession::ExecuteCapabilityAction(
	const FCWDialogueChoice& Choice,
	const FString& ChoiceIDStr,
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg,
	int32 RelScore,
	FString& OutLine,
	ECWEmotion& OutMood)
{
	if (!NPC)
	{
		return false;
	}

	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_AnalyzeSubstance")) && GM && GM->WorldSimulation && GM->WorldState)
	{
		const FString PlayerKeyStr = Reg ? Reg->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey")) : FString();
		const FString SelfKeyStr = Reg ? Reg->GetMetadataString(TEXT("AnalyzedPoisonSelfBeliefKey")) : FString();
		const FName PlayerBeliefKey = PlayerKeyStr.IsEmpty() ? FName(TEXT("Belief.Player.AnalyzedSubstance")) : FName(*PlayerKeyStr);
		const FName SelfBeliefKey = SelfKeyStr.IsEmpty() ? FName(*FString::Printf(TEXT("Belief.%s.ConfirmedSubstance"), *NPC->NPCID.ToString())) : FName(*SelfKeyStr);
		GM->WorldSimulation->SetIsolatedNPCBelief(FName(TEXT("Player")), PlayerBeliefKey, TEXT("true"), 1.0f, ECWBeliefSource::PhysicalInspection, NPC->NPCID);
		GM->WorldSimulation->SetIsolatedNPCBelief(NPC->NPCID, SelfBeliefKey, TEXT("true"), 1.0f, ECWBeliefSource::PhysicalInspection, NPC->NPCID);
		OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID, TEXT("Service_AnalyzeSubstance"), RelScore, NPC->DialogueState, TEXT("我已经化验完毕，确认了样本里的异常成分。"));
		OutMood = ECWEmotion::Cooperative;
		return true;
	}

	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_PayBounty"))) { return CWDialogueHelper::TryExecutePayBountyAction(GM, Reg, NPC, OutLine, OutMood); }
	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_SurrenderBounty"))) { return CWDialogueHelper::TryExecuteSurrenderBountyAction(GM, Reg, NPC, OutLine, OutMood); }
	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_OpenTrade")))
	{
		if (World)
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					if (HUD->OpenTrade(NPC))
					{
						OutLine = TEXT("请看货架，银币不够也可以拿手头的物件折抵。");
						OutMood = ECWEmotion::Cooperative;
						return true;
					}
				}
			}
		}
		OutLine = TEXT("眼下不便开市交易。");
		OutMood = ECWEmotion::Defensive;
		return true;
	}
	if (ChoiceIDStr.StartsWith(TEXT("Dyn_Action_BuyItem_")) && GM && GM->WorldSimulation && Reg)
	{
		FString BarterRejectReason;
		const bool bCanBarter = GM->WorldSimulation->CanMerchantTradeWithPlayer(NPC->NPCID, BarterRejectReason);
		if (bCanBarter) { OutLine = TEXT("买卖请直接看货架，银币不够也能拿手头物件折抵。"); OutMood = ECWEmotion::Calm; return false; }
		if (CWDialogueHelper::IsBarterMerchantNPC(Reg, NPC->NPCID)) { OutLine = BarterRejectReason.IsEmpty() ? TEXT("眼下不便与你交易。") : BarterRejectReason; OutMood = ECWEmotion::Defensive; return false; }
		const FName OfferItemID(*ChoiceIDStr.RightChop(FString(TEXT("Dyn_Action_BuyItem_")).Len()));
		const FCWSceneNPCSpec* TradeSpec = Reg->FindNPCSpec(NPC->NPCID);
		const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(OfferItemID);
		const int32 ConfiguredCost = TradeSpec ? TradeSpec->ItemOrServiceCoinCost.FindRef(OfferItemID) : 0;
		const int32 BuyCost = (Choice.EffectiveCoinCost > 0) ? Choice.EffectiveCoinCost : ConfiguredCost;
		if (!ItemSpec || BuyCost <= 0)
		{
			OutLine = TEXT("眼下我这里没这件货。");
			OutMood = ECWEmotion::Defensive;
			return false;
		}
		const FName PocketID = NPC->GetPocketContainerID();
		const FName BoughtFactID(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *NPC->NPCID.ToString(), *OfferItemID.ToString()));
		const int32 PocketStock = GM->WorldState ? GM->WorldState->GetItemCount(PocketID, OfferItemID) : 0;
		if (PocketStock <= 0 && GM->WorldState && GM->WorldState->HasGlobalFact(BoughtFactID))
		{
			OutLine = TEXT("这件货已经卖给你了，眼下没有余货。");
			OutMood = ECWEmotion::Calm;
			return false;
		}
		if (GM->WorldSimulation->MoveItem(FName(TEXT("Player_Inventory")), PocketID, FName(TEXT("Item_PlayerCoins")), BuyCost, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true))
		{
			bool bDelivered = true;
			if (PocketStock >= 1)
			{
				bDelivered = GM->WorldSimulation->MoveItem(PocketID, FName(TEXT("Player_Inventory")), OfferItemID, 1, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true);
			}
			else
			{
				GM->WorldSimulation->AddItemStack(
					FName(TEXT("Player_Inventory")),
					FCWItemStack(OfferItemID, 1, false, FName(TEXT("Player")), ItemSpec->UnitWeight, ItemSpec->UnitValue));
			}
			if (!bDelivered)
			{
				GM->WorldSimulation->MoveItem(PocketID, FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")), BuyCost, false, NPC->NPCID, /*bAuthorizedTransfer=*/true);
				OutLine = TEXT("这件货眼下没能交割妥当，银币已原数退还。");
				OutMood = ECWEmotion::Defensive;
				return false;
			}
			FCWSemanticEntry BoughtFact;
			BoughtFact.EntryID = BoughtFactID;
			BoughtFact.DisplayName = FText::FromString(FString::Printf(TEXT("向%s购得%s"), *NPC->NPCID.ToString(), *OfferItemID.ToString()));
			GM->WorldSimulation->AddGlobalFact(BoughtFact);
			const FString ItemName = ItemSpec->DisplayName.IsEmpty() ? OfferItemID.ToString() : ItemSpec->DisplayName;
			OutLine = CWDialogueHelper::QueryRuleLineSafe(
				GM, NPC->NPCID, FString::Printf(TEXT("Trade_%s"), *OfferItemID.ToString()), RelScore, NPC->DialogueState,
				FString::Printf(TEXT("银货两讫，这件「%s」你收好。"), *ItemName));
			const FString BuyReceipt = FString::Printf(TEXT("支付 %d 银币 · 获得 %s"), BuyCost, *ItemName);
			OutLine += FString::Printf(TEXT("\n（账本结算：%s）"), *BuyReceipt);
			if (World)
			{
				if (APlayerController* PC = World->GetFirstPlayerController())
				{
					if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
					{
						HUD->ShowNotification(FString::Printf(TEXT("【交易成交】%s"), *BuyReceipt), FLinearColor(0.96f, 0.84f, 0.35f), 4.0f);
					}
				}
			}
			OutMood = ECWEmotion::Cooperative;
			return true;
		}
		OutLine = TEXT("你身上的银币不够，这笔买卖做不成。");
		OutMood = ECWEmotion::Defensive;
		return false;
	}

	if (ChoiceIDStr.StartsWith(TEXT("Dyn_Action_InspectTarget_")))
	{
		const FName SuspectID(*ChoiceIDStr.RightChop(FString(TEXT("Dyn_Action_InspectTarget_")).Len()));
		UCWTwoBeatExecutionService::StartTwoBeatActionForNPC(World, NPC, ECWTwoBeatActionType::InspectTarget, SuspectID, OutLine);
		OutMood = ECWEmotion::Alert;
		return true;
	}

	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_ProvokeRival")) && GM && GM->WorldSimulation)
	{
		ChoicesTaken.Add(Choice.ChoiceID);
		const FString ProvokeRuleKey = Reg ? Reg->GetMetadataString(TEXT("ProvokeRivalRuleKey"), TEXT("Action_ClaimReceived")) : TEXT("Action_ClaimReceived");
		const FName ProvokeBeliefKey = Reg ? FName(*Reg->GetMetadataString(TEXT("ProvokeRivalBeliefKey"), TEXT("Belief.Rival.LawTargetsCargo"))) : FName(TEXT("Belief.Rival.LawTargetsCargo"));
		OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID, ProvokeRuleKey, RelScore, NPC->DialogueState, TEXT("他们真敢动我的货？走着瞧！"));
		OutMood = ECWEmotion::Hostile;
		FName LawNPCID;
		if (Reg)
		{
			for (const TPair<FName, FCWSceneNPCSpec>& Pair : Reg->GetNPCSpecMap())
			{
				const FCWSceneNPCSpec& OtherSpec = Pair.Value;
				if (UCWCausalOntologyLibrary::GetNPCCapabilities(OtherSpec.NPCID).Contains(ECWNPCCapability::EnforceLaw))
				{
					LawNPCID = OtherSpec.NPCID;
					break;
				}
			}
		}
		if (!LawNPCID.IsNone())
		{
			GM->WorldSimulation->ModifyRelation(NPC->NPCID, LawNPCID, -60, false);
		}
		if (UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr)
		{
			StrategySvc->NotifyPlayerClaimOrEvidence(NPC->NPCID, ProvokeBeliefKey, TEXT("true"), 0.85f, NAME_None, TEXT("Player provoked rival against law authority"));
		}
		return true;
	}

	return false;
}
