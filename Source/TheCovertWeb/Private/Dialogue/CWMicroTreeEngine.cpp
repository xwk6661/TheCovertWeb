// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWMicroTreeEngine.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Interaction/CWInteractableActor.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "EngineUtils.h"

namespace CWMicroTreeDetail
{
	static bool ExtractJsonObjectFromRaw(const FString& Raw, TSharedPtr<FJsonObject>& OutObj)
	{
		FString Clean = Raw.TrimStartAndEnd();
		const int32 Start = Clean.Find(TEXT("{"));
		const int32 End = Clean.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (Start == INDEX_NONE || End <= Start)
		{
			return false;
		}
		Clean = Clean.Mid(Start, End - Start + 1);
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Clean);
		return FJsonSerializer::Deserialize(Reader, OutObj) && OutObj.IsValid();
	}

	static TSharedRef<FJsonObject> MakeStringField(const FString& Desc = FString())
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("type"), TEXT("string"));
		if (!Desc.IsEmpty()) { Obj->SetStringField(TEXT("description"), Desc); }
		return Obj;
	}

	static TSharedRef<FJsonObject> MakeIntField(const FString& Desc = FString())
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("type"), TEXT("integer"));
		if (!Desc.IsEmpty()) { Obj->SetStringField(TEXT("description"), Desc); }
		return Obj;
	}

	static TSharedRef<FJsonObject> MakeBoolField(const FString& Desc = FString())
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("type"), TEXT("boolean"));
		if (!Desc.IsEmpty()) { Obj->SetStringField(TEXT("description"), Desc); }
		return Obj;
	}

	static TArray<TSharedPtr<FJsonValue>> MakeStringJsonArray(const TArray<FString>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		Arr.Reserve(Values.Num());
		for (const FString& V : Values)
		{
			Arr.Add(MakeShared<FJsonValueString>(V));
		}
		return Arr;
	}

	static TArray<FString> NamesToStrings(const TArray<FName>& Names, bool bIncludeEmpty = false)
	{
		TArray<FString> Out;
		if (bIncludeEmpty)
		{
			Out.Add(TEXT(""));
		}
		for (const FName& N : Names)
		{
			if (!N.IsNone())
			{
				Out.AddUnique(N.ToString());
			}
		}
		return Out;
	}

	static bool ParseEffectFromJson(const TSharedPtr<FJsonObject>& Obj, FCWMicroTreeEffect& OutEff)
	{
		if (!Obj.IsValid()) { return false; }
		FString OpStr, SrcStr, TgtStr, KeyStr;
		if (!Obj->TryGetStringField(TEXT("op"), OpStr)) { return false; }
		OutEff.Op = FCWMicroTreeEngine::ParsePrimitiveOp(OpStr);
		if (Obj->TryGetStringField(TEXT("source_id"), SrcStr) && !SrcStr.IsEmpty()) { OutEff.SourceID = FName(*SrcStr); }
		if (Obj->TryGetStringField(TEXT("target_id"), TgtStr) && !TgtStr.IsEmpty()) { OutEff.TargetID = FName(*TgtStr); }
		if (Obj->TryGetStringField(TEXT("item_or_key_id"), KeyStr) && !KeyStr.IsEmpty()) { OutEff.ItemOrKeyID = FName(*KeyStr); }
		Obj->TryGetStringField(TEXT("string_value"), OutEff.StringValue);
		Obj->TryGetNumberField(TEXT("int_value"), OutEff.IntValue);
		return OutEff.Op != ECWMicroTreePrimitiveOp::None;
	}

	static TSharedRef<FJsonObject> SerializeEffectToJson(const FCWMicroTreeEffect& Eff)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("op"), FCWMicroTreeEngine::PrimitiveOpToString(Eff.Op));
		Obj->SetStringField(TEXT("source_id"), Eff.SourceID.IsNone() ? TEXT("") : Eff.SourceID.ToString());
		Obj->SetStringField(TEXT("target_id"), Eff.TargetID.IsNone() ? TEXT("") : Eff.TargetID.ToString());
		Obj->SetStringField(TEXT("item_or_key_id"), Eff.ItemOrKeyID.IsNone() ? TEXT("") : Eff.ItemOrKeyID.ToString());
		Obj->SetStringField(TEXT("string_value"), Eff.StringValue);
		Obj->SetNumberField(TEXT("int_value"), Eff.IntValue);
		return Obj;
	}

	static bool ValidateSingleEffect(
		const FCWMicroTreeEffect& RawEff,
		FCWMicroTreeEffect& OutClampedEff,
		const FCWMicroTreeDynamicAllowlist& Allowlist,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		FString& OutReason)
	{
		OutClampedEff = RawEff;
		if (RawEff.Op == ECWMicroTreePrimitiveOp::None)
		{
			OutReason = TEXT("invalid_op");
			return false;
		}
		if (!RawEff.TargetID.IsNone() && !Allowlist.AllowedTargetIDs.Contains(RawEff.TargetID))
		{
			OutReason = FString::Printf(TEXT("target_not_in_allowlist:%s"), *RawEff.TargetID.ToString());
			return false;
		}
		if (!RawEff.SourceID.IsNone() && !Allowlist.AllowedTargetIDs.Contains(RawEff.SourceID))
		{
			OutReason = FString::Printf(TEXT("source_not_in_allowlist:%s"), *RawEff.SourceID.ToString());
			return false;
		}

		switch (RawEff.Op)
		{
		case ECWMicroTreePrimitiveOp::TransferItem:
		{
			if (RawEff.ItemOrKeyID.IsNone() || !Allowlist.AllowedItemOrKeyIDs.Contains(RawEff.ItemOrKeyID))
			{
				OutReason = FString::Printf(TEXT("item_not_in_allowlist:%s"), *RawEff.ItemOrKeyID.ToString());
				return false;
			}
			if (RawEff.IntValue <= 0 || RawEff.IntValue > 9999)
			{
				OutReason = TEXT("transfer_qty_out_of_range");
				return false;
			}
			const FName EffectiveSrc = RawEff.SourceID.IsNone() ? FName(TEXT("Player")) : RawEff.SourceID;
			const FName EffectiveTgt = RawEff.TargetID.IsNone() ? Allowlist.NPCID : RawEff.TargetID;
			OutClampedEff.SourceID = EffectiveSrc;
			OutClampedEff.TargetID = EffectiveTgt;

			// 若由 NPC 交给玩家，必须校验 NPC 授权资产/口袋及唯一非消耗道具防重复赠予
			if (EffectiveSrc == Allowlist.NPCID && EffectiveTgt == FName(TEXT("Player")))
			{
				const bool bAuthorized = Allowlist.NPCAuthorizedGrants.Contains(RawEff.ItemOrKeyID) ||
					RawEff.ItemOrKeyID == FName(TEXT("Item_PlayerCoins"));
				if (!bAuthorized)
				{
					OutReason = FString::Printf(TEXT("npc_unauthorized_grant:%s"), *RawEff.ItemOrKeyID.ToString());
					return false;
				}
				if (WS && Reg && RawEff.ItemOrKeyID != FName(TEXT("Item_PlayerCoins")))
				{
					if (const FCWContentItemSpec* Spec = Reg->FindItemSpec(RawEff.ItemOrKeyID))
					{
						const bool bIsConsumable = (Spec->Category == ECWItemCategory::Consumable);
						const bool bIsCurrency = Spec->CausalProperties.Contains(FName(TEXT("Currency")));
						if (!bIsConsumable && !bIsCurrency && WS->HasItem(FName(TEXT("Player_Inventory")), RawEff.ItemOrKeyID, 1))
						{
							OutReason = FString::Printf(TEXT("duplicate_unique_grant:%s"), *RawEff.ItemOrKeyID.ToString());
							return false;
						}
					}
				}
			}
			else if (EffectiveSrc == FName(TEXT("Player")))
			{
				const bool bIsCoins = (RawEff.ItemOrKeyID == FName(TEXT("Item_PlayerCoins")));
				if (!bIsCoins && !Allowlist.RelevantPlayerItems.Contains(RawEff.ItemOrKeyID))
				{
					OutReason = FString::Printf(TEXT("player_item_not_owned:%s"), *RawEff.ItemOrKeyID.ToString());
					return false;
				}
			}
			return true;
		}
		case ECWMicroTreePrimitiveOp::WriteBelief:
		{
			if (RawEff.ItemOrKeyID.IsNone())
			{
				OutReason = TEXT("empty_belief_key");
				return false;
			}
			// 严禁借 WriteBelief 篡改客观 WorldTruth
			if (RawEff.ItemOrKeyID.ToString().StartsWith(TEXT("Truth.")))
			{
				OutReason = TEXT("forbidden_world_truth_write");
				return false;
			}
			if (CWDialogueHelper::ContainsInternalIdentifierToken(RawEff.StringValue))
			{
				OutReason = TEXT("belief_value_id_leak");
				return false;
			}
			if (OutClampedEff.TargetID.IsNone())
			{
				OutClampedEff.TargetID = Allowlist.NPCID;
			}
			return true;
		}
		case ECWMicroTreePrimitiveOp::ModifyTrust:
		{
			// 硬钳制 [-20, +20]，杜绝纯嘴炮无限刷满关系
			OutClampedEff.IntValue = FMath::Clamp(
				RawEff.IntValue,
				-FCWMicroTreeEngine::MaxTrustDeltaPerEffect,
				FCWMicroTreeEngine::MaxTrustDeltaPerEffect);
			if (OutClampedEff.TargetID.IsNone())
			{
				OutClampedEff.TargetID = Allowlist.NPCID;
			}
			return OutClampedEff.IntValue != 0;
		}
		case ECWMicroTreePrimitiveOp::SetEntityOrGateState:
		{
			const FName GateOrEntity = RawEff.TargetID.IsNone() ? RawEff.ItemOrKeyID : RawEff.TargetID;
			if (GateOrEntity.IsNone() || !Allowlist.NPCAuthorizedGates.Contains(GateOrEntity))
			{
				OutReason = FString::Printf(TEXT("unauthorized_gate_or_entity:%s"), *GateOrEntity.ToString());
				return false;
			}
			OutClampedEff.TargetID = GateOrEntity;
			return true;
		}
		case ECWMicroTreePrimitiveOp::SetHostilityOrBounty:
		{
			OutClampedEff.IntValue = FMath::Clamp(RawEff.IntValue, 0, 200);
			if (OutClampedEff.TargetID.IsNone())
			{
				OutClampedEff.TargetID = Allowlist.NPCID;
			}
			return true;
		}
		default:
			OutReason = TEXT("unsupported_op");
			return false;
		}
	}
}

