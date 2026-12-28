// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

TArray<FCWDialogueChoice> UCWDialogueSession::GetAvailableChoices() const
{
	const FName TopMenu = GetCurrentMenuID();
	if (TopMenu.IsNone())
	{
		return BuildRootChoices();
	}
	if (TopMenu == SubmenuEvidenceActionsID)
	{
		return GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
	}
	const FString TopStr = TopMenu.ToString();
	if (TopStr.StartsWith(TEXT("Topic_")))
	{
		return BuildTopicChoices(FName(*TopStr.RightChop(6)));
	}
	if (TopStr.StartsWith(TEXT("Recovery_")))
	{
		return BuildRecoveryChoices(FName(*TopStr.RightChop(9)));
	}
	return BuildRootChoices();
}

TArray<FCWDialogueChoice> UCWDialogueSession::GetChoicesForMenuLevel(ECWDialogueMenuLevel Level) const
{
	if (Level == ECWDialogueMenuLevel::EvidenceAndActions)
	{
		TArray<FCWDialogueChoice> Secondary = BuildSecondaryActionChoices();

		FCWDialogueChoice BackChoice;
		BackChoice.ChoiceID = SubmenuBackID;
		BackChoice.ChoiceText = FText::FromString(TEXT("返回上级对话选项"));
		BackChoice.bIsSubmenuNavigation = true;
		Secondary.Add(BackChoice);
		return Secondary;
	}

	return BuildRootChoices();
}

TArray<UCWDialogueSession::FCWDialogueTopicEntry> UCWDialogueSession::CollectActiveTopicsForNPC() const
{
	TArray<FCWDialogueTopicEntry> Topics;
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC) { return Topics; }
	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	if (!WS || !Reg) { return Topics; }

	const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPC->NPCID);
	const FName MyFaction = Spec ? Spec->FactionTag : FName();
	const TArray<FCWDynamicInteractionHook> ActiveHooks = QuestWeb
		? QuestWeb->CollectActiveHooksForTarget(NPC->NPCID, WS, Reg)
		: TArray<FCWDynamicInteractionHook>();
	const UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();

	for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
	{
		const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
		if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active)
		{
			continue;
		}
		if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction))
		{
			continue;
		}
		const bool bHasHook = ActiveHooks.ContainsByPredicate([&QSpec](const FCWDynamicInteractionHook& H)
		{
			return H.QuestID == QSpec.QuestID;
		});
		const bool bHasAnchor = Spec && Spec->KeyAnchors.ContainsByPredicate([&QSpec](const FCWContentDialogueAnchorSpec& A)
		{
			return A.RelatedQuestID == QSpec.QuestID;
		});
		const bool bHasMicroNode = Cog && Cog->GetCachedMicroTree().Nodes.ContainsByPredicate([&QSpec](const FCWMicroTreeNode& N)
		{
			return !N.bConsumed && N.TopicQuestID == QSpec.QuestID;
		});
		if (bHasHook || bHasAnchor || bHasMicroNode || QSpec.InvolvedNPCs.Contains(NPC->NPCID))
		{
			FCWDialogueTopicEntry Entry;
			Entry.TopicID = QSpec.QuestID;
			Entry.Label = QSpec.Title.IsEmpty() ? QSpec.QuestID.ToString() : QSpec.Title;
			Topics.Add(MoveTemp(Entry));
		}
	}
	return Topics;
}

namespace CWDialogueChoicesDetail
{
	static void InspectLiveMicroTree(
		const ACWNPCCharacter* NPC,
		bool& bOutHasLiveMicroTree,
		bool& bOutHasLiveMicroAsk,
		TSet<FName>& OutCommitCoveredItems)
	{
		bOutHasLiveMicroTree = false;
		bOutHasLiveMicroAsk = false;
		OutCommitCoveredItems.Reset();
		const UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
		if (!Cog || !Cog->GetCachedMicroTree().HasNodes()) { return; }
		bOutHasLiveMicroTree = true;
		for (const FCWMicroTreeNode& N : Cog->GetCachedMicroTree().Nodes)
		{
			if (N.bConsumed) { continue; }
			if (N.Kind == ECWMicroTreeNodeKind::Ask) { bOutHasLiveMicroAsk = true; }
			else if (N.Kind == ECWMicroTreeNodeKind::Commit)
			{
				if (!N.RequiredItemID.IsNone()) { OutCommitCoveredItems.Add(N.RequiredItemID); }
				for (const FCWMicroTreeEffect& E : N.OnSuccessEffects)
				{
					if (E.Op == ECWMicroTreePrimitiveOp::TransferItem && !E.ItemOrKeyID.IsNone())
					{
						OutCommitCoveredItems.Add(E.ItemOrKeyID);
					}
				}
			}
		}
	}
}

