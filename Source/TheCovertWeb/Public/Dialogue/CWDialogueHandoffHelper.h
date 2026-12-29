// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/CWContentPackTypes.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

namespace CWDialogueHelper
{
	enum class ECWItemHandoffRole : uint8
	{
		None,
		SelfIsRecipient,
		OtherIsRecipient,
		QuestKeyItemNoHook
	};

	struct FCWItemHandoffInfo
	{
		ECWItemHandoffRole Role = ECWItemHandoffRole::None;
		FName ItemID = NAME_None;
		FString ItemDisplayName;
		FName QuestID = NAME_None;
		FName HookID = NAME_None;
		FString HookLabel;
		FName RecipientNPCID = NAME_None;
		FString RecipientDisplayName;
		bool bRecipientSameFaction = false;
		bool bSpeakerInSameQuest = false;
		bool bConcealed = false;
		bool bSpeakerIsAdverseToHandoff = false;
		bool bSpeakerIsIssuer = false;
	};

	inline bool IsSpeakerAdverseToItemHandoff(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName SpeakerNPCID,
		FName ItemID,
		FName RecipientNPCID)
	{
		if (!WS || SpeakerNPCID.IsNone() || ItemID.IsNone() || (!RecipientNPCID.IsNone() && SpeakerNPCID == RecipientNPCID))
		{
			return false;
		}
		// 1. 说话者与收件人存在敌对/负向关系（绝不热心替对头收证）
		if (!RecipientNPCID.IsNone() && (WS->GetRelation(SpeakerNPCID, RecipientNPCID, 0) < 0 || WS->GetRelation(RecipientNPCID, SpeakerNPCID, 0) < 0))
		{
			return true;
		}
		// 2. 玩家刚从该角色处窃取此物品（绝不热情指引小偷把赃物交给第三方）
		const FName TheftFactID(*FString::Printf(TEXT("Fact_Theft_%s_%s"), *SpeakerNPCID.ToString(), *ItemID.ToString()));
		if (WS->HasGlobalFact(TheftFactID))
		{
			return true;
		}
		// 3. 说话者是内容包中持有该物品容器的所有者（如私货箱主/密信所有者）
		if (Reg)
		{
			for (const TPair<FName, FCWScenePropSpec>& PropPair : Reg->GetPropSpecMap())
			{
				const FCWScenePropSpec& Prop = PropPair.Value;
				if (Prop.OwnerID != SpeakerNPCID) { continue; }
				if (Prop.PrimaryItem.ItemID == ItemID)
				{
					return true;
				}
				for (const FCWSceneItemSpec& Extra : Prop.ExtraItems)
				{
					if (Extra.ItemID == ItemID)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	inline const TCHAR* FormatItemHandoffRoleCode(ECWItemHandoffRole Role)
	{
		switch (Role)
		{
		case ECWItemHandoffRole::SelfIsRecipient:    return TEXT("self_recipient");
		case ECWItemHandoffRole::OtherIsRecipient:   return TEXT("other_recipient");
		case ECWItemHandoffRole::QuestKeyItemNoHook: return TEXT("related_only");
		case ECWItemHandoffRole::None:
		default:                                     return TEXT("none");
		}
	}

	inline bool IsQuestRelatedToNPC(const FCWContentQuestFrameSpec& QSpec, FName NPCID, FName FactionTag)
	{
		return QSpec.InvolvedNPCs.Contains(NPCID)
			|| (!FactionTag.IsNone() && QSpec.InvolvedFactions.Contains(FactionTag));
	}

	inline bool IsCurrencyItem(const UCWContentRegistrySubsystem* Reg, FName ItemID)
	{
		if (ItemID.IsNone())
		{
			return false;
		}
		if (ItemID == FName(TEXT("Item_PlayerCoins")))
		{
			return true;
		}
		if (Reg)
		{
			if (const FCWContentItemSpec* Spec = Reg->FindItemSpec(ItemID))
			{
				return Spec->CausalProperties.Contains(FName(TEXT("Currency")));
			}
		}
		return false;
	}

	inline bool IsConcealedItem(const UCWContentRegistrySubsystem* Reg, FName ItemID)
	{
		if (ItemID.IsNone() || !Reg)
		{
			return false;
		}
		if (const FCWContentItemSpec* Spec = Reg->FindItemSpec(ItemID))
		{
			return Spec->bContraband || Spec->CausalProperties.Contains(FName(TEXT("Concealed")));
		}
		return false;
	}

	/** @brief 判定某物品是否属于该 NPC 在抽屉 1 常规商店固定标价出售的商品（与微树叙事交涉解耦） */
	inline bool IsRoutineRetailItemOfNPC(const UCWContentRegistrySubsystem* Reg, FName NPCID, FName ItemID)
	{
		if (!Reg || NPCID.IsNone() || ItemID.IsNone())
		{
			return false;
		}
		if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPCID))
		{
			return Spec->ItemOrServiceCoinCost.FindRef(ItemID) > 0;
		}
		return false;
	}

	/**
	 * @brief 判定玩家背包中的该物品是否是从当前对话者或其同阵营商贩处合法买来的常规零售品
	 *        （防“刚买完合剂再找药师/学徒又提示交回合剂”的回流荒唐循环）
	 */
	inline bool IsPlayerOwnedRetailPurchaseFromSpeakerOrFaction(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName SpeakerNPCID,
		FName SpeakerFactionTag,
		FName ItemID)
	{
		if (!WS || !Reg || ItemID.IsNone())
		{
			return false;
		}
		const FCWItemStackContainer* Bag = WS->FindContainer(FName(TEXT("Player_Inventory")));
		if (!Bag)
		{
			return false;
		}
		for (const FCWItemStack& Stk : Bag->Stacks)
		{
			if (Stk.ItemID != ItemID || Stk.Count <= 0) { continue; }
			if (Stk.bIsStolen) { return false; }
			if (IsRoutineRetailItemOfNPC(Reg, SpeakerNPCID, ItemID) &&
				(Stk.OriginalOwnerID == SpeakerNPCID || Stk.OriginalOwnerID.IsNone()))
			{
				return true;
			}
			if (!Stk.OriginalOwnerID.IsNone() && IsRoutineRetailItemOfNPC(Reg, Stk.OriginalOwnerID, ItemID))
			{
				if (const FCWSceneNPCSpec* OrigSpec = Reg->FindNPCSpec(Stk.OriginalOwnerID))
				{
					if (!SpeakerFactionTag.IsNone() && OrigSpec->FactionTag == SpeakerFactionTag)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	inline bool IsHookCurrentlyActionable(
		const FCWDynamicInteractionHook& Hook,
		const UCWWorldState* WS,
		FName QuestID,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (Hook.bOneShot && Hook.bConsumed)
		{
			return false;
		}
		if (WS && !Hook.TargetNPCOrPropID.IsNone() && WS->IsEntityDead(Hook.TargetNPCOrPropID))
		{
			return false;
		}
		if (WS && Hook.InvalidationPredicateGroups.Num() > 0 &&
			UCWQuestWebSubsystem::EvaluatePredicateGroups(Hook.InvalidationPredicateGroups, WS, QuestID, Reg))
		{
			return false;
		}
		return true;
	}

	inline TArray<FCWItemHandoffInfo> ResolveAllActiveItemHandoffs(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName SpeakerNPCID,
		FName SpeakerFactionTag,
		FName FilterItemID = NAME_None)
	{
		TArray<FCWItemHandoffInfo> Results;
		if (!WS || !Reg)
		{
			return Results;
		}

		TArray<FName> CandidateItemIDs;
		if (!FilterItemID.IsNone())
		{
			if (!IsCurrencyItem(Reg, FilterItemID))
			{
				CandidateItemIDs.Add(FilterItemID);
			}
		}
		else if (const FCWItemStackContainer* Bag = WS->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			for (const FCWItemStack& Stack : Bag->Stacks)
			{
				if (Stack.Count > 0 && !Stack.ItemID.IsNone() && !IsCurrencyItem(Reg, Stack.ItemID))
				{
					CandidateItemIDs.AddUnique(Stack.ItemID);
				}
			}
		}

		if (CandidateItemIDs.Num() == 0)
		{
			return Results;
		}

		TMap<FName, FCWItemHandoffInfo> BestByItem;
		TMap<FName, int32> BestScoreByItem;

		// First pass: actionable handoff hooks across ALL active quests
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
			if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active)
			{
				continue;
			}
			const bool bSpeakerRelated = IsQuestRelatedToNPC(QSpec, SpeakerNPCID, SpeakerFactionTag);

			for (const FCWQuestObjectiveRecord& ObjRec : QState->Objectives)
			{
				if (ObjRec.State != ECWQuestObjectiveState::Active &&
					ObjRec.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
				{
					continue;
				}

				for (const FCWDynamicInteractionHook& Hook : ObjRec.InteractionHooks)
				{
					if (Hook.RequiredItemOrFactID.IsNone() || Hook.TargetNPCOrPropID.IsNone())
					{
						continue;
					}
					if (!CandidateItemIDs.Contains(Hook.RequiredItemOrFactID))
					{
						continue;
					}
					if (!IsHookCurrentlyActionable(Hook, WS, QSpec.QuestID, Reg))
					{
						continue;
					}

					FName RecipientFaction = NAME_None;
					if (const FCWSceneNPCSpec* RecipSpec = Reg->FindNPCSpec(Hook.TargetNPCOrPropID))
					{
						RecipientFaction = RecipSpec->FactionTag;
					}
					else if (const FCWContentFactionSpec* FacSpec = Reg->FindFactionOfEntity(Hook.TargetNPCOrPropID))
					{
						RecipientFaction = FacSpec->FactionID;
					}

					const bool bIsSelf = (Hook.TargetNPCOrPropID == SpeakerNPCID);
					const bool bSameFaction = !SpeakerFactionTag.IsNone()
						&& !RecipientFaction.IsNone()
						&& (RecipientFaction == SpeakerFactionTag);

					// Check hooks across ALL active quests even if speaker is outside InvolvedNPCs
					// whenever the recipient is the speaker or shares the speaker's faction.
					if (!bSpeakerRelated && !bIsSelf && !bSameFaction)
					{
						continue;
					}

					const int32 Score = bIsSelf
						? (300 + (bSpeakerRelated ? 10 : 0))
						: (200 + (bSameFaction ? 20 : 0) + (bSpeakerRelated ? 10 : 0));

					if (Score > BestScoreByItem.FindRef(Hook.RequiredItemOrFactID))
					{
						FCWItemHandoffInfo Info;
						Info.Role = bIsSelf ? ECWItemHandoffRole::SelfIsRecipient : ECWItemHandoffRole::OtherIsRecipient;
						Info.ItemID = Hook.RequiredItemOrFactID;
						Info.ItemDisplayName = Reg->ResolveEntityDisplayName(Info.ItemID);
						Info.QuestID = QSpec.QuestID;
						Info.HookID = Hook.HookID;
						Info.HookLabel = Hook.PlayerOptionLabel.ToString();
						Info.RecipientNPCID = Hook.TargetNPCOrPropID;
						Info.RecipientDisplayName = Reg->ResolveEntityDisplayName(Info.RecipientNPCID);
						Info.bRecipientSameFaction = bSameFaction;
						Info.bSpeakerInSameQuest = bSpeakerRelated;
						Info.bConcealed = IsConcealedItem(Reg, Info.ItemID);
						bool bIsIssuer = false;
						if (const FCWSceneNPCSpec* SpeakerSpec = Reg->FindNPCSpec(SpeakerNPCID))
						{
							const FName TheftFactID(*FString::Printf(TEXT("Fact_Theft_%s_%s"), *SpeakerNPCID.ToString(), *Info.ItemID.ToString()));
							bIsIssuer = SpeakerSpec->NegotiableGrants.Contains(Info.ItemID) && !WS->HasGlobalFact(TheftFactID);
						}
						Info.bSpeakerIsIssuer = bIsIssuer;
						Info.bSpeakerIsAdverseToHandoff = !bIsSelf && !bIsIssuer &&
							IsSpeakerAdverseToItemHandoff(WS, Reg, SpeakerNPCID, Info.ItemID, Info.RecipientNPCID);

						BestScoreByItem.Add(Info.ItemID, Score);
						BestByItem.Add(Info.ItemID, MoveTemp(Info));
					}
				}
			}
		}

		// Second pass: quest key items without any live hook (only when speaker is related to the quest)
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
			if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active)
			{
				continue;
			}
			if (!IsQuestRelatedToNPC(QSpec, SpeakerNPCID, SpeakerFactionTag))
			{
				continue;
			}
			for (const FName& ItemID : CandidateItemIDs)
			{
				if (BestByItem.Contains(ItemID))
				{
					continue;
				}
				if (IsPlayerOwnedRetailPurchaseFromSpeakerOrFaction(WS, Reg, SpeakerNPCID, SpeakerFactionTag, ItemID))
				{
					continue;
				}
				if (QSpec.KeyItemTags.Contains(ItemID))
				{
					FCWItemHandoffInfo Info;
					Info.Role = ECWItemHandoffRole::QuestKeyItemNoHook;
					Info.ItemID = ItemID;
					Info.ItemDisplayName = Reg->ResolveEntityDisplayName(ItemID);
					Info.QuestID = QSpec.QuestID;
					Info.bSpeakerInSameQuest = true;
					Info.bConcealed = IsConcealedItem(Reg, Info.ItemID);
					Info.bSpeakerIsAdverseToHandoff = IsSpeakerAdverseToItemHandoff(WS, Reg, SpeakerNPCID, ItemID, NAME_None);

					BestScoreByItem.Add(ItemID, 100);
					BestByItem.Add(ItemID, MoveTemp(Info));
				}
			}
		}

		BestByItem.GenerateValueArray(Results);
		auto RoleRank = [](ECWItemHandoffRole Role) -> int32
		{
			switch (Role)
			{
			case ECWItemHandoffRole::SelfIsRecipient:    return 0;
			case ECWItemHandoffRole::OtherIsRecipient:   return 1;
			case ECWItemHandoffRole::QuestKeyItemNoHook: return 2;
			case ECWItemHandoffRole::None:
			default:                                     return 3;
			}
		};

		Results.Sort([&](const FCWItemHandoffInfo& A, const FCWItemHandoffInfo& B)
		{
			const int32 RankA = RoleRank(A.Role);
			const int32 RankB = RoleRank(B.Role);
			if (RankA != RankB) { return RankA < RankB; }
			if (A.bRecipientSameFaction != B.bRecipientSameFaction) { return A.bRecipientSameFaction; }
			if (A.bSpeakerInSameQuest != B.bSpeakerInSameQuest) { return A.bSpeakerInSameQuest; }
			return A.ItemID.LexicalLess(B.ItemID);
		});
		return Results;
	}

	inline FCWItemHandoffInfo ResolveActiveItemHandoff(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName SpeakerNPCID,
		FName SpeakerFactionTag,
		FName FilterItemID = NAME_None)
	{
		const TArray<FCWItemHandoffInfo> All = ResolveAllActiveItemHandoffs(WS, Reg, SpeakerNPCID, SpeakerFactionTag, FilterItemID);
		return All.Num() > 0 ? All[0] : FCWItemHandoffInfo();
	}

	inline FString ResolveQuestStakeHint(
		const FCWContentQuestFrameSpec& QSpec,
		const FCWQuestRuntimeState& QState,
		FName NPCID,
		FName FactionTag)
	{
		if (QState.Lifecycle == ECWQuestLifecycle::Resolved)
		{
			if (const FString* Hint = QSpec.ResolvedNPCStakeHints.Find(NPCID))
			{
				if (!Hint->IsEmpty()) { return *Hint; }
			}
			if (!FactionTag.IsNone())
			{
				if (const FString* Hint = QSpec.ResolvedNPCStakeHints.Find(FactionTag))
				{
					if (!Hint->IsEmpty()) { return *Hint; }
				}
			}
			return FString::Printf(TEXT("「%s」已处理完毕，先前的短缺或危机已经解除。"), *QSpec.Title);
		}
		if (QState.Lifecycle == ECWQuestLifecycle::Failed)
		{
			if (const FString* Hint = QSpec.FailedNPCStakeHints.Find(NPCID))
			{
				if (!Hint->IsEmpty()) { return *Hint; }
			}
			if (!FactionTag.IsNone())
			{
				if (const FString* Hint = QSpec.FailedNPCStakeHints.Find(FactionTag))
				{
					if (!Hint->IsEmpty()) { return *Hint; }
				}
			}
			return FString::Printf(TEXT("「%s」已告吹或失效，需按眼下局面另作打算。"), *QSpec.Title);
		}

		if (const FString* Hint = QSpec.NPCStakeHints.Find(NPCID))
		{
			if (!Hint->IsEmpty()) { return *Hint; }
		}
		if (!FactionTag.IsNone())
		{
			if (const FString* Hint = QSpec.NPCStakeHints.Find(FactionTag))
			{
				if (!Hint->IsEmpty()) { return *Hint; }
			}
		}
		return FString();
	}

	inline bool HasAnyRelatedQuestMutatedFromInitial(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName NPCID,
		FName FactionTag)
	{
		if (!WS || !Reg)
		{
			return false;
		}
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			if (!IsQuestRelatedToNPC(QSpec, NPCID, FactionTag))
			{
				continue;
			}
			const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
			if (!QState)
			{
				continue;
			}
			if (QState->Lifecycle == ECWQuestLifecycle::Resolved ||
				QState->Lifecycle == ECWQuestLifecycle::Failed ||
				QState->Lifecycle != UCWQuestWebSubsystem::ParseLifecycle(QSpec.InitialLifecycle))
			{
				return true;
			}
		}
		return false;
	}

	inline bool ContainsInternalIdentifierToken(const FString& Text)
	{
		if (Text.Contains(TEXT("`")) || Text.Contains(TEXT("NPC_")) || Text.Contains(TEXT("Item_")) ||
			Text.Contains(TEXT("Fact_")) || Text.Contains(TEXT("Fact.")) ||
			Text.Contains(TEXT("Belief_")) || Text.Contains(TEXT("Belief.")) ||
			Text.Contains(TEXT("Truth_")) || Text.Contains(TEXT("Truth.")) ||
			Text.Contains(TEXT("Hook_")) || Text.Contains(TEXT("Quest_")) ||
			Text.Contains(TEXT("Zone_")) || Text.Contains(TEXT("Faction.")))
		{
			return true;
		}
		for (int32 i = 0; i + 2 < Text.Len(); ++i)
		{
			if (Text[i] == TEXT('Q') && FChar::IsDigit(Text[i + 1]) && Text[i + 2] == TEXT('_'))
			{
				return true;
			}
		}
		return false;
	}

	inline bool IsPlayerWanted(const UCWWorldState* WS)
	{
		return WS && (WS->HasGlobalFact(FName(TEXT("Fact.Crime.MurderWitnessed"))) || WS->GetBounty(FName(TEXT("Player"))) >= 50);
	}

	inline bool IsNPCAuthorityRole(const UCWContentRegistrySubsystem* Reg, const TArray<FName>& RoleTags)
	{
		for (const FName& Tag : RoleTags)
		{
			if (Tag == FName(TEXT("Role.Authority")) || (Reg && Reg->IsAuthorityRole(Tag)))
			{
				return true;
			}
		}
		return false;
	}

	inline uint32 BuildQuestStateSignature(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FName NPCID,
		FName FactionTag)
	{
		uint32 Hash = 0;
		if (WS && Reg)
		{
			for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
			{
				if (!IsQuestRelatedToNPC(QSpec, NPCID, FactionTag))
				{
					continue;
				}
				const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
				if (!QState)
				{
					continue;
				}
				Hash = HashCombine(Hash, GetTypeHash(QSpec.QuestID));
				Hash = HashCombine(Hash, static_cast<uint32>(QState->Lifecycle));
				// 仅直接参与 NPC 追踪子目标与 Epoch；仅因派系关联的旁观 NPC 只随终局 Lifecycle 变动刷新，防止拾物推进子目标作废目击记忆
				if (QSpec.InvolvedNPCs.Contains(NPCID))
				{
					Hash = HashCombine(Hash, static_cast<uint32>(QState->QuestEpoch));
					for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
					{
						Hash = HashCombine(Hash, GetTypeHash(Obj.ObjectiveID));
						Hash = HashCombine(Hash, static_cast<uint32>(Obj.State));
					}
				}
			}
		}
		if (WS && !NPCID.IsNone())
		{
			if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPCID))
			{
				TArray<FName> RippleKeys;
				for (const TPair<FName, FCWBeliefEntry>& Pair : Slice->Entries)
				{
					if (Pair.Key.ToString().StartsWith(TEXT("Belief.Ripple.")))
					{
						RippleKeys.Add(Pair.Key);
					}
				}
				RippleKeys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
				for (const FName& RK : RippleKeys)
				{
					Hash = HashCombine(Hash, GetTypeHash(RK));
					Hash = HashCombine(Hash, GetTypeHash(Slice->Entries[RK].Value));
				}
			}
		}
		return (Hash == 0) ? 1u : Hash;
	}
}