FString FCWMicroTreeEngine::PrimitiveOpToString(ECWMicroTreePrimitiveOp Op)
{
	switch (Op)
	{
	case ECWMicroTreePrimitiveOp::TransferItem:         return TEXT("TransferItem");
	case ECWMicroTreePrimitiveOp::WriteBelief:          return TEXT("WriteBelief");
	case ECWMicroTreePrimitiveOp::ModifyTrust:          return TEXT("ModifyTrust");
	case ECWMicroTreePrimitiveOp::SetEntityOrGateState: return TEXT("SetEntityOrGateState");
	case ECWMicroTreePrimitiveOp::SetHostilityOrBounty: return TEXT("SetHostilityOrBounty");
	default:                                            return TEXT("None");
	}
}

ECWMicroTreePrimitiveOp FCWMicroTreeEngine::ParsePrimitiveOp(const FString& Str)
{
	const FString T = Str.TrimStartAndEnd();
	if (T.Equals(TEXT("TransferItem"), ESearchCase::IgnoreCase))         return ECWMicroTreePrimitiveOp::TransferItem;
	if (T.Equals(TEXT("WriteBelief"), ESearchCase::IgnoreCase))          return ECWMicroTreePrimitiveOp::WriteBelief;
	if (T.Equals(TEXT("ModifyTrust"), ESearchCase::IgnoreCase))          return ECWMicroTreePrimitiveOp::ModifyTrust;
	if (T.Equals(TEXT("SetEntityOrGateState"), ESearchCase::IgnoreCase)) return ECWMicroTreePrimitiveOp::SetEntityOrGateState;
	if (T.Equals(TEXT("SetHostilityOrBounty"), ESearchCase::IgnoreCase)) return ECWMicroTreePrimitiveOp::SetHostilityOrBounty;
	return ECWMicroTreePrimitiveOp::None;
}

FString FCWMicroTreeEngine::EmotionToString(ECWEmotion Mood)
{
	switch (Mood)
	{
	case ECWEmotion::Cooperative: return TEXT("Cooperative");
	case ECWEmotion::Suspicious:  return TEXT("Suspicious");
	case ECWEmotion::Hostile:     return TEXT("Hostile");
	case ECWEmotion::Defensive:   return TEXT("Defensive");
	case ECWEmotion::Fearful:     return TEXT("Fearful");
	case ECWEmotion::Alert:       return TEXT("Alert");
	case ECWEmotion::Rage:        return TEXT("Rage");
	case ECWEmotion::Greed:       return TEXT("Greed");
	case ECWEmotion::Panic:       return TEXT("Panic");
	default:                      return TEXT("Calm");
	}
}

ECWEmotion FCWMicroTreeEngine::ParseEmotion(const FString& Str)
{
	const FString T = Str.TrimStartAndEnd();
	if (T.Equals(TEXT("Cooperative"), ESearchCase::IgnoreCase)) return ECWEmotion::Cooperative;
	if (T.Equals(TEXT("Suspicious"), ESearchCase::IgnoreCase))  return ECWEmotion::Suspicious;
	if (T.Equals(TEXT("Hostile"), ESearchCase::IgnoreCase))     return ECWEmotion::Hostile;
	if (T.Equals(TEXT("Defensive"), ESearchCase::IgnoreCase))   return ECWEmotion::Defensive;
	if (T.Equals(TEXT("Fearful"), ESearchCase::IgnoreCase))     return ECWEmotion::Fearful;
	if (T.Equals(TEXT("Alert"), ESearchCase::IgnoreCase))       return ECWEmotion::Alert;
	if (T.Equals(TEXT("Rage"), ESearchCase::IgnoreCase))        return ECWEmotion::Rage;
	if (T.Equals(TEXT("Greed"), ESearchCase::IgnoreCase))       return ECWEmotion::Greed;
	if (T.Equals(TEXT("Panic"), ESearchCase::IgnoreCase))       return ECWEmotion::Panic;
	return ECWEmotion::Calm;
}

bool FCWMicroTreeEngine::ContainsForbiddenFuturePromise(const FString& Text)
{
	static const TCHAR* ForbiddenPromises[] = {
		TEXT("以后打八折"), TEXT("以后给你打折"), TEXT("下次打折"), TEXT("全场八折"),
		TEXT("午夜来找我"), TEXT("半夜来找我"), TEXT("明天再给你"), TEXT("改天再给你"),
		TEXT("日后必有重谢"), TEXT("以后再来领")
	};
	for (const TCHAR* Phrase : ForbiddenPromises)
	{
		if (Text.Contains(Phrase))
		{
			return true;
		}
	}
	return false;
}

FString FCWMicroTreeEngine::ClampPlayerOptionText(const FString& InText)
{
	FString Out = InText.TrimStartAndEnd();
	Out.ReplaceInline(TEXT("\r"), TEXT(""));
	Out.ReplaceInline(TEXT("\n"), TEXT(" "));
	if (Out.Len() > MaxPlayerTextChars)
	{
		Out = Out.Left(MaxPlayerTextChars - 1).TrimEnd() + TEXT("…");
	}
	return Out;
}

uint32 FCWMicroTreeEngine::ComputeChannel1OpeningHash(
	const ACWNPCCharacter* NPC,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg)
{
	if (!NPC || !WS)
	{
		return 0;
	}
	uint32 Hash = GetTypeHash(NPC->NPCID);
	const FCWSceneNPCSpec* Spec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const FName Faction = Spec ? Spec->FactionTag : FName();

	// 仅纳入 NPC 自身局部信念、关系、关联任务态与玩家明面可见态（通缉/公开非隐蔽交付物）；
	// 严禁纳入玩家隐蔽道具与未公开 PlayerKnowledge！
	Hash = HashCombine(Hash, static_cast<uint32>(WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) / 10));
	Hash = HashCombine(Hash, static_cast<uint32>(CWDialogueHelper::IsPlayerWanted(WS) ? 1 : 0));
	Hash = HashCombine(Hash, static_cast<uint32>(WS->GetBounty(FName(TEXT("Player"))) > 0 ? 1 : 0));
	Hash = HashCombine(Hash, CWDialogueHelper::BuildQuestStateSignature(WS, Reg, NPC->NPCID, Faction));

	if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPC->NPCID))
	{
		TArray<FName> Keys;
		Slice->Entries.GetKeys(Keys);
		Keys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		for (const FName& K : Keys)
		{
			Hash = HashCombine(Hash, GetTypeHash(K));
			Hash = HashCombine(Hash, GetTypeHash(Slice->Entries[K].Value));
		}
	}

	// 明面可见的非隐蔽交付物
	if (Reg)
	{
		for (const CWDialogueHelper::FCWItemHandoffInfo& H : CWDialogueHelper::ResolveAllActiveItemHandoffs(WS, Reg, NPC->NPCID, Faction))
		{
			if (!H.bConcealed && !H.bSpeakerIsAdverseToHandoff)
			{
				Hash = HashCombine(Hash, GetTypeHash(H.ItemID));
				Hash = HashCombine(Hash, static_cast<uint32>(H.Role));
			}
		}
	}
	return (Hash == 0) ? 1u : Hash;
}

TArray<FName> FCWMicroTreeEngine::CollectRelevantPlayerItems(
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg,
	FName NPCID,
	FName FactionTag,
	int32 MaxItems)
{
	TArray<FName> Results;
	if (!WS || MaxItems <= 0)
	{
		return Results;
	}
	const FCWItemStackContainer* PlayerBag = WS->FindContainer(FName(TEXT("Player_Inventory")));
	if (!PlayerBag || PlayerBag->Stacks.Num() == 0)
	{
		return Results;
	}

	// 收集当前 NPC 关联的活跃任务关键物/作用域标签，从大背包中仅筛选 1~4 件真正相关的筹码
	TSet<FName> ScopeItemIDs;
	TSet<FName> ScopeProps;
	if (Reg)
	{
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
			if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active) { continue; }
			if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPCID, FactionTag)) { continue; }
			for (const FName& KeyItem : QSpec.KeyItemTags)
			{
				ScopeItemIDs.Add(KeyItem);
			}
			for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
			{
				for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
				{
					if (!Hook.RequiredItemOrFactID.IsNone())
					{
						ScopeItemIDs.Add(Hook.RequiredItemOrFactID);
					}
				}
			}
		}
		if (const FCWSceneNPCSpec* NSpec = Reg->FindNPCSpec(NPCID))
		{
			for (const FName& Grant : NSpec->NegotiableGrants) { ScopeItemIDs.Add(Grant); }
		}
		for (const TPair<FName, FCWScenePropSpec>& PropPair : Reg->GetPropSpecMap())
		{
			if (PropPair.Value.OwnerID == NPCID)
			{
				if (!PropPair.Value.PrimaryItem.ItemID.IsNone()) { ScopeItemIDs.Add(PropPair.Value.PrimaryItem.ItemID); }
				for (const FCWSceneItemSpec& Extra : PropPair.Value.ExtraItems) { ScopeItemIDs.Add(Extra.ItemID); }
			}
		}
	}

	struct FScoredItem
	{
		FName ItemID;
		int32 Score = 0;
	};
	TArray<FScoredItem> Candidates;
	TSet<FName> Seen;
	for (const FCWItemStack& Stk : PlayerBag->Stacks)
	{
		if (Stk.Count <= 0 || Stk.ItemID.IsNone() || Seen.Contains(Stk.ItemID)) { continue; }
		if (CWDialogueHelper::IsCurrencyItem(Reg, Stk.ItemID)) { continue; }
		Seen.Add(Stk.ItemID);

		int32 Score = 0;
		if (ScopeItemIDs.Contains(Stk.ItemID)) { Score += 100; }
		if (Stk.OriginalOwnerID == NPCID) { Score += 90; }
		if (Reg)
		{
			if (const FCWContentItemSpec* Spec = Reg->FindItemSpec(Stk.ItemID))
			{
				if (Spec->Category == ECWItemCategory::Evidence) { Score += 50; }
				else if (Spec->Category == ECWItemCategory::Document) { Score += 40; }
				else if (Spec->Rarity == ECWItemRarity::KeyItem) { Score += 45; }
				if (Spec->CausalProperties.Contains(FName(TEXT("Concealed")))) { Score += 25; }
				if (Spec->CausalProperties.Contains(FName(TEXT("SmugglingRecord"))) ||
					Spec->CausalProperties.Contains(FName(TEXT("OfficialSeal"))) ||
					Spec->CausalProperties.Contains(FName(TEXT("FeverCure"))))
				{
					Score += 30;
				}
			}
		}
		if (Score > 0)
		{
			Candidates.Add({ Stk.ItemID, Score });
		}
	}

	Candidates.Sort([](const FScoredItem& A, const FScoredItem& B)
	{
		if (A.Score != B.Score) { return A.Score > B.Score; }
		return A.ItemID.LexicalLess(B.ItemID);
	});

	for (int32 i = 0; i < FMath::Min(MaxItems, Candidates.Num()); ++i)
	{
		Results.Add(Candidates[i].ItemID);
	}
	return Results;
}

