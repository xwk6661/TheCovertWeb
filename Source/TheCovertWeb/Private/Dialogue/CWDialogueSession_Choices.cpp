// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

TArray<FCWDialogueChoice> UCWDialogueSession::GetAvailableChoices() const
{
	return GetChoicesForMenuLevel(CurrentMenuLevel);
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

	const UCWNPCCognitiveComponent* RootCog = NPC->GetCognitiveComponent();
	const bool bCrisisTop = RootCog && RootCog->IsHighPriorityEventGreeting();
	const int32 RootBounty = WS ? WS->GetBounty(FName(TEXT("Player"))) : 0;
	const bool bWantedAuthTop = WS && CWDialogueHelper::IsPlayerWanted(WS) && CWDialogueHelper::IsNPCAuthorityRole(Reg, NPC->RoleTags) && RootBounty > 0;
	const TArray<FCWDynamicInteractionHook> PreActiveHooks = (QuestWeb && WS) ? QuestWeb->CollectActiveHooksForTarget(NPCID, WS, Reg) : TArray<FCWDynamicInteractionHook>();

	// 0. 通缉态权威角色：把缴纳赏金销案直接置顶，避免玩家以为只能从子菜单才能销案
	if (bWantedAuthTop)
	{
		FCWDialogueChoice PayTop;
		PayTop.ChoiceID = FName(TEXT("Dyn_Action_PayBounty"));
		const FString PayFmt = Reg ? Reg->GetMetadataString(FName(TEXT("Dialogue.Wanted.PayBounty")), TEXT("[销案：缴纳 %d 枚银币消除通缉]")) : TEXT("[销案：缴纳 %d 枚银币消除通缉]");
		const FString BountyStr = FString::FromInt(RootBounty);
		PayTop.ChoiceText = FText::FromString(PayFmt.Contains(TEXT("%d")) ? PayFmt.Replace(TEXT("%d"), *BountyStr) : FString::Printf(TEXT("%s (%s)"), *PayFmt, *BountyStr));
		PayTop.RequiredMinCoins = RootBounty;
		PayTop.EffectiveCoinCost = RootBounty;
		Result.Add(PayTop);
	}

	auto AppendDynamicOptions = [&]()
	{
		for (int32 OptIdx = 0; OptIdx < DynamicAIOptions.Num(); ++OptIdx)
		{
			const FString& OptLabel = DynamicAIOptions[OptIdx];
			if (OptLabel.IsEmpty() || CWDialogueHelper::ShouldSuppressDuplicateAIOption(OptLabel, Reg, PreActiveHooks))
			{
				continue;
			}
			FCWDialogueChoice DynOpt;
			DynOpt.ChoiceID = FName(*FString::Printf(TEXT("AIDyn_%d"), OptIdx));
			DynOpt.ChoiceText = FText::FromString(OptLabel);
			Result.Add(DynOpt);
		}
	};

	// 1. 高危事件（命案/毁证/失败）时动态危机追问置顶；常规语境“探询近况”在先
	if (bCrisisTop) { AppendDynamicOptions(); }
	{
		FCWDialogueChoice AskStatus;
		AskStatus.ChoiceID = FName(TEXT("Dyn_AskStatus"));
		AskStatus.ChoiceText = FText::FromString(TEXT("探询近况与当前局势"));
		Result.Add(AskStatus);
	}
	if (!bCrisisTop) { AppendDynamicOptions(); }

	// 2. 策划关键叙事锚点（KeyAnchors，归属任务终结自动隐藏，再按 ConditionGroups 实时求值）
	if (Reg)
	{
		auto IsAnchorQuestEnded = [WS](const FCWContentDialogueAnchorSpec& InAnchor) -> bool
		{
			if (InAnchor.RelatedQuestID.IsNone() || !WS)
			{
				return false;
			}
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
				if (Anchor.AnchorID.IsNone() || IsAnchorQuestEnded(Anchor))
				{
					continue;
				}
				// 2~3 层浅层对话树：子锚点需在父锚点被询问后（或父锚点产出的全局事实已落账时）才解锁，
				// 且任一祖先锚点的归属任务终结或 ConditionGroups 失效时，子锚点也必须一并隐藏。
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
							if (Cand.AnchorID == CursorParentID)
							{
								AncestorSpec = &Cand;
								break;
							}
						}
						if (!AncestorSpec)
						{
							break;
						}
						if (IsAnchorQuestEnded(*AncestorSpec) ||
							(AncestorSpec->ConditionGroups.Num() > 0 &&
							!UCWQuestWebSubsystem::EvaluatePredicateGroups(AncestorSpec->ConditionGroups, WS, NPCID, Reg)))
						{
							bAncestorsValid = false;
							break;
						}
						CursorParentID = AncestorSpec->ParentAnchorID;
					}
					if (!bAncestorsValid)
					{
						continue;
					}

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
										if (!WS->HasGlobalFact(Pred.TagOrKey))
										{
											bAllFactsPresent = false;
											break;
										}
									}
								}
								bParentUnlocked = bHasFactPred && bAllFactsPresent;
								break;
							}
						}
					}
					if (!bParentUnlocked)
					{
						continue;
					}
				}
				const FName AnchorChoiceID(*FString::Printf(TEXT("Anchor_%s"), *Anchor.AnchorID.ToString()));
				if (Anchor.bOneShot && ChoicesTaken.Contains(AnchorChoiceID))
				{
					continue;
				}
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
				Result.Add(AnchorChoice);
			}
		}
	}

	// 3. 动态付费/议价条款（纯免费回馈已在 StartSession 由 NPC 主动递交，不作为机械按钮占用菜单）
	{
		const FString DealTerms = SessionDealTerms.TrimStartAndEnd();
		const bool bIsFreeGift = SessionDealProposal.IsValidProposal() && SessionDealProposal.PlayerGives.Num() == 0;
		const FName DealChoiceID(TEXT("Dyn_DealTerms_Accept"));
		if (!DealTerms.IsEmpty() && !bIsFreeGift)
		{
			FCWDialogueChoice DealChoice;
			DealChoice.ChoiceID = DealChoiceID;
			DealChoice.bOneShot = true;

			FString Summary = DealTerms;
			if (Summary.Len() > 36)
			{
				Summary = Summary.Left(36) + TEXT("…");
			}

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
			Result.Add(DealChoice);
		}
	}

	// 4. 任务中枢动态交互钩子（按文案去重，防止异常重入产生同名重复选项）
	if (QuestWeb && WS)
	{
		const TArray<FCWDynamicInteractionHook> Hooks = QuestWeb->CollectActiveHooksForTarget(NPCID, WS, Reg);
		TSet<FString> SeenHookLabels;
		for (const FCWDynamicInteractionHook& Hook : Hooks)
		{
			const FString LabelKey = Hook.PlayerOptionLabel.ToString().TrimStartAndEnd();
			if (!LabelKey.IsEmpty() && SeenHookLabels.Contains(LabelKey))
			{
				continue;
			}
			SeenHookLabels.Add(LabelKey);
			FCWDialogueChoice HookChoice;
			HookChoice.ChoiceID = FName(*FString::Printf(TEXT("Hook_%s"), *Hook.HookID.ToString()));
			HookChoice.RequiredStatName = Hook.RequiredSkillName;
			HookChoice.RequiredMinStatValue = 0; // 允许玩家尝试检定并由 ExecuteHookSelection 判定成败
			HookChoice.SkillCheckDC = Hook.SkillCheckDC;
			HookChoice.bOneShot = Hook.bOneShot;
			HookChoice.ChoiceText = Hook.PlayerOptionLabel;

			const int32 HookBaseCoins = CWDialogueHelper::ResolveHookBaseCoinCost(Reg, NPCID, Hook.HookID);
			if (HookBaseCoins > 0)
			{
				HookChoice.RequiredMinCoins = HookBaseCoins;
				HookChoice.EffectiveCoinCost = HookBaseCoins;
			}
			Result.Add(HookChoice);
		}
	}

	// 5. 二级菜单入口：仅当存在可用的物证出示 / 质询指证 / 职能行动时展示
	const TArray<FCWDialogueChoice> SecondaryActions = BuildSecondaryActionChoices();
	if (SecondaryActions.Num() > 0)
	{
		FCWDialogueChoice SubmenuEntry;
		SubmenuEntry.ChoiceID = SubmenuEvidenceActionsID;
		SubmenuEntry.ChoiceText = FText::FromString(CWDialogueHelper::BuildSubmenuEntryLabel(SecondaryActions));
		SubmenuEntry.bIsSubmenuNavigation = true;
		Result.Add(SubmenuEntry);
	}

	// 6. 离开对话
	FCWDialogueChoice LeaveChoice;
	LeaveChoice.ChoiceID = FName(TEXT("Topic_Leave"));
	LeaveChoice.ChoiceText = FText::FromString(TEXT("暂且告辞，稍后再谈"));
	LeaveChoice.bIsExit = true;
	Result.Add(LeaveChoice);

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

	// 1. 出示背包物证/信物（按本体分类跳过纯货币与常规补给消耗品，不硬编码具体道具名）
	if (WS)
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
				if (Stk.Count <= 0 || CWDialogueHelper::IsCurrencyItem(Reg, Stk.ItemID))
				{
					continue;
				}
				if (!CWDialogueHelper::ShouldShowInPresentSubmenu(Reg, Stk.ItemID, ActiveHandoffs))
				{
					continue;
				}
				if (SeenItems.Contains(Stk.ItemID))
				{
					continue;
				}
				SeenItems.Add(Stk.ItemID);

				const FName ChoiceID(*FString::Printf(TEXT("Dyn_Present_%s_%s"), *NPCID.ToString(), *Stk.ItemID.ToString()));
				if (ChoicesTaken.Contains(ChoiceID))
				{
					continue;
				}
				const FString DisplayName = Reg ? Reg->ResolveEntityDisplayName(Stk.ItemID) : Stk.ItemID.ToString();
				FCWDialogueChoice Pres;
				Pres.ChoiceID = ChoiceID;
				Pres.RequiredItemID = Stk.ItemID;
				Pres.ChoiceText = FText::FromString(FString::Printf(TEXT("[出示：%s]"), *DisplayName));
				Secondary.Add(Pres);
			}
		}
	}

	// 2. 告知线索发现与栽赃举报（从 ContentPack Dyn_ClaimCandidate 与 Truth.ItemPlanted.* 动态扫描）
	if (WS)
	{
		struct FClaimCandidate { FName FactOrTruthKey; FName ClaimKey; FString Label; };
		TArray<FClaimCandidate> Candidates;
		if (Reg)
		{
			for (const FCWContentInteractionRule& IR : Reg->GetAllInteractionRules())
			{
				if (IR.TriggerAction == FName(TEXT("Dyn_ClaimCandidate")) && !IR.TargetID.IsNone())
				{
					Candidates.Add({ IR.RequiredItemOrFactID, IR.TargetID, IR.NotificationMessage });
				}
			}
		}

		for (const TPair<FName, FString>& TruthPair : WS->GetWorldTruthMap())
		{
			const FString TruthKeyStr = TruthPair.Key.ToString();
			if (TruthKeyStr.StartsWith(TEXT("Truth.ItemPlanted.")) && TruthPair.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase))
			{
				TArray<FString> Parts;
				TruthKeyStr.ParseIntoArray(Parts, TEXT("."), true);
				if (Parts.Num() >= 4)
				{
					const FName TargetNPCID(*Parts.Last());
					const FName ClaimKey(*FString::Printf(TEXT("Belief.PlayerClaim.%s_CarriesContraband"), *TargetNPCID.ToString()));
					const bool bAlreadyAdded = Candidates.ContainsByPredicate([&ClaimKey](const FClaimCandidate& C) { return C.ClaimKey == ClaimKey; });
					if (!bAlreadyAdded)
					{
						FString DisplayName = TargetNPCID.ToString();
						if (Reg)
						{
							if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(TargetNPCID))
							{
								if (!Spec->DisplayName.IsEmpty())
								{
									DisplayName = Spec->DisplayName.ToString();
								}
							}
						}
						Candidates.Insert({ FName(TEXT("")), ClaimKey, FString::Printf(TEXT("%s随身藏有可疑违禁物证"), *DisplayName) }, 0);
					}
				}
			}
		}

		for (const FClaimCandidate& Cand : Candidates)
		{
			const bool bPlayerKnows = Cand.FactOrTruthKey.IsNone() ||
				WS->HasGlobalFact(Cand.FactOrTruthKey) ||
				WS->IsWorldTruthTrue(Cand.FactOrTruthKey);
			if (!bPlayerKnows || WS->HasIsolatedBelief(NPCID, Cand.ClaimKey))
			{
				continue;
			}
			const FName ClaimChoiceID(*FString::Printf(TEXT("Dyn_Claim_%s_%s"), *NPCID.ToString(), *Cand.ClaimKey.ToString()));
			if (ChoicesTaken.Contains(ClaimChoiceID))
			{
				continue;
			}
			FCWDialogueChoice ClaimChoice;
			ClaimChoice.ChoiceID = ClaimChoiceID;
			ClaimChoice.ChoiceText = FText::FromString(FString::Printf(TEXT("[告知：%s]"), *Cand.Label));
			Secondary.Add(ClaimChoice);
		}
	}

	// 3. NPC 能力上下文服务、交易与执法指证动作
	const TArray<ECWNPCCapability> Caps = UCWCausalOntologyLibrary::GetEffectiveNPCCapabilities(NPCID, NPC->ActionRuleSet);
	if (Caps.Contains(ECWNPCCapability::AnalyzeSubstance) && WS)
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
		if (bHasUnknownOrToxic && !WS->IsNPCBeliefTrue(FName(TEXT("Player")), PlayerSubstanceBeliefKey))
		{
			FCWDialogueChoice Svc;
			Svc.ChoiceID = FName(TEXT("Dyn_Action_AnalyzeSubstance"));
			Svc.ChoiceText = FText::FromString(FString::Printf(TEXT("[委托检验：请%s化验未知样本成分]"), *NPC->DisplayName.ToString()));
			Secondary.Add(Svc);
		}
	}

	// 数据驱动常规买卖：按 NPC 配置的 ItemOrServiceCoinCost 生成交易项（去除旧关卡硬编码撬锁/通风栅特判与物价倍率膨胀）
	if (Caps.Contains(ECWNPCCapability::TradeTools) && WS && Reg)
	{
		if (const FCWSceneNPCSpec* TradeSpec = Reg->FindNPCSpec(NPCID))
		{
			for (const TPair<FName, int32>& CostPair : TradeSpec->ItemOrServiceCoinCost)
			{
				const FName OfferItemID = CostPair.Key;
				const int32 BaseCost = CostPair.Value;
				if (OfferItemID.IsNone() || BaseCost <= 0)
				{
					continue;
				}
				const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(OfferItemID);
				if (!ItemSpec)
				{
					continue;
				}
				// 已由本角色专属任务钩子（Hook_*）售卖的关键凭证不重复出现在常规买卖菜单中
				bool bSoldByQuestHook = false;
				for (const FCWContentInteractionRule& IR : Reg->GetAllInteractionRules())
				{
					if (!IR.TriggerAction.ToString().StartsWith(TEXT("Hook_")))
					{
						continue;
					}
					if (!IR.ActorNPCID.IsNone() && IR.ActorNPCID != NPCID)
					{
						continue;
					}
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
				if (bSoldByQuestHook)
				{
					continue;
				}
				const bool bWantedForMurder = CWDialogueHelper::IsPlayerWanted(WS);
				if (bWantedForMurder && CWDialogueHelper::IsNPCAuthorityRole(Reg, NPC->RoleTags))
				{
					continue;
				}
				const bool bIsConsumable = (ItemSpec->Category == ECWItemCategory::Consumable);
				if (!bIsConsumable && WS->HasItem(PlayerInv, OfferItemID, 1))
				{
					continue;
				}
				FCWDialogueChoice BuyChoice;
				BuyChoice.ChoiceID = FName(*FString::Printf(TEXT("Dyn_Action_BuyItem_%s"), *OfferItemID.ToString()));
				const FString ItemName = ItemSpec->DisplayName.IsEmpty() ? OfferItemID.ToString() : ItemSpec->DisplayName;
				BuyChoice.ChoiceText = FText::FromString(FString::Printf(TEXT("[交易：花 %d 枚银币购买%s]"), BaseCost, *ItemName));
				BuyChoice.RequiredMinCoins = BaseCost;
				BuyChoice.EffectiveCoinCost = BaseCost;
				Secondary.Add(BuyChoice);
			}
		}
	}

	if (WS && CWDialogueHelper::IsNPCAuthorityRole(Reg, NPC->RoleTags))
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
			Secondary.Add(PayChoice);
		}
	}

	if (Caps.Contains(ECWNPCCapability::EnforceLaw) && Reg &&
		(!NPC->ActionRuleSet || NPC->ActionRuleSet->IsVerbAllowed(ECWTwoBeatActionType::InspectTarget)))
	{
		for (const TPair<FName, FCWSceneNPCSpec>& Pair : Reg->GetNPCSpecMap())
		{
			const FCWSceneNPCSpec& OtherSpec = Pair.Value;
			if (OtherSpec.NPCID == NPCID || (WS && WS->IsEntityDead(OtherSpec.NPCID)))
			{
				continue;
			}
			const TArray<ECWNPCCapability> OtherCaps = UCWCausalOntologyLibrary::GetNPCCapabilities(OtherSpec.NPCID);
			if (OtherCaps.Contains(ECWNPCCapability::EnforceLaw))
			{
				continue;
			}
			if (OtherCaps.Contains(ECWNPCCapability::BlackmailTarget) || OtherCaps.Contains(ECWNPCCapability::HostileRival))
			{
				FCWDialogueChoice InspectChoice;
				InspectChoice.ChoiceID = FName(*FString::Printf(TEXT("Dyn_Action_InspectTarget_%s"), *OtherSpec.NPCID.ToString()));
				const FString TargetLabel = OtherSpec.DisplayName.IsEmpty() ? OtherSpec.NPCID.ToString() : OtherSpec.DisplayName.ToString();
				InspectChoice.ChoiceText = FText::FromString(FString::Printf(TEXT("[指证：请%s当场搜查%s]"), *NPC->DisplayName.ToString(), *TargetLabel));
				Secondary.Add(InspectChoice);
			}
		}
	}

	if (Caps.Contains(ECWNPCCapability::HostileRival) && WS && !ChoicesTaken.Contains(FName(TEXT("Dyn_Action_ProvokeRival"))))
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
		Secondary.Add(Provoke);
	}

	return Secondary;
}

bool UCWDialogueSession::HasRelevantResolvedQuestOrVisibleItem(FString& OutFallbackGreeting) const
{
	OutFallbackGreeting.Empty();
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC)
	{
		return false;
	}
	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (!WS || !Reg)
	{
		return false;
	}
	const FCWSceneNPCSpec* NSpec = Reg->FindNPCSpec(NPC->NPCID);
	const FName MyFaction = NSpec ? NSpec->FactionTag : FName();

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
		if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction))
		{
			continue;
		}
		const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
		if (!QState)
		{
			continue;
		}
		if (QState->Lifecycle == ECWQuestLifecycle::Active)
		{
			bAnyActiveRelated = true;
		}
		else if (QState->Lifecycle == ECWQuestLifecycle::Resolved)
		{
			bAnyResolvedRelated = true;
		}
	}

	if (bAnyResolvedRelated && !bAnyActiveRelated)
	{
		OutFallbackGreeting = TEXT("多亏先前的事有了着落，眼下这边总算安稳多了。你还有什么事吗？");
		return true;
	}
	return false;
}
