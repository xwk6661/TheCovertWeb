// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWHttpSemanticProvider.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"
#include "Core/CWTypes.h"

UCWHttpSemanticProvider::UCWHttpSemanticProvider()
{
	// 注意：禁止在 UObject 构造函数（CDO 初始化期间）调用 NewObject；TransportClient 将在 EnsureConfigLoaded/GetOrCreateTransportClient 时延迟装配
}

UCWLLMTransportClient* UCWHttpSemanticProvider::GetOrCreateTransportClient()
{
	if (!TransportClient)
	{
		TransportClient = NewObject<UCWLLMTransportClient>(this);
		TransportClient->EnsureConfigLoaded();
	}
	return TransportClient;
}

void UCWHttpSemanticProvider::EnsureConfigLoaded()
{
	if (UCWLLMTransportClient* Client = GetOrCreateTransportClient())
	{
		Client->EnsureConfigLoaded();
	}
}

void UCWHttpSemanticProvider::CancelRequest(const FGuid& RequestId)
{
	if (TransportClient)
	{
		TransportClient->CancelRequest(RequestId);
	}
}

void UCWHttpSemanticProvider::CancelAllRequests()
{
	if (TransportClient)
	{
		TransportClient->CancelAllRequests();
	}
}

bool UCWHttpSemanticProvider::HasConfiguredApiKey() const
{
	return TransportClient ? TransportClient->HasConfiguredApiKey() : false;
}

FString UCWHttpSemanticProvider::BuildCognitiveSystemPrompt()
{
	FString RoleBrief = TEXT("You are an NPC cognitive planner operating strictly from your local beliefs and observed events.");
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get())
	{
		RoleBrief = Registry->GetLLMPrompt(TEXT("NPCStrategyRoleBrief"), RoleBrief);
	}

	return FString::Printf(
		TEXT("%s\n"
			"Reason strictly from LocalBeliefs, MemoryEntryIDs, RecentEvents, Relations, RelationNotes, and VisibleQuestStakes.\n"
			"Output ONLY valid JSON matching:\n"
			"{\"goal\":\"<AllowedGoal>\",\"target_id\":\"<AllowedTarget|None>\",\"evidence_tag\":\"<LocalBeliefKey|None>\","
			"\"belief_updates\":[{\"key\":\"Belief.<Key>\",\"value\":\"<Val>\",\"anchor_memory_id\":\"<GroundedKeyOrEvent>\",\"confidence\":0.8}],"
			"\"relation_deltas\":[{\"target_id\":\"<Target>\",\"delta\":-25}],"
			"\"rumor_policy\":\"Truthful|Withhold|Distort|None\","
			"\"motive_boosts\":{\"GuardZone\":15},"
			"\"deal_terms\":\"<=64 chars optional social deal or empty\","
			"\"deal_proposal\":{\"summary\":\"<=64 chars optional\","
			"\"npc_offers\":[{\"EffectType\":\"GiveItem\",\"KeyOrItemID\":\"<ExactItemOrGrantID>\",\"IntValue\":1}],"
			"\"player_gives\":[{\"EffectType\":\"RemoveItem\",\"KeyOrItemID\":\"<ExactItemID>\",\"IntValue\":1}]},"
			"\"bark_line\":\"<=32 chars in-character Chinese\",\"greeting_brief\":\"<=50 chars in-character Chinese\","
			"\"situation_comment\":\"<=100 chars in-character Chinese reaction to recent quest/faction/relation changes or empty\"}\n"
			"Rules:\n"
			"1. Select goal ONLY from AllowedGoals and target_id ONLY from AllowedTargets (or None for MaintainRoutine).\n"
			"2. Every belief_updates item MUST anchor to LocalBeliefs or MemoryEntryIDs; NEVER invent unanchored facts or world truth.\n"
			"3. motive_boosts keys must be valid HTN compound tasks (SeizeCaravan|InvestigateZone|EscortEntity|GuardZone|TradeRun|ReportToAuthority|ArrestOrConfront).\n"
			"4. bark_line<=32 chars, greeting_brief<=50 chars, situation_comment<=100 chars, deal_terms<=64 chars, zero internal IDs or meta words.\n"
			"5. Include deal_proposal ONLY when goal is in AllowedDealActions; otherwise omit it.\n"
			"6. npc_offers may use GiveItem with an exact ID from PocketItems (IntValue must not exceed owned count) or NegotiableGrants. "
			"OpenGate and AddGlobalFact may use only an exact ID from NegotiableGrants.\n"
			"7. player_gives may use only RemoveItem with an exact existing item ID (coins use Item_PlayerCoins).\n"
			"8. Never offer IDs outside PocketItems or NegotiableGrants. Each side has at most 16 entries, at least one side is non-empty, "
			"and every IntValue is 1..9999. deal_proposal.summary<=64 chars."),
		*RoleBrief);
}