TArray<FCWPlayerKnowledgeEntry> FCWMicroTreeEngine::CollectRelevantPlayerKnowledge(
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg,
	FName NPCID,
	FName FactionTag,
	int32 MaxEntries)
{
	TArray<FCWPlayerKnowledgeEntry> Results;
	if (!WS || MaxEntries <= 0)
	{
		return Results;
	}

	TSet<FName> ScopeEntities;
	ScopeEntities.Add(NPCID);
	if (Reg)
	{
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPCID, FactionTag)) { continue; }
			for (const FName& N : QSpec.InvolvedNPCs) { ScopeEntities.Add(N); }
			for (const FName& I : QSpec.KeyItemTags) { ScopeEntities.Add(I); }
		}
	}

	TArray<FCWPlayerKnowledgeEntry> Matched;
	for (const TPair<FName, FCWPlayerKnowledgeEntry>& Pair : WS->GetPlayerKnowledge().Entries)
	{
		const FCWPlayerKnowledgeEntry& E = Pair.Value;
		if (E.State == ECWPlayerKnowledgeState::Invalidated) { continue; }
		bool bRelevant = (E.SourceEntityID == NPCID) || (E.AnchorEntityIDs.Num() == 0);
		if (!bRelevant)
		{
			for (const FName& Anchor : E.AnchorEntityIDs)
			{
				if (ScopeEntities.Contains(Anchor))
				{
					bRelevant = true;
					break;
				}
			}
		}
		if (bRelevant)
		{
			Matched.Add(E);
		}
	}

	Matched.Sort([](const FCWPlayerKnowledgeEntry& A, const FCWPlayerKnowledgeEntry& B)
	{
		if (A.LastUpdatedSeqID != B.LastUpdatedSeqID) { return A.LastUpdatedSeqID > B.LastUpdatedSeqID; }
		return A.FactKey.LexicalLess(B.FactKey);
	});
	for (int32 i = 0; i < FMath::Min(MaxEntries, Matched.Num()); ++i)
	{
		Results.Add(Matched[i]);
	}
	return Results;
}

uint32 FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(
	uint32 OpeningBeliefHash,
	const ACWNPCCharacter* NPC,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg)
{
	if (!NPC || !WS)
	{
		return 0;
	}
	const FCWSceneNPCSpec* Spec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const FName Faction = Spec ? Spec->FactionTag : FName();

	uint32 Hash = (OpeningBeliefHash != 0) ? OpeningBeliefHash : ComputeChannel1OpeningHash(NPC, WS, Reg);
	const int32 Coins = WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
	Hash = HashCombine(Hash, static_cast<uint32>(Coins));

	// 仅对相关 1~4 件筹码（排序稳定）做哈希：反复拿放回原态时哈希严格相等 -> 0 次 LLM 请求
	TArray<FName> RelItems = CollectRelevantPlayerItems(WS, Reg, NPC->NPCID, Faction, MaxRelevantPlayerItems);
	RelItems.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	for (const FName& ItemID : RelItems)
	{
		Hash = HashCombine(Hash, GetTypeHash(ItemID));
		Hash = HashCombine(Hash, static_cast<uint32>(WS->GetItemCount(FName(TEXT("Player_Inventory")), ItemID)));
	}

	TArray<FCWPlayerKnowledgeEntry> RelKnowledge = CollectRelevantPlayerKnowledge(WS, Reg, NPC->NPCID, Faction, 6);
	RelKnowledge.Sort([](const FCWPlayerKnowledgeEntry& A, const FCWPlayerKnowledgeEntry& B) { return A.FactKey.LexicalLess(B.FactKey); });
	for (const FCWPlayerKnowledgeEntry& K : RelKnowledge)
	{
		Hash = HashCombine(Hash, GetTypeHash(K.FactKey));
		Hash = HashCombine(Hash, static_cast<uint32>(K.State));
	}

	return (Hash == 0) ? 1u : Hash;
}

FCWMicroTreeDynamicAllowlist FCWMicroTreeEngine::BuildDynamicAllowlist(
	const ACWNPCCharacter* NPC,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg)
{
	FCWMicroTreeDynamicAllowlist List;
	if (!NPC || !WS)
	{
		return List;
	}
	List.NPCID = NPC->NPCID;
	List.PlayerCoins = WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));

	const FCWSceneNPCSpec* NSpec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const FName Faction = NSpec ? NSpec->FactionTag : FName();

	List.RelevantPlayerItems = CollectRelevantPlayerItems(WS, Reg, NPC->NPCID, Faction, MaxRelevantPlayerItems);
	List.AllowedTargetIDs.AddUnique(NPC->NPCID);
	List.AllowedTargetIDs.AddUnique(FName(TEXT("Player")));
	List.AllowedAnchorIDs.AddUnique(NPC->NPCID);
	List.AllowedItemOrKeyIDs.AddUnique(FName(TEXT("Item_PlayerCoins")));

	for (const FName& ItemID : List.RelevantPlayerItems)
	{
		List.AllowedItemOrKeyIDs.AddUnique(ItemID);
		List.AllowedAnchorIDs.AddUnique(ItemID);
		if (CWDialogueHelper::IsConcealedItem(Reg, ItemID))
		{
			const FString Disp = Reg ? Reg->ResolveEntityDisplayName(ItemID) : ItemID.ToString();
			if (!Disp.IsEmpty())
			{
				List.ConcealedSecretNames.AddUnique(Disp);
			}
		}
	}

	// 收集 NPC 口袋与授权资产/门禁
	if (const FCWItemStackContainer* Pocket = WS->FindContainer(NPC->GetPocketContainerID()))
	{
		for (const FCWItemStack& Stk : Pocket->Stacks)
		{
			if (Stk.Count > 0 && !Stk.ItemID.IsNone())
			{
				List.NPCAuthorizedGrants.AddUnique(Stk.ItemID);
				List.AllowedItemOrKeyIDs.AddUnique(Stk.ItemID);
				List.AllowedAnchorIDs.AddUnique(Stk.ItemID);
			}
		}
	}
	if (NSpec)
	{
		for (const FName& Grant : NSpec->NegotiableGrants)
		{
			if (!Grant.IsNone())
			{
				List.NPCAuthorizedGrants.AddUnique(Grant);
				List.AllowedItemOrKeyIDs.AddUnique(Grant);
				List.AllowedAnchorIDs.AddUnique(Grant);
				if (Grant.ToString().StartsWith(TEXT("Gate_")))
				{
					List.NPCAuthorizedGates.AddUnique(Grant);
					List.AllowedTargetIDs.AddUnique(Grant);
				}
			}
		}
		for (const TPair<FName, int32>& Offer : NSpec->ItemOrServiceCoinCost)
		{
			if (!Offer.Key.IsNone() && Offer.Value > 0)
			{
				List.NPCAuthorizedGrants.AddUnique(Offer.Key);
				List.AllowedItemOrKeyIDs.AddUnique(Offer.Key);
				List.AllowedAnchorIDs.AddUnique(Offer.Key);
			}
		}
		for (const TPair<FName, FString>& Peer : NSpec->RelationNotes)
		{
			if (!Peer.Key.IsNone())
			{
				List.AllowedTargetIDs.AddUnique(Peer.Key);
				List.AllowedAnchorIDs.AddUnique(Peer.Key);
			}
		}
	}

	if (Reg)
	{
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, Faction)) { continue; }
			for (const FName& PeerNPC : QSpec.InvolvedNPCs)
			{
				List.AllowedTargetIDs.AddUnique(PeerNPC);
				List.AllowedAnchorIDs.AddUnique(PeerNPC);
			}
			for (const FName& KeyItem : QSpec.KeyItemTags)
			{
				List.AllowedAnchorIDs.AddUnique(KeyItem);
			}
		}
		// 检查 NPC 所有权门锁/设施
		for (const TPair<FName, FCWScenePropSpec>& PropPair : Reg->GetPropSpecMap())
		{
			if (PropPair.Value.OwnerID == NPC->NPCID &&
				(PropPair.Value.Type == ECWInteractableType::Gate ||
				 PropPair.Value.Type == ECWInteractableType::WoodDoor ||
				 PropPair.Value.Type == ECWInteractableType::VentHatch))
			{
				List.NPCAuthorizedGates.AddUnique(PropPair.Key);
				List.AllowedTargetIDs.AddUnique(PropPair.Key);
				List.AllowedItemOrKeyIDs.AddUnique(PropPair.Key);
			}
		}
	}

	// 允许的通用对话信念键（跨关卡无特化）
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerConfessed"), *NPC->NPCID.ToString())));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerBlamedOther"), *NPC->NPCID.ToString())));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.AlertedByPlayer"), *NPC->NPCID.ToString())));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.DealAgreed"), *NPC->NPCID.ToString())));

	return List;
}