TArray<FCWDialogueChoice> UCWDialogueSession::BuildTopicChoices(FName TopicQuestID) const
{
	TArray<FCWDialogueChoice> Result;
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC || NPC->IsDead()) { return Result; }

	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	const FName NPCID = NPC->NPCID;
	if (CWDialogueHelper::IsHostileLocked(WS, Reg, NPC)) { return Result; }

	// 该话题下的微树打听项（抽屉 3）与拍板项（抽屉 4）
	bool bHasLiveMicroTree = false, bUnusedHasAsk = false;
	TSet<FName> MicroCommitCoveredItems;
	CWDialogueChoicesDetail::InspectLiveMicroTree(NPC, bHasLiveMicroTree, bUnusedHasAsk, MicroCommitCoveredItems);
	AppendMicroTreeChoices(Result, TopicQuestID);

	// 该话题下的活跃任务钩子（若已被实时微树拍板节点覆盖同一交付物，则去重不再双份并排显示）
	if (QuestWeb && WS)
	{
		const TArray<FCWDynamicInteractionHook> Hooks = QuestWeb->CollectActiveHooksForTarget(NPCID, WS, Reg);
		TSet<FString> SeenLabels;
		for (const FCWDynamicInteractionHook& Hook : Hooks)
		{
			if (!Hook.QuestID.IsNone() && Hook.QuestID != TopicQuestID) { continue; }
			if (bHasLiveMicroTree && !Hook.RequiredItemOrFactID.IsNone() && MicroCommitCoveredItems.Contains(Hook.RequiredItemOrFactID))
			{
				continue;
			}
			const FString LabelKey = Hook.PlayerOptionLabel.ToString().TrimStartAndEnd();
			if (!LabelKey.IsEmpty() && SeenLabels.Contains(LabelKey)) { continue; }
			SeenLabels.Add(LabelKey);
			FCWDialogueChoice HookChoice;
			HookChoice.ChoiceID = FName(*FString::Printf(TEXT("Hook_%s"), *Hook.HookID.ToString()));
			HookChoice.RequiredStatName = Hook.RequiredSkillName;
			HookChoice.SkillCheckDC = Hook.SkillCheckDC;
			HookChoice.bOneShot = Hook.bOneShot;
			HookChoice.ChoiceText = Hook.PlayerOptionLabel;
			const int32 HookBaseCoins = CWDialogueHelper::ResolveHookBaseCoinCost(Reg, NPCID, Hook.HookID);
			if (HookBaseCoins > 0)
			{
				HookChoice.RequiredMinCoins = HookBaseCoins;
				HookChoice.EffectiveCoinCost = HookBaseCoins;
			}
			Result.Add(MoveTemp(HookChoice));
		}
	}

	// 旧版 v1 静态锚点树：仅在无实时微树（离线/无头测试/冷启动兜底）时展示，杜绝与 v2 微树打听节点重复堆砌
	if (!bHasLiveMicroTree && Reg)
	{
		if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPCID))
		{
			for (const FCWContentDialogueAnchorSpec& Anchor : Spec->KeyAnchors)
			{
				if (Anchor.AnchorID.IsNone() || Anchor.RelatedQuestID != TopicQuestID) { continue; }
				const FName AnchorChoiceID(*FString::Printf(TEXT("Anchor_%s"), *Anchor.AnchorID.ToString()));
				if (Anchor.bOneShot && ChoicesTaken.Contains(AnchorChoiceID)) { continue; }
				if (Anchor.ConditionGroups.Num() > 0 &&
					!UCWQuestWebSubsystem::EvaluatePredicateGroups(Anchor.ConditionGroups, WS, NPCID, Reg))
				{
					continue;
				}
				FCWDialogueChoice AnchorChoice;
				AnchorChoice.ChoiceID = AnchorChoiceID;
				AnchorChoice.RequiredStatName = Anchor.RequiredSkillName;
				AnchorChoice.RequiredMinStatValue = Anchor.SkillCheckDC;
				AnchorChoice.SkillCheckDC = Anchor.SkillCheckDC;
				AnchorChoice.bOneShot = Anchor.bOneShot;
				AnchorChoice.ChoiceText = FText::FromString(Anchor.PlayerOptionLabel);
				Result.Add(MoveTemp(AnchorChoice));
			}
		}
	}

	FCWDialogueChoice BackChoice;
	BackChoice.ChoiceID = SubmenuBackID;
	BackChoice.ChoiceText = FText::FromString(TEXT("返回上级话题目录"));
	BackChoice.bIsSubmenuNavigation = true;
	Result.Add(MoveTemp(BackChoice));
	return Result;
}

