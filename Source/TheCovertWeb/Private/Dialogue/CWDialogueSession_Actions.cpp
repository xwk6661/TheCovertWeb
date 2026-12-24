// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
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
		const int32 LiveBounty = GM->WorldState ? GM->WorldState->GetBounty(FName(TEXT("Player"))) : 0;
		if (LiveBounty > 0)
		{
			OutLine += FString::Printf(TEXT(" 另外，听说官府正挂着你的悬赏（%d 银币），自己小心些。"), LiveBounty);
			OutMood = ECWEmotion::Suspicious;
		}
		if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
		{
			const FString DealTerms = Cog->ActiveDealTerms.TrimStartAndEnd();
			if (!DealTerms.IsEmpty())
			{
				OutLine += FString::Printf(TEXT(" 至于刚才说的条件依旧作数：%s"), *DealTerms);
			}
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
		const float PriceMult = (GM && GM->WorldState)
			? CWDialogueHelper::ResolveZonePriceMultiplier(GM->WorldState, ZoneID)
			: 1.0f;
		if (!ZoneLabel.IsEmpty())
		{
			if (PriceMult > 1.05f)
			{
				Segments.Add(FString::Printf(TEXT("眼下%s风声紧得很，盘查严、行市也比平日贵出不少。"), *ZoneLabel));
			}
			else
			{
				Segments.Add(FString::Printf(TEXT("%s这边表面看着平静，私底下各方人马都在互相提防。"), *ZoneLabel));
			}
		}

		const int32 PlayerBounty = (GM && GM->WorldState)
			? GM->WorldState->GetBounty(FName(TEXT("Player")))
			: 0;
		if (PlayerBounty > 0)
		{
			Segments.Add(FString::Printf(TEXT("听说官府正挂着你的悬赏（%d 银币），说话办事最好留个心眼。"), PlayerBounty));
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
						ActiveRelatedSeg = FString::Printf(TEXT("最近商路上都在议论「%s」，你若想插手，可得先摸清实据。"), *QSpec.Title);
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
						Segments.Add(FString::Printf(TEXT("最近商路上都在议论「%s」，你若想插手，可得先摸清实据。"), *QTitle));
					}
				}
			}
		}

		if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
		{
			const FString DealTerms = Cog->ActiveDealTerms.TrimStartAndEnd();
			if (!DealTerms.IsEmpty())
			{
				Segments.Add(FString::Printf(TEXT("至于刚才说的条件依旧作数：%s"), *DealTerms));
			}
		}

		if (Segments.Num() > 0)
		{
			OutLine = FString::Printf(TEXT("「%s」"), *FString::Join(Segments, TEXT(" ")));
		}
		else
		{
			OutLine = TEXT("「这一带近来风声不算太平，各方都在盯着商路与码头的动静，有实据再细谈吧。」");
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
	if (!Reg || !NPC)
	{
		return false;
	}
	ChoicesTaken.Add(Choice.ChoiceID);
	if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPC->NPCID))
	{
		for (const FCWContentDialogueAnchorSpec& Anchor : Spec->KeyAnchors)
		{
			if (Anchor.AnchorID == AnchorID)
			{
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
	if (!QuestWeb || !GM || !GM->WorldSimulation)
	{
		return false;
	}
	bool bSkillPassed = true;
	if (QuestWeb->ExecuteHookSelection(HookID, FName(TEXT("Player")), GM->WorldSimulation, PlayerStats, OutLine, bSkillPassed))
	{
		OutMood = bSkillPassed ? ECWEmotion::Cooperative : ECWEmotion::Defensive;
		if (bSkillPassed)
		{
			FString RuleNotification;
			FLinearColor RuleColor = FLinearColor::White;
			float RuleDuration = 0.0f;
			UCWWorldActionService::HandleDialogueWorldEvent(
				World,
				HookID,
				NPC,
				CachedPlayer.Get(),
				NAME_None,
				RuleNotification,
				RuleColor,
				RuleDuration,
				Choice.EffectiveCoinCost);
			if (!RuleNotification.IsEmpty())
			{
				UE_LOG(LogCW, Display, TEXT("[DialogueSession] Hook %s 规则交割: %s"),
					*HookID.ToString(), *RuleNotification);
			}
			// 任务交互钩子办结后（旧信念清理由 QuestFrames[].BeliefUpdatesOnResolve 数据驱动完成），
			// 向当事人及同阵营近邻写入 HookCompleted 局部认知，推进认知纪元并后台预烘焙下次对话
			if (NPC)
			{
				const FName HookBeliefKey(*FString::Printf(TEXT("Belief.HookCompleted.%s"), *HookID.ToString()));
				const FString BeliefVal = TEXT("completed");
				UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr;
				GM->WorldSimulation->SetIsolatedNPCBelief(NPC->NPCID, HookBeliefKey, BeliefVal, 1.0f, ECWBeliefSource::DirectWitness, FName(TEXT("Player")));
				if (UCWNPCCognitiveComponent* NPCCog = NPC->GetCognitiveComponent())
				{
					NPCCog->IncrementEpoch(TEXT("HookCompleted"));
				}
				if (StrategySvc)
				{
					StrategySvc->PrebakeDialogueForNPC(NPC, NAME_None, TEXT("HookCompleted"));
				}
				const FGameplayTag MyFaction = NPC->SpecialStats ? NPC->SpecialStats->FactionTag : FGameplayTag();
				if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
				{
					TArray<ACWNPCCharacter*> Nearby;
					Spatial->QueryNPCsInRadius(NPC->GetActorLocation(), 950.0f, Nearby, true);
					for (ACWNPCCharacter* Ally : Nearby)
					{
						if (!Ally || Ally == NPC || Ally->IsDead())
						{
							continue;
						}
						const bool bSameFaction = MyFaction.IsValid() && Ally->SpecialStats && Ally->SpecialStats->FactionTag == MyFaction;
						if (bSameFaction)
						{
							GM->WorldSimulation->SetIsolatedNPCBelief(Ally->NPCID, HookBeliefKey, BeliefVal, 1.0f, ECWBeliefSource::DirectWitness, NPC->NPCID);
							if (UCWNPCCognitiveComponent* AllyCog = Ally->GetCognitiveComponent())
							{
								AllyCog->IncrementEpoch(TEXT("AllyHookCompleted"));
							}
							if (StrategySvc)
							{
								StrategySvc->PrebakeDialogueForNPC(Ally, NAME_None, TEXT("AllyHookCompleted"));
							}
						}
					}
				}
			}
		}
		return true;
	}
	return false;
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

	const FName PassItemID = Reg ? FName(*Reg->GetMetadataString(TEXT("OfficialPassItemID"), TEXT("Item_RoyalPass"))) : FName(TEXT("Item_RoyalPass"));
	const FName BlackmailRewardID = Reg ? FName(*Reg->GetMetadataString(TEXT("BlackmailRewardItemID"), TEXT("Item_BlackmailReward"))) : FName(TEXT("Item_BlackmailReward"));
	const FName RivalRewardID = Reg ? FName(*Reg->GetMetadataString(TEXT("RivalRewardItemID"), TEXT("Item_StableKey"))) : FName(TEXT("Item_StableKey"));
	const FName InspectPoisonKey = Reg ? FName(*Reg->GetMetadataString(TEXT("InspectPoisonBeliefKey"), TEXT("Belief.Law.SuspectsPoison"))) : FName(TEXT("Belief.Law.SuspectsPoison"));

	if (NPCCaps.Contains(ECWNPCCapability::EnforceLaw) && bIsFake && GM && GM->WorldState && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->RemoveItemStack(PlayerInv, ItemID, 1))
		{
			OutLine = TEXT("你身上并没有这件物证。");
			return false;
		}
		const bool bSuspectsPoison = !InspectPoisonKey.IsNone() && GM->WorldState->IsNPCBeliefTrue(NPC->NPCID, InspectPoisonKey);
		if (bSuspectsPoison)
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
	else if (NPCCaps.Contains(ECWNPCCapability::EnforceLaw) && bIsOfficialSeal && bIsHighValue && GM && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->MoveItem(PlayerInv, NPC->GetPocketContainerID(), ItemID, 1))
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
	else if (NPCCaps.Contains(ECWNPCCapability::BlackmailTarget) && (bIsSmugglingRecord || (bIsOfficialSeal && bIsHighValue)) && GM && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->MoveItem(PlayerInv, NPC->GetPocketContainerID(), ItemID, 1))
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
	else if (NPCCaps.Contains(ECWNPCCapability::HostileRival) && ((bIsOfficialSeal && bIsHighValue) || bIsDecoy) && GM && GM->WorldSimulation)
	{
		if (!GM->WorldSimulation->MoveItem(PlayerInv, NPC->GetPocketContainerID(), ItemID, 1))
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

bool UCWDialogueSession::ExecuteClaim(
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
	ChoicesTaken.Add(Choice.ChoiceID);
	const FString Prefix = FString::Printf(TEXT("Dyn_Claim_%s_"), *NPC->NPCID.ToString());
	const FName ClaimKey(*ChoiceIDStr.RightChop(Prefix.Len()));

	FString RuleTag = TEXT("Action_ClaimReceived");
	if (ClaimKey.ToString().EndsWith(TEXT("_CarriesContraband")))
	{
		RuleTag = Reg ? Reg->GetMetadataString(TEXT("SuspectContrabandRuleKey"), TEXT("Action_ClaimReceived")) : TEXT("Action_ClaimReceived");
	}
	else if (Reg)
	{
		for (const FCWContentInteractionRule& IR : Reg->GetAllInteractionRules())
		{
			if (IR.TriggerAction == FName(TEXT("Dyn_ClaimCandidate")) && IR.TargetID == ClaimKey && !IR.FeedbackRuleKey.IsNone())
			{
				RuleTag = IR.FeedbackRuleKey.ToString();
				break;
			}
		}
	}

	OutLine = CWDialogueHelper::QueryRuleLineSafe(
		GM, NPC->NPCID, RuleTag, RelScore, NPC->DialogueState,
		TEXT("这说法倒有几分蹊跷，我亲自去核查！"));
	OutMood = ECWEmotion::Suspicious;

	if (UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr)
	{
		StrategySvc->NotifyPlayerClaimOrEvidence(NPC->NPCID, ClaimKey, TEXT("true"), 0.75f, NAME_None,
			FString::Printf(TEXT("Player claimed %s to %s"), *ClaimKey.ToString(), *NPC->NPCID.ToString()));
	}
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
	if (!NPC || !GM || !GM->WorldSimulation || !GM->WorldState)
	{
		return false;
	}
	UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();
	const FString AcceptedTerms = Cog ? Cog->ActiveDealTerms : FString();
	const int32 AgreedCost = Choice.EffectiveCoinCost;
	const FName PlayerInv(TEXT("Player_Inventory"));

	bool bDealSettled = true;
	if (Cog && Cog->HasActiveDealProposal())
	{
		FString DealFailReason;
		if (!UCWWorldActionService::ExecuteDealProposal(World, Cog->ActiveDealProposal, NPC, DealFailReason))
		{
			OutLine = DealFailReason.IsEmpty() ? TEXT("你手头缺约定的东西，这交易没法成。") : DealFailReason;
			OutMood = ECWEmotion::Defensive;
			bDealSettled = false;
		}
		else
		{
			Cog->ActiveDealProposal = FCWDealProposal();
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
		if (Cog)
		{
			Cog->ActiveDealTerms.Empty();
		}
		ChoicesTaken.Add(Choice.ChoiceID);
		OutLine = Reg
			? Reg->GetMetadataString(FName(TEXT("Notify.DealAccepted")), TEXT("【条款达成】对方接受了你的回应，交易已由单写者落账。"))
			: TEXT("【条款达成】对方接受了你的回应，交易已由单写者落账。");
		OutMood = ECWEmotion::Cooperative;
		UE_LOG(LogCW, Display, TEXT("[DialogueSession] 动态条款已落账: %s (NPC=%s, Cost=%d)"),
			*DealFact.EntryID.ToString(), *NPC->NPCID.ToString(), AgreedCost);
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

	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_AnalyzePoison")) && GM && GM->WorldSimulation && GM->WorldState)
	{
		const FName PlayerBeliefKey = Reg ? FName(*Reg->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey"), TEXT("Belief.Player.PoisonIsAconite"))) : FName(TEXT("Belief.Player.PoisonIsAconite"));
		const FName SelfBeliefKey = Reg ? FName(*Reg->GetMetadataString(TEXT("AnalyzedPoisonSelfBeliefKey"), TEXT("Belief.Apothecary.ConfirmedPoison"))) : FName(TEXT("Belief.Apothecary.ConfirmedPoison"));
		GM->WorldSimulation->SetIsolatedNPCBelief(FName(TEXT("Player")), PlayerBeliefKey, TEXT("true"), 1.0f, ECWBeliefSource::PhysicalInspection, NPC->NPCID);
		GM->WorldSimulation->SetIsolatedNPCBelief(NPC->NPCID, SelfBeliefKey, TEXT("true"), 1.0f, ECWBeliefSource::PhysicalInspection, NPC->NPCID);
		OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID, TEXT("Service_AnalyzePoison"), RelScore, NPC->DialogueState, TEXT("我已经化验完毕，残渣里确有乌头碱毒素。"));
		OutMood = ECWEmotion::Cooperative;
		return true;
	}

	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_BuyLockpick")) && GM && GM->WorldSimulation)
	{
		const int32 BuyCost = Choice.EffectiveCoinCost > 0 ? Choice.EffectiveCoinCost : 25;
		if (GM->WorldSimulation->RemoveItemStack(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")), BuyCost))
		{
			GM->WorldSimulation->AddItemStack(FName(TEXT("Player_Inventory")), FCWItemStack(FName(TEXT("Item_LockpickSet")), 1, false, NPC->NPCID, 0.3f, 25));
			OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID, TEXT("Trade_BuyLockpick"), RelScore, NPC->DialogueState, TEXT("银货两讫，这副撬锁器具收好。"));
			OutMood = ECWEmotion::Cooperative;
			return true;
		}
		OutLine = TEXT("你身上的银币不够，这笔买卖做不成。");
		OutMood = ECWEmotion::Defensive;
		return false;
	}

	if (Choice.ChoiceID == FName(TEXT("Dyn_Action_OpenVent")) && GM && GM->WorldSimulation)
	{
		const int32 VentCost = Choice.EffectiveCoinCost > 0 ? Choice.EffectiveCoinCost : 15;
		if (GM->WorldSimulation->RemoveItemStack(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")), VentCost))
		{
			const FName VentUnlockedKey = Reg ? FName(*Reg->GetMetadataString(TEXT("VentUnlockedTruthKey"), TEXT("Truth.Vent.Unlocked"))) : FName(TEXT("Truth.Vent.Unlocked"));
			const FName VentGateID = Reg ? FName(*Reg->GetMetadataString(TEXT("VentGateID"), TEXT("Gate_EscapeVent"))) : FName(TEXT("Gate_EscapeVent"));
			GM->WorldSimulation->SetWorldTruth(VentUnlockedKey, TEXT("true"));
			GM->WorldSimulation->EmitEvent(FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Gate.Open")), false), NPC->NPCID, VentGateID, TEXT("{\"Reason\":\"DynAction\"}"));
			const FString VentRuleKey = Reg ? Reg->GetMetadataString(TEXT("VentAccessRuleKey"), TEXT("Access_CellarVent")) : TEXT("Access_CellarVent");
			OutLine = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID, VentRuleKey, RelScore, NPC->DialogueState, TEXT("铁栅的插销我已经松开了，动作利落些。"));
			OutMood = ECWEmotion::Cooperative;
			return true;
		}
		OutLine = TEXT("银币不够，我可不会白担这个风险。");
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