bool FCWMicroTreeEngine::BuildChannel1OpeningRequest(
	const ACWNPCCharacter* NPC,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg,
	FString& OutSystemPrompt,
	FString& OutUserPrompt,
	TSharedPtr<FJsonObject>& OutJsonSchema)
{
	if (!NPC || !WS)
	{
		return false;
	}
	const FCWSceneNPCSpec* NSpec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const FName MyFaction = NSpec ? NSpec->FactionTag : FName();

	TSharedRef<FJsonObject> Ctx = MakeShared<FJsonObject>();
	const FString SpeakerDisplay = NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString();
	Ctx->SetStringField(TEXT("NPCName"), SpeakerDisplay);
	if (NSpec)
	{
		Ctx->SetStringField(TEXT("FactionName"), Reg ? Reg->ResolveEntityDisplayName(NSpec->FactionTag) : NSpec->FactionTag.ToString());
		if (!NSpec->TimelessPersona.IsEmpty())
		{
			Ctx->SetStringField(TEXT("TimelessPersona"), NSpec->TimelessPersona);
		}
		if (NSpec->RoleTags.Num() > 0)
		{
			TArray<FString> RoleParts;
			for (const FName& RT : NSpec->RoleTags) { RoleParts.Add(RT.ToString()); }
			Ctx->SetStringField(TEXT("TimelessRoleTags"), FString::Join(RoleParts, TEXT(", ")));
		}
		if (NSpec->RelationNotes.Num() > 0)
		{
			TSharedRef<FJsonObject> NotesObj = MakeShared<FJsonObject>();
			for (const TPair<FName, FString>& NP : NSpec->RelationNotes)
			{
				NotesObj->SetStringField(Reg ? Reg->ResolveEntityDisplayName(NP.Key) : NP.Key.ToString(), NP.Value);
			}
			Ctx->SetObjectField(TEXT("RelationNotes"), NotesObj);
		}
	}
	Ctx->SetNumberField(TEXT("RelationToPlayer"), WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0));

	// 仅传入玩家明面可见态（通缉/悬赏/非隐蔽非敌对交付物）；物理禁止传入任何隐蔽物品与 PlayerKnowledge！
	TSharedRef<FJsonObject> OvertPlayerObj = MakeShared<FJsonObject>();
	OvertPlayerObj->SetBoolField(TEXT("Wanted"), CWDialogueHelper::IsPlayerWanted(WS));
	OvertPlayerObj->SetNumberField(TEXT("Bounty"), WS->GetBounty(FName(TEXT("Player"))));
	TArray<TSharedPtr<FJsonValue>> OvertItemsArr;
	if (Reg)
	{
		for (const CWDialogueHelper::FCWItemHandoffInfo& H : CWDialogueHelper::ResolveAllActiveItemHandoffs(WS, Reg, NPC->NPCID, MyFaction))
		{
			if (!H.bConcealed && !H.bSpeakerIsAdverseToHandoff)
			{
				OvertItemsArr.Add(MakeShared<FJsonValueString>(H.ItemDisplayName));
			}
		}
	}
	OvertPlayerObj->SetArrayField(TEXT("OvertCarriedItems"), OvertItemsArr);
	Ctx->SetObjectField(TEXT("PlayerOvertState"), OvertPlayerObj);

	// 仅传入此 NPC 的局部认知切片
	TArray<TSharedPtr<FJsonValue>> BeliefsArr;
	if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPC->NPCID))
	{
		for (const TPair<FName, FCWBeliefEntry>& BP : Slice->Entries)
		{
			if (BeliefsArr.Num() >= 8) { break; }
			if (BP.Value.Value.Equals(TEXT("false"), ESearchCase::IgnoreCase)) { continue; }
			if (!CWDialogueHelper::ContainsInternalIdentifierToken(BP.Value.Value) &&
				!BP.Value.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase))
			{
				BeliefsArr.Add(MakeShared<FJsonValueString>(BP.Value.Value));
			}
		}
	}
	Ctx->SetArrayField(TEXT("NPCLocalBeliefs"), BeliefsArr);

	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutUserPrompt);
	FJsonSerializer::Serialize(Ctx, Writer);

	FString RoleBrief = TEXT("You are an in-world RPG NPC greeting the player strictly from your own eyes and ears in natural Simplified Chinese.");
	if (Reg) { RoleBrief = Reg->GetLLMPrompt(TEXT("NPCDialogueRoleBrief"), RoleBrief); }
	OutSystemPrompt = FString::Printf(
		TEXT("%s\n"
			"Channel 1 (Pure NPC Perspective Opening):\n"
			"Speak ONLY from NPCLocalBeliefs, TimelessPersona, RelationNotes, and PlayerOvertState.\n"
			"NEVER guess hidden items, unwitnessed crimes, private player secrets, or unmentioned weather (e.g. snowstorms).\n"
			"Output compact single-line JSON in natural Simplified Chinese (1-2 sentences, <=55 chars) with zero English IDs."),
		*RoleBrief);

	// Channel 1 strict json_schema
	TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
	Props->SetObjectField(TEXT("opening_line"), CWMicroTreeDetail::MakeStringField(TEXT("Natural Simplified Chinese NPC opening, 1-2 sentences")));
	Props->SetObjectField(TEXT("mood"), UCWLLMTransportClient::MakeEnumStringSchema(
		{ TEXT("Calm"), TEXT("Cooperative"), TEXT("Suspicious"), TEXT("Hostile"), TEXT("Defensive"), TEXT("Fearful") }));
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetObjectField(TEXT("properties"), Props);
	Schema->SetArrayField(TEXT("required"), CWMicroTreeDetail::MakeStringJsonArray({ TEXT("opening_line"), TEXT("mood") }));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	OutJsonSchema = Schema;
	return true;
}

bool FCWMicroTreeEngine::VerifyChannel1OpeningResponse(
	const FString& RawJson,
	const TArray<FString>& ConcealedItemDisplayNames,
	FString& OutOpeningLine,
	ECWEmotion& OutOpeningMood,
	FString& OutRejectReason)
{
	OutOpeningLine.Reset();
	OutOpeningMood = ECWEmotion::Calm;
	OutRejectReason.Reset();

	TSharedPtr<FJsonObject> Obj;
	if (!CWMicroTreeDetail::ExtractJsonObjectFromRaw(RawJson, Obj))
	{
		OutRejectReason = TEXT("channel1_malformed_json");
		return false;
	}
	FString Line, MoodStr;
	if (!Obj->TryGetStringField(TEXT("opening_line"), Line))
	{
		OutRejectReason = TEXT("channel1_missing_opening_line");
		return false;
	}
	Line = Line.TrimStartAndEnd();
	if (Line.IsEmpty() || CWDialogueHelper::ContainsInternalIdentifierToken(Line))
	{
		OutRejectReason = TEXT("channel1_empty_or_id_leak");
		return false;
	}
	if (ContainsForbiddenFuturePromise(Line))
	{
		OutRejectReason = TEXT("channel1_forbidden_future_promise");
		return false;
	}
	for (const FString& SecretName : ConcealedItemDisplayNames)
	{
		if (SecretName.Len() >= 2 && Line.Contains(SecretName))
		{
			OutRejectReason = FString::Printf(TEXT("channel1_mind_reading_leak:%s"), *SecretName);
			return false;
		}
	}
	Obj->TryGetStringField(TEXT("mood"), MoodStr);
	OutOpeningLine = Line;
	OutOpeningMood = ParseEmotion(MoodStr);
	return true;
}