TArray<FCWDialogueChoice> UCWDialogueSession::BuildRecoveryChoices(FName ParentNodeID) const
{
	TArray<FCWDialogueChoice> Result;
	ACWNPCCharacter* NPC = CachedNPC.Get();
	const UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!Cog) { return Result; }

	for (const FCWMicroTreeNode& Node : Cog->GetCachedMicroTree().Nodes)
	{
		if (Node.NodeID != ParentNodeID) { continue; }
		for (int32 i = 0; i < Node.OnFailRecoveryOptions.Num(); ++i)
		{
			const FCWMicroTreeRecoveryOption& Rec = Node.OnFailRecoveryOptions[i];
			FCWDialogueChoice Choice;
			Choice.ChoiceID = FName(*FString::Printf(TEXT("MicroRec_%s_%d"), *ParentNodeID.ToString(), i));
			Choice.ChoiceText = FText::FromString(Rec.PlayerText);
			Choice.RequiredItemID = Rec.RequiredItemID;
			Choice.RequiredMinCoins = Rec.RequiredMinCoins;
			Choice.EffectiveCoinCost = Rec.RequiredMinCoins;
			Choice.bIsExit = Rec.bIsExit && Rec.Effects.Num() == 0 && Rec.NPCResponse.IsEmpty();
			Choice.Channel = ECWInteractionChannel::Channel3_EvidenceLeverage;
			Result.Add(MoveTemp(Choice));
		}
		break;
	}

	FCWDialogueChoice BackChoice;
	BackChoice.ChoiceID = SubmenuBackID;
	BackChoice.ChoiceText = FText::FromString(TEXT("算了，换个话题"));
	BackChoice.bIsSubmenuNavigation = true;
	Result.Add(MoveTemp(BackChoice));
	return Result;
}