FString UCWHttpSemanticProvider::BuildCognitiveUserPrompt(const FCWCognitiveSnapshot& Snapshot)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

	TSharedRef<FJsonObject> ProfObj = MakeShared<FJsonObject>();
	ProfObj->SetStringField(TEXT("ID"), Snapshot.NPCID.ToString());
	ProfObj->SetStringField(TEXT("Name"), Snapshot.DisplayName);
	ProfObj->SetStringField(TEXT("Objective"), Snapshot.CoreObjective);

	TArray<TSharedPtr<FJsonValue>> TraitArr;
	for (const FString& T : Snapshot.PersonalityTags)
	{
		TraitArr.Add(MakeShared<FJsonValueString>(T));
	}
	ProfObj->SetArrayField(TEXT("Traits"), TraitArr);

	TArray<TSharedPtr<FJsonValue>> CapArr;
	for (const FString& C : Snapshot.Capabilities)
	{
		CapArr.Add(MakeShared<FJsonValueString>(C));
	}
	ProfObj->SetArrayField(TEXT("Capabilities"), CapArr);
	Root->SetObjectField(TEXT("NPCProfile"), ProfObj);

	TArray<TSharedPtr<FJsonValue>> BeliefArr;
	const int32 MaxBeliefs = FMath::Min(8, Snapshot.LocalBeliefs.Num());
	for (int32 i = 0; i < MaxBeliefs; ++i)
	{
		const FCWBeliefEntry& B = Snapshot.LocalBeliefs[i];
		TSharedRef<FJsonObject> BObj = MakeShared<FJsonObject>();
		BObj->SetStringField(TEXT("key"), B.Key.ToString());
		BObj->SetStringField(TEXT("value"), B.Value);
		BObj->SetNumberField(TEXT("confidence"), B.Confidence);
		BeliefArr.Add(MakeShared<FJsonValueObject>(BObj));
	}
	Root->SetArrayField(TEXT("LocalBeliefs"), BeliefArr);

	TArray<TSharedPtr<FJsonValue>> EvArr;
	const int32 MaxEvents = FMath::Min(3, Snapshot.RecentEvents.Num());
	for (int32 i = 0; i < MaxEvents; ++i)
	{
		EvArr.Add(MakeShared<FJsonValueString>(Snapshot.RecentEvents[i]));
	}
	Root->SetArrayField(TEXT("RecentEvents"), EvArr);

	const UCWContentRegistrySubsystem* NameReg = UCWContentRegistrySubsystem::Get();
	Root->SetStringField(TEXT("NPCID"), Snapshot.NPCID.ToString());
	TSharedRef<FJsonObject> NamesObj = MakeShared<FJsonObject>();
	NamesObj->SetStringField(Snapshot.NPCID.ToString(), Snapshot.DisplayName);

	TSharedRef<FJsonObject> RelObj = MakeShared<FJsonObject>();
	for (const auto& Pair : Snapshot.Relations)
	{
		RelObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
		if (!Pair.Key.IsNone())
		{
			NamesObj->SetStringField(Pair.Key.ToString(), NameReg ? NameReg->ResolveEntityDisplayName(Pair.Key) : Pair.Key.ToString());
		}
	}
	Root->SetObjectField(TEXT("Relations"), RelObj);

	if (Snapshot.RelationNotes.Num() > 0)
	{
		TSharedRef<FJsonObject> NoteObj = MakeShared<FJsonObject>();
		for (const auto& Pair : Snapshot.RelationNotes)
		{
			const FString PeerName = NameReg ? NameReg->ResolveEntityDisplayName(Pair.Key) : Pair.Key.ToString();
			NoteObj->SetStringField(PeerName, Pair.Value);
			if (!Pair.Key.IsNone())
			{
				NamesObj->SetStringField(Pair.Key.ToString(), PeerName);
			}
		}
		Root->SetObjectField(TEXT("RelationNotes"), NoteObj);
	}
	Root->SetObjectField(TEXT("NPCDisplayNames"), NamesObj);

	TArray<TSharedPtr<FJsonValue>> GoalArr;
	if (Snapshot.AllowedActionIDs.Num() > 0)
	{
		TSharedPtr<FJsonObject> DescObj = MakeShared<FJsonObject>();
		for (const FName& AID : Snapshot.AllowedActionIDs)
		{
			GoalArr.Add(MakeShared<FJsonValueString>(AID.ToString()));
			if (const FString* Desc = Snapshot.AllowedActionDescriptions.Find(AID))
			{
				DescObj->SetStringField(AID.ToString(), *Desc);
			}
		}
		Root->SetObjectField(TEXT("AllowedActionDescriptions"), DescObj);
	}
	else
	{
		for (ECWCognitiveGoal G : Snapshot.AllowedGoals)
		{
			GoalArr.Add(MakeShared<FJsonValueString>(UCWNPCCognitiveComponent::GoalToString(G)));
		}
	}
	Root->SetArrayField(TEXT("AllowedGoals"), GoalArr);

	TArray<TSharedPtr<FJsonValue>> DealActionArr;
	for (const FName& ActionID : Snapshot.AllowedDealActionIDs)
	{
		DealActionArr.Add(MakeShared<FJsonValueString>(ActionID.ToString()));
	}
	Root->SetArrayField(TEXT("AllowedDealActions"), DealActionArr);

	TSharedRef<FJsonObject> PocketObj = MakeShared<FJsonObject>();
	for (const TPair<FName, int32>& Pair : Snapshot.PocketItemCounts)
	{
		if (Pair.Value > 0)
		{
			PocketObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
		}
	}
	Root->SetObjectField(TEXT("PocketItems"), PocketObj);

	if (Snapshot.NegotiableGrants.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> GrantsArr;
		for (const FName& G : Snapshot.NegotiableGrants)
		{
			GrantsArr.Add(MakeShared<FJsonValueString>(G.ToString()));
		}
		Root->SetArrayField(TEXT("NegotiableGrants"), GrantsArr);
	}

	TArray<TSharedPtr<FJsonValue>> TargetArr;
	for (const FName& T : Snapshot.AllowedTargets)
	{
		TargetArr.Add(MakeShared<FJsonValueString>(T.ToString()));
	}
	Root->SetArrayField(TEXT("AllowedTargets"), TargetArr);

	if (Snapshot.MemoryEntryIDs.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> MemArr;
		for (const FName& MemId : Snapshot.MemoryEntryIDs)
		{
			MemArr.Add(MakeShared<FJsonValueString>(MemId.ToString()));
		}
		Root->SetArrayField(TEXT("MemoryEntryIDs"), MemArr);
	}

	if (Snapshot.VisibleQuestStakes.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> StakeArr;
		for (const FString& Stake : Snapshot.VisibleQuestStakes)
		{
			StakeArr.Add(MakeShared<FJsonValueString>(Stake));
		}
		Root->SetArrayField(TEXT("VisibleQuestStakes"), StakeArr);
	}

	FString OutStr;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutStr);
	FJsonSerializer::Serialize(Root, Writer);
	return OutStr;
}