bool FCWMicroTreeEngine::BuildChannel2MicroTreeRequest(
	const ACWNPCCharacter* NPC,
	const FString& FrozenOpeningLine,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg,
	FCWMicroTreeDynamicAllowlist& OutAllowlist,
	FString& OutSystemPrompt,
	FString& OutUserPrompt,
	TSharedPtr<FJsonObject>& OutJsonSchema)
{
	if (!NPC || !WS)
	{
		return false;
	}
	OutAllowlist = BuildDynamicAllowlist(NPC, WS, Reg);
	const FCWSceneNPCSpec* NSpec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const FName MyFaction = NSpec ? NSpec->FactionTag : FName();

	TSharedRef<FJsonObject> Ctx = MakeShared<FJsonObject>();
	Ctx->SetStringField(TEXT("NPCID"), NPC->NPCID.ToString());
	Ctx->SetStringField(TEXT("NPCName"), NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString());
	Ctx->SetStringField(TEXT("npc_already_said_opening"), FrozenOpeningLine);
	Ctx->SetNumberField(TEXT("RelationToPlayer"), WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0));
	Ctx->SetNumberField(TEXT("PlayerCoins"), OutAllowlist.PlayerCoins);

	// 仅传 1~4 件相关性筹码子集（绝不传满包杂物）
	TArray<TSharedPtr<FJsonValue>> RelItemsArr;
	for (const FName& ItemID : OutAllowlist.RelevantPlayerItems)
	{
		TSharedRef<FJsonObject> IObj = MakeShared<FJsonObject>();
		IObj->SetStringField(TEXT("id"), ItemID.ToString());
		IObj->SetStringField(TEXT("name"), Reg ? Reg->ResolveEntityDisplayName(ItemID) : ItemID.ToString());
		IObj->SetBoolField(TEXT("concealed"), CWDialogueHelper::IsConcealedItem(Reg, ItemID));
		RelItemsArr.Add(MakeShared<FJsonValueObject>(IObj));
	}
	Ctx->SetArrayField(TEXT("PlayerRelevantItems"), RelItemsArr);

	// NPC 授权资产/门禁
	TArray<TSharedPtr<FJsonValue>> GrantsArr;
	for (const FName& G : OutAllowlist.NPCAuthorizedGrants)
	{
		TSharedRef<FJsonObject> GObj = MakeShared<FJsonObject>();
		GObj->SetStringField(TEXT("id"), G.ToString());
		GObj->SetStringField(TEXT("name"), Reg ? Reg->ResolveEntityDisplayName(G) : G.ToString());
		GrantsArr.Add(MakeShared<FJsonValueObject>(GObj));
	}
	Ctx->SetArrayField(TEXT("NPCAuthorizedGrants"), GrantsArr);

	// 仅传相关性过滤后的 PlayerKnowledge（绝不泄露未获知 WorldTruth）
	TArray<TSharedPtr<FJsonValue>> PKArr;
	for (const FCWPlayerKnowledgeEntry& PK : CollectRelevantPlayerKnowledge(WS, Reg, NPC->NPCID, MyFaction, 6))
	{
		TSharedRef<FJsonObject> PObj = MakeShared<FJsonObject>();
		PObj->SetStringField(TEXT("key"), PK.FactKey.ToString());
		PObj->SetStringField(TEXT("summary"), PK.Summary);
		PKArr.Add(MakeShared<FJsonValueObject>(PObj));
	}
	Ctx->SetArrayField(TEXT("PlayerKnowledge"), PKArr);

	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutUserPrompt);
	FJsonSerializer::Serialize(Ctx, Writer);

	OutSystemPrompt = TEXT(
		"Channel 2 (Player-Side Incremental Micro-Tree):\n"
		"Given read-only npc_already_said_opening, PlayerRelevantItems (1-4 items), PlayerCoins, PlayerKnowledge, and NPCAuthorizedGrants,\n"
		"generate 2-3 crisp Simplified Chinese player dialogue options (1-2 kind=\"ask\" for inquiry with empty effects; 1-2 kind=\"commit\" for real state-changing actions).\n"
		"Strict Rules:\n"
		"1. Every player_text <= 24 Chinese chars; keep on_success_line <= 45 Chinese chars; zero English IDs or markdown in any player-facing text.\n"
		"2. NEVER invent items outside PlayerRelevantItems / NPCAuthorizedGrants / Item_PlayerCoins.\n"
		"3. NEVER promise unfulfilled future perks (discounts later, meet at midnight, etc.).\n"
		"4. At most 1 commit node may include a skill check with up to 2 short pre-baked on_fail_recovery options (0ms fallback).\n"
		"5. ModifyTrust int_value must be non-zero within [-20, 20]; TransferItem int_value must be >= 1; WriteBelief must NEVER use Truth.* keys.\n"
		"6. Output compact single-line JSON with no extra indentation or blank lines.");

	// 动态组装 json_schema，在传输解码层锁死合法枚举
	const TArray<FString> AllowedOps = {
		TEXT("TransferItem"), TEXT("WriteBelief"), TEXT("ModifyTrust"),
		TEXT("SetEntityOrGateState"), TEXT("SetHostilityOrBounty")
	};
	const TArray<FString> AllowedTargets = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedTargetIDs, true);
	const TArray<FString> AllowedItemsAndKeys = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedItemOrKeyIDs, true);
	const TArray<FString> AllowedAnchors = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedAnchorIDs, false);
	const TArray<FString> AllowedMoods = { TEXT("Calm"), TEXT("Cooperative"), TEXT("Suspicious"), TEXT("Hostile"), TEXT("Defensive"), TEXT("Fearful") };

	auto MakeEffectSchema = [&]() -> TSharedRef<FJsonObject>
	{
		TSharedRef<FJsonObject> EffProps = MakeShared<FJsonObject>();
		EffProps->SetObjectField(TEXT("op"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedOps));
		EffProps->SetObjectField(TEXT("source_id"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedTargets));
		EffProps->SetObjectField(TEXT("target_id"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedTargets));
		EffProps->SetObjectField(TEXT("item_or_key_id"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedItemsAndKeys));
		EffProps->SetObjectField(TEXT("string_value"), CWMicroTreeDetail::MakeStringField());
		EffProps->SetObjectField(TEXT("int_value"), CWMicroTreeDetail::MakeIntField());
		TSharedRef<FJsonObject> EffObj = MakeShared<FJsonObject>();
		EffObj->SetStringField(TEXT("type"), TEXT("object"));
		EffObj->SetObjectField(TEXT("properties"), EffProps);
		EffObj->SetArrayField(TEXT("required"), CWMicroTreeDetail::MakeStringJsonArray({ TEXT("op"), TEXT("source_id"), TEXT("target_id"), TEXT("item_or_key_id"), TEXT("string_value"), TEXT("int_value") }));
		EffObj->SetBoolField(TEXT("additionalProperties"), false);
		return EffObj;
	};

	auto MakeEffectsArraySchema = [&]() -> TSharedRef<FJsonObject>
	{
		TSharedRef<FJsonObject> ArrObj = MakeShared<FJsonObject>();
		ArrObj->SetStringField(TEXT("type"), TEXT("array"));
		ArrObj->SetObjectField(TEXT("items"), MakeEffectSchema());
		return ArrObj;
	};

	TSharedRef<FJsonObject> RecProps = MakeShared<FJsonObject>();
	RecProps->SetObjectField(TEXT("option_id"), CWMicroTreeDetail::MakeStringField());
	RecProps->SetObjectField(TEXT("player_text"), CWMicroTreeDetail::MakeStringField());
	RecProps->SetObjectField(TEXT("npc_response"), CWMicroTreeDetail::MakeStringField());
	RecProps->SetObjectField(TEXT("mood"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedMoods));
	RecProps->SetObjectField(TEXT("effects"), MakeEffectsArraySchema());
	RecProps->SetObjectField(TEXT("b_is_exit"), CWMicroTreeDetail::MakeBoolField());
	TSharedRef<FJsonObject> RecItemSchema = MakeShared<FJsonObject>();
	RecItemSchema->SetStringField(TEXT("type"), TEXT("object"));
	RecItemSchema->SetObjectField(TEXT("properties"), RecProps);
	RecItemSchema->SetArrayField(TEXT("required"), CWMicroTreeDetail::MakeStringJsonArray({ TEXT("option_id"), TEXT("player_text"), TEXT("npc_response"), TEXT("mood"), TEXT("effects"), TEXT("b_is_exit") }));
	RecItemSchema->SetBoolField(TEXT("additionalProperties"), false);

	TSharedRef<FJsonObject> RecArrSchema = MakeShared<FJsonObject>();
	RecArrSchema->SetStringField(TEXT("type"), TEXT("array"));
	RecArrSchema->SetObjectField(TEXT("items"), RecItemSchema);

	TSharedRef<FJsonObject> AnchorArrSchema = MakeShared<FJsonObject>();
	AnchorArrSchema->SetStringField(TEXT("type"), TEXT("array"));
	AnchorArrSchema->SetObjectField(TEXT("items"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedAnchors));

	TSharedRef<FJsonObject> NodeProps = MakeShared<FJsonObject>();
	NodeProps->SetObjectField(TEXT("node_id"), CWMicroTreeDetail::MakeStringField());
	NodeProps->SetObjectField(TEXT("kind"), UCWLLMTransportClient::MakeEnumStringSchema({ TEXT("ask"), TEXT("commit") }));
	NodeProps->SetObjectField(TEXT("player_text"), CWMicroTreeDetail::MakeStringField(TEXT("<=24 Chinese chars")));
	NodeProps->SetObjectField(TEXT("required_item_id"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedItemsAndKeys));
	NodeProps->SetObjectField(TEXT("required_min_coins"), CWMicroTreeDetail::MakeIntField());
	NodeProps->SetObjectField(TEXT("skill_name"), UCWLLMTransportClient::MakeEnumStringSchema({ TEXT(""), TEXT("Speech"), TEXT("Barter"), TEXT("Strength"), TEXT("Intelligence"), TEXT("Perception") }));
	NodeProps->SetObjectField(TEXT("skill_dc"), CWMicroTreeDetail::MakeIntField());
	NodeProps->SetObjectField(TEXT("on_success_line"), CWMicroTreeDetail::MakeStringField());
	NodeProps->SetObjectField(TEXT("on_success_mood"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedMoods));
	NodeProps->SetObjectField(TEXT("on_success_effects"), MakeEffectsArraySchema());
	NodeProps->SetObjectField(TEXT("journal_summary"), CWMicroTreeDetail::MakeStringField());
	NodeProps->SetObjectField(TEXT("anchor_ids"), AnchorArrSchema);
	NodeProps->SetObjectField(TEXT("on_fail_line"), CWMicroTreeDetail::MakeStringField());
	NodeProps->SetObjectField(TEXT("on_fail_mood"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedMoods));
	NodeProps->SetObjectField(TEXT("on_fail_recovery"), RecArrSchema);

	TSharedRef<FJsonObject> NodeSchema = MakeShared<FJsonObject>();
	NodeSchema->SetStringField(TEXT("type"), TEXT("object"));
	NodeSchema->SetObjectField(TEXT("properties"), NodeProps);
	NodeSchema->SetArrayField(TEXT("required"), CWMicroTreeDetail::MakeStringJsonArray({
		TEXT("node_id"), TEXT("kind"), TEXT("player_text"), TEXT("on_success_line"),
		TEXT("on_success_mood"), TEXT("on_success_effects")
	}));
	NodeSchema->SetBoolField(TEXT("additionalProperties"), false);

	TSharedRef<FJsonObject> NodesArrSchema = MakeShared<FJsonObject>();
	NodesArrSchema->SetStringField(TEXT("type"), TEXT("array"));
	NodesArrSchema->SetObjectField(TEXT("items"), NodeSchema);

	TSharedRef<FJsonObject> RootProps = MakeShared<FJsonObject>();
	RootProps->SetObjectField(TEXT("nodes"), NodesArrSchema);

	TSharedRef<FJsonObject> RootSchema = MakeShared<FJsonObject>();
	RootSchema->SetStringField(TEXT("type"), TEXT("object"));
	RootSchema->SetObjectField(TEXT("properties"), RootProps);
	RootSchema->SetArrayField(TEXT("required"), CWMicroTreeDetail::MakeStringJsonArray({ TEXT("nodes") }));
	RootSchema->SetBoolField(TEXT("additionalProperties"), false);
	OutJsonSchema = RootSchema;
	return true;
}