TArray<FCWDialogueChoice> UCWDialogueSession::BuildRootChoices() const
{
	TArray<FCWDialogueChoice> Result;
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC || NPC->IsDead())
	{
		return Result;
	}

	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	const FName NPCID = NPC->NPCID;

	const bool bHostileLocked = CWDialogueHelper::IsHostileLocked(WS, Reg, NPC);
	const int32 RootBounty = WS ? WS->GetBounty(FName(TEXT("Player"))) : 0;
	const bool bWantedAuthTop = WS && CWDialogueHelper::IsPlayerWanted(WS) && CWDialogueHelper::IsNPCAuthorityRole(Reg, NPC->RoleTags) && RootBounty > 0;

	// 抽屉 1（顶置紧急项）：通缉态权威角色直接置顶销案按钮
	if (bWantedAuthTop)
	{
		FCWDialogueChoice PayTop;
		PayTop.ChoiceID = FName(TEXT("Dyn_Action_PayBounty"));
		const FString PayFmt = Reg ? Reg->GetMetadataString(FName(TEXT("Dialogue.Wanted.PayBounty")), TEXT("[销案：缴纳 %d 枚银币消除通缉]")) : TEXT("[销案：缴纳 %d 枚银币消除通缉]");
		const FString BountyStr = FString::FromInt(RootBounty);
		PayTop.ChoiceText = FText::FromString(PayFmt.Contains(TEXT("%d")) ? PayFmt.Replace(TEXT("%d"), *BountyStr) : FString::Printf(TEXT("%s (%s)"), *PayFmt, *BountyStr));
		PayTop.RequiredMinCoins = RootBounty;
		PayTop.EffectiveCoinCost = RootBounty;
		Result.Add(MoveTemp(PayTop));

		CWDialogueHelper::AppendSurrenderBountyChoiceIfUnaffordable(WS, RootBounty, Result);
	}
	CWDialogueHelper::AppendOpenTradeChoiceIfEligible(GM, NPCID, bHostileLocked, Result);

	// 抽屉 2（话题目录）：当 NPC 同时关联 >=2 个活跃任务议题时，根菜单自动折叠为确定性话题入口（敌对翻脸时屏蔽）
	const TArray<FCWDialogueTopicEntry> ActiveTopics = bHostileLocked ? TArray<FCWDialogueTopicEntry>() : CollectActiveTopicsForNPC();
	const bool bUseTopicDirectory = (!bHostileLocked && ActiveTopics.Num() >= 2);
	if (!bHostileLocked)
	{
		if (bUseTopicDirectory)
		{
			for (const FCWDialogueTopicEntry& T : ActiveTopics)
			{
				FCWDialogueChoice TopicChoice;
				TopicChoice.ChoiceID = FName(*FString::Printf(TEXT("Topic_%s"), *T.TopicID.ToString()));
				TopicChoice.ChoiceText = FText::FromString(FString::Printf(TEXT("关于：%s…"), *T.Label));
				TopicChoice.bIsSubmenuNavigation = true;
				Result.Add(MoveTemp(TopicChoice));
			}
			// 未归属特定任务的微树选项仍直接展示
			AppendMicroTreeChoices(Result, NAME_None);
		}
		else
		{
			// 单话题或无话题时直接铺开抽屉 3（打听 ask）与抽屉 4（拍板 commit）
			AppendMicroTreeChoices(Result, NAME_None);
		}
	}

	bool bHasLiveMicroTree = false, bHasLiveMicroAsk = false;
	TSet<FName> MicroCommitCoveredItems;
	CWDialogueChoicesDetail::InspectLiveMicroTree(NPC, bHasLiveMicroTree, bHasLiveMicroAsk, MicroCommitCoveredItems);

	// 抽屉 1（常驻基础项）：敌对翻脸时自动屏蔽友好闲聊；已有实时微树打听节点时不再重复展示冗余的“探询近况”
	if (!bHostileLocked && !bHasLiveMicroAsk)
	{
		FCWDialogueChoice AskStatus;
		AskStatus.ChoiceID = FName(TEXT("Dyn_AskStatus"));
		AskStatus.ChoiceText = FText::FromString(TEXT("探询近况与当前局势"));
		Result.Add(MoveTemp(AskStatus));
	}

	// 旧版 v1 静态锚点树：仅在无实时微树（离线/无头测试/冷启动兜底）时展示，彻底消除新旧两套选项在同屏重影
	if (!bHasLiveMicroTree && Reg && !bHostileLocked)
	{
		auto IsAnchorQuestEnded = [WS](const FCWContentDialogueAnchorSpec& InAnchor) -> bool
		{
			if (InAnchor.RelatedQuestID.IsNone() || !WS) { return false; }
			if (const FCWQuestRuntimeState* QS = WS->FindQuestState(InAnchor.RelatedQuestID))
			{
				return QS->Lifecycle == ECWQuestLifecycle::Resolved || QS->Lifecycle == ECWQuestLifecycle::Failed;
			}
			return false;
		};
		if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPCID))
		{
			for (const FCWContentDialogueAnchorSpec& Anchor : Spec->KeyAnchors)
			{
				if (Anchor.AnchorID.IsNone() || IsAnchorQuestEnded(Anchor)) { continue; }
				if (bUseTopicDirectory && !Anchor.RelatedQuestID.IsNone()) { continue; }
				if (!Anchor.ParentAnchorID.IsNone())
				{
					bool bAncestorsValid = true;
					TSet<FName> VisitedAncestors;
					FName CursorParentID = Anchor.ParentAnchorID;
					while (!CursorParentID.IsNone() && !VisitedAncestors.Contains(CursorParentID))
					{
						VisitedAncestors.Add(CursorParentID);
						const FCWContentDialogueAnchorSpec* AncestorSpec = nullptr;
						for (const FCWContentDialogueAnchorSpec& Cand : Spec->KeyAnchors)
						{
							if (Cand.AnchorID == CursorParentID) { AncestorSpec = &Cand; break; }
						}
						if (!AncestorSpec) { break; }
						if (IsAnchorQuestEnded(*AncestorSpec) ||
							(AncestorSpec->ConditionGroups.Num() > 0 &&
							!UCWQuestWebSubsystem::EvaluatePredicateGroups(AncestorSpec->ConditionGroups, WS, NPCID, Reg)))
						{
							bAncestorsValid = false;
							break;
						}
						CursorParentID = AncestorSpec->ParentAnchorID;
					}
					if (!bAncestorsValid) { continue; }

					const FName ParentChoiceID(*FString::Printf(TEXT("Anchor_%s"), *Anchor.ParentAnchorID.ToString()));
					bool bParentUnlocked = ChoicesTaken.Contains(ParentChoiceID);
					if (!bParentUnlocked && WS)
					{
						for (const FCWContentDialogueAnchorSpec& ParentCand : Spec->KeyAnchors)
						{
							if (ParentCand.AnchorID == Anchor.ParentAnchorID && ParentCand.OnSelectPredicates.Num() > 0)
							{
								bool bHasFactPred = false;
								bool bAllFactsPresent = true;
								for (const FCWStructuredPredicate& Pred : ParentCand.OnSelectPredicates)
								{
									if (Pred.Op == ECWPredicateOp::GlobalFactPresent && !Pred.TagOrKey.IsNone())
									{
										bHasFactPred = true;
										if (!WS->HasGlobalFact(Pred.TagOrKey)) { bAllFactsPresent = false; break; }
									}
								}
								bParentUnlocked = bHasFactPred && bAllFactsPresent;
								break;
							}
						}
					}
					if (!bParentUnlocked) { continue; }
				}
				const FName AnchorChoiceID(*FString::Printf(TEXT("Anchor_%s"), *Anchor.AnchorID.ToString()));
				if (Anchor.bOneShot && ChoicesTaken.Contains(AnchorChoiceID)) { continue; }
				if (Anchor.ConditionGroups.Num() > 0 &&
					!UCWQuestWebSubsystem::EvaluatePredicateGroups(Anchor.ConditionGroups, WS, NPCID, Reg))
				{
					continue;
				}
				FCWDialogueChoice AnchorChoice;
				AnchorChoice.ChoiceID = AnchorChoiceID;
				AnchorChoice.RequiredStatName = Anchor.RequiredSkillName;
				AnchorChoice.RequiredMinStatValue = Anchor.SkillCheckDC;
				AnchorChoice.SkillCheckDC = Anchor.SkillCheckDC;
				AnchorChoice.bOneShot = Anchor.bOneShot;
				AnchorChoice.ChoiceText = FText::FromString(Anchor.PlayerOptionLabel);
				Result.Add(MoveTemp(AnchorChoice));
			}
		}
	}

	// 动态付费/议价条款（纯免费回馈已在 StartSession 主动递交）
	if (!bHostileLocked)
	{
		const FString DealTerms = SessionDealTerms.TrimStartAndEnd();
		const bool bIsFreeGift = SessionDealProposal.IsValidProposal() && SessionDealProposal.PlayerGives.Num() == 0;
		if (!DealTerms.IsEmpty() && !bIsFreeGift)
		{
			FCWDialogueChoice DealChoice;
			DealChoice.ChoiceID = FName(TEXT("Dyn_DealTerms_Accept"));
			DealChoice.bOneShot = true;
			FString Summary = (DealTerms.Len() > 36) ? (DealTerms.Left(36) + TEXT("…")) : DealTerms;
			int32 DirectCoinCost = 0;
			if (SessionDealProposal.IsValidProposal())
			{
				for (const FCWContentInteractionEffect& Give : SessionDealProposal.PlayerGives)
				{
					const FName GiveItem = Give.KeyOrItemID.IsNone() ? Give.TargetID : Give.KeyOrItemID;
					if (Give.EffectType == FName(TEXT("RemoveItem")) && GiveItem == FName(TEXT("Item_PlayerCoins")))
					{
						DirectCoinCost += FMath::Max(1, Give.IntValue);
					}
				}
			}
			else
			{
				DirectCoinCost = CWDialogueHelper::ParseCurrencyAmount(DealTerms);
			}
			const FString AcceptFormat = Reg
				? Reg->GetMetadataString(FName(TEXT("HUD.Dialogue.DealTerms.Accept")), TEXT("[回应条件：%s]"))
				: TEXT("[回应条件：%s]");
			DealChoice.ChoiceText = FText::FromString(AcceptFormat.Replace(TEXT("%s"), *Summary));
			if (DirectCoinCost > 0)
			{
				DealChoice.RequiredMinCoins = DirectCoinCost;
				DealChoice.EffectiveCoinCost = DirectCoinCost;
			}
			Result.Add(MoveTemp(DealChoice));
		}
	}

	// 任务钩子（当未折叠进抽屉 2 话题目录且未敌对翻脸时在根菜单展示；若实时微树拍板节点已覆盖同一交付物则去重，杜绝双按钮并排）
	if (!bHostileLocked && !bUseTopicDirectory && QuestWeb && WS)
	{
		const TArray<FCWDynamicInteractionHook> Hooks = QuestWeb->CollectActiveHooksForTarget(NPCID, WS, Reg);
		TSet<FString> SeenHookLabels;
		for (const FCWDynamicInteractionHook& Hook : Hooks)
		{
			if (bHasLiveMicroTree && !Hook.RequiredItemOrFactID.IsNone() && MicroCommitCoveredItems.Contains(Hook.RequiredItemOrFactID))
			{
				continue;
			}
			const FString LabelKey = Hook.PlayerOptionLabel.ToString().TrimStartAndEnd();
			if (!LabelKey.IsEmpty() && SeenHookLabels.Contains(LabelKey)) { continue; }
			SeenHookLabels.Add(LabelKey);
			FCWDialogueChoice HookChoice;
			HookChoice.ChoiceID = FName(*FString::Printf(TEXT("Hook_%s"), *Hook.HookID.ToString()));
			HookChoice.RequiredStatName = Hook.RequiredSkillName;
			HookChoice.RequiredMinStatValue = 0;
			HookChoice.SkillCheckDC = Hook.SkillCheckDC;
			HookChoice.bOneShot = Hook.bOneShot;
			HookChoice.ChoiceText = Hook.PlayerOptionLabel;
			const int32 HookBaseCoins = CWDialogueHelper::ResolveHookBaseCoinCost(Reg, NPCID, Hook.HookID);
			if (HookBaseCoins > 0)
			{
				HookChoice.RequiredMinCoins = HookBaseCoins;
				HookChoice.EffectiveCoinCost = HookBaseCoins;
			}
			Result.Add(MoveTemp(HookChoice));
		}
	}

	// 二级子菜单入口（常规买卖 / 出示物证 / 执法指证）
	const TArray<FCWDialogueChoice> SecondaryActions = BuildSecondaryActionChoices();
	if (SecondaryActions.Num() > 0)
	{
		FCWDialogueChoice SubmenuEntry;
		SubmenuEntry.ChoiceID = SubmenuEvidenceActionsID;
		SubmenuEntry.ChoiceText = FText::FromString(CWDialogueHelper::BuildSubmenuEntryLabel(SecondaryActions));
		SubmenuEntry.bIsSubmenuNavigation = true;
		Result.Add(MoveTemp(SubmenuEntry));
	}

	// 抽屉 1：离开对话
	FCWDialogueChoice LeaveChoice;
	LeaveChoice.ChoiceID = FName(TEXT("Topic_Leave"));
	LeaveChoice.ChoiceText = FText::FromString(TEXT("暂且告辞，稍后再谈"));
	LeaveChoice.bIsExit = true;
	Result.Add(MoveTemp(LeaveChoice));

	return Result;
}

