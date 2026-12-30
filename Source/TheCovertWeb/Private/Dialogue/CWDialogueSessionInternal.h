// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Core/CWHUD.h"
#include "Core/CWTypes.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWTextAssembler.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Core/CWGameModeBase.h"

namespace CWDialogueHelper
{
	inline FName ResolveZoneIDForLocation(const FVector& Location, const UCWContentRegistrySubsystem* Reg)
	{
		if (!Reg)
		{
			return NAME_None;
		}
		FName BestZoneID = NAME_None;
		float BestArea = TNumericLimits<float>::Max();
		for (const FCWContentZoneSpec& Zone : Reg->GetAllZones())
		{
			if (FMath::Abs(Location.X - Zone.Center.X) > Zone.Extent.X ||
				FMath::Abs(Location.Y - Zone.Center.Y) > Zone.Extent.Y)
			{
				continue;
			}
			const float Area = FMath::Max(1.0f, Zone.Extent.X) * FMath::Max(1.0f, Zone.Extent.Y);
			if (Area < BestArea)
			{
				BestArea = Area;
				BestZoneID = Zone.ZoneID;
			}
		}
		return BestZoneID;
	}

	inline bool IsHostileLocked(const UCWWorldState* WS, const UCWContentRegistrySubsystem* Reg, const ACWNPCCharacter* NPC)
	{
		if (!NPC)
		{
			return true;
		}
		const int32 RelScore = WS ? WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) : 0;
		const bool bRelHostile = Reg ? Reg->IsRelationHostileForNPC(NPC->NPCID, RelScore) : (RelScore <= -50);
		return bRelHostile || NPC->IsCombatActive();
	}

	inline bool IsBarterMerchantNPC(const UCWContentRegistrySubsystem* Reg, FName NPCID)
	{
		if (!Reg || NPCID.IsNone()) { return false; }
		const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPCID);
		if (!Spec || Spec->ItemOrServiceCoinCost.Num() == 0) { return false; }
		return Spec->RoleTags.Contains(FName(TEXT("Role.Merchant"))) ||
			Spec->RoleTags.Contains(FName(TEXT("Role.Healer"))) ||
			Spec->RoleTags.Contains(FName(TEXT("Role.Innkeeper"))) ||
			Spec->RoleTags.Contains(FName(TEXT("Role.Trader"))) ||
			Spec->RoleTags.Contains(FName(TEXT("Role.Outlaw"))) ||
			Spec->RoleTags.Contains(FName(TEXT("Role.Fence"))) ||
			Spec->RoleTags.Contains(FName(TEXT("Role.Smuggler")));
	}

	/**
	 * 仅解析紧跟货币单位（银币/金币/铜币/钱/coin/coins/silver/gold）的整数金额，
	 * 允许数字与货币单位之间存在中文量词（如 "20 枚银币" / "40 两银子"），
	 * 防止将 "3天"/"2份货物" 等非价格数字误当成银币扣款。
	 */
	inline int32 ParseCurrencyAmount(const FString& Text)
	{
		static const TCHAR* CurrencyTokens[] = {
			TEXT("银币"), TEXT("金币"), TEXT("铜币"), TEXT("银钱"), TEXT("钱"),
			TEXT("coins"), TEXT("coin"), TEXT("silver"), TEXT("gold")
		};
		static const TCHAR* CurrencyMeasureWords[] = {
			TEXT("枚"), TEXT("个"), TEXT("文"), TEXT("两"), TEXT("贯"), TEXT("锭"), TEXT("块")
		};
		const FString Lower = Text.ToLower();
		int32 Index = 0;
		while (Index < Lower.Len())
		{
			if (!FChar::IsDigit(Lower[Index]))
			{
				++Index;
				continue;
			}
			const int32 Start = Index;
			while (Index < Lower.Len() && FChar::IsDigit(Lower[Index]))
			{
				++Index;
			}
			const FString Digits = Lower.Mid(Start, Index - Start);
			int32 After = Index;
			while (After < Lower.Len() && FChar::IsWhitespace(Lower[After]))
			{
				++After;
			}
			for (const TCHAR* Measure : CurrencyMeasureWords)
			{
				const int32 MeasureLen = FCString::Strlen(Measure);
				if (Lower.Mid(After, MeasureLen) == Measure)
				{
					After += MeasureLen;
					while (After < Lower.Len() && FChar::IsWhitespace(Lower[After]))
					{
						++After;
					}
					break;
				}
			}
			const FString Tail = Lower.Mid(After, 12);
			for (const TCHAR* Token : CurrencyTokens)
			{
				if (Tail.StartsWith(Token))
				{
					return FCString::Atoi(*Digits);
				}
			}
		}
		return 0;
	}

	inline int32 ResolveHookBaseCoinCost(
		const UCWContentRegistrySubsystem* Reg,
		FName NPCID,
		FName HookID)
	{
		if (!Reg)
		{
			return 0;
		}
		for (const FCWContentInteractionRule& Rule : Reg->GetAllInteractionRules())
		{
			if (Rule.TriggerAction != HookID)
			{
				continue;
			}
			if (!Rule.ActorNPCID.IsNone() && Rule.ActorNPCID != NPCID)
			{
				continue;
			}
			for (const FCWContentInteractionEffect& Effect : Rule.Effects)
			{
				if (Effect.EffectType != FName(TEXT("RemoveItem")))
				{
					continue;
				}
				const FName ItemID = Effect.KeyOrItemID.IsNone() ? Effect.TargetID : Effect.KeyOrItemID;
				if (ItemID == FName(TEXT("Item_PlayerCoins")))
				{
					return FMath::Max(1, Effect.IntValue);
				}
			}
		}
		return 0;
	}

	inline int32 EvaluateSkillOrStatScore(const UCWSpecialStatsComponent* Stats, FName StatOrSkillName)
	{
		if (!Stats || StatOrSkillName.IsNone())
		{
			return 0;
		}
		const FString S = StatOrSkillName.ToString();
		if (S.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) return Stats->Strength * 10;
		if (S.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) return Stats->Perception * 10;
		if (S.Equals(TEXT("Endurance"), ESearchCase::IgnoreCase)) return Stats->Endurance * 10;
		if (S.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) return Stats->Charisma * 10;
		if (S.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) return Stats->Intelligence * 10;
		if (S.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) return Stats->Agility * 10;
		if (S.Equals(TEXT("Luck"), ESearchCase::IgnoreCase)) return Stats->Luck * 10;
		return Stats->GetDerivedSkill(StatOrSkillName);
	}

	inline void ApplyAnchorPredicateEffect(
		const FCWStructuredPredicate& Pred,
		FName DefaultTargetNPCID,
		UCWWorldSimulation* Sim)
	{
		if (!Sim)
		{
			return;
		}
		switch (Pred.Op)
		{
		case ECWPredicateOp::GlobalFactPresent:
			if (!Pred.TagOrKey.IsNone())
			{
				FCWSemanticEntry Fact;
				Fact.EntryID = Pred.TagOrKey;
				Fact.PayloadType = ECWPayloadType::WorldFact;
				Sim->AddGlobalFact(Fact);
			}
			break;
		case ECWPredicateOp::EntityStateEquals:
			Sim->SetEntityStateFlag(
				Pred.SubjectID.IsNone() ? DefaultTargetNPCID : Pred.SubjectID,
				Pred.TagOrKey,
				Pred.ExpectedValue.IsEmpty() ? TEXT("true") : Pred.ExpectedValue);
			break;
		case ECWPredicateOp::ZoneControlledBy:
			Sim->SetZoneControl(Pred.SubjectID, !Pred.TargetID.IsNone() ? Pred.TargetID : Pred.TagOrKey);
			break;
		case ECWPredicateOp::ZoneFlagEquals:
			Sim->SetZoneFlag(Pred.SubjectID, Pred.TagOrKey, Pred.ExpectedValue);
			break;
		case ECWPredicateOp::FactionRelationGE:
			Sim->ModifyFactionReputation(Pred.SubjectID, Pred.Threshold != 0 ? Pred.Threshold : 15);
			break;
		case ECWPredicateOp::NPCBeliefMatches:
			if (!Pred.SubjectID.IsNone() && !Pred.TagOrKey.IsNone())
			{
				Sim->SetIsolatedNPCBelief(
					Pred.SubjectID,
					Pred.TagOrKey,
					Pred.ExpectedValue.IsEmpty() ? TEXT("true") : Pred.ExpectedValue,
					0.9f,
					ECWBeliefSource::PlayerClaim,
					FName(TEXT("Player")));
			}
			break;
		default:
			if (!Pred.TagOrKey.IsNone())
			{
				FCWSemanticEntry Fact;
				Fact.EntryID = Pred.TagOrKey;
				Fact.PayloadType = ECWPayloadType::WorldFact;
				Sim->AddGlobalFact(Fact);
			}
			break;
		}
	}

	inline FString QueryRuleLineSafe(
		ACWGameModeBase* GM,
		FName NPCID,
		const FString& RuleTag,
		int32 RelScore,
		FCWNPCDialogueState& DialogueState,
		const FString& FallbackLine,
		bool bAllowGenericFallback = true,
		bool* bOutMatchedConditional = nullptr,
		const UCWWorldState* ExplicitWS = nullptr)
	{
		if (GM && GM->TextAssembler)
		{
			const UCWWorldState* WS = ExplicitWS ? ExplicitWS : GM->WorldState;
			// 若调用方已显式提供上下文兜底句（如交易成交/化验/挑拨），禁止命中通用冷冰冰兜底 R40（“此间事态未明”）覆盖上下文台词
			const bool bUseGenericDefault = bAllowGenericFallback && FallbackLine.IsEmpty();
			const FString Line = GM->TextAssembler->QueryContextualRuleLine(
				NPCID, RuleTag, RelScore, DialogueState, bUseGenericDefault, bOutMatchedConditional, WS);
			if (!Line.IsEmpty())
			{
				return Line;
			}
		}
		return FallbackLine;
	}

	inline void AppendPlayerAndShopContext(
		const TSharedRef<FJsonObject>& Ctx,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const FCWSceneNPCSpec* NSpec)
	{
		if (!WS)
		{
			return;
		}
		const int32 Coins = WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
		const int32 Bounty = WS->GetBounty(FName(TEXT("Player")));
		Ctx->SetNumberField(TEXT("PlayerCoins"), Coins);
		Ctx->SetNumberField(TEXT("PlayerBounty"), Bounty);
		Ctx->SetBoolField(TEXT("PlayerWanted"), IsPlayerWanted(WS));
		if (NSpec && Reg && NSpec->ItemOrServiceCoinCost.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> Offers;
			for (const TPair<FName, int32>& Pair : NSpec->ItemOrServiceCoinCost)
			{
				if (!Pair.Key.IsNone() && Pair.Value > 0)
				{
					TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
					O->SetStringField(TEXT("item_name"), Reg->ResolveEntityDisplayName(Pair.Key));
					O->SetNumberField(TEXT("coin_cost"), Pair.Value);
					Offers.Add(MakeShared<FJsonValueObject>(O));
				}
			}
			Ctx->SetArrayField(TEXT("ShopOffers"), Offers);
		}
	}

	inline FString FormatBountyStatusSuffix(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const ACWNPCCharacter* NPC)
	{
		const int32 LiveBounty = WS ? WS->GetBounty(FName(TEXT("Player"))) : 0;
		if (LiveBounty <= 0)
		{
			return FString();
		}
		if (NPC && IsNPCAuthorityRole(Reg, NPC->RoleTags))
		{
			const FString Fmt = Reg
				? Reg->GetMetadataString(FName(TEXT("Dialogue.Wanted.AuthorityStatus")), TEXT(" 你身上背着通缉赏金（%d 银币），请立刻缴清罚金消除通缉！"))
				: TEXT(" 你身上背着通缉赏金（%d 银币），请立刻缴清罚金消除通缉！");
			const FString BountyStr = FString::FromInt(LiveBounty);
			return Fmt.Contains(TEXT("%d"))
				? Fmt.Replace(TEXT("%d"), *BountyStr)
				: FString::Printf(TEXT("%s (%s)"), *Fmt, *BountyStr);
		}
		return FString::Printf(TEXT(" 另外，听说官府正挂着你的悬赏（%d 银币），自己小心些。"), LiveBounty);
	}

	inline bool TryExecutePayBountyAction(
		ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg,
		const ACWNPCCharacter* NPC,
		FString& OutLine,
		ECWEmotion& OutMood)
	{
		if (!GM || !GM->WorldSimulation || !GM->WorldState || !NPC || !IsNPCAuthorityRole(Reg, NPC->RoleTags))
		{
			OutLine = TEXT("这里办不了销案手续。");
			OutMood = ECWEmotion::Defensive;
			return false;
		}
		const int32 Bounty = GM->WorldState->GetBounty(FName(TEXT("Player")));
		if (Bounty <= 0)
		{
			OutLine = TEXT("你名下目前没有待缴赏金。");
			OutMood = ECWEmotion::Calm;
			return false;
		}
		if (!GM->WorldSimulation->RemoveItemStack(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")), Bounty))
		{
			OutLine = FString::Printf(TEXT("银币不足，需要 %d 枚银币才能缴清赏金销案。"), Bounty);
			OutMood = ECWEmotion::Defensive;
			return false;
		}
		// 同步没收背包内赃物（杜绝花钱交罚金洗白赃物）
		int32 ConfiscatedStacks = 0;
		TMap<FName, int32> StolenToRemove;
		if (const FCWItemStackContainer* Inv = GM->WorldState->GetContainers().Find(FName(TEXT("Player_Inventory"))))
		{
			for (const FCWItemStack& Stack : Inv->Stacks)
			{
				if (Stack.Count > 0 && Stack.bIsStolen && Stack.ItemID != FName(TEXT("Item_PlayerCoins")))
				{
					StolenToRemove.FindOrAdd(Stack.ItemID) += Stack.Count;
				}
			}
		}
		for (const TPair<FName, int32>& Pair : StolenToRemove)
		{
			if (GM->WorldSimulation->RemoveItemStack(FName(TEXT("Player_Inventory")), Pair.Key, Pair.Value, /*bStolenOnly=*/true))
			{
				++ConfiscatedStacks;
			}
		}
		GM->WorldSimulation->ClearBounty(FName(TEXT("Player")));
		OutLine = (ConfiscatedStacks > 0)
			? FString::Printf(TEXT("收到 %d 枚银币罚金，并依法没收赃物%d项。你的通缉与悬赏已正式撤销，往后安分守己。"), Bounty, ConfiscatedStacks)
			: FString::Printf(TEXT("收到 %d 枚银币罚金，你的通缉与悬赏已正式撤销，往后安分守己。"), Bounty);
		OutMood = ECWEmotion::Calm;
		return true;
	}

	inline bool TryExecuteSurrenderBountyAction(
		ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg,
		ACWNPCCharacter* NPC,
		FString& OutLine,
		ECWEmotion& OutMood)
	{
		if (!GM || !GM->WorldState || !GM->WorldSimulation || !NPC || !IsNPCAuthorityRole(Reg, NPC->RoleTags))
		{
			OutLine = TEXT("这里办不了自首销案手续。");
			OutMood = ECWEmotion::Defensive;
			return false;
		}
		const FName PlayerID(TEXT("Player"));
		const FName PlayerInv(TEXT("Player_Inventory"));
		const FName CoinID(TEXT("Item_PlayerCoins"));
		const int32 Bounty = GM->WorldState->GetBounty(PlayerID);
		if (Bounty <= 0)
		{
			OutLine = TEXT("你眼下并没有在案悬赏，无需自首服役。");
			OutMood = ECWEmotion::Calm;
			return true;
		}

		// 1. 没收背包内所有赃物（防带着赃物白嫖销案）
		int32 ConfiscatedStacks = 0;
		TMap<FName, int32> StolenToRemove;
		if (const FCWItemStackContainer* Inv = GM->WorldState->GetContainers().Find(PlayerInv))
		{
			for (const FCWItemStack& Stack : Inv->Stacks)
			{
				if (Stack.Count > 0 && Stack.bIsStolen && Stack.ItemID != CoinID)
				{
					StolenToRemove.FindOrAdd(Stack.ItemID) += Stack.Count;
				}
			}
		}
		for (const TPair<FName, int32>& Pair : StolenToRemove)
		{
			if (GM->WorldSimulation->RemoveItemStack(PlayerInv, Pair.Key, Pair.Value, /*bStolenOnly=*/true))
			{
				++ConfiscatedStacks;
			}
		}

		// 2. 扣除现有银币（上限为悬赏额），剩余部分以服役抵债
		const int32 OwnedCoins = GM->WorldState->GetItemCount(PlayerInv, CoinID);
		const int32 PaidCoins = FMath::Min(OwnedCoins, Bounty);
		if (PaidCoins > 0)
		{
			GM->WorldSimulation->RemoveItemStack(PlayerInv, CoinID, PaidCoins);
		}

		// 3. 清除通缉并记录自首服役事实；若现款与赃物不足抵罚，则以真实体力/精力消耗与声望受损折抵（杜绝零代价白嫖）
		const int32 UnpaidBounty = FMath::Max(0, Bounty - PaidCoins);
		if (UnpaidBounty > 0)
		{
			if (APlayerController* PC = GM->GetWorld() ? GM->GetWorld()->GetFirstPlayerController() : nullptr)
			{
				if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
				{
					if (PlayerChar->SpecialStats)
					{
						const float PenaltyAP = FMath::Clamp(PlayerChar->SpecialStats->GetMaxActionPoints() * 0.70f, 20.0f, PlayerChar->SpecialStats->CurrentActionPoints);
						PlayerChar->SpecialStats->CurrentActionPoints = FMath::Max(5.0f, PlayerChar->SpecialStats->CurrentActionPoints - PenaltyAP);
					}
					if (PlayerChar->CombatComponent)
					{
						PlayerChar->CombatComponent->CurrentStamina = FMath::Max(20.0f, PlayerChar->CombatComponent->MaxStamina * 0.25f);
					}
				}
			}
			GM->WorldSimulation->ModifyRelation(NPC->NPCID, PlayerID, -15, false);
		}
		else
		{
			GM->WorldSimulation->ModifyRelation(NPC->NPCID, PlayerID, -5, false);
		}
		GM->WorldSimulation->ClearBounty(PlayerID);

		FCWSemanticEntry SurrenderFact;
		SurrenderFact.EntryID = FName(TEXT("Fact.Justice.PlayerSurrenderedBounty"));
		SurrenderFact.DisplayName = FText::FromString(TEXT("已向守备官自首并服役抵债销案"));
		GM->WorldSimulation->AddGlobalFact(SurrenderFact);

		OutLine = (UnpaidBounty > 0)
			? FString::Printf(
				TEXT("既肯认罪伏法，便按律没收赃物%d项、抵扣银币%d枚，余款%d枚已罚做苦役折抵（精力与声望受损）。今日起你的通缉令作废，日后好自为之。"),
				ConfiscatedStacks, PaidCoins, UnpaidBounty)
			: FString::Printf(
				TEXT("既肯认罪伏法，便按律没收赃物%d项、抵扣银币%d枚。今日起你的通缉令作废，日后好自为之。"),
				ConfiscatedStacks, PaidCoins);
		OutMood = ECWEmotion::Calm;
		return true;
	}


	inline bool FilterLocalBeliefForLiveDialogue(
		const UCWContentRegistrySubsystem* Reg,
		FName BeliefKey,
		const FString& Value,
		FString& OutLine)
	{
		OutLine.Empty();
		const FString KeyStr = BeliefKey.ToString();
		// 传闻信念只透传纯净中文摘要，不再带英文 Belief.Ripple.* 键名
		if (KeyStr.StartsWith(TEXT("Belief.Ripple.")))
		{
			if (!Value.IsEmpty() && !ContainsInternalIdentifierToken(Value))
			{
				OutLine = Value;
				return true;
			}
			return false;
		}
		// 过滤纯内部布尔否值（如 Belief.Lookout.HaleBribed=false），防止在不知情角色提示词里从键名反向泄漏他人姓名
		if (Value.Equals(TEXT("false"), ESearchCase::IgnoreCase))
		{
			return false;
		}
		if (!Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) && !ContainsInternalIdentifierToken(Value))
		{
			OutLine = Value;
			return true;
		}
		(void)Reg;
		return false;
	}

	inline bool ShouldSuppressDuplicateAIOption(
		const FString& AIOption,
		const UCWContentRegistrySubsystem* Reg,
		const TArray<FCWDynamicInteractionHook>& ActiveHooks)
	{
		if (AIOption.IsEmpty() || ActiveHooks.Num() == 0)
		{
			return false;
		}
		for (const FCWDynamicInteractionHook& Hook : ActiveHooks)
		{
			const FString HookText = Hook.PlayerOptionLabel.ToString();
			const bool bIsTradeOrGive = HookText.Contains(TEXT("交易")) || HookText.Contains(TEXT("交付")) || HookText.Contains(TEXT("支付"));
			const bool bOptionLooksLikeBuy = AIOption.Contains(TEXT("买")) || AIOption.Contains(TEXT("购")) || AIOption.Contains(TEXT("交出")) || AIOption.Contains(TEXT("交给"));
			if (bIsTradeOrGive && bOptionLooksLikeBuy)
			{
				if (Reg && !Hook.TargetNPCOrPropID.IsNone())
				{
					const FString TargetName = Reg->ResolveEntityDisplayName(Hook.TargetNPCOrPropID);
					if (!TargetName.IsEmpty() && TargetName.Len() >= 2 && AIOption.Contains(TargetName.Right(FMath::Min(4, TargetName.Len()))))
					{
						return true;
					}
				}
				if (Reg)
				{
					for (const FCWContentInteractionRule& IR : Reg->GetAllInteractionRules())
					{
						if (IR.TriggerAction != Hook.HookID) { continue; }
						const FString ItemName = Reg->ResolveEntityDisplayName(IR.TargetID);
						if (!ItemName.IsEmpty() && AIOption.Contains(ItemName))
						{
							return true;
						}
					}
				}
			}
		}
		return false;
	}

	inline bool ShouldShowInPresentSubmenu(
		const UCWContentRegistrySubsystem* Reg,
		FName ItemID,
		const TArray<FCWItemHandoffInfo>& ActiveHandoffs)
	{
		if (const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr)
		{
			if (ItemSpec->Category == ECWItemCategory::Consumable)
			{
				// 消耗品（含被标为 KeyItem 的回礼药剂）仅在存在活跃交付钩子或属待检毒物/未知样本时才列入“出示物证”
				const bool bHasHook = ActiveHandoffs.ContainsByPredicate([ItemID](const FCWItemHandoffInfo& H)
				{
					return H.ItemID == ItemID && (H.Role == ECWItemHandoffRole::SelfIsRecipient || H.Role == ECWItemHandoffRole::OtherIsRecipient);
				});
				const bool bAnalyzable = Reg->ItemHasCausalTag(ItemID, TEXT("UnknownSubstance")) || Reg->ItemHasCausalTag(ItemID, TEXT("Toxic"));
				return bHasHook || bAnalyzable;
			}
		}
		return true;
	}

	inline FString BuildSubmenuEntryLabel(const TArray<FCWDialogueChoice>& SecondaryActions)
	{
		const bool bHasTradeOrBounty = SecondaryActions.ContainsByPredicate([](const FCWDialogueChoice& C)
		{
			const FString IDStr = C.ChoiceID.ToString();
			return IDStr.StartsWith(TEXT("Dyn_Action_BuyItem_")) || IDStr == TEXT("Dyn_Action_PayBounty");
		});
		const bool bHasEvidenceOrInspect = SecondaryActions.ContainsByPredicate([](const FCWDialogueChoice& C)
		{
			const FString IDStr = C.ChoiceID.ToString();
			return IDStr.StartsWith(TEXT("Dyn_Present_")) || IDStr.StartsWith(TEXT("Dyn_Action_InspectTarget_"));
		});
		if (bHasTradeOrBounty && !bHasEvidenceOrInspect)
		{
			return FString::Printf(TEXT("交易与事务办理… (%d)"), SecondaryActions.Num());
		}
		if (bHasTradeOrBounty)
		{
			return FString::Printf(TEXT("交易 / 出示物证与交涉… (%d)"), SecondaryActions.Num());
		}
		return FString::Printf(TEXT("出示物证 / 指证与交涉行动… (%d)"), SecondaryActions.Num());
	}

	inline void AppendSurrenderBountyChoiceIfUnaffordable(
		const UCWWorldState* WS,
		int32 Bounty,
		TArray<FCWDialogueChoice>& OutChoices)
	{
		if (!WS || Bounty <= 0) { return; }
		const int32 CoinsNow = WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
		if (CoinsNow < Bounty)
		{
			FCWDialogueChoice SurrenderChoice;
			SurrenderChoice.ChoiceID = FName(TEXT("Dyn_Action_SurrenderBounty"));
			SurrenderChoice.ChoiceText = FText::FromString(TEXT("[自首服役：交出赃物并服役抵债消除通缉]"));
			OutChoices.Add(MoveTemp(SurrenderChoice));
		}
	}

	inline void AppendOpenTradeChoiceIfEligible(
		const ACWGameModeBase* GM,
		FName NPCID,
		bool bHostileLocked,
		TArray<FCWDialogueChoice>& OutChoices)
	{
		if (!GM || !GM->WorldSimulation || bHostileLocked) { return; }
		FString TradeReject;
		if (GM->WorldSimulation->CanMerchantTradeWithPlayer(NPCID, TradeReject))
		{
			const bool bIsFence = GM->WorldSimulation->IsOutlawOrFenceMerchant(NPCID);
			FCWDialogueChoice OpenTradeChoice;
			OpenTradeChoice.ChoiceID = FName(TEXT("Dyn_Action_OpenTrade"));
			OpenTradeChoice.ChoiceText = FText::FromString(bIsFence
				? TEXT("[暗渡黑市 / 销赃交易]")
				: TEXT("[交易 / 以物易物]"));
			OutChoices.Add(MoveTemp(OpenTradeChoice));
		}
		else if (!TradeReject.IsEmpty() && IsBarterMerchantNPC(UCWContentRegistrySubsystem::Get(GM), NPCID))
		{
			const int32 Bounty = GM->WorldState ? GM->WorldState->GetBounty(FName(TEXT("Player"))) : 0;
			FCWDialogueChoice BlockedChoice;
			BlockedChoice.ChoiceID = FName(TEXT("Dyn_Action_OpenTrade_Blocked"));
			BlockedChoice.ChoiceText = FText::FromString(Bounty > 0
				? TEXT("[交易 / 以物易物]（通缉期拒售）")
				: TEXT("[交易 / 以物易物]（暂不可用）"));
			BlockedChoice.ExplicitDisabledReason = TradeReject;
			OutChoices.Add(MoveTemp(BlockedChoice));
		}
	}

	inline void ShowHookCheckToast(UWorld* World, const FString& Line, bool bSkillPassed)
	{
		if (!World || !Line.StartsWith(TEXT("【")))
		{
			return;
		}
		int32 EndBracket = INDEX_NONE;
		if (!Line.FindChar(TEXT('】'), EndBracket))
		{
			return;
		}
		const FString Banner = Line.Left(EndBracket + 1);
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				HUD->ShowNotification(
					Banner,
					bSkillPassed ? FLinearColor(0.38f, 0.96f, 0.56f) : FLinearColor(1.0f, 0.52f, 0.25f),
					4.0f);
			}
		}
	}

	inline FString FormatSelfRecipientPresentLine(
		const UCWContentRegistrySubsystem* Reg,
		const FCWItemHandoffInfo& Handoff,
		FName CurrentMenuID,
		bool bFoldedIntoTopic)
	{
		if (bFoldedIntoTopic)
		{
			FString QuestTitle = Handoff.QuestID.ToString();
			if (Reg)
			{
				for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
				{
					if (QSpec.QuestID == Handoff.QuestID && !QSpec.Title.IsEmpty())
					{
						QuestTitle = QSpec.Title;
						break;
					}
				}
			}
			if (CurrentMenuID == FName(TEXT("Submenu_EvidenceAndActions")))
			{
				return FString::Printf(
					TEXT("这正是我急着要的「%s」！请返回上级菜单，进入「关于：%s…」里正式交给我吧。"),
					*Handoff.ItemDisplayName, *QuestTitle);
			}
			return FString::Printf(
				TEXT("这正是我急着要的「%s」！请进入「关于：%s…」话题里正式交给我吧。"),
				*Handoff.ItemDisplayName, *QuestTitle);
		}
		return FString::Printf(
			TEXT("这正是我急着要的「%s」！若你决定好了，就在上面的选项里正式交给我吧。"),
			*Handoff.ItemDisplayName);
	}

	inline bool ShouldNotifyPresentEvidenceToStrategy(const UCWContentRegistrySubsystem* Reg, FName ItemID)
	{
		if (!Reg || ItemID.IsNone())
		{
			return false;
		}
		return Reg->ItemHasCausalTag(ItemID, TEXT("IncriminatingEvidence"))
			|| Reg->ItemHasCausalTag(ItemID, TEXT("SmugglingRecord"))
			|| Reg->ItemHasCausalTag(ItemID, TEXT("OfficialSeal"))
			|| Reg->ItemHasCausalTag(ItemID, TEXT("BlackmailLeverage"))
			|| Reg->ItemHasCausalTag(ItemID, TEXT("LawfulMediation"));
	}

	inline FString BuildAskStatusMainAnswer(
		ACWNPCCharacter* NPC,
		const ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg,
		const UCWQuestWebSubsystem* QuestWeb,
		int32 RelScore,
		FName MyFaction,
		const FString& ActiveTopicResponseText,
		ECWEmotion& OutMood)
	{
		const UCWWorldState* WS = (GM && GM->WorldState) ? GM->WorldState : nullptr;
		if (GM && GM->TextAssembler && NPC)
		{
			bool bMatchedConditional = false;
			const FString RuleStatus = GM->TextAssembler->QueryContextualRuleLine(
				NPC->NPCID, TEXT("AskStatus"), RelScore, NPC->DialogueState, false, &bMatchedConditional, WS);
			const bool bQuestMutated = (WS && Reg)
				? HasAnyRelatedQuestMutatedFromInitial(WS, Reg, NPC->NPCID, MyFaction)
				: false;
			if (!RuleStatus.IsEmpty() && RuleStatus != ActiveTopicResponseText && (bMatchedConditional || !bQuestMutated))
			{
				return RuleStatus.TrimStartAndEnd();
			}
		}
		if (!NPC)
		{
			return FString();
		}

		TArray<FString> Segments;
		const FName ZoneID = ResolveZoneIDForLocation(NPC->GetActorLocation(), Reg);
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
			const FCWZoneStateRecord* ZoneRec = WS ? WS->FindZoneState(ZoneID) : nullptr;
			const FName ZoneAlert = ZoneRec ? ZoneRec->AlertStateTag : NAME_None;
			const bool bTenseZone = ZoneAlert.ToString().Contains(TEXT("Lockdown")) || ZoneAlert.ToString().Contains(TEXT("Alert"));
			Segments.Add(bTenseZone
				? FString::Printf(TEXT("眼下%s盘查很严，各方都绷紧了神经。"), *ZoneLabel)
				: FString::Printf(TEXT("%s这边表面看着平静，私底下各方人马都在互相提防。"), *ZoneLabel));
		}

		if (RelScore >= 20)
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
				if (!IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction)) { continue; }
				const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
				if (!QState) { continue; }
				if (QState->Lifecycle == ECWQuestLifecycle::Resolved)
				{
					const FString Hint = ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
					Segments.Add(!Hint.IsEmpty() ? Hint : FString::Printf(TEXT("「%s」的事已经办妥了。"), *QSpec.Title));
					bAddedQuestSegment = true;
				}
				else if (QState->Lifecycle == ECWQuestLifecycle::Active && ActiveRelatedSeg.IsEmpty())
				{
					const FString Hint = ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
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

		if (Segments.Num() > 0)
		{
			return FString::Printf(TEXT("「%s」"), *FString::Join(Segments, TEXT(" ")));
		}
		return TEXT("「这一带近来风声不算太平，各方都在互相提防，有实据再细谈吧。」");
	}

	inline bool ShouldShowInspectTargetChoice(
		const ACWNPCCharacter* SpeakerNPC,
		const FCWSceneNPCSpec& OtherSpec,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (!SpeakerNPC || !Reg || OtherSpec.NPCID == SpeakerNPC->NPCID || (WS && WS->IsEntityDead(OtherSpec.NPCID)))
		{
			return false;
		}
		const TArray<ECWNPCCapability> OtherCaps = UCWCausalOntologyLibrary::GetNPCCapabilities(OtherSpec.NPCID);
		if (OtherCaps.Contains(ECWNPCCapability::EnforceLaw) ||
			(!OtherCaps.Contains(ECWNPCCapability::BlackmailTarget) && !OtherCaps.Contains(ECWNPCCapability::HostileRival)))
		{
			return false;
		}
		const FCWSceneNPCSpec* SelfSpec = Reg->FindNPCSpec(SpeakerNPC->NPCID);
		const FName SelfFaction = SelfSpec ? SelfSpec->FactionTag : FName();
		if (!SelfFaction.IsNone() && OtherSpec.FactionTag == SelfFaction &&
			(!WS || WS->GetRelation(SpeakerNPC->NPCID, OtherSpec.NPCID, 0) >= 0))
		{
			return false;
		}
		if (SelfSpec && !OtherSpec.Location.IsNearlyZero() &&
			FVector::DistSquared2D(SpeakerNPC->GetActorLocation(), OtherSpec.Location) <= FMath::Square(2500.0f))
		{
			return true;
		}
		if (!WS)
		{
			return false;
		}
		const FName MetFact(*FString::Printf(TEXT("Fact.Met.%s"), *OtherSpec.NPCID.ToString()));
		if (WS->HasGlobalFact(MetFact))
		{
			return true;
		}
		for (const TPair<FName, FCWPlayerKnowledgeEntry>& P : WS->GetPlayerKnowledge().Entries)
		{
			if (P.Value.State != ECWPlayerKnowledgeState::Invalidated &&
				(P.Value.SourceEntityID == OtherSpec.NPCID || P.Value.AnchorEntityIDs.Contains(OtherSpec.NPCID)))
			{
				return true;
			}
		}
		if (const FCWItemStackContainer* Bag = WS->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			const FString OtherDisp = OtherSpec.DisplayName.ToString();
			const FString OtherShort = OtherDisp.Contains(TEXT("·"))
				? OtherDisp.Mid(OtherDisp.Find(TEXT("·")) + 1)
				: OtherDisp;
			for (const FCWItemStack& Stk : Bag->Stacks)
			{
				if (Stk.Count <= 0) { continue; }
				if (Stk.OriginalOwnerID == OtherSpec.NPCID) { return true; }
				if (const FCWContentItemSpec* ISpec = Reg->FindItemSpec(Stk.ItemID))
				{
					if (!OtherShort.IsEmpty() && (ISpec->DocumentBody.Contains(OtherShort) || ISpec->Description.Contains(OtherShort)))
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	inline bool HasAnyVisibleTopicContent(
		const FCWContentQuestFrameSpec& QSpec,
		const FCWSceneNPCSpec* Spec,
		FName NPCID,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const TArray<FCWDynamicInteractionHook>& ActiveHooks,
		const UCWNPCCognitiveComponent* Cog,
		const TSet<FName>& ChoicesTaken)
	{
		for (const FCWDynamicInteractionHook& H : ActiveHooks)
		{
			if (H.QuestID == QSpec.QuestID) { return true; }
		}
		const bool bHasLiveMicroTree = (Cog && Cog->GetCachedMicroTree().HasNodes());
		if (bHasLiveMicroTree)
		{
			for (const FCWMicroTreeNode& N : Cog->GetCachedMicroTree().Nodes)
			{
				if (!N.bConsumed && N.TopicQuestID == QSpec.QuestID) { return true; }
			}
			return false;
		}
		if (Spec)
		{
			for (const FCWContentDialogueAnchorSpec& A : Spec->KeyAnchors)
			{
				if (A.RelatedQuestID != QSpec.QuestID) { continue; }
				const FName AnchorChoiceID(*FString::Printf(TEXT("Anchor_%s"), *A.AnchorID.ToString()));
				if (A.bOneShot && ChoicesTaken.Contains(AnchorChoiceID)) { continue; }
				if (A.ConditionGroups.Num() == 0 ||
					UCWQuestWebSubsystem::EvaluatePredicateGroups(A.ConditionGroups, WS, NPCID, Reg))
				{
					return true;
				}
			}
		}
		return false;
	}

	inline void RecordMetNPCFact(const ACWNPCCharacter* NPC, ACWGameModeBase* GM)
	{
		if (!NPC || NPC->NPCID.IsNone() || !GM || !GM->WorldSimulation || !GM->WorldState) { return; }
		const FName MetFact(*FString::Printf(TEXT("Fact.Met.%s"), *NPC->NPCID.ToString()));
		if (!GM->WorldState->HasGlobalFact(MetFact))
		{
			GM->WorldSimulation->AddGlobalFact(FCWSemanticEntry::MakeClue(
				MetFact,
				FText::FromString(FString::Printf(TEXT("曾与%s交谈"), *NPC->DisplayName.ToString())),
				FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Clue")), false),
				FName(TEXT("Player")),
				FGameplayTag(),
				NPC->NPCID,
				FGameplayTag(),
				0));
		}
	}

	inline bool PushMenuPromptAndRefresh(
		FName MenuID,
		FName SubmenuEvidenceID,
		const ACWNPCCharacter* NPC,
		TArray<TPair<FString, ECWEmotion>>& InOutPromptStack,
		FString& InOutResponseText,
		ECWEmotion& InOutEmotion)
	{
		const FString MenuStr = MenuID.ToString();
		if (MenuID != SubmenuEvidenceID && !MenuStr.StartsWith(TEXT("Topic_")))
		{
			InOutPromptStack.Emplace(FString(), InOutEmotion);
			return false;
		}
		InOutPromptStack.Emplace(InOutResponseText, InOutEmotion);
		if (MenuID == SubmenuEvidenceID)
		{
			InOutResponseText = TEXT("要出示什么物证，还是谈些别的事务？");
			return true;
		}
		const FName TopicQID(*MenuStr.RightChop(6));
		FString Title = TopicQID.ToString();
		if (NPC)
		{
			if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(NPC->GetWorld()))
			{
				for (const FCWContentQuestFrameSpec& Q : Reg->GetQuestFrames())
				{
					if (Q.QuestID == TopicQID && !Q.Title.IsEmpty()) { Title = Q.Title; break; }
				}
			}
		}
		InOutResponseText = FString::Printf(TEXT("你想了解「%s」的哪一环？"), *Title);
		return true;
	}

	inline bool PopMenuPrompt(
		TArray<TPair<FString, ECWEmotion>>& InOutPromptStack,
		bool bRestorePrompt,
		FString& InOutResponseText,
		ECWEmotion& InOutEmotion)
	{
		if (InOutPromptStack.Num() == 0) { return false; }
		const TPair<FString, ECWEmotion> Prev = InOutPromptStack.Pop();
		if (bRestorePrompt && !Prev.Key.IsEmpty())
		{
			InOutResponseText = Prev.Key;
			InOutEmotion = Prev.Value;
			return true;
		}
		return false;
	}
}