FCWMicroTreeVerifyResult FCWMicroTreeEngine::VerifyAndCompileMicroTree(
	const FString& RawJson,
	const FString& FrozenOpeningLine,
	ECWEmotion FrozenOpeningMood,
	uint32 OpeningBeliefHash,
	uint32 ExpectedStateHash,
	uint32 CurrentStateHash,
	uint32 ExpectedEpoch,
	uint32 CurrentEpoch,
	double WorldTime,
	const FCWMicroTreeDynamicAllowlist& Allowlist,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg)
{
	FCWMicroTreeVerifyResult Result;

	// 第 1 关：时序、实体存活与状态指纹校验
	if (ExpectedEpoch != CurrentEpoch)
	{
		Result.RejectReasons.Add(TEXT("epoch_mismatch"));
		return Result;
	}
	if (ExpectedStateHash != 0 && CurrentStateHash != 0 && ExpectedStateHash != CurrentStateHash)
	{
		Result.RejectReasons.Add(TEXT("state_hash_drifted"));
		return Result;
	}
	if (WS && WS->IsEntityDead(Allowlist.NPCID))
	{
		Result.RejectReasons.Add(TEXT("npc_dead"));
		return Result;
	}

	TSharedPtr<FJsonObject> RootObj;
	if (!CWMicroTreeDetail::ExtractJsonObjectFromRaw(RawJson, RootObj))
	{
		Result.RejectReasons.Add(TEXT("malformed_json"));
		return Result;
	}

	const TArray<TSharedPtr<FJsonValue>>* NodesArr = nullptr;
	if (!RootObj->TryGetArrayField(TEXT("nodes"), NodesArr) || !NodesArr || NodesArr->Num() == 0)
	{
		Result.RejectReasons.Add(TEXT("missing_nodes"));
		return Result;
	}

	Result.CompiledTree.NPCID = Allowlist.NPCID;
	Result.CompiledTree.OpeningLine = FrozenOpeningLine;
	Result.CompiledTree.OpeningMood = FrozenOpeningMood;
	Result.CompiledTree.OpeningBeliefHash = OpeningBeliefHash;
	Result.CompiledTree.SourceStateHash = CurrentStateHash != 0 ? CurrentStateHash : ExpectedStateHash;
	Result.CompiledTree.SnapshotEpoch = CurrentEpoch;
	Result.CompiledTree.GeneratedWorldTime = WorldTime;

	bool bUsedRecoveryBudget = false;
	TSet<FName> SeenNodeIDs;

	for (int32 Idx = 0; Idx < NodesArr->Num() && Result.CompiledTree.Nodes.Num() < MaxNodesPerTree; ++Idx)
	{
		const TSharedPtr<FJsonObject> NObj = (*NodesArr)[Idx].IsValid() ? (*NodesArr)[Idx]->AsObject() : nullptr;
		if (!NObj.IsValid())
		{
			++Result.DegradedBadLeafCount;
			continue;
		}

		FCWMicroTreeNode Node;
		FString IdStr, KindStr, PlayerText, SuccessLine, SuccessMoodStr;
		NObj->TryGetStringField(TEXT("node_id"), IdStr);
		NObj->TryGetStringField(TEXT("kind"), KindStr);
		NObj->TryGetStringField(TEXT("player_text"), PlayerText);
		NObj->TryGetStringField(TEXT("on_success_line"), SuccessLine);
		NObj->TryGetStringField(TEXT("on_success_mood"), SuccessMoodStr);

		Node.NodeID = IdStr.IsEmpty() ? FName(*FString::Printf(TEXT("Node_%d"), Idx)) : FName(*IdStr);
		if (SeenNodeIDs.Contains(Node.NodeID))
		{
			Node.NodeID = FName(*FString::Printf(TEXT("%s_%d"), *Node.NodeID.ToString(), Idx));
		}
		Node.Kind = KindStr.Equals(TEXT("commit"), ESearchCase::IgnoreCase)
			? ECWMicroTreeNodeKind::Commit
			: ECWMicroTreeNodeKind::Ask;
		Node.PlayerText = ClampPlayerOptionText(PlayerText);
		Node.OnSuccessLine = SuccessLine.TrimStartAndEnd();
		Node.OnSuccessMood = ParseEmotion(SuccessMoodStr);

		// 第 2 关：文本洁净度与禁止空头支票校验
		if (Node.PlayerText.IsEmpty() || Node.OnSuccessLine.IsEmpty() ||
			CWDialogueHelper::ContainsInternalIdentifierToken(Node.PlayerText) ||
			CWDialogueHelper::ContainsInternalIdentifierToken(Node.OnSuccessLine) ||
			ContainsForbiddenFuturePromise(Node.PlayerText) ||
			ContainsForbiddenFuturePromise(Node.OnSuccessLine))
		{
			++Result.DegradedBadLeafCount;
			Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_text:%s"), *Node.NodeID.ToString()));
			continue;
		}

		FString TopicStr, ReqItemStr, ReqAliveStr, SkillStr;
		if (NObj->TryGetStringField(TEXT("topic_quest_id"), TopicStr) && !TopicStr.IsEmpty())
		{
			Node.TopicQuestID = FName(*TopicStr);
		}
		if (NObj->TryGetStringField(TEXT("required_item_id"), ReqItemStr) && !ReqItemStr.IsEmpty())
		{
			const FName ReqItem(*ReqItemStr);
			if (!Allowlist.AllowedItemOrKeyIDs.Contains(ReqItem))
			{
				++Result.DegradedBadLeafCount;
				Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_req_item:%s"), *ReqItemStr));
				continue;
			}
			Node.RequiredItemID = ReqItem;
		}
		NObj->TryGetNumberField(TEXT("required_min_coins"), Node.RequiredMinCoins);
		Node.RequiredMinCoins = FMath::Max(0, Node.RequiredMinCoins);
		if (NObj->TryGetStringField(TEXT("required_alive_entity_id"), ReqAliveStr) && !ReqAliveStr.IsEmpty())
		{
			Node.RequiredAliveEntityID = FName(*ReqAliveStr);
		}
		if (NObj->TryGetStringField(TEXT("skill_name"), SkillStr) && !SkillStr.IsEmpty())
		{
			Node.SkillName = FName(*SkillStr);
		}
		NObj->TryGetNumberField(TEXT("skill_dc"), Node.SkillCheckDC);
		Node.SkillCheckDC = FMath::Clamp(Node.SkillCheckDC, 0, 100);

		// 第 3 关：原语合法性与权限白名单校验（ask 节点强制 effects=[]）
		bool bLeafEffectsValid = true;
		const TArray<TSharedPtr<FJsonValue>>* EffArr = nullptr;
		if (NObj->TryGetArrayField(TEXT("on_success_effects"), EffArr) && EffArr)
		{
			if (Node.Kind == ECWMicroTreeNodeKind::Ask && EffArr->Num() > 0)
			{
				// 抽屉 3 ask 强制忽略状态原语，降级为纯问询
			}
			else
			{
				for (const TSharedPtr<FJsonValue>& EVal : *EffArr)
				{
					FCWMicroTreeEffect Parsed, Clamped;
					FString EffErr;
					if (!EVal.IsValid() || !CWMicroTreeDetail::ParseEffectFromJson(EVal->AsObject(), Parsed) ||
						!CWMicroTreeDetail::ValidateSingleEffect(Parsed, Clamped, Allowlist, WS, Reg, EffErr))
					{
						bLeafEffectsValid = false;
						Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_effect:%s:%s"), *Node.NodeID.ToString(), *EffErr));
						break;
					}
					Node.OnSuccessEffects.Add(MoveTemp(Clamped));
				}
			}
		}
		if (!bLeafEffectsValid)
		{
			// 第 4 关：局部坏叶降级——仅剥离当前坏节点，不破坏其他合法兄弟节点
			++Result.DegradedBadLeafCount;
			continue;
		}

		// 可选锚点化任务栏活线索
		FString JournalSummary;
		if (NObj->TryGetStringField(TEXT("journal_summary"), JournalSummary))
		{
			JournalSummary = JournalSummary.TrimStartAndEnd();
			if (!JournalSummary.IsEmpty() && !CWDialogueHelper::ContainsInternalIdentifierToken(JournalSummary))
			{
				TArray<FName> ValidAnchors;
				const TArray<TSharedPtr<FJsonValue>>* AnchorArr = nullptr;
				if (NObj->TryGetArrayField(TEXT("anchor_ids"), AnchorArr) && AnchorArr)
				{
					for (const TSharedPtr<FJsonValue>& AVal : *AnchorArr)
					{
						if (AVal.IsValid() && ValidAnchors.Num() < 2)
						{
							const FName AId(*AVal->AsString());
							if (Allowlist.AllowedAnchorIDs.Contains(AId))
							{
								ValidAnchors.AddUnique(AId);
							}
						}
					}
				}
				if (ValidAnchors.Num() > 0)
				{
					Node.OnSuccessJournalLead.FactKey = FName(*FString::Printf(TEXT("Lead.%s.%s"), *Allowlist.NPCID.ToString(), *Node.NodeID.ToString()));
					Node.OnSuccessJournalLead.Summary = JournalSummary.Left(64);
					Node.OnSuccessJournalLead.SourceType = ECWBeliefSource::HeardFromNPC;
					Node.OnSuccessJournalLead.SourceEntityID = Allowlist.NPCID;
					Node.OnSuccessJournalLead.AnchorEntityIDs = MoveTemp(ValidAnchors);
				}
			}
		}

		// 失败分支与至多 1 个节点的预烘焙 0ms 挽回子选项（最多 2 条，深度封顶 1）
		FString FailLine, FailMoodStr;
		if (NObj->TryGetStringField(TEXT("on_fail_line"), FailLine))
		{
			FailLine = FailLine.TrimStartAndEnd();
			if (!CWDialogueHelper::ContainsInternalIdentifierToken(FailLine) && !ContainsForbiddenFuturePromise(FailLine))
			{
				Node.OnFailLine = FailLine;
			}
		}
		if (NObj->TryGetStringField(TEXT("on_fail_mood"), FailMoodStr))
		{
			Node.OnFailMood = ParseEmotion(FailMoodStr);
		}
		const TArray<TSharedPtr<FJsonValue>>* RecArr = nullptr;
		if (Node.Kind == ECWMicroTreeNodeKind::Commit && !bUsedRecoveryBudget &&
			NObj->TryGetArrayField(TEXT("on_fail_recovery"), RecArr) && RecArr && RecArr->Num() > 0)
		{
			for (int32 r = 0; r < RecArr->Num() && Node.OnFailRecoveryOptions.Num() < MaxRecoveryOptionsPerNode; ++r)
			{
				const TSharedPtr<FJsonObject> RObj = (*RecArr)[r].IsValid() ? (*RecArr)[r]->AsObject() : nullptr;
				if (!RObj.IsValid()) { continue; }
				FCWMicroTreeRecoveryOption RecOpt;
				FString RId, RText, RResp, RMood;
				RObj->TryGetStringField(TEXT("option_id"), RId);
				RObj->TryGetStringField(TEXT("player_text"), RText);
				RObj->TryGetStringField(TEXT("npc_response"), RResp);
				RObj->TryGetStringField(TEXT("mood"), RMood);
				RObj->TryGetBoolField(TEXT("b_is_exit"), RecOpt.bIsExit);
				RecOpt.OptionID = RId.IsEmpty() ? FName(*FString::Printf(TEXT("Rec_%d"), r)) : FName(*RId);
				RecOpt.PlayerText = ClampPlayerOptionText(RText);
				RecOpt.NPCResponse = RResp.TrimStartAndEnd();
				RecOpt.Mood = ParseEmotion(RMood);
				if (RecOpt.PlayerText.IsEmpty() ||
					CWDialogueHelper::ContainsInternalIdentifierToken(RecOpt.PlayerText) ||
					CWDialogueHelper::ContainsInternalIdentifierToken(RecOpt.NPCResponse) ||
					ContainsForbiddenFuturePromise(RecOpt.PlayerText) ||
					ContainsForbiddenFuturePromise(RecOpt.NPCResponse))
				{
					continue;
				}
				bool bRecEffOk = true;
				const TArray<TSharedPtr<FJsonValue>>* REffArr = nullptr;
				if (RObj->TryGetArrayField(TEXT("effects"), REffArr) && REffArr)
				{
					for (const TSharedPtr<FJsonValue>& EVal : *REffArr)
					{
						FCWMicroTreeEffect Parsed, Clamped;
						FString EffErr;
						if (!EVal.IsValid() || !CWMicroTreeDetail::ParseEffectFromJson(EVal->AsObject(), Parsed) ||
							!CWMicroTreeDetail::ValidateSingleEffect(Parsed, Clamped, Allowlist, WS, Reg, EffErr))
						{
							bRecEffOk = false;
							break;
						}
						RecOpt.Effects.Add(MoveTemp(Clamped));
					}
				}
				if (bRecEffOk)
				{
					Node.OnFailRecoveryOptions.Add(MoveTemp(RecOpt));
				}
			}
			if (Node.OnFailRecoveryOptions.Num() > 0)
			{
				bUsedRecoveryBudget = true;
			}
		}

		SeenNodeIDs.Add(Node.NodeID);
		Result.CompiledTree.Nodes.Add(MoveTemp(Node));
	}

	Result.AcceptedNodeCount = Result.CompiledTree.Nodes.Num();
	Result.bAccepted = (Result.AcceptedNodeCount > 0);
	return Result;
}

