// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWMicroTreeEngine.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWWorldActionService.h"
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

	static FString HumanizeBeliefKeyToken(const FName& Key)
	{
		const FString Raw = Key.ToString();
		int32 LastDot = INDEX_NONE;
		const FString Tail = Raw.FindLastChar(TEXT('.'), LastDot) ? Raw.Mid(LastDot + 1) : Raw;
		FString Out;
		Out.Reserve(Tail.Len() + 8);
		for (int32 i = 0; i < Tail.Len(); ++i)
		{
			const TCHAR Ch = Tail[i];
			if (Ch == TEXT('_'))
			{
				Out.AppendChar(TEXT(' '));
				continue;
			}
			if (i > 0 && FChar::IsUpper(Ch) && !FChar::IsUpper(Tail[i - 1]) && Tail[i - 1] != TEXT('_'))
			{
				Out.AppendChar(TEXT(' '));
			}
			Out.AppendChar(Ch);
		}
		return Out.TrimStartAndEnd();
	}

	static void AppendNPCGroundedPerspectiveContext(
		const TSharedRef<FJsonObject>& Ctx,
		const ACWNPCCharacter* NPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const FCWSceneNPCSpec* NSpec,
		FName MyFaction)
	{
		if (!NPC || !WS)
		{
			return;
		}

		// 1. 当前所在区域的公开局势（ZoneDisplayName + 公开 ZoneFlags，零私密信息）
		if (Reg)
		{
			const FName ZoneID = CWDialogueHelper::ResolveZoneIDForLocation(NPC->GetActorLocation(), Reg);
			if (!ZoneID.IsNone())
			{
				for (const FCWContentZoneSpec& ZSpec : Reg->GetAllZones())
				{
					if (ZSpec.ZoneID != ZoneID) { continue; }
					TArray<FString> FlagParts;
					if (const FCWZoneStateRecord* ZRec = WS->FindZoneState(ZoneID))
					{
						if (!ZRec->AlertStateTag.IsNone())
						{
							FlagParts.Add(FString::Printf(TEXT("Alert=%s"), *ZRec->AlertStateTag.ToString()));
						}
						for (const TPair<FName, FString>& FP : ZRec->ZoneFlags)
						{
							FlagParts.Add(FString::Printf(TEXT("%s=%s"), *FP.Key.ToString(), *FP.Value));
						}
					}
					else
					{
						for (const TPair<FName, FString>& FP : ZSpec.ZoneFlags)
						{
							FlagParts.Add(FString::Printf(TEXT("%s=%s"), *FP.Key.ToString(), *FP.Value));
						}
					}
					const FString ZoneName = ZSpec.DisplayName.IsEmpty() ? ZSpec.ZoneID.ToString() : ZSpec.DisplayName;
					Ctx->SetStringField(TEXT("ZoneSituation"), FlagParts.Num() > 0
						? FString::Printf(TEXT("%s (%s)"), *ZoneName, *FString::Join(FlagParts, TEXT(", ")))
						: ZoneName);
					break;
				}
			}

			// 1b. 全域公开封锁/戒严态势（严格只读公开 ZoneFlags，绝不读取 WorldTruth 或 GetPlayerKnowledge）
			TArray<FString> PublicRestrictParts;
			for (const FCWContentZoneSpec& ZSpec : Reg->GetAllZones())
			{
				const TMap<FName, FString>* Flags = &ZSpec.ZoneFlags;
				if (const FCWZoneStateRecord* ZRec = WS->FindZoneState(ZSpec.ZoneID))
				{
					Flags = &ZRec->ZoneFlags;
				}
				const FString Gate = Flags->FindRef(FName(TEXT("GateAccess")));
				const FString Supply = Flags->FindRef(FName(TEXT("SupplyStatus")));
				const FString ZName = ZSpec.DisplayName.IsEmpty() ? ZSpec.ZoneID.ToString() : ZSpec.DisplayName;
				if (Gate.Equals(TEXT("Restricted"), ESearchCase::IgnoreCase) || Gate.Equals(TEXT("Locked"), ESearchCase::IgnoreCase))
				{
					PublicRestrictParts.Add(FString::Printf(TEXT("%s：通行受限"), *ZName));
				}
				else if (Supply.Equals(TEXT("Blockaded"), ESearchCase::IgnoreCase))
				{
					PublicRestrictParts.Add(FString::Printf(TEXT("%s：补给封锁"), *ZName));
				}
				else if (Supply.Equals(TEXT("CriticalLow"), ESearchCase::IgnoreCase))
				{
					PublicRestrictParts.Add(FString::Printf(TEXT("%s：补给紧缺"), *ZName));
				}
			}
			if (PublicRestrictParts.Num() > 0)
			{
				Ctx->SetStringField(TEXT("GlobalPublicSituation"), FString::Join(PublicRestrictParts, TEXT("；")));
			}
		}

		// 2. NPC 角色视角可见的当前任务诉求（NPCActiveStakes，严格零 WorldTruth）
		TArray<TSharedPtr<FJsonValue>> StakesArr;
		if (Reg)
		{
			for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
			{
				if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction)) { continue; }
				const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
				if (!QState || (QState->Lifecycle != ECWQuestLifecycle::Active &&
					QState->Lifecycle != ECWQuestLifecycle::Resolved &&
					QState->Lifecycle != ECWQuestLifecycle::Failed))
				{
					continue;
				}
				const FString Hint = CWDialogueHelper::ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
				if (Hint.IsEmpty()) { continue; }
				const TCHAR* StatePrefix = (QState->Lifecycle == ECWQuestLifecycle::Resolved)
					? TEXT("[已解决] ")
					: ((QState->Lifecycle == ECWQuestLifecycle::Failed) ? TEXT("[已受挫] ") : TEXT("[当前牵挂] "));
				const FString StakeLine = FString::Printf(TEXT("%s%s：%s"), StatePrefix, *QSpec.Title, *Hint);
				StakesArr.Add(MakeShared<FJsonValueString>(StakeLine));
				if (StakesArr.Num() >= 4) { break; }
			}
		}
		Ctx->SetArrayField(TEXT("NPCActiveStakes"), StakesArr);

		// 3. 可读的 NPC 局部认知切片（不再丢弃 Value=="true" 的布尔信念，同时合并近期记忆摘要）
		TArray<TSharedPtr<FJsonValue>> BeliefsArr;
		TSet<FString> SeenBeliefs;
		if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPC->NPCID))
		{
			for (const TPair<FName, FCWBeliefEntry>& BP : Slice->Entries)
			{
				if (BeliefsArr.Num() >= 8) { break; }
				if (BP.Value.Value.Equals(TEXT("false"), ESearchCase::IgnoreCase)) { continue; }
				FString Readable;
				if (BP.Value.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) ||
					BP.Value.Value.Equals(TEXT("completed"), ESearchCase::IgnoreCase))
				{
					Readable = HumanizeBeliefKeyToken(BP.Key);
				}
				else if (!CWDialogueHelper::ContainsInternalIdentifierToken(BP.Value.Value))
				{
					Readable = BP.Value.Value;
				}
				if (!Readable.IsEmpty() && !SeenBeliefs.Contains(Readable))
				{
					SeenBeliefs.Add(Readable);
					BeliefsArr.Add(MakeShared<FJsonValueString>(Readable));
				}
			}
		}
		if (const UCWNPCMemoryComponent* MemComp = NPC->GetMemoryComponent())
		{
			TArray<FName> EmptyEntities;
			TArray<FName> FocusFactions;
			if (!MyFaction.IsNone()) { FocusFactions.Add(MyFaction); }
			TArray<FName> EmptyQuests;
			for (const FCWNPCMemoryRecord& Mem : MemComp->RetrieveRelevantMemories(EmptyEntities, FocusFactions, EmptyQuests, -1.0, 3))
			{
				if (BeliefsArr.Num() >= 8) { break; }
				const FString Sum = Mem.Summary.TrimStartAndEnd();
				if (!Sum.IsEmpty() && !CWDialogueHelper::ContainsInternalIdentifierToken(Sum) && !SeenBeliefs.Contains(Sum))
				{
					SeenBeliefs.Add(Sum);
					BeliefsArr.Add(MakeShared<FJsonValueString>(Sum));
				}
			}
		}
		Ctx->SetArrayField(TEXT("NPCLocalBeliefs"), BeliefsArr);
	}

	static FString SanitizeMetaPlayerWord(FString Text)
	{
		Text.ReplaceInline(TEXT("委托玩家"), TEXT("委托你"));
		Text.ReplaceInline(TEXT("向玩家"), TEXT("向你"));
		Text.ReplaceInline(TEXT("给玩家"), TEXT("给你"));
		Text.ReplaceInline(TEXT("玩家"), TEXT("你"));
		return Text;
	}

	static bool IsTrivialJournalBoilerplate(const FString& Summary)
	{
		const FString T = Summary.TrimStartAndEnd();
		if (T.Len() < 8)
		{
			return true;
		}
		static const TCHAR* TrivialPrefixes[] = {
			TEXT("询问了"), TEXT("打听了镇上的近况"), TEXT("询问了店内的"),
			TEXT("询问了药铺"), TEXT("询问了关于"), TEXT("向对方询问"),
			TEXT("了解了近况"), TEXT("询问了草药茶")
		};
		for (const TCHAR* Prefix : TrivialPrefixes)
		{
			if (T.StartsWith(Prefix))
			{
				return true;
			}
		}
		return false;
	}

	static bool IsClaimingItemPurchaseText(const FString& Text)
	{
		static const TCHAR* BuyVerbs[] = {
			TEXT("买一份"), TEXT("买一点"), TEXT("买点"), TEXT("买些"), TEXT("买一"),
			TEXT("买套"), TEXT("购买"), TEXT("买走"), TEXT("卖给我"), TEXT("来一碗"),
			TEXT("买下")
		};
		for (const TCHAR* Verb : BuyVerbs)
		{
			if (Text.Contains(Verb))
			{
				return true;
			}
		}
		return false;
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
			if (EffectiveSrc == EffectiveTgt)
			{
				OutReason = TEXT("self_transfer_noop");
				return false;
			}
			OutClampedEff.SourceID = EffectiveSrc;
			OutClampedEff.TargetID = EffectiveTgt;

			// 若由 NPC 交给玩家：非授权常规零售品归抽屉 1/交易面板；若同时属于 NegotiableGrants 则允许经叙事交涉/检定授予，后续经济校验再拦截纯现金重复售卖
			if (EffectiveSrc == Allowlist.NPCID && EffectiveTgt == FName(TEXT("Player")))
			{
				const bool bIsNegotiableGrant = Allowlist.NPCAuthorizedGrants.Contains(RawEff.ItemOrKeyID);
				if (Allowlist.RoutineRetailItems.Contains(RawEff.ItemOrKeyID) && !bIsNegotiableGrant)
				{
					OutReason = FString::Printf(TEXT("routine_retail_belongs_to_drawer1:%s"), *RawEff.ItemOrKeyID.ToString());
					return false;
				}
				const bool bAuthorized = bIsNegotiableGrant ||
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
				if (!bIsCoins && Allowlist.BoughtRetailFromSpeakerItems.Contains(RawEff.ItemOrKeyID))
				{
					OutReason = FString::Printf(TEXT("circular_retail_giveback:%s"), *RawEff.ItemOrKeyID.ToString());
					return false;
				}
				if (!bIsCoins && !Allowlist.RelevantPlayerItems.Contains(RawEff.ItemOrKeyID))
				{
					OutReason = FString::Printf(TEXT("player_item_not_owned:%s"), *RawEff.ItemOrKeyID.ToString());
					return false;
				}
				if (!bIsCoins && WS && Reg)
				{
					if (const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(RawEff.ItemOrKeyID);
						ItemSpec && ItemSpec->Rarity == ECWItemRarity::KeyItem && ItemSpec->Category != ECWItemCategory::Consumable)
					{
						const FCWSceneNPCSpec* SelfSpec = Reg->FindNPCSpec(Allowlist.NPCID);
						const FName SelfFaction = SelfSpec ? SelfSpec->FactionTag : FName();
						const CWDialogueHelper::FCWItemHandoffInfo Handoff =
							CWDialogueHelper::ResolveActiveItemHandoff(WS, Reg, Allowlist.NPCID, SelfFaction, RawEff.ItemOrKeyID);
						const bool bExplicitPropOwner = [&]()
						{
							for (const TPair<FName, FCWScenePropSpec>& PP : Reg->GetPropSpecMap())
							{
								if (PP.Value.OwnerID == Allowlist.NPCID && PP.Value.PrimaryItem.ItemID == RawEff.ItemOrKeyID)
								{
									return true;
								}
							}
							return false;
						}();
						const bool bExplicitGrant = SelfSpec && SelfSpec->NegotiableGrants.Contains(RawEff.ItemOrKeyID);
						if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient ||
							(Handoff.Role != CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient && !bExplicitPropOwner && !bExplicitGrant))
						{
							OutReason = FString::Printf(TEXT("keyitem_reserved_for_other_recipient:%s"), *RawEff.ItemOrKeyID.ToString());
							return false;
						}
					}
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
			// 若信念键明确归属当前 NPC（Belief.<NPCID>.*），强制归位写入 NPC 局部信念，防止写入 PlayerKnowledge="True"
			const FString KeyStr = RawEff.ItemOrKeyID.ToString();
			const FString SelfPrefix = FString::Printf(TEXT("Belief.%s."), *Allowlist.NPCID.ToString());
			if (OutClampedEff.TargetID.IsNone() ||
				(OutClampedEff.TargetID == FName(TEXT("Player")) && KeyStr.StartsWith(SelfPrefix)))
			{
				OutClampedEff.TargetID = Allowlist.NPCID;
			}
			return true;
		}
		case ECWMicroTreePrimitiveOp::ModifyTrust:
		{
			// 硬钳制 [-20, +20]，并将误填的 TargetID="Player" 归一为当前 NPC，防止对 Player 自己调关系
			OutClampedEff.IntValue = FMath::Clamp(
				RawEff.IntValue,
				-FCWMicroTreeEngine::MaxTrustDeltaPerEffect,
				FCWMicroTreeEngine::MaxTrustDeltaPerEffect);
			if (OutClampedEff.TargetID.IsNone() || OutClampedEff.TargetID == FName(TEXT("Player")))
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
			if (OutClampedEff.TargetID.IsNone() || OutClampedEff.TargetID == FName(TEXT("Player")))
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

	static bool ValidateEffectListEconomics(
		const TArray<FCWMicroTreeEffect>& Effects,
		int32 RequiredMinCoins,
		const FString& PlayerText,
		const FCWMicroTreeDynamicAllowlist& Allowlist,
		FString& OutReason)
	{
		int32 PlayerCoinsPaid = 0;
		int32 NPCCoinsPaid = 0;
		bool bPlayerGaveNonCoinItem = false;
		bool bNPCGaveNonCoinItem = false;

		for (const FCWMicroTreeEffect& Eff : Effects)
		{
			if (Eff.Op != ECWMicroTreePrimitiveOp::TransferItem) { continue; }
			const bool bIsCoins = (Eff.ItemOrKeyID == FName(TEXT("Item_PlayerCoins")));
			if (Eff.SourceID == FName(TEXT("Player")) && Eff.TargetID != FName(TEXT("Player")))
			{
				if (bIsCoins) { PlayerCoinsPaid += Eff.IntValue; }
				else { bPlayerGaveNonCoinItem = true; }
			}
			else if (Eff.SourceID == Allowlist.NPCID && Eff.TargetID == FName(TEXT("Player")))
			{
				if (bIsCoins) { NPCCoinsPaid += Eff.IntValue; }
				else { bNPCGaveNonCoinItem = true; }
			}
		}

		// 1. 标了银币门槛就必须真的扣这么多银币，杜绝“写着花钱却零扣款”或反方向倒贴钱
		if (RequiredMinCoins > 0 && PlayerCoinsPaid < RequiredMinCoins)
		{
			OutReason = TEXT("required_coins_not_deducted");
			return false;
		}
		// 2. 禁止 NPC 在玩家未交出任何实物时凭空倒贴银币（根治买货写反源/目标倒贴钱 Bug）
		//    例外：当玩家持有要挟/实证筹码（BlackmailLeverage/IncriminatingEvidence）且并非声称买货时，允许上限 150 银币的封口费/和解金
		if (NPCCoinsPaid > 0 && !bPlayerGaveNonCoinItem)
		{
			const bool bAllowedLeveragePayout = Allowlist.bPlayerHasBlackmailLeverage &&
				!IsClaimingItemPurchaseText(PlayerText) &&
				NPCCoinsPaid <= 150;
			if (!bAllowedLeveragePayout)
			{
				OutReason = TEXT("unilateral_npc_coin_payout");
				return false;
			}
		}
		// 2b. 若同时是常规商店零售品，禁止在对话中做“纯现金直购”重复抽屉 1/商店面板（叙事换物、要挟、说服让步等仍放行）
		if (PlayerCoinsPaid > 0 && !bPlayerGaveNonCoinItem && IsClaimingItemPurchaseText(PlayerText))
		{
			for (const FCWMicroTreeEffect& Eff : Effects)
			{
				if (Eff.Op == ECWMicroTreePrimitiveOp::TransferItem &&
					Eff.SourceID == Allowlist.NPCID &&
					Eff.TargetID == FName(TEXT("Player")) &&
					Allowlist.RoutineRetailItems.Contains(Eff.ItemOrKeyID))
				{
					OutReason = FString::Printf(TEXT("routine_retail_belongs_to_drawer1:%s"), *Eff.ItemOrKeyID.ToString());
					return false;
				}
			}
		}
		// 3. 禁止文本声称买货却无任何真实非货币物品交割（根治“花 10 银币买空气草药”）
		if (IsClaimingItemPurchaseText(PlayerText) && !bNPCGaveNonCoinItem)
		{
			OutReason = TEXT("fake_shop_no_item_delivered");
			return false;
		}
		// 4. 禁止无真实交割/启闸效果却写入 *.DealAgreed；禁止键名与交割关键物明显错位（如交调解书却写 ManifestChecked）
		const bool bHasRealSettlement = bPlayerGaveNonCoinItem || bNPCGaveNonCoinItem || PlayerCoinsPaid > 0 || NPCCoinsPaid > 0 ||
			Effects.ContainsByPredicate([](const FCWMicroTreeEffect& E) { return E.Op == ECWMicroTreePrimitiveOp::SetEntityOrGateState; });
		bool bTransferredManifest = false;
		bool bTransferredAnyNonCoin = false;
		for (const FCWMicroTreeEffect& Eff : Effects)
		{
			if (Eff.Op == ECWMicroTreePrimitiveOp::TransferItem && Eff.ItemOrKeyID != FName(TEXT("Item_PlayerCoins")))
			{
				bTransferredAnyNonCoin = true;
				if (Eff.ItemOrKeyID.ToString().Contains(TEXT("Manifest"))) { bTransferredManifest = true; }
			}
		}
		for (const FCWMicroTreeEffect& Eff : Effects)
		{
			if (Eff.Op != ECWMicroTreePrimitiveOp::WriteBelief) { continue; }
			const FString KeyStr = Eff.ItemOrKeyID.ToString();
			if (KeyStr.EndsWith(TEXT(".DealAgreed")) && !bHasRealSettlement)
			{
				OutReason = TEXT("deal_agreed_without_settlement");
				return false;
			}
			if (bTransferredAnyNonCoin && !bTransferredManifest && KeyStr.Contains(TEXT("Manifest")))
			{
				OutReason = TEXT("belief_key_item_mismatch");
				return false;
			}
		}
		return true;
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
		TEXT("午夜来找我"), TEXT("半夜来找我"), TEXT("三更天去"), TEXT("三更来找我"),
		TEXT("明天再给你"), TEXT("改天再给你"), TEXT("下回请你"), TEXT("下月发饷"), TEXT("一并结清"),
		TEXT("日后必有重谢"), TEXT("以后再来领"),
		TEXT("这就派人去抓"), TEXT("马上派人去抓"), TEXT("立刻派人去抓"), TEXT("我这就派人"),
		TEXT("下令拿办"), TEXT("今晚换防"), TEXT("回头派人"), TEXT("马上就去办"), TEXT("我立刻让人"),
		TEXT("叫人去抓"), TEXT("叫人去拿"), TEXT("派人拿下")
	};
	for (const TCHAR* Phrase : ForbiddenPromises)
	{
		if (Text.Contains(Phrase))
		{
			return true;
		}
	}

	// 结构化时间延期 + 未来回馈/行动空头支票拦截（跨措辞泛化）
	// 排除明确威胁/拒绝语境（如“以后别提……否则算你同谋”“待风头过去再谈”）
	const bool bIsRefusalOrThreat =
		Text.Contains(TEXT("别提")) || Text.Contains(TEXT("同谋")) || Text.Contains(TEXT("否则")) ||
		Text.Contains(TEXT("过去再谈")) || Text.Contains(TEXT("再商量封条")) ||
		Text.Contains(TEXT("别来找我")) || Text.Contains(TEXT("不打折"));
	if (!bIsRefusalOrThreat)
	{
		static const TCHAR* DeferredTimeMarkers[] = {
			TEXT("日后"), TEXT("改日"), TEXT("改天"), TEXT("回头"), TEXT("下次"), TEXT("下回"),
			TEXT("下周"), TEXT("下月"), TEXT("过阵子"), TEXT("明早"), TEXT("以后"), TEXT("稍后"),
			TEXT("明天"), TEXT("明儿"), TEXT("来日"), TEXT("过两天"), TEXT("晚些"), TEXT("有空再")
		};
		static const TCHAR* DeferredRewardMarkers[] = {
			TEXT("打折"), TEXT("让利"), TEXT("优惠"), TEXT("便宜"), TEXT("报答"),
			TEXT("重谢"), TEXT("补偿"), TEXT("厚礼"), TEXT("分你"), TEXT("补给"),
			TEXT("奉上"), TEXT("再给你"), TEXT("再来领"), TEXT("结清"),
			TEXT("送过去"), TEXT("把钱给你"), TEXT("银子给你")
		};
		bool bHasTimeMarker = false;
		for (const TCHAR* T : DeferredTimeMarkers)
		{
			if (Text.Contains(T)) { bHasTimeMarker = true; break; }
		}
		if (bHasTimeMarker)
		{
			for (const TCHAR* R : DeferredRewardMarkers)
			{
				if (Text.Contains(R)) { return true; }
			}
		}
	}
	return false;
}

bool FCWMicroTreeEngine::ContainsHollowMetaReply(const FString& Text)
{
	static const TCHAR* HollowPatterns[] = {
		TEXT("你想打听什么"), TEXT("只要我知道的都可以告诉你"), TEXT("我知道的都可以告诉你"),
		TEXT("你想问什么我都告诉你"), TEXT("有什么想问的尽管问"), TEXT("你问吧，我都会答复"),
		TEXT("知无不言"), TEXT("但说无妨"), TEXT("洗耳恭听"),
		TEXT("尽可直言"), TEXT("尽管开口"), TEXT("尽管跟我讲"), TEXT("尽管说出来"), TEXT("愿闻其详"),
		TEXT("尽量告诉你"), TEXT("尽管问"), TEXT("了解哪方面"), TEXT("静听高见")
	};
	for (const TCHAR* Phrase : HollowPatterns)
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
	// 注意：仅凭同派系不直接赋予他人专属关键道具 +100 相关度（防止无关搬运工收走应交给万斯的调解书）
	TSet<FName> ScopeItemIDs;
	TSet<FName> ScopeProps;
	if (Reg)
	{
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
			if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active) { continue; }
			if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPCID, FactionTag)) { continue; }
			const bool bExplicitlyInvolved = QSpec.InvolvedNPCs.Contains(NPCID);
			if (bExplicitlyInvolved)
			{
				for (const FName& KeyItem : QSpec.KeyItemTags)
				{
					const CWDialogueHelper::FCWItemHandoffInfo Handoff =
						CWDialogueHelper::ResolveActiveItemHandoff(WS, Reg, NPCID, FactionTag, KeyItem);
					if (Handoff.Role != CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient)
					{
						ScopeItemIDs.Add(KeyItem);
					}
				}
			}
			for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
			{
				for (const FCWDynamicInteractionHook& Hook : Obj.InteractionHooks)
				{
					if (!Hook.RequiredItemOrFactID.IsNone() && Hook.TargetNPCOrPropID == NPCID)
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
		// 排除玩家从当前 NPC 或同阵营商贩处合法购得的常规零售品，彻底杜绝“刚买完又让交回去”
		if (CWDialogueHelper::IsPlayerOwnedRetailPurchaseFromSpeakerOrFaction(WS, Reg, NPCID, FactionTag, Stk.ItemID))
		{
			continue;
		}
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

	// 记录该 NPC 的常规商店零售商品（归抽屉 1 静态商店，禁止微树重复造假商店）
	// 以及玩家已从本 NPC/同阵营合法购得的零售品（禁止回流交还）
	if (NSpec)
	{
		for (const TPair<FName, int32>& Offer : NSpec->ItemOrServiceCoinCost)
		{
			if (!Offer.Key.IsNone() && Offer.Value > 0)
			{
				List.RoutineRetailItems.AddUnique(Offer.Key);
			}
		}
	}
	if (const FCWItemStackContainer* PlayerBag = WS->FindContainer(FName(TEXT("Player_Inventory"))))
	{
		for (const FCWItemStack& Stk : PlayerBag->Stacks)
		{
			if (Stk.Count > 0 && !Stk.ItemID.IsNone() &&
				CWDialogueHelper::IsPlayerOwnedRetailPurchaseFromSpeakerOrFaction(WS, Reg, NPC->NPCID, Faction, Stk.ItemID))
			{
				List.BoughtRetailFromSpeakerItems.AddUnique(Stk.ItemID);
			}
		}
	}

	// 仅收录 NPC 显式授权的【非零售特权物与门禁】；严禁将私有口袋秘物（如书吏私藏副印）或银币伪装为常规可售商品
	if (NSpec)
	{
		for (const FName& Grant : NSpec->NegotiableGrants)
		{
			if (Grant.IsNone() || Grant == FName(TEXT("Item_PlayerCoins"))) { continue; }
			if (Grant.ToString().StartsWith(TEXT("Gate_")))
			{
				List.NPCAuthorizedGates.AddUnique(Grant);
				List.AllowedTargetIDs.AddUnique(Grant);
				List.AllowedItemOrKeyIDs.AddUnique(Grant);
				continue;
			}
			if (List.RoutineRetailItems.Contains(Grant))
			{
				// 常规商店标价商品一律归抽屉 1 确定性售卖，禁止微树绕过货架价白送或低价重卖
				continue;
			}
			List.NPCAuthorizedGrants.AddUnique(Grant);
			List.AllowedItemOrKeyIDs.AddUnique(Grant);
			List.AllowedAnchorIDs.AddUnique(Grant);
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

	// 检测玩家是否持有要挟/实证筹码（用于合法封口费与威慑交涉校验）
	if (Reg)
	{
		for (const FName& RelItem : List.RelevantPlayerItems)
		{
			if (const FCWContentItemSpec* Spec = Reg->FindItemSpec(RelItem))
			{
				if (Spec->CausalProperties.Contains(FName(TEXT("BlackmailLeverage"))) ||
					Spec->CausalProperties.Contains(FName(TEXT("IncriminatingEvidence"))))
				{
					List.bPlayerHasBlackmailLeverage = true;
					break;
				}
			}
		}
	}

	// 允许的通用对话信念键（8 个跨关卡无特化语义键）
	const FString SelfName = NPC->NPCID.ToString();
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerConfessed"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerBlamedOther"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.AlertedByPlayer"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.DealAgreed"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerReportedTarget"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerExtortedSelf"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.PlayerMediatedDispute"), *SelfName)));
	List.AllowedItemOrKeyIDs.AddUnique(FName(*FString::Printf(TEXT("Belief.%s.TargetExposedToAuthority"), *SelfName)));

	// 允许关联的活跃任务 ID（"" 允许未归属特定任务的常驻打听）
	List.AllowedTopicQuestIDs.AddUnique(NAME_None);
	if (Reg)
	{
		for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
		{
			const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
			if (QState && QState->Lifecycle == ECWQuestLifecycle::Active &&
				CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, Faction))
			{
				List.AllowedTopicQuestIDs.AddUnique(QSpec.QuestID);
			}
		}

		// 玩家尚未接触/获知的私密人名与暗桩词，禁止泄漏进 player_text
		FString KnownCorpus;
		for (const TPair<FName, FCWPlayerKnowledgeEntry>& P : WS->GetPlayerKnowledge().Entries)
		{
			if (P.Value.State != ECWPlayerKnowledgeState::Invalidated)
			{
				KnownCorpus += P.Value.Summary;
				KnownCorpus += TEXT(" ");
			}
		}
		for (const FName& ItemID : List.RelevantPlayerItems)
		{
			KnownCorpus += Reg->ResolveEntityDisplayName(ItemID);
			KnownCorpus += TEXT(" ");
			if (const FCWContentItemSpec* ISpec = Reg->FindItemSpec(ItemID))
			{
				KnownCorpus += ISpec->DocumentBody;
				KnownCorpus += TEXT(" ");
			}
		}
		for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : Reg->GetNPCSpecMap())
		{
			if (NPCPair.Key == NPC->NPCID) { continue; }
			const FName MetFact(*FString::Printf(TEXT("Fact.Met.%s"), *NPCPair.Key.ToString()));
			if (WS->HasGlobalFact(MetFact)) { continue; }
			const FString Disp = NPCPair.Value.DisplayName.ToString();
			const FString ShortName = Disp.Contains(TEXT("·")) ? Disp.Mid(Disp.Find(TEXT("·")) + 1) : Disp;
			if (ShortName.Len() >= 2 && !KnownCorpus.Contains(ShortName))
			{
				List.UnmetSecretNames.AddUnique(ShortName);
			}
		}
		static const TCHAR* PrivateSecretTokens[] = { TEXT("暗账"), TEXT("私货"), TEXT("副印鉴"), TEXT("密信") };
		for (const TCHAR* Tok : PrivateSecretTokens)
		{
			if (!KnownCorpus.Contains(Tok))
			{
				List.UnmetSecretNames.AddUnique(Tok);
			}
		}
	}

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
			const FCWContentItemSpec* HSpec = Reg->FindItemSpec(H.ItemID);
			const bool bIsContraband = HSpec && HSpec->bContraband;
			if (!H.bConcealed && !bIsContraband && !H.bSpeakerIsAdverseToHandoff)
			{
				OvertItemsArr.Add(MakeShared<FJsonValueString>(H.ItemDisplayName));
			}
		}
	}
	OvertPlayerObj->SetArrayField(TEXT("OvertCarriedItems"), OvertItemsArr);
	Ctx->SetObjectField(TEXT("PlayerOvertState"), OvertPlayerObj);

	// 注入 NPC 自身视角的公开区域态、当前任务诉求与可读局部认知（严守零 WorldTruth、零玩家隐蔽物隔离）
	CWMicroTreeDetail::AppendNPCGroundedPerspectiveContext(Ctx, NPC, WS, Reg, NSpec, MyFaction);

	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutUserPrompt);
	FJsonSerializer::Serialize(Ctx, Writer);

	FString RoleBrief = TEXT("You are an in-world RPG NPC greeting the player strictly from your own eyes and ears in natural Simplified Chinese.");
	if (Reg) { RoleBrief = Reg->GetLLMPrompt(TEXT("NPCDialogueRoleBrief"), RoleBrief); }
	OutSystemPrompt = FString::Printf(
		TEXT("%s\n"
			"Channel 1 (Pure NPC Perspective Opening):\n"
			"Speak strictly from TimelessPersona, ZoneSituation, NPCActiveStakes, NPCLocalBeliefs, RelationNotes, and PlayerOvertState.\n"
			"NPCLocalBeliefs phrases are internal cognitive hints ONLY — express their meaning naturally in Simplified Chinese, NEVER copy English words or IDs.\n"
			"NEVER guess hidden items, unwitnessed crimes, private player secrets, or unmentioned weather (e.g. snowstorms).\n"
			"NEVER contradict ZoneSituation or GlobalPublicSituation (e.g. if crossing/trade is blockaded, do NOT claim shipments arrived freely or busy river traffic unless framed as illegal smuggling), and NEVER claim another NPC holds a quest item unless stated in NPCActiveStakes or NPCLocalBeliefs.\n"
			"Output compact single-line JSON in natural Simplified Chinese (1-2 sentences, <=55 chars)."),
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

bool FCWMicroTreeEngine::HasActivePublicBlockade(const UCWWorldState* WS, const UCWContentRegistrySubsystem* Reg)
{
	if (!Reg) { return false; }
	for (const FCWContentZoneSpec& Z : Reg->GetAllZones())
	{
		const TMap<FName, FString>* Flags = &Z.ZoneFlags;
		if (WS)
		{
			if (const FCWZoneStateRecord* Rec = WS->FindZoneState(Z.ZoneID))
			{
				Flags = &Rec->ZoneFlags;
			}
		}
		const FString Gate = Flags->FindRef(FName(TEXT("GateAccess")));
		const FString Supply = Flags->FindRef(FName(TEXT("SupplyStatus")));
		if (Gate.Equals(TEXT("Restricted"), ESearchCase::IgnoreCase) ||
			Gate.Equals(TEXT("Locked"), ESearchCase::IgnoreCase) ||
			Supply.Equals(TEXT("Blockaded"), ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

bool FCWMicroTreeEngine::ContainsBlockadeContradiction(const FString& Text, bool bBlockadeActive)
{
	if (!bBlockadeActive || Text.IsEmpty()) { return false; }
	static const TCHAR* FramingTokens[] = {
		TEXT("私渡"), TEXT("暗渡"), TEXT("走私"), TEXT("偷运"), TEXT("偷偷"),
		TEXT("封锁"), TEXT("戒严"), TEXT("停航"), TEXT("断航"), TEXT("扣押"),
		TEXT("卡住"), TEXT("查禁"), TEXT("偷渡"), TEXT("夜船"), TEXT("绕关"), TEXT("黑市")
	};
	for (const TCHAR* Tok : FramingTokens)
	{
		if (Text.Contains(Tok)) { return false; }
	}
	static const TCHAR* BusyTrafficClaims[] = {
		TEXT("南来北往"), TEXT("船只挺多"), TEXT("船只增多"), TEXT("通航顺畅"),
		TEXT("商船络绎"), TEXT("货船照常"), TEXT("照常通行"), TEXT("自由运到"), TEXT("来往船只多")
	};
	for (const TCHAR* Claim : BusyTrafficClaims)
	{
		if (Text.Contains(Claim)) { return true; }
	}
	return false;
}

bool FCWMicroTreeEngine::VerifyChannel1OpeningResponse(
	const FString& RawJson,
	const TArray<FString>& ConcealedItemDisplayNames,
	FString& OutOpeningLine,
	ECWEmotion& OutOpeningMood,
	FString& OutRejectReason,
	bool bBlockadeActive)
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
	if (ContainsHollowMetaReply(Line))
	{
		OutRejectReason = TEXT("channel1_hollow_meta_reply");
		return false;
	}
	if (ContainsBlockadeContradiction(Line, bBlockadeActive))
	{
		OutRejectReason = TEXT("channel1_blockade_contradiction");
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
	if (NSpec)
	{
		Ctx->SetStringField(TEXT("FactionName"), Reg ? Reg->ResolveEntityDisplayName(NSpec->FactionTag) : NSpec->FactionTag.ToString());
		if (!NSpec->TimelessPersona.IsEmpty())
		{
			Ctx->SetStringField(TEXT("TimelessPersona"), NSpec->TimelessPersona);
		}
		if (NSpec->RelationNotes.Num() > 0)
		{
			TSharedRef<FJsonObject> NotesObj = MakeShared<FJsonObject>();
			for (const TPair<FName, FString>& NP : NSpec->RelationNotes)
			{
				NotesObj->SetStringField(Reg ? Reg->ResolveEntityDisplayName(NP.Key) : NP.Key.ToString(), NP.Value);
			}
			Ctx->SetObjectField(TEXT("NPCPrivateKnowledge_RevealOnlyInReply"), NotesObj);
		}
	}
	CWMicroTreeDetail::AppendNPCGroundedPerspectiveContext(Ctx, NPC, WS, Reg, NSpec, MyFaction);
	if (Reg)
	{
		TArray<TSharedPtr<FJsonValue>> KnownNamesArr;
		KnownNamesArr.Add(MakeShared<FJsonValueString>(NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString()));
		for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : Reg->GetNPCSpecMap())
		{
			if (NPCPair.Key == NPC->NPCID) { continue; }
			const FName MetFact(*FString::Printf(TEXT("Fact.Met.%s"), *NPCPair.Key.ToString()));
			if (WS->HasGlobalFact(MetFact))
			{
				KnownNamesArr.Add(MakeShared<FJsonValueString>(NPCPair.Value.DisplayName.IsEmpty() ? NPCPair.Key.ToString() : NPCPair.Value.DisplayName.ToString()));
			}
		}
		Ctx->SetArrayField(TEXT("KnownPlayerNPCNames"), KnownNamesArr);
	}
	Ctx->SetNumberField(TEXT("RelationToPlayer"), WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0));
	Ctx->SetNumberField(TEXT("PlayerCoins"), OutAllowlist.PlayerCoins);
	Ctx->SetStringField(TEXT("PlayerSkillScaleHint"), TEXT("Speech 25-40 (avg 32), Barter 15-30 (avg 17), Strength/Intelligence/Perception 50-80 (stat*10, avg 60). Choose meaningful DCs on this scale!"));

	// 仅传 1~4 件相关性筹码子集（绝不传满包杂物，且已剔除己方常规商店售出品）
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

	// 仅传 NPC 非零售特权物与授权门禁（常规标价商品已由抽屉 1 确定性商店承接）
	TArray<TSharedPtr<FJsonValue>> PrivArr;
	for (const FName& G : OutAllowlist.NPCAuthorizedGrants)
	{
		TSharedRef<FJsonObject> GObj = MakeShared<FJsonObject>();
		GObj->SetStringField(TEXT("id"), G.ToString());
		GObj->SetStringField(TEXT("name"), Reg ? Reg->ResolveEntityDisplayName(G) : G.ToString());
		GObj->SetStringField(TEXT("kind"), TEXT("privilege_item"));
		PrivArr.Add(MakeShared<FJsonValueObject>(GObj));
	}
	for (const FName& GateID : OutAllowlist.NPCAuthorizedGates)
	{
		TSharedRef<FJsonObject> GObj = MakeShared<FJsonObject>();
		GObj->SetStringField(TEXT("id"), GateID.ToString());
		GObj->SetStringField(TEXT("name"), Reg ? Reg->ResolveEntityDisplayName(GateID) : GateID.ToString());
		GObj->SetStringField(TEXT("kind"), TEXT("gate"));
		PrivArr.Add(MakeShared<FJsonValueObject>(GObj));
	}
	Ctx->SetArrayField(TEXT("NPCNegotiablePrivileges"), PrivArr);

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
		"Channel 2 (Player-Side Narrative Micro-Tree):\n"
		"You design meaningful RPG dialogue choices grounded in NPCActiveStakes, NPCLocalBeliefs, ZoneSituation, RelationNotes, PlayerRelevantItems, NPCNegotiablePrivileges, and PlayerKnowledge.\n"
		"Generate 1-3 crisp Simplified Chinese options: 1-2 kind=\"ask\" (concrete intel/rumor inquiry) and 0-2 kind=\"commit\" (real narrative leverage/persuasion/bribe/handoff/confession ONLY when genuinely meaningful).\n"
		"Strict Design Rules:\n"
		"1. NEVER generate routine shopping (e.g. buying herbs/remedies/lockpicks/tea) — fixed-price shopping is handled by the static shop menu!\n"
		"2. Every kind=\"ask\" MUST have empty on_success_effects=[], skill_name=\"\", skill_dc=0, required_min_coins=0, and MUST directly reveal concrete in-world facts/clues/opinions from NPCActiveStakes/NPCLocalBeliefs/RelationNotes (NEVER hollow meta-replies like '你想打听什么我都告诉你').\n"
		"3. When PlayerRelevantItems or NPCNegotiablePrivileges is NON-EMPTY, include 1 high-impact kind=\"commit\" leveraging that item/privilege (e.g. handoff, confronting with evidence, negotiating gate access). When BOTH are empty, output ONLY 1-2 ask nodes unless a genuine persuasion/bribe directly addresses NPCActiveStakes — quality over quota!\n"
		"4. Skill checks follow PlayerSkillScaleHint: Speech DC 25-40, Barter DC 15-30, Strength/Intelligence/Perception DC 50-80 (NEVER tiny 10!). At most 1 commit node may have a skill check with up to 2 short pre-baked on_fail_recovery options.\n"
		"5. Economic integrity: if required_min_coins>0, on_success_effects MUST include TransferItem(Player->NPC, Item_PlayerCoins, >=required_min_coins). NPC->Player Item_PlayerCoins is allowed either when Player gives a real item in PlayerRelevantItems OR as blackmail hush-money (<=150 coins) when Player holds BlackmailLeverage/IncriminatingEvidence and is not buying an item. ModifyTrust target_id MUST be the NPCID with non-zero int_value in [-20, 20].\n"
		"6. Every player_text <= 24 Chinese chars; on_success_line <= 45 Chinese chars; zero English IDs or markdown. Set journal_summary=\"\" unless a concrete actionable clue or major deal is learned.\n"
		"7. NEVER contradict ZoneSituation or GlobalPublicSituation (e.g. active blockade; busy river traffic must be framed as smuggling/restriction) and NEVER fabricate canal droughts, free upstream shipments, or promise items held by other NPCs unless present in NPCActiveStakes/NPCLocalBeliefs/PlayerKnowledge.\n"
		"8. NEVER mention names or secrets from NPCPrivateKnowledge_RevealOnlyInReply or NPCLocalBeliefs inside player_text unless also present in KnownPlayerNPCNames, PlayerRelevantItems, or PlayerKnowledge; reveal secrets ONLY inside on_success_line.\n"
		"9. NEVER use the meta word '玩家' in player_text, on_success_line, or journal_summary; write naturally as '你'. NEVER TransferItem(Player->NPC, KeyItem) unless NPCID is the explicit recipient. Always assign topic_quest_id to the matching active quest ID (or \"\" if ambient).\n"
		"10. Output compact single-line JSON with no extra indentation or blank lines.");

	// 动态组装 json_schema，在传输解码层锁死合法枚举
	const TArray<FString> AllowedOps = {
		TEXT("TransferItem"), TEXT("WriteBelief"), TEXT("ModifyTrust"),
		TEXT("SetEntityOrGateState"), TEXT("SetHostilityOrBounty")
	};
	const TArray<FString> AllowedTargets = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedTargetIDs, true);
	const TArray<FString> AllowedItemsAndKeys = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedItemOrKeyIDs, true);
	const TArray<FString> AllowedAnchors = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedAnchorIDs, false);
	const TArray<FString> AllowedTopics = CWMicroTreeDetail::NamesToStrings(OutAllowlist.AllowedTopicQuestIDs, true);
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
	RecProps->SetObjectField(TEXT("required_item_id"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedItemsAndKeys));
	RecProps->SetObjectField(TEXT("required_min_coins"), CWMicroTreeDetail::MakeIntField());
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
	NodeProps->SetObjectField(TEXT("topic_quest_id"), UCWLLMTransportClient::MakeEnumStringSchema(AllowedTopics));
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
		Node.PlayerText = CWMicroTreeDetail::SanitizeMetaPlayerWord(ClampPlayerOptionText(PlayerText));
		Node.OnSuccessLine = CWMicroTreeDetail::SanitizeMetaPlayerWord(SuccessLine.TrimStartAndEnd());
		Node.OnSuccessMood = ParseEmotion(SuccessMoodStr);

		// 第 2 关：文本洁净度、禁止空头支票、禁止空心套话、封锁矛盾与未接触暗桩剧透校验
		const bool bBlockadeActive = HasActivePublicBlockade(WS, Reg);
		bool bPlayerSpoilerLeak = false;
		for (const FString& SecretTok : Allowlist.UnmetSecretNames)
		{
			if (SecretTok.Len() >= 2 && Node.PlayerText.Contains(SecretTok))
			{
				bPlayerSpoilerLeak = true;
				break;
			}
		}
		if (bPlayerSpoilerLeak)
		{
			++Result.DegradedBadLeafCount;
			Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_player_spoiler:%s"), *Node.NodeID.ToString()));
			continue;
		}
		if (ContainsBlockadeContradiction(Node.OnSuccessLine, bBlockadeActive))
		{
			++Result.DegradedBadLeafCount;
			Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_blockade_contradiction:%s"), *Node.NodeID.ToString()));
			continue;
		}
		if (Node.PlayerText.IsEmpty() || Node.OnSuccessLine.IsEmpty() ||
			CWDialogueHelper::ContainsInternalIdentifierToken(Node.PlayerText) ||
			CWDialogueHelper::ContainsInternalIdentifierToken(Node.OnSuccessLine) ||
			ContainsForbiddenFuturePromise(Node.PlayerText) ||
			ContainsForbiddenFuturePromise(Node.OnSuccessLine) ||
			ContainsHollowMetaReply(Node.OnSuccessLine))
		{
			++Result.DegradedBadLeafCount;
			Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_text:%s"), *Node.NodeID.ToString()));
			continue;
		}

		FString TopicStr, ReqItemStr, ReqAliveStr, SkillStr;
		if (NObj->TryGetStringField(TEXT("topic_quest_id"), TopicStr) && !TopicStr.IsEmpty())
		{
			const FName TopicQ(*TopicStr);
			if (Allowlist.AllowedTopicQuestIDs.Contains(TopicQ))
			{
				Node.TopicQuestID = TopicQ;
			}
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

		// 抽屉 3（ask）纯净性铁律：纯问询绝不携带技能检定、扣费或状态原语（彻底消灭假技能徽章）
		if (Node.Kind == ECWMicroTreeNodeKind::Ask)
		{
			Node.SkillName = NAME_None;
			Node.SkillCheckDC = 0;
			Node.RequiredMinCoins = 0;
		}

		// 第 3 关：原语合法性、权限白名单与经济方向校验（ask 节点强制 effects=[]；commit 严禁空效果或假买卖）
		bool bLeafEffectsValid = true;
		const TArray<TSharedPtr<FJsonValue>>* EffArr = nullptr;
		if (NObj->TryGetArrayField(TEXT("on_success_effects"), EffArr) && EffArr)
		{
			if (Node.Kind == ECWMicroTreeNodeKind::Ask && EffArr->Num() > 0)
			{
				// 抽屉 3 ask 强制忽略状态原语，保持纯问询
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
		if (bLeafEffectsValid && Node.Kind == ECWMicroTreeNodeKind::Commit)
		{
			if (Node.OnSuccessEffects.Num() == 0)
			{
				bLeafEffectsValid = false;
				Result.RejectReasons.Add(FString::Printf(TEXT("empty_commit_effects:%s"), *Node.NodeID.ToString()));
			}
			else
			{
				FString EconErr;
				if (!CWMicroTreeDetail::ValidateEffectListEconomics(
					Node.OnSuccessEffects, Node.RequiredMinCoins, Node.PlayerText, Allowlist, EconErr))
				{
					bLeafEffectsValid = false;
					Result.RejectReasons.Add(FString::Printf(TEXT("bad_leaf_economics:%s:%s"), *Node.NodeID.ToString(), *EconErr));
				}
			}
		}
		if (!bLeafEffectsValid)
		{
			// 第 4 关：局部坏叶降级——仅剥离当前坏节点，不破坏其他合法兄弟节点
			++Result.DegradedBadLeafCount;
			continue;
		}

		// 可选锚点化任务栏活线索（屏蔽“询问了近况”类流水账垃圾条目）
		FString JournalSummary;
		if (NObj->TryGetStringField(TEXT("journal_summary"), JournalSummary))
		{
			JournalSummary = CWMicroTreeDetail::SanitizeMetaPlayerWord(JournalSummary.TrimStartAndEnd());
			if (!JournalSummary.IsEmpty() &&
				!ContainsBlockadeContradiction(JournalSummary, bBlockadeActive) &&
				!CWMicroTreeDetail::IsTrivialJournalBoilerplate(JournalSummary) &&
				!CWDialogueHelper::ContainsInternalIdentifierToken(JournalSummary))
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
				if (!Node.TopicQuestID.IsNone())
				{
					ValidAnchors.AddUnique(Node.TopicQuestID);
				}
				if (ValidAnchors.Num() > 0)
				{
					const TCHAR* LeadPrefix = (Node.Kind == ECWMicroTreeNodeKind::Commit) ? TEXT("LeadCommit") : TEXT("Lead");
					Node.OnSuccessJournalLead.FactKey = Node.TopicQuestID.IsNone()
						? FName(*FString::Printf(TEXT("%s.%s.%s"), LeadPrefix, *Allowlist.NPCID.ToString(), *Node.NodeID.ToString()))
						: FName(*FString::Printf(TEXT("%s.%s.%s.%s"), LeadPrefix, *Allowlist.NPCID.ToString(), *Node.TopicQuestID.ToString(), *Node.NodeID.ToString()));
					Node.OnSuccessJournalLead.Summary = JournalSummary.Left(64);
					Node.OnSuccessJournalLead.SourceType = (Node.Kind == ECWMicroTreeNodeKind::Commit)
						? ECWBeliefSource::DirectWitness
						: ECWBeliefSource::HeardFromNPC;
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
				FString RReqItem;
				bool bInvalidReqItem = false;
				if (RObj->TryGetStringField(TEXT("required_item_id"), RReqItem) && !RReqItem.IsEmpty())
				{
					const FName ReqItemName(*RReqItem);
					if (Allowlist.RelevantPlayerItems.Contains(ReqItemName) || Allowlist.AllowedItemOrKeyIDs.Contains(ReqItemName))
					{
						RecOpt.RequiredItemID = ReqItemName;
					}
					else
					{
						bInvalidReqItem = true;
					}
				}
				int32 RMinCoins = 0;
				if (RObj->TryGetNumberField(TEXT("required_min_coins"), RMinCoins) && RMinCoins > 0)
				{
					RecOpt.RequiredMinCoins = FMath::Clamp(RMinCoins, 0, 99999);
				}
				RecOpt.OptionID = RId.IsEmpty() ? FName(*FString::Printf(TEXT("Rec_%d"), r)) : FName(*RId);
				RecOpt.PlayerText = ClampPlayerOptionText(RText);
				RecOpt.NPCResponse = RResp.TrimStartAndEnd();
				RecOpt.Mood = ParseEmotion(RMood);
				if (bInvalidReqItem ||
					RecOpt.PlayerText.IsEmpty() ||
					RecOpt.NPCResponse.IsEmpty() ||
					CWDialogueHelper::ContainsInternalIdentifierToken(RecOpt.PlayerText) ||
					CWDialogueHelper::ContainsInternalIdentifierToken(RecOpt.NPCResponse) ||
					ContainsForbiddenFuturePromise(RecOpt.PlayerText) ||
					ContainsForbiddenFuturePromise(RecOpt.NPCResponse) ||
					ContainsHollowMetaReply(RecOpt.NPCResponse))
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
				if (bRecEffOk && (RecOpt.Effects.Num() > 0 || RecOpt.RequiredMinCoins > 0))
				{
					FString RecEconErr;
					if (!CWMicroTreeDetail::ValidateEffectListEconomics(
						RecOpt.Effects, RecOpt.RequiredMinCoins, RecOpt.PlayerText, Allowlist, RecEconErr))
					{
						bRecEffOk = false;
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
	FString& OutFailReason,
	FString* OutSettlementSummary)
{
	OutFailReason.Reset();
	if (OutSettlementSummary) { OutSettlementSummary->Reset(); }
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

	// 1. 事务前校验：确保双方所有 TransferItem（含 NPC 银币余额）充足，防止双向交换中途部分失败
	TMap<FName, int32> RequiredPlayerDeductions;
	bool bHasNPCCoinPayout = false;
	int32 RequiredNPCCoinPayout = 0;
	for (const FCWMicroTreeEffect& Eff : Effects)
	{
		if (Eff.Op == ECWMicroTreePrimitiveOp::TransferItem && Eff.SourceID == FName(TEXT("Player")))
		{
			RequiredPlayerDeductions.FindOrAdd(Eff.ItemOrKeyID) += FMath::Max(1, Eff.IntValue);
		}
		else if (Eff.Op == ECWMicroTreePrimitiveOp::TransferItem &&
			Eff.TargetID == FName(TEXT("Player")) &&
			Eff.ItemOrKeyID == FName(TEXT("Item_PlayerCoins")))
		{
			bHasNPCCoinPayout = true;
			RequiredNPCCoinPayout += FMath::Max(1, Eff.IntValue);
		}
	}
	for (const TPair<FName, int32>& Req : RequiredPlayerDeductions)
	{
		if (Req.Key != FName(TEXT("Item_PlayerCoins")))
		{
			const FName BoughtFactID(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *NPC->NPCID.ToString(), *Req.Key.ToString()));
			if (WS->HasGlobalFact(BoughtFactID))
			{
				const FString Disp = Reg ? Reg->ResolveEntityDisplayName(Req.Key) : Req.Key.ToString();
				OutFailReason = FString::Printf(TEXT("「%s」是你刚从对方手里买来的常规商品，无法当作筹码交还。"), *Disp);
				return false;
			}
		}
		if (WS->GetItemCount(PlayerInv, Req.Key) < Req.Value)
		{
			const FString Disp = Reg ? Reg->ResolveEntityDisplayName(Req.Key) : Req.Key.ToString();
			OutFailReason = FString::Printf(TEXT("手头缺少足够数量的「%s」"), *Disp);
			return false;
		}
	}
	if (bHasNPCCoinPayout &&
		WS->GetItemCount(NPC->GetPocketContainerID(), FName(TEXT("Item_PlayerCoins"))) < RequiredNPCCoinPayout)
	{
		OutFailReason = TEXT("对方手头银币不足，拿不出这笔钱。");
		return false;
	}
	if (RequiredPlayerDeductions.Contains(FName(TEXT("Item_PlayerCoins"))) &&
		CWDialogueHelper::IsBarterMerchantNPC(Reg, NPC->NPCID))
	{
		FString TradeReject;
		if (!Sim->CanMerchantTradeWithPlayer(NPC->NPCID, TradeReject))
		{
			OutFailReason = TradeReject;
			return false;
		}
	}

	// 2. 按五类原子原语经单写者执行，并生成面向玩家的透明结算回执
	TArray<FString> ReceiptParts;
	for (const FCWMicroTreeEffect& Eff : Effects)
	{
		switch (Eff.Op)
		{
		case ECWMicroTreePrimitiveOp::TransferItem:
		{
			const int32 Qty = FMath::Max(1, Eff.IntValue);
			const bool bIsCoins = (Eff.ItemOrKeyID == FName(TEXT("Item_PlayerCoins")));
			const FString ItemDisp = Reg ? Reg->ResolveEntityDisplayName(Eff.ItemOrKeyID) : Eff.ItemOrKeyID.ToString();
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
				ReceiptParts.Add(bIsCoins
					? FString::Printf(TEXT("支付 %d 银币"), Qty)
					: (Qty > 1 ? FString::Printf(TEXT("交付 %s×%d"), *ItemDisp, Qty) : FString::Printf(TEXT("交付 %s"), *ItemDisp)));
			}
			else if (Eff.TargetID == FName(TEXT("Player")))
			{
				const FName SrcPocket = NPC->GetPocketContainerID();
				const int32 PocketCount = WS->GetItemCount(SrcPocket, Eff.ItemOrKeyID);
				int32 DeliveredQty = Qty;
				if (bIsCoins)
				{
					// 严禁 NPC 凭空造币：最多只支付对方口袋实际持有的银币
					DeliveredQty = FMath::Min(Qty, PocketCount);
					if (DeliveredQty <= 0)
					{
						OutFailReason = TEXT("对方手头银币不足，拿不出这笔钱。");
						return false;
					}
					if (!Sim->MoveItem(SrcPocket, PlayerInv, Eff.ItemOrKeyID, DeliveredQty, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true))
					{
						OutFailReason = TEXT("银币交割未成功。");
						return false;
					}
				}
				else if (!bIsCoins && Reg && WS)
				{
					const FCWContentItemSpec* UniqueSpec = Reg->FindItemSpec(Eff.ItemOrKeyID);
					const bool bUniqueKeyItem = UniqueSpec
						&& UniqueSpec->Rarity == ECWItemRarity::KeyItem
						&& UniqueSpec->Category != ECWItemCategory::Consumable
						&& !UniqueSpec->CausalProperties.Contains(FName(TEXT("Currency")));
					if (bUniqueKeyItem && WS->HasItem(PlayerInv, Eff.ItemOrKeyID, 1))
					{
						UE_LOG(LogCW, Log, TEXT("[MicroTree] 执行期跳过重复唯一关键道具授予: %s"), *Eff.ItemOrKeyID.ToString());
						ReceiptParts.Add(FString::Printf(TEXT("已有 %s"), *ItemDisp));
						break;
					}
					if (PocketCount >= Qty)
					{
						Sim->MoveItem(SrcPocket, PlayerInv, Eff.ItemOrKeyID, Qty, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true);
					}
					else
					{
						Sim->AddItemStack(PlayerInv, FCWItemStack(Eff.ItemOrKeyID, Qty, false, FName(TEXT("Player")),
							UniqueSpec ? UniqueSpec->UnitWeight : 0.2f, UniqueSpec ? UniqueSpec->UnitValue : 20));
					}
					ReceiptParts.Add(DeliveredQty > 1 ? FString::Printf(TEXT("获得 %s×%d"), *ItemDisp, DeliveredQty) : FString::Printf(TEXT("获得 %s"), *ItemDisp));
					break;
				}
				else if (PocketCount >= Qty)
				{
					Sim->MoveItem(SrcPocket, PlayerInv, Eff.ItemOrKeyID, Qty, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true);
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
					Sim->AddItemStack(PlayerInv, FCWItemStack(Eff.ItemOrKeyID, Qty, false, FName(TEXT("Player")), Weight, Value));
				}
				ReceiptParts.Add(bIsCoins
					? FString::Printf(TEXT("获得 %d 银币"), DeliveredQty)
					: (DeliveredQty > 1 ? FString::Printf(TEXT("获得 %s×%d"), *ItemDisp, DeliveredQty) : FString::Printf(TEXT("获得 %s"), *ItemDisp)));
			}
			break;
		}
		case ECWMicroTreePrimitiveOp::WriteBelief:
		{
			if (Eff.ItemOrKeyID.ToString().StartsWith(TEXT("Truth."))) { break; }
			const FString SelfPrefix = FString::Printf(TEXT("Belief.%s."), *NPC->NPCID.ToString());
			if (Eff.TargetID == FName(TEXT("Player")) && !Eff.ItemOrKeyID.ToString().StartsWith(SelfPrefix))
			{
				if (!Eff.StringValue.IsEmpty() && !Eff.StringValue.Equals(TEXT("true"), ESearchCase::IgnoreCase))
				{
					Sim->UpsertPlayerKnowledge(
						Eff.ItemOrKeyID,
						Eff.StringValue,
						ECWBeliefSource::HeardFromNPC,
						NPC->NPCID,
						{ NPC->NPCID },
						ECWPlayerKnowledgeState::Active);
				}
			}
			else
			{
				const FName TgtNPC = (Eff.TargetID.IsNone() || Eff.TargetID == FName(TEXT("Player"))) ? NPC->NPCID : Eff.TargetID;
				const FString BeliefVal = Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue;
				Sim->SetIsolatedNPCBelief(
					TgtNPC,
					Eff.ItemOrKeyID,
					BeliefVal,
					0.9f,
					ECWBeliefSource::PlayerClaim,
					FName(TEXT("Player")));

				// 举报/揭发类信念写入执法角色时，实时广播世界警觉事件，避免守卫收证后原地沉默
				const FString KeyStr = Eff.ItemOrKeyID.ToString();
				if (KeyStr.EndsWith(TEXT(".PlayerReportedTarget")) || KeyStr.EndsWith(TEXT(".TargetExposedToAuthority")))
				{
					const FCWSceneNPCSpec* NSpec = Reg ? Reg->FindNPCSpec(TgtNPC) : nullptr;
					const bool bIsAuthority = NSpec && (NSpec->RoleTags.Contains(FName(TEXT("Role.Authority"))) || NSpec->Capabilities.Contains(FName(TEXT("EnforceLaw"))));
					if (bIsAuthority)
					{
						const FName AlertZoneID = (NSpec && !NSpec->TerritoryRule.ZoneID.IsNone()) ? NSpec->TerritoryRule.ZoneID : FName(TEXT("Zone_Global"));
						Sim->SetZoneAlertState(AlertZoneID, FName(TEXT("Alert.Investigating")));
						const FString AlertPayload = FString::Printf(
							TEXT("{\"authority\":\"%s\",\"belief_key\":\"%s\",\"value\":\"%s\"}"),
							*TgtNPC.ToString(), *KeyStr, *BeliefVal.ReplaceCharWithEscapedChar());
						Sim->EmitEvent(
							FGameplayTag::RequestGameplayTag(TEXT("Act.Zone.AlertChanged"), false),
							TgtNPC,
							AlertZoneID,
							AlertPayload);
					}
				}
			}
			break;
		}
		case ECWMicroTreePrimitiveOp::ModifyTrust:
		{
			const int32 ClampedDelta = FMath::Clamp(Eff.IntValue, -MaxTrustDeltaPerEffect, MaxTrustDeltaPerEffect);
			const FName TgtNPC = (Eff.TargetID.IsNone() || Eff.TargetID == FName(TEXT("Player"))) ? NPC->NPCID : Eff.TargetID;
			Sim->ModifyRelation(TgtNPC, FName(TEXT("Player")), ClampedDelta, false);
			if (ClampedDelta != 0)
			{
				ReceiptParts.Add(FString::Printf(TEXT("关系 %s%d"), ClampedDelta > 0 ? TEXT("+") : TEXT(""), ClampedDelta));
			}
			break;
		}
		case ECWMicroTreePrimitiveOp::SetEntityOrGateState:
		{
			const FName TargetEntity = Eff.TargetID.IsNone() ? Eff.ItemOrKeyID : Eff.TargetID;
			const FName StateKey = Eff.ItemOrKeyID.IsNone() ? FName(TEXT("Opened")) : Eff.ItemOrKeyID;
			const FString StateVal = Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue;
			Sim->SetEntityStateFlag(TargetEntity, StateKey, StateVal);
			const FString KeyLow = StateKey.ToString().ToLower();
			const FString ValLow = StateVal.ToLower();
			const bool bIsGateCloseOrLock =
				(((KeyLow.Contains(TEXT("lock")) && !KeyLow.Contains(TEXT("unlock"))) || KeyLow.Contains(TEXT("close"))) && ValLow != TEXT("false")) ||
				((KeyLow.Contains(TEXT("open")) || KeyLow.Contains(TEXT("unlock"))) && ValLow == TEXT("false"));
			if (TargetEntity.ToString().StartsWith(TEXT("Gate_")) && !bIsGateCloseOrLock)
			{
				// 仅当意图为开闸/解锁时，归一落盘标准门禁开启态并联动守卫让路
				Sim->SetEntityStateFlag(TargetEntity, FName(TEXT("Opened")), TEXT("true"));
				Sim->SetWorldTruth(FName(*FString::Printf(TEXT("Truth.GateUnlocked.%s"), *TargetEntity.ToString())), TEXT("true"));
				if (World)
				{
					Sim->EmitEvent(
						FGameplayTag::RequestGameplayTag(TEXT("Act.Gate.Open"), false),
						NPC->NPCID,
						TargetEntity,
						FString::Printf(TEXT("{\"GateID\":\"%s\"}"), *TargetEntity.ToString()));
					FString IgnoredGateMsg;
					FLinearColor IgnoredGateColor;
					float IgnoredGateDur = 0.0f;
					UCWWorldActionService::HandleDialogueWorldEvent(World, FName(TEXT("Act.Gate.Open")), NPC, nullptr, NAME_None, IgnoredGateMsg, IgnoredGateColor, IgnoredGateDur);
				}
			}
			const FString EntDisp = Reg ? Reg->ResolveEntityDisplayName(TargetEntity) : TargetEntity.ToString();
			ReceiptParts.Add(bIsGateCloseOrLock ? FString::Printf(TEXT("封锁 %s"), *EntDisp) : FString::Printf(TEXT("放行 %s"), *EntDisp));
			break;
		}
		case ECWMicroTreePrimitiveOp::SetHostilityOrBounty:
		{
			const FName TgtNPC = (Eff.TargetID.IsNone() || Eff.TargetID == FName(TEXT("Player"))) ? NPC->NPCID : Eff.TargetID;
			Sim->ModifyRelation(TgtNPC, FName(TEXT("Player")), -60, false);
			if (Eff.IntValue > 0)
			{
				const int32 BountyDelta = FMath::Clamp(Eff.IntValue, 1, 200);
				Sim->AddBounty(FName(TEXT("Player")), BountyDelta);
				ReceiptParts.Add(FString::Printf(TEXT("悬赏 +%d"), BountyDelta));
			}
			else
			{
				ReceiptParts.Add(TEXT("对方翻脸敌对"));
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
	if (OutSettlementSummary && ReceiptParts.Num() > 0)
	{
		*OutSettlementSummary = FString::Join(ReceiptParts, TEXT(" · "));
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