TArray<FCWDialogueChoice> UCWDialogueSession::BuildSecondaryActionChoices() const
{
	TArray<FCWDialogueChoice> Secondary;
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC || NPC->IsDead())
	{
		return Secondary;
	}

	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const FName NPCID = NPC->NPCID;
	const FName PlayerInv(TEXT("Player_Inventory"));
	const bool bHostileLocked = CWDialogueHelper::IsHostileLocked(WS, Reg, NPC);

	// 1. 出示背包物证/信物（敌对翻脸时禁止出示友好物证）
	if (WS && !bHostileLocked)
	{
		if (const FCWItemStackContainer* PlayerBag = WS->FindContainer(PlayerInv))
		{
			const FCWSceneNPCSpec* PresentSpec = Reg ? Reg->FindNPCSpec(NPCID) : nullptr;
			const TArray<CWDialogueHelper::FCWItemHandoffInfo> ActiveHandoffs = (Reg)
				? CWDialogueHelper::ResolveAllActiveItemHandoffs(WS, Reg, NPCID, PresentSpec ? PresentSpec->FactionTag : FName())
				: TArray<CWDialogueHelper::FCWItemHandoffInfo>();
			TSet<FName> SeenItems;
			for (const FCWItemStack& Stk : PlayerBag->Stacks)
			{
				if (Stk.Count <= 0 || CWDialogueHelper::IsCurrencyItem(Reg, Stk.ItemID)) { continue; }
				if (!CWDialogueHelper::ShouldShowInPresentSubmenu(Reg, Stk.ItemID, ActiveHandoffs)) { continue; }
				if (SeenItems.Contains(Stk.ItemID)) { continue; }
				SeenItems.Add(Stk.ItemID);

				const FName ChoiceID(*FString::Printf(TEXT("Dyn_Present_%s_%s"), *NPCID.ToString(), *Stk.ItemID.ToString()));
				if (ChoicesTaken.Contains(ChoiceID)) { continue; }
				const FString DisplayName = Reg ? Reg->ResolveEntityDisplayName(Stk.ItemID) : Stk.ItemID.ToString();
				FCWDialogueChoice Pres;
				Pres.ChoiceID = ChoiceID;
				Pres.RequiredItemID = Stk.ItemID;
				Pres.ChoiceText = FText::FromString(FString::Printf(TEXT("[出示：%s]"), *DisplayName));
				Secondary.Add(MoveTemp(Pres));
			}
		}
	}

	// 2. NPC 能力服务、常规买卖（敌对翻脸时自动关闭买卖与友好服务）与执法指证动作
	const TArray<ECWNPCCapability> Caps = UCWCausalOntologyLibrary::GetEffectiveNPCCapabilities(NPCID, NPC->ActionRuleSet);
	if (!bHostileLocked && Caps.Contains(ECWNPCCapability::AnalyzeSubstance) && WS)
	{
		const FString ConfiguredKey = Reg ? Reg->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey")) : FString();
		const FName PlayerSubstanceBeliefKey = ConfiguredKey.IsEmpty()
			? FName(TEXT("Belief.Player.AnalyzedSubstance"))
			: FName(*ConfiguredKey);
		bool bHasUnknownOrToxic = false;
		if (const FCWItemStackContainer* PlayerBag = WS->FindContainer(PlayerInv))
		{
			for (const FCWItemStack& Stk : PlayerBag->Stacks)
			{
				if (Stk.Count > 0 && Reg && (Reg->ItemHasCausalTag(Stk.ItemID, TEXT("UnknownSubstance")) || Reg->ItemHasCausalTag(Stk.ItemID, TEXT("Toxic"))))
				{
					bHasUnknownOrToxic = true;
					break;
				}
			}
		}
		if (bHasUnknownOrToxic && !WS->HasPlayerKnowledge(PlayerSubstanceBeliefKey) && !WS->IsNPCBeliefTrue(FName(TEXT("Player")), PlayerSubstanceBeliefKey))
		{
			FCWDialogueChoice Svc;
			Svc.ChoiceID = FName(TEXT("Dyn_Action_AnalyzeSubstance"));
			Svc.ChoiceText = FText::FromString(FString::Printf(TEXT("[委托检验：请%s化验未知样本成分]"), *NPC->DisplayName.ToString()));
			Secondary.Add(MoveTemp(Svc));
		}
	}

	FString BarterCheckReject;
	const bool bHasBarterShop = (GM && GM->WorldSimulation && GM->WorldSimulation->CanMerchantTradeWithPlayer(NPCID, BarterCheckReject));
	const bool bIsBarterMerchant = CWDialogueHelper::IsBarterMerchantNPC(Reg, NPCID);
	if (!bHostileLocked && !bHasBarterShop && !bIsBarterMerchant && Caps.Contains(ECWNPCCapability::TradeTools) && WS && Reg)
	{
		if (const FCWSceneNPCSpec* TradeSpec = Reg->FindNPCSpec(NPCID))
		{
			for (const TPair<FName, int32>& CostPair : TradeSpec->ItemOrServiceCoinCost)
			{
				const FName OfferItemID = CostPair.Key;
				const int32 BaseCost = CostPair.Value;
				if (OfferItemID.IsNone() || BaseCost <= 0) { continue; }
				const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(OfferItemID);
				if (!ItemSpec) { continue; }
				bool bSoldByQuestHook = false;
				for (const FCWContentInteractionRule& IR : Reg->GetAllInteractionRules())
				{
					if (!IR.TriggerAction.ToString().StartsWith(TEXT("Hook_"))) { continue; }
					if (!IR.ActorNPCID.IsNone() && IR.ActorNPCID != NPCID) { continue; }
					for (const FCWContentInteractionEffect& Eff : IR.Effects)
					{
						const FName EffItem = Eff.KeyOrItemID.IsNone() ? Eff.TargetID : Eff.KeyOrItemID;
						if ((Eff.EffectType == FName(TEXT("AddItem")) || Eff.EffectType == FName(TEXT("GiveItem"))) && EffItem == OfferItemID)
						{
							bSoldByQuestHook = true;
							break;
						}
					}
					if (bSoldByQuestHook) { break; }
				}
				if (bSoldByQuestHook) { continue; }
				if (CWDialogueHelper::IsPlayerWanted(WS) && CWDialogueHelper::IsNPCAuthorityRole(Reg, NPC->RoleTags)) { continue; }
				const bool bIsConsumable = (ItemSpec->Category == ECWItemCategory::Consumable);
				if (!bIsConsumable && WS->HasItem(PlayerInv, OfferItemID, 1)) { continue; }
				FCWDialogueChoice BuyChoice;
				BuyChoice.ChoiceID = FName(*FString::Printf(TEXT("Dyn_Action_BuyItem_%s"), *OfferItemID.ToString()));
				const FString ItemName = ItemSpec->DisplayName.IsEmpty() ? OfferItemID.ToString() : ItemSpec->DisplayName;
				BuyChoice.ChoiceText = FText::FromString(FString::Printf(TEXT("[交易：花 %d 枚银币购买%s]"), BaseCost, *ItemName));
				BuyChoice.RequiredMinCoins = BaseCost;
				BuyChoice.EffectiveCoinCost = BaseCost;
				Secondary.Add(MoveTemp(BuyChoice));
			}
		}
	}

	if (WS && CWDialogueHelper::IsNPCAuthorityRole(Reg, NPC->RoleTags) && !CWDialogueHelper::IsPlayerWanted(WS))
	{
		const int32 Bounty = WS->GetBounty(FName(TEXT("Player")));
		if (Bounty > 0)
		{
			FCWDialogueChoice PayChoice;
			PayChoice.ChoiceID = FName(TEXT("Dyn_Action_PayBounty"));
			const FString PayFmt = Reg
				? Reg->GetMetadataString(FName(TEXT("Dialogue.Wanted.PayBounty")), TEXT("[销案：缴纳 %d 枚银币消除通缉]"))
				: TEXT("[销案：缴纳 %d 枚银币消除通缉]");
			const FString BountyStr = FString::FromInt(Bounty);
			PayChoice.ChoiceText = FText::FromString(PayFmt.Contains(TEXT("%d"))
				? PayFmt.Replace(TEXT("%d"), *BountyStr)
				: FString::Printf(TEXT("%s (%s)"), *PayFmt, *BountyStr));
			PayChoice.RequiredMinCoins = Bounty;
			PayChoice.EffectiveCoinCost = Bounty;
			Secondary.Add(MoveTemp(PayChoice));

			CWDialogueHelper::AppendSurrenderBountyChoiceIfUnaffordable(WS, Bounty, Secondary);
		}
	}

	if (!bHostileLocked && Caps.Contains(ECWNPCCapability::EnforceLaw) && Reg &&
		(!NPC->ActionRuleSet || NPC->ActionRuleSet->IsVerbAllowed(ECWTwoBeatActionType::InspectTarget)))
	{
		for (const TPair<FName, FCWSceneNPCSpec>& Pair : Reg->GetNPCSpecMap())
		{
			const FCWSceneNPCSpec& OtherSpec = Pair.Value;
			if (OtherSpec.NPCID == NPCID || (WS && WS->IsEntityDead(OtherSpec.NPCID))) { continue; }
			const TArray<ECWNPCCapability> OtherCaps = UCWCausalOntologyLibrary::GetNPCCapabilities(OtherSpec.NPCID);
			if (OtherCaps.Contains(ECWNPCCapability::EnforceLaw)) { continue; }
			if (OtherCaps.Contains(ECWNPCCapability::BlackmailTarget) || OtherCaps.Contains(ECWNPCCapability::HostileRival))
			{
				FCWDialogueChoice InspectChoice;
				InspectChoice.ChoiceID = FName(*FString::Printf(TEXT("Dyn_Action_InspectTarget_%s"), *OtherSpec.NPCID.ToString()));
				const FString TargetLabel = OtherSpec.DisplayName.IsEmpty() ? OtherSpec.NPCID.ToString() : OtherSpec.DisplayName.ToString();
				InspectChoice.ChoiceText = FText::FromString(FString::Printf(TEXT("[指证：请%s当场搜查%s]"), *NPC->DisplayName.ToString(), *TargetLabel));
				Secondary.Add(MoveTemp(InspectChoice));
			}
		}
	}

	if (!bHostileLocked && Caps.Contains(ECWNPCCapability::HostileRival) && WS && !ChoicesTaken.Contains(FName(TEXT("Dyn_Action_ProvokeRival"))))
	{
		FString LawName = TEXT("执法官");
		if (Reg)
		{
			for (const TPair<FName, FCWSceneNPCSpec>& Pair : Reg->GetNPCSpecMap())
			{
				const FCWSceneNPCSpec& OtherSpec = Pair.Value;
				if (UCWCausalOntologyLibrary::GetNPCCapabilities(OtherSpec.NPCID).Contains(ECWNPCCapability::EnforceLaw) && !OtherSpec.DisplayName.IsEmpty())
				{
					LawName = OtherSpec.DisplayName.ToString();
					break;
				}
			}
		}
		FCWDialogueChoice Provoke;
		Provoke.ChoiceID = FName(TEXT("Dyn_Action_ProvokeRival"));
		Provoke.ChoiceText = FText::FromString(FString::Printf(TEXT("[挑拨：暗示%s已盯上商队准备没收货物]"), *LawName));
		Secondary.Add(MoveTemp(Provoke));
	}

	return Secondary;
}