bool FCWMicroTreeEngine::ExecuteMicroTreeEffects(
	UWorld* World,
	ACWNPCCharacter* NPC,
	const TArray<FCWMicroTreeEffect>& Effects,
	const FCWMicroTreeJournalLead& JournalLead,
	FString& OutFailReason)
{
	OutFailReason.Reset();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState || !NPC)
	{
		OutFailReason = TEXT("世界仿真器尚未就绪");
		return false;
	}
	UCWWorldSimulation* Sim = GM->WorldSimulation;
	const UCWWorldState* WS = GM->WorldState;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const FName PlayerInv(TEXT("Player_Inventory"));

	// 1. 事务前校验：确保所有 TransferItem 余额充足，防止双向交换中途部分失败
	TMap<FName, int32> RequiredPlayerDeductions;
	for (const FCWMicroTreeEffect& Eff : Effects)
	{
		if (Eff.Op == ECWMicroTreePrimitiveOp::TransferItem && Eff.SourceID == FName(TEXT("Player")))
		{
			RequiredPlayerDeductions.FindOrAdd(Eff.ItemOrKeyID) += FMath::Max(1, Eff.IntValue);
		}
	}
	for (const TPair<FName, int32>& Req : RequiredPlayerDeductions)
	{
		if (WS->GetItemCount(PlayerInv, Req.Key) < Req.Value)
		{
			const FString Disp = Reg ? Reg->ResolveEntityDisplayName(Req.Key) : Req.Key.ToString();
			OutFailReason = FString::Printf(TEXT("手头缺少足够数量的「%s」"), *Disp);
			return false;
		}
	}

	// 2. 按五类原子原语经单写者执行
	for (const FCWMicroTreeEffect& Eff : Effects)
	{
		switch (Eff.Op)
		{
		case ECWMicroTreePrimitiveOp::TransferItem:
		{
			const int32 Qty = FMath::Max(1, Eff.IntValue);
			if (Eff.SourceID == FName(TEXT("Player")))
			{
				if (!Sim->RemoveItemStack(PlayerInv, Eff.ItemOrKeyID, Qty))
				{
					OutFailReason = TEXT("扣除随身物品失败");
					return false;
				}
				if (!Eff.TargetID.IsNone() && Eff.TargetID != FName(TEXT("Player")))
				{
					const FName DestPocket(*FString::Printf(TEXT("Pocket_%s"), *Eff.TargetID.ToString()));
					Sim->AddItemStack(DestPocket, FCWItemStack(Eff.ItemOrKeyID, Qty, false, FName(TEXT("Player"))));
				}
			}
			else if (Eff.TargetID == FName(TEXT("Player")))
			{
				const FName SrcPocket = NPC->GetPocketContainerID();
				if (WS->GetItemCount(SrcPocket, Eff.ItemOrKeyID) >= Qty)
				{
					Sim->MoveItem(SrcPocket, PlayerInv, Eff.ItemOrKeyID, Qty);
				}
				else
				{
					float Weight = 0.2f;
					int32 Value = 20;
					if (const FCWContentItemSpec* Spec = Reg ? Reg->FindItemSpec(Eff.ItemOrKeyID) : nullptr)
					{
						Weight = Spec->UnitWeight;
						Value = Spec->UnitValue;
					}
					Sim->AddItemStack(PlayerInv, FCWItemStack(Eff.ItemOrKeyID, Qty, false, NPC->NPCID, Weight, Value));
				}
			}
			break;
		}
		case ECWMicroTreePrimitiveOp::WriteBelief:
		{
			if (Eff.ItemOrKeyID.ToString().StartsWith(TEXT("Truth."))) { break; }
			if (Eff.TargetID == FName(TEXT("Player")))
			{
				Sim->UpsertPlayerKnowledge(
					Eff.ItemOrKeyID,
					Eff.StringValue.IsEmpty() ? Eff.ItemOrKeyID.ToString() : Eff.StringValue,
					ECWBeliefSource::HeardFromNPC,
					NPC->NPCID,
					{ NPC->NPCID },
					ECWPlayerKnowledgeState::Active);
			}
			else
			{
				const FName TgtNPC = Eff.TargetID.IsNone() ? NPC->NPCID : Eff.TargetID;
				Sim->SetIsolatedNPCBelief(
					TgtNPC,
					Eff.ItemOrKeyID,
					Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue,
					0.9f,
					ECWBeliefSource::PlayerClaim,
					FName(TEXT("Player")));
			}
			break;
		}
		case ECWMicroTreePrimitiveOp::ModifyTrust:
		{
			const int32 ClampedDelta = FMath::Clamp(Eff.IntValue, -MaxTrustDeltaPerEffect, MaxTrustDeltaPerEffect);
			const FName TgtNPC = Eff.TargetID.IsNone() ? NPC->NPCID : Eff.TargetID;
			Sim->ModifyRelation(TgtNPC, FName(TEXT("Player")), ClampedDelta, false);
			break;
		}
		case ECWMicroTreePrimitiveOp::SetEntityOrGateState:
		{
			const FName TargetEntity = Eff.TargetID.IsNone() ? Eff.ItemOrKeyID : Eff.TargetID;
			const FName StateKey = Eff.ItemOrKeyID.IsNone() ? FName(TEXT("Opened")) : Eff.ItemOrKeyID;
			const FString StateVal = Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue;
			Sim->SetEntityStateFlag(TargetEntity, StateKey, StateVal);
			if (TargetEntity.ToString().StartsWith(TEXT("Gate_")) && World)
			{
				Sim->EmitEvent(
					FGameplayTag::RequestGameplayTag(TEXT("Act.Gate.Open"), false),
					NPC->NPCID,
					TargetEntity,
					FString::Printf(TEXT("{\"GateID\":\"%s\"}"), *TargetEntity.ToString()));
			}
			break;
		}
		case ECWMicroTreePrimitiveOp::SetHostilityOrBounty:
		{
			const FName TgtNPC = Eff.TargetID.IsNone() ? NPC->NPCID : Eff.TargetID;
			Sim->ModifyRelation(TgtNPC, FName(TEXT("Player")), -60, false);
			if (Eff.IntValue > 0)
			{
				Sim->AddBounty(FName(TEXT("Player")), FMath::Clamp(Eff.IntValue, 1, 200));
			}
			break;
		}
		default:
			break;
		}
	}

	if (JournalLead.IsValid())
	{
		Sim->UpsertPlayerKnowledge(
			JournalLead.FactKey,
			JournalLead.Summary,
			JournalLead.SourceType,
			JournalLead.SourceEntityID.IsNone() ? NPC->NPCID : JournalLead.SourceEntityID,
			JournalLead.AnchorEntityIDs,
			ECWPlayerKnowledgeState::Active);
	}
	return true;
}

FString FCWMicroTreeEngine::SerializeMicroTreeToJson(const FCWDialogueMicroTree& Tree)
{
	if (!Tree.HasValidOpening() && !Tree.HasNodes())
	{
		return FString();
	}
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("npc_id"), Tree.NPCID.ToString());
	Root->SetStringField(TEXT("opening_line"), Tree.OpeningLine);
	Root->SetStringField(TEXT("opening_mood"), EmotionToString(Tree.OpeningMood));
	Root->SetNumberField(TEXT("opening_hash"), static_cast<double>(Tree.OpeningBeliefHash));
	Root->SetNumberField(TEXT("state_hash"), static_cast<double>(Tree.SourceStateHash));
	Root->SetNumberField(TEXT("epoch"), static_cast<double>(Tree.SnapshotEpoch));
	Root->SetNumberField(TEXT("generated_time"), Tree.GeneratedWorldTime);

	TArray<TSharedPtr<FJsonValue>> NodesArr;
	for (const FCWMicroTreeNode& N : Tree.Nodes)
	{
		TSharedRef<FJsonObject> NObj = MakeShared<FJsonObject>();
		NObj->SetStringField(TEXT("node_id"), N.NodeID.ToString());
		NObj->SetStringField(TEXT("kind"), N.Kind == ECWMicroTreeNodeKind::Commit ? TEXT("commit") : TEXT("ask"));
		NObj->SetStringField(TEXT("topic_quest_id"), N.TopicQuestID.IsNone() ? TEXT("") : N.TopicQuestID.ToString());
		NObj->SetStringField(TEXT("player_text"), N.PlayerText);
		NObj->SetStringField(TEXT("required_item_id"), N.RequiredItemID.IsNone() ? TEXT("") : N.RequiredItemID.ToString());
		NObj->SetNumberField(TEXT("required_min_coins"), N.RequiredMinCoins);
		NObj->SetStringField(TEXT("required_alive_entity_id"), N.RequiredAliveEntityID.IsNone() ? TEXT("") : N.RequiredAliveEntityID.ToString());
		NObj->SetStringField(TEXT("skill_name"), N.SkillName.IsNone() ? TEXT("") : N.SkillName.ToString());
		NObj->SetNumberField(TEXT("skill_dc"), N.SkillCheckDC);
		NObj->SetStringField(TEXT("on_success_line"), N.OnSuccessLine);
		NObj->SetStringField(TEXT("on_success_mood"), EmotionToString(N.OnSuccessMood));
		TArray<TSharedPtr<FJsonValue>> SuccEffs;
		for (const FCWMicroTreeEffect& E : N.OnSuccessEffects) { SuccEffs.Add(MakeShared<FJsonValueObject>(CWMicroTreeDetail::SerializeEffectToJson(E))); }
		NObj->SetArrayField(TEXT("on_success_effects"), SuccEffs);
		if (N.OnSuccessJournalLead.IsValid())
		{
			TSharedRef<FJsonObject> LeadObj = MakeShared<FJsonObject>();
			LeadObj->SetStringField(TEXT("fact_key"), N.OnSuccessJournalLead.FactKey.ToString());
			LeadObj->SetStringField(TEXT("summary"), N.OnSuccessJournalLead.Summary);
			LeadObj->SetNumberField(TEXT("source_type"), static_cast<int32>(N.OnSuccessJournalLead.SourceType));
			LeadObj->SetStringField(TEXT("source_entity_id"), N.OnSuccessJournalLead.SourceEntityID.ToString());
			LeadObj->SetArrayField(TEXT("anchor_ids"), CWMicroTreeDetail::MakeStringJsonArray(CWMicroTreeDetail::NamesToStrings(N.OnSuccessJournalLead.AnchorEntityIDs)));
			NObj->SetObjectField(TEXT("journal_lead"), LeadObj);
		}
		NObj->SetStringField(TEXT("on_fail_line"), N.OnFailLine);
		NObj->SetStringField(TEXT("on_fail_mood"), EmotionToString(N.OnFailMood));
		TArray<TSharedPtr<FJsonValue>> FailEffs;
		for (const FCWMicroTreeEffect& E : N.OnFailEffects) { FailEffs.Add(MakeShared<FJsonValueObject>(CWMicroTreeDetail::SerializeEffectToJson(E))); }
		NObj->SetArrayField(TEXT("on_fail_effects"), FailEffs);
		TArray<TSharedPtr<FJsonValue>> RecArr;
		for (const FCWMicroTreeRecoveryOption& R : N.OnFailRecoveryOptions)
		{
			TSharedRef<FJsonObject> RObj = MakeShared<FJsonObject>();
			RObj->SetStringField(TEXT("option_id"), R.OptionID.ToString());
			RObj->SetStringField(TEXT("player_text"), R.PlayerText);
			RObj->SetStringField(TEXT("npc_response"), R.NPCResponse);
			RObj->SetStringField(TEXT("mood"), EmotionToString(R.Mood));
			RObj->SetStringField(TEXT("required_item_id"), R.RequiredItemID.IsNone() ? TEXT("") : R.RequiredItemID.ToString());
			RObj->SetNumberField(TEXT("required_min_coins"), R.RequiredMinCoins);
			RObj->SetBoolField(TEXT("b_is_exit"), R.bIsExit);
			TArray<TSharedPtr<FJsonValue>> REffs;
			for (const FCWMicroTreeEffect& E : R.Effects) { REffs.Add(MakeShared<FJsonValueObject>(CWMicroTreeDetail::SerializeEffectToJson(E))); }
			RObj->SetArrayField(TEXT("effects"), REffs);
			RecArr.Add(MakeShared<FJsonValueObject>(RObj));
		}
		NObj->SetArrayField(TEXT("on_fail_recovery"), RecArr);
		NObj->SetBoolField(TEXT("b_visited"), N.bVisited);
		NObj->SetBoolField(TEXT("b_consumed"), N.bConsumed);
		NodesArr.Add(MakeShared<FJsonValueObject>(NObj));
	}
	Root->SetArrayField(TEXT("nodes"), NodesArr);

	FString OutJson;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutJson);
	FJsonSerializer::Serialize(Root, Writer);
	return OutJson;
}