FGuid UCWHttpSemanticProvider::RequestCognitivePlanAsync(
	const FCWCognitiveSnapshot& Snapshot,
	float TimeoutSecOverride,
	TFunction<void(const FGuid&, bool, int32, const FString&)> Callback)
{
	UCWLLMTransportClient* Client = GetOrCreateTransportClient();
	Client->EnsureConfigLoaded();

	const FString SysPrompt = BuildCognitiveSystemPrompt();
	const FString UserPrompt = BuildCognitiveUserPrompt(Snapshot);
	const float RequestedTimeout = (TimeoutSecOverride > 0.1f) ? TimeoutSecOverride : Client->DefaultTimeoutSeconds;
	const float EffectiveTimeout = FMath::Clamp(RequestedTimeout, 3.5f, 30.0f);
	const int32 EffectiveTokens = FMath::Clamp(MaxTokens > 0 ? MaxTokens : 1536, 64, 4096);

	return Client->SendChatCompletionAsync(
		SysPrompt,
		UserPrompt,
		EffectiveTimeout,
		EffectiveTokens,
		0.25f,
		FString::Printf(TEXT("STRAT-%s"), *Snapshot.NPCID.ToString()),
		[Callback](const FGuid& ReqId, bool bOk, int32 /*HttpCode*/, int32 ElapsedMs, const FString& Content)
		{
			if (Callback)
			{
				Callback(ReqId, bOk, ElapsedMs, Content);
			}
		});
}