bool UCWDialogueSession::HasRelevantResolvedQuestOrVisibleItem(FString& OutFallbackGreeting) const
{
	OutFallbackGreeting.Empty();
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC) { return false; }
	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (!WS || !Reg) { return false; }
	const FCWSceneNPCSpec* NSpec = Reg->FindNPCSpec(NPC->NPCID);
	const FName MyFaction = NSpec ? NSpec->FactionTag : FName();
	if (CWDialogueHelper::IsHostileLocked(WS, Reg, NPC)) { return false; }

	const CWDialogueHelper::FCWItemHandoffInfo Handoff =
		CWDialogueHelper::ResolveActiveItemHandoff(WS, Reg, NPC->NPCID, MyFaction);
	if (!Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff && Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient)
	{
		OutFallbackGreeting = FString::Printf(TEXT("咦，你把「%s」带来了？这正是我急着要的，快交给我吧。"), *Handoff.ItemDisplayName);
		return true;
	}
	if (!Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff && Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient)
	{
		OutFallbackGreeting = FString::Printf(TEXT("咦，你带着「%s」？这正是%s急着要的，快拿去交给%s吧。"),
			*Handoff.ItemDisplayName, *Handoff.RecipientDisplayName, *Handoff.RecipientDisplayName);
		return true;
	}
	if (!Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff && Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::QuestKeyItemNoHook)
	{
		OutFallbackGreeting = FString::Printf(TEXT("咦，你带着「%s」？这东西跟眼下的风波牵扯不小，你可得收好了。"), *Handoff.ItemDisplayName);
		return true;
	}

	bool bAnyActiveRelated = false;
	bool bAnyResolvedRelated = false;
	for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
	{
		if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction)) { continue; }
		const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
		if (!QState) { continue; }
		if (QState->Lifecycle == ECWQuestLifecycle::Active) { bAnyActiveRelated = true; }
		else if (QState->Lifecycle == ECWQuestLifecycle::Resolved) { bAnyResolvedRelated = true; }
	}

	if (bAnyResolvedRelated && !bAnyActiveRelated)
	{
		OutFallbackGreeting = TEXT("多亏先前的事有了着落，眼下这边总算安稳多了。你还有什么事吗？");
		return true;
	}
	return false;
}