bool FCWMicroTreeEngine::DeserializeMicroTreeFromJson(const FString& JsonStr, FCWDialogueMicroTree& OutTree)
{
	OutTree.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!CWMicroTreeDetail::ExtractJsonObjectFromRaw(JsonStr, Root))
	{
		return false;
	}
	FString Str;
	if (Root->TryGetStringField(TEXT("npc_id"), Str) && !Str.IsEmpty()) { OutTree.NPCID = FName(*Str); }
	Root->TryGetStringField(TEXT("opening_line"), OutTree.OpeningLine);
	if (Root->TryGetStringField(TEXT("opening_mood"), Str)) { OutTree.OpeningMood = ParseEmotion(Str); }
	double Num = 0.0;
	if (Root->TryGetNumberField(TEXT("opening_hash"), Num)) { OutTree.OpeningBeliefHash = static_cast<uint32>(Num); }
	if (Root->TryGetNumberField(TEXT("state_hash"), Num)) { OutTree.SourceStateHash = static_cast<uint32>(Num); }
	if (Root->TryGetNumberField(TEXT("epoch"), Num)) { OutTree.SnapshotEpoch = static_cast<uint32>(Num); }
	Root->TryGetNumberField(TEXT("generated_time"), OutTree.GeneratedWorldTime);

	const TArray<TSharedPtr<FJsonValue>>* NodesArr = nullptr;
	if (Root->TryGetArrayField(TEXT("nodes"), NodesArr) && NodesArr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *NodesArr)
		{
			const TSharedPtr<FJsonObject> NObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!NObj.IsValid()) { continue; }
			FCWMicroTreeNode N;
			if (NObj->TryGetStringField(TEXT("node_id"), Str) && !Str.IsEmpty()) { N.NodeID = FName(*Str); }
			if (NObj->TryGetStringField(TEXT("kind"), Str)) { N.Kind = Str.Equals(TEXT("commit"), ESearchCase::IgnoreCase) ? ECWMicroTreeNodeKind::Commit : ECWMicroTreeNodeKind::Ask; }
			if (NObj->TryGetStringField(TEXT("topic_quest_id"), Str) && !Str.IsEmpty()) { N.TopicQuestID = FName(*Str); }
			NObj->TryGetStringField(TEXT("player_text"), N.PlayerText);
			if (NObj->TryGetStringField(TEXT("required_item_id"), Str) && !Str.IsEmpty()) { N.RequiredItemID = FName(*Str); }
			NObj->TryGetNumberField(TEXT("required_min_coins"), N.RequiredMinCoins);
			if (NObj->TryGetStringField(TEXT("required_alive_entity_id"), Str) && !Str.IsEmpty()) { N.RequiredAliveEntityID = FName(*Str); }
			if (NObj->TryGetStringField(TEXT("skill_name"), Str) && !Str.IsEmpty()) { N.SkillName = FName(*Str); }
			NObj->TryGetNumberField(TEXT("skill_dc"), N.SkillCheckDC);
			NObj->TryGetStringField(TEXT("on_success_line"), N.OnSuccessLine);
			if (NObj->TryGetStringField(TEXT("on_success_mood"), Str)) { N.OnSuccessMood = ParseEmotion(Str); }

			const TArray<TSharedPtr<FJsonValue>>* EffArr = nullptr;
			if (NObj->TryGetArrayField(TEXT("on_success_effects"), EffArr) && EffArr)
			{
				for (const auto& EVal : *EffArr)
				{
					FCWMicroTreeEffect Eff;
					if (EVal.IsValid() && CWMicroTreeDetail::ParseEffectFromJson(EVal->AsObject(), Eff)) { N.OnSuccessEffects.Add(MoveTemp(Eff)); }
				}
			}
			const TSharedPtr<FJsonObject>* LeadObj = nullptr;
			if (NObj->TryGetObjectField(TEXT("journal_lead"), LeadObj) && LeadObj && (*LeadObj).IsValid())
			{
				if ((*LeadObj)->TryGetStringField(TEXT("fact_key"), Str) && !Str.IsEmpty()) { N.OnSuccessJournalLead.FactKey = FName(*Str); }
				(*LeadObj)->TryGetStringField(TEXT("summary"), N.OnSuccessJournalLead.Summary);
				int32 SrcInt = 0;
				if ((*LeadObj)->TryGetNumberField(TEXT("source_type"), SrcInt)) { N.OnSuccessJournalLead.SourceType = static_cast<ECWBeliefSource>(SrcInt); }
				if ((*LeadObj)->TryGetStringField(TEXT("source_entity_id"), Str) && !Str.IsEmpty()) { N.OnSuccessJournalLead.SourceEntityID = FName(*Str); }
				const TArray<TSharedPtr<FJsonValue>>* AArr = nullptr;
				if ((*LeadObj)->TryGetArrayField(TEXT("anchor_ids"), AArr) && AArr)
				{
					for (const auto& AVal : *AArr)
					{
						if (AVal.IsValid()) { N.OnSuccessJournalLead.AnchorEntityIDs.AddUnique(FName(*AVal->AsString())); }
					}
				}
			}
			NObj->TryGetStringField(TEXT("on_fail_line"), N.OnFailLine);
			if (NObj->TryGetStringField(TEXT("on_fail_mood"), Str)) { N.OnFailMood = ParseEmotion(Str); }
			if (NObj->TryGetArrayField(TEXT("on_fail_effects"), EffArr) && EffArr)
			{
				for (const auto& EVal : *EffArr)
				{
					FCWMicroTreeEffect Eff;
					if (EVal.IsValid() && CWMicroTreeDetail::ParseEffectFromJson(EVal->AsObject(), Eff)) { N.OnFailEffects.Add(MoveTemp(Eff)); }
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* RecArr = nullptr;
			if (NObj->TryGetArrayField(TEXT("on_fail_recovery"), RecArr) && RecArr)
			{
				for (const auto& RVal : *RecArr)
				{
					const TSharedPtr<FJsonObject> RObj = RVal.IsValid() ? RVal->AsObject() : nullptr;
					if (!RObj.IsValid()) { continue; }
					FCWMicroTreeRecoveryOption Rec;
					if (RObj->TryGetStringField(TEXT("option_id"), Str) && !Str.IsEmpty()) { Rec.OptionID = FName(*Str); }
					RObj->TryGetStringField(TEXT("player_text"), Rec.PlayerText);
					RObj->TryGetStringField(TEXT("npc_response"), Rec.NPCResponse);
					if (RObj->TryGetStringField(TEXT("mood"), Str)) { Rec.Mood = ParseEmotion(Str); }
					if (RObj->TryGetStringField(TEXT("required_item_id"), Str) && !Str.IsEmpty()) { Rec.RequiredItemID = FName(*Str); }
					RObj->TryGetNumberField(TEXT("required_min_coins"), Rec.RequiredMinCoins);
					RObj->TryGetBoolField(TEXT("b_is_exit"), Rec.bIsExit);
					const TArray<TSharedPtr<FJsonValue>>* REffArr = nullptr;
					if (RObj->TryGetArrayField(TEXT("effects"), REffArr) && REffArr)
					{
						for (const auto& EVal : *REffArr)
						{
							FCWMicroTreeEffect Eff;
							if (EVal.IsValid() && CWMicroTreeDetail::ParseEffectFromJson(EVal->AsObject(), Eff)) { Rec.Effects.Add(MoveTemp(Eff)); }
						}
					}
					N.OnFailRecoveryOptions.Add(MoveTemp(Rec));
				}
			}
			NObj->TryGetBoolField(TEXT("b_visited"), N.bVisited);
			NObj->TryGetBoolField(TEXT("b_consumed"), N.bConsumed);
			OutTree.Nodes.Add(MoveTemp(N));
		}
	}
	return OutTree.HasValidOpening() || OutTree.HasNodes();
}
