// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

const FName UCWDialogueSession::SubmenuEvidenceActionsID(TEXT("Submenu_EvidenceAndActions"));
const FName UCWDialogueSession::SubmenuBackID(TEXT("Submenu_Back"));

UCWDialogueSession::UCWDialogueSession()
{
	bIsEnded = true;
	++LiveDialogueRequestGen;
	DynamicAIOptions.Reset();
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
}

void UCWDialogueSession::StartSession(ACWNPCCharacter* InNPC, APawn* InPlayer)
{
	if (ACWNPCCharacter* PrevNPC = CachedNPC.Get())
	{
		if (PrevNPC != InNPC && !PrevNPC->NPCID.IsNone())
		{
			ChoicesTakenByNPC.Add(PrevNPC->NPCID, ChoicesTaken);
		}
	}
	if (CachedNPC.Get() != InNPC)
	{
		ChoicesTaken.Empty();
		if (InNPC && !InNPC->NPCID.IsNone())
		{
			if (const TSet<FName>* Saved = ChoicesTakenByNPC.Find(InNPC->NPCID))
			{
				ChoicesTaken = *Saved;
			}
		}
	}
	CachedNPC = InNPC;
	CachedPlayer = InPlayer;
	bIsEnded = false;
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
	ActiveTopicEmotion = ECWEmotion::Calm;
	ConversationHistory.Reset();
	DynamicAIOptions.Reset();
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();
	CachedGuidedDeliveryTargetName.Empty();
	CachedGuidedItemName.Empty();

	// 严格事件驱动 0ms 读取 + 会话快照冻结：打开对话框时锁定付费/议价条款；纯感谢赠礼由 NPC 开场主动递交，不作为机械按钮
	++LiveDialogueRequestGen;
	UCWNPCCognitiveComponent* Cog = InNPC ? InNPC->GetCognitiveComponent() : nullptr;
	if (Cog && (!Cog->HasActiveDealProposal() || Cog->ActiveDealProposal.PlayerGives.Num() > 0))
	{
		SessionDealTerms = Cog->ActiveDealTerms.TrimStartAndEnd();
		SessionDealProposal = Cog->ActiveDealProposal;
	}
	UWorld* StartWorld = InNPC ? InNPC->GetWorld() : nullptr;
	ACWGameModeBase* StartGM = StartWorld ? StartWorld->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWContentRegistrySubsystem* StartReg = UCWContentRegistrySubsystem::Get(StartWorld);
	const FCWSceneNPCSpec* StartSpec = (InNPC && StartReg) ? StartReg->FindNPCSpec(InNPC->NPCID) : nullptr;
	const CWDialogueHelper::FCWItemHandoffInfo Handoff = (InNPC && StartGM && StartGM->WorldState && StartReg)
		? CWDialogueHelper::ResolveActiveItemHandoff(StartGM->WorldState, StartReg, InNPC->NPCID, StartSpec ? StartSpec->FactionTag : FName())
		: CWDialogueHelper::FCWItemHandoffInfo();
	FString OpeningLine;
	const FName StartFaction = StartSpec ? StartSpec->FactionTag : FName();
	const uint32 StartQuestSig = (InNPC && StartGM && StartGM->WorldState && StartReg)
		? CWDialogueHelper::BuildQuestStateSignature(StartGM->WorldState, StartReg, InNPC->NPCID, StartFaction) : 0;
	const bool bWantedAuthority = InNPC && StartGM && StartGM->WorldState
		&& CWDialogueHelper::IsPlayerWanted(StartGM->WorldState)
		&& CWDialogueHelper::IsNPCAuthorityRole(StartReg, InNPC->RoleTags);
	const bool bIsHighPriorityCached = Cog && Cog->IsHighPriorityEventGreeting();
	const bool bHasFreshCausalGreeting = Cog && !(bIsHighPriorityCached ? Cog->GetValidGreetingBrief() : ((StartQuestSig != 0) ? Cog->GetValidGreetingBriefForState(StartQuestSig) : Cog->GetValidGreetingBrief())).IsEmpty();
	const bool bHighPriorityEvent = bIsHighPriorityCached && bHasFreshCausalGreeting;
	const bool bActionableHandoff = !bWantedAuthority && !bHighPriorityEvent && !Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff
		&& (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
			|| Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient);
	if (bWantedAuthority)
	{
		OpeningLine = StartReg
			? StartReg->GetMetadataString(FName(TEXT("Dialogue.Wanted.AuthorityRefuse")), TEXT("你身上背着当众命案的通缉，官方关防绝不会为你开任何方便之门！"))
			: TEXT("你身上背着当众命案的通缉，官方关防绝不会为你开任何方便之门！");
	}
	else if (bActionableHandoff || (!Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff && Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::QuestKeyItemNoHook && !bHasFreshCausalGreeting))
	{
		CachedGuidedItemName = Handoff.ItemDisplayName;
		FString PrebakedLine;
		TArray<FString> PrebakedOpts;
		if (Cog && Cog->GetValidVisibleItemDialogue(Handoff.ItemID, PrebakedLine, PrebakedOpts))
		{
			OpeningLine = PrebakedLine;
			DynamicAIOptions = PrebakedOpts;
		}
		if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient)
		{
			CachedGuidedDeliveryTargetName.Empty();
			if (OpeningLine.IsEmpty()) { OpeningLine = FString::Printf(TEXT("咦，你把「%s」带来了？这正是我急着要的，快交给我吧。"), *Handoff.ItemDisplayName); }
		}
		else if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient)
		{
			CachedGuidedDeliveryTargetName = Handoff.RecipientDisplayName;
			if (OpeningLine.IsEmpty()) { OpeningLine = FString::Printf(TEXT("咦，你带着「%s」？这正是%s急着要的，快拿去交给%s吧。"), *Handoff.ItemDisplayName, *Handoff.RecipientDisplayName, *Handoff.RecipientDisplayName); }
			if (DynamicAIOptions.Num() == 0 && !Handoff.RecipientDisplayName.IsEmpty() && !OpeningLine.Contains(Handoff.RecipientDisplayName))
			{
				const FString GuideOpt = FString::Printf(TEXT("我有%s了，该交给谁？"), *Handoff.ItemDisplayName);
				DynamicAIOptions.Add(GuideOpt.Len() > 26 ? TEXT("我拿到要找的东西了，该交给谁？") : GuideOpt);
			}
		}
		else
		{
			CachedGuidedDeliveryTargetName.Empty();
			if (OpeningLine.IsEmpty()) { OpeningLine = FString::Printf(TEXT("咦，你带着「%s」？这东西跟眼下的风波牵扯不小，你可得收好了。"), *Handoff.ItemDisplayName); }
		}
	}
	else
	{
		OpeningLine = bHighPriorityEvent ? Cog->GetValidGreetingBrief() : ResolveDynamicOpeningText();
		if (Cog) { DynamicAIOptions = bHighPriorityEvent ? Cog->GetValidDynamicOptions() : ((StartQuestSig != 0) ? Cog->GetValidDynamicOptionsForState(StartQuestSig) : Cog->GetValidDynamicOptions()); }
	}

	TryDeliverProactiveGiftOnOpen(InNPC, StartWorld, StartGM, StartReg, OpeningLine);
	ActiveTopicResponseText = OpeningLine;
	bHasActiveTopicResponse = !ActiveTopicResponseText.IsEmpty();
	AppendHistoryEntry(
		(InNPC && !InNPC->DisplayName.IsEmpty()) ? InNPC->DisplayName.ToString() : TEXT("对方"),
		ActiveTopicResponseText,
		ECWEmotion::Calm,
		false);
}

void UCWDialogueSession::EnterSubmenu(ECWDialogueMenuLevel TargetLevel)
{
	CurrentMenuLevel = TargetLevel;
}

void UCWDialogueSession::ReturnToRootMenu()
{
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
}

void UCWDialogueSession::AppendHistoryEntry(const FString& SpeakerName, const FString& LineText, ECWEmotion Emotion, bool bIsPlayerLine)
{
	const FString Trimmed = LineText.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return;
	}

	FCWDialogueHistoryEntry Entry;
	Entry.SpeakerName = SpeakerName.IsEmpty() ? TEXT("旁白") : SpeakerName;
	Entry.LineText = Trimmed;
	Entry.Emotion = Emotion;
	Entry.bIsPlayerLine = bIsPlayerLine;
	ConversationHistory.Add(MoveTemp(Entry));
}

void UCWDialogueSession::RequestLiveDialogueResponse(
	const FString& PlayerUtterance,
	bool bIsOpening,
	const FString& PresetFallbackText,
	bool bUpdateLine)
{
	if (UCWNPCStrategyService::GetCognitiveMode() != ECWCognitiveMode::LiveLLM)
	{
		return;
	}
	ACWNPCCharacter* NPC = CachedNPC.Get();
	UWorld* World = NPC ? NPC->GetWorld() : nullptr;
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWLLMTransportClient* Transport = (GM && GM->SemanticProvider) ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (!NPC || NPC->IsDead() || !Transport || !Transport->HasConfiguredApiKey() || !WS || !Reg)
	{
		return;
	}

	const FCWSceneNPCSpec* NSpec = Reg->FindNPCSpec(NPC->NPCID);
	const FName MyFaction = NSpec ? NSpec->FactionTag : FName();

	TSharedRef<FJsonObject> Ctx = MakeShared<FJsonObject>();
	const FString SpeakerDisplay = NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString();
	Ctx->SetStringField(TEXT("SpeakerID"), NPC->NPCID.ToString());
	Ctx->SetStringField(TEXT("NPCName"), SpeakerDisplay);
	TSharedRef<FJsonObject> NamesObj = MakeShared<FJsonObject>();
	NamesObj->SetStringField(NPC->NPCID.ToString(), SpeakerDisplay);
	if (NSpec)
	{
		Ctx->SetStringField(TEXT("FactionName"), Reg->ResolveEntityDisplayName(NSpec->FactionTag));
		TArray<TSharedPtr<FJsonValue>> Roles;
		for (const FName& R : NSpec->RoleTags) { Roles.Add(MakeShared<FJsonValueString>(R.ToString())); }
		Ctx->SetArrayField(TEXT("RoleTags"), Roles);
		if (NSpec->RelationNotes.Num() > 0)
		{
			TSharedRef<FJsonObject> NotesObj = MakeShared<FJsonObject>();
			for (const TPair<FName, FString>& NP : NSpec->RelationNotes) { NotesObj->SetStringField(Reg->ResolveEntityDisplayName(NP.Key), NP.Value); }
			Ctx->SetObjectField(TEXT("RelationNotes"), NotesObj);
		}
	}
	Ctx->SetNumberField(TEXT("RelationToPlayer"), WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0));
	CWDialogueHelper::AppendPlayerAndShopContext(Ctx, WS, Reg, NSpec);

	// 严格零上帝视角：仅传入此 NPC 的局部信念与近期亲历事件，绝不注入 WorldTruth
	TArray<TSharedPtr<FJsonValue>> BeliefsArr;
	if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPC->NPCID))
	{
		for (const TPair<FName, FCWBeliefEntry>& BP : Slice->Entries)
		{
			if (BeliefsArr.Num() >= 8) { break; }
			FString SafeBelief;
			if (CWDialogueHelper::FilterLocalBeliefForLiveDialogue(Reg, BP.Key, BP.Value.Value, SafeBelief)) { BeliefsArr.Add(MakeShared<FJsonValueString>(SafeBelief)); }
		}
	}
	Ctx->SetArrayField(TEXT("LocalBeliefs"), BeliefsArr);

	if (const UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
	{
		TArray<TSharedPtr<FJsonValue>> EvArr;
		for (const FString& Ev : Cog->GetRecentPerceivedEvents()) { EvArr.Add(MakeShared<FJsonValueString>(Ev)); }
		Ctx->SetArrayField(TEXT("RecentPerceivedEvents"), EvArr);
	}

	TArray<TSharedPtr<FJsonValue>> QuestArr;
	for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
	{
		if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction)) { continue; }
		const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
		if (!QState || QState->Lifecycle == ECWQuestLifecycle::Latent) { continue; }
		const FString LifeStr = (QState->Lifecycle == ECWQuestLifecycle::Resolved) ? TEXT("Resolved")
			: ((QState->Lifecycle == ECWQuestLifecycle::Failed) ? TEXT("Failed") : TEXT("Active"));
		TSharedRef<FJsonObject> QObj = MakeShared<FJsonObject>();
		QObj->SetStringField(TEXT("Title"), QSpec.Title);
		QObj->SetStringField(TEXT("Lifecycle"), LifeStr);
		const FString StakeHint = CWDialogueHelper::ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
		if (QState->Lifecycle == ECWQuestLifecycle::Active && StakeHint.IsEmpty() && !QSpec.InvolvedNPCs.Contains(NPC->NPCID)) { continue; }
		if (!StakeHint.IsEmpty()) { QObj->SetStringField(TEXT("StakeHint"), StakeHint); }
		QuestArr.Add(MakeShared<FJsonValueObject>(QObj));
	}
	TArray<TSharedPtr<FJsonValue>> VisibleItemsArr;
	TArray<TSharedPtr<FJsonValue>> HandoffsArr;
	for (const CWDialogueHelper::FCWItemHandoffInfo& H : CWDialogueHelper::ResolveAllActiveItemHandoffs(WS, Reg, NPC->NPCID, MyFaction))
	{
		if (H.bConcealed || H.bSpeakerIsAdverseToHandoff) { continue; }
		VisibleItemsArr.Add(MakeShared<FJsonValueString>(H.ItemDisplayName));
		TSharedRef<FJsonObject> HObj = MakeShared<FJsonObject>();
		HObj->SetStringField(TEXT("item_name"), H.ItemDisplayName);
		HObj->SetStringField(TEXT("role"), CWDialogueHelper::FormatItemHandoffRoleCode(H.Role));
		HObj->SetStringField(TEXT("delivery_target_name"), H.RecipientDisplayName);
		HObj->SetStringField(TEXT("hook_label"), H.HookLabel);
		HandoffsArr.Add(MakeShared<FJsonValueObject>(HObj));
	}
	Ctx->SetArrayField(TEXT("RelatedQuests"), QuestArr);
	Ctx->SetArrayField(TEXT("PlayerVisibleCarriedItems"), VisibleItemsArr);
	Ctx->SetArrayField(TEXT("ItemHandoffs"), HandoffsArr);
	Ctx->SetStringField(TEXT("Mode"), bIsOpening ? TEXT("OpeningGreeting") : TEXT("PlayerQuestion"));
	if (!bIsOpening) { Ctx->SetStringField(TEXT("PlayerQuestion"), PlayerUtterance); }
	(void)NamesObj; (void)PresetFallbackText;

	FString UserPrompt;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&UserPrompt);
	FJsonSerializer::Serialize(Ctx, Writer);

	FString RoleBrief = TEXT("You are an in-world RPG NPC speaking directly to the player in natural first-person Simplified Chinese.");
	RoleBrief = Reg->GetLLMPrompt(TEXT("NPCDialogueRoleBrief"), RoleBrief);
	const FString SysPrompt = FString::Printf(TEXT(
		"%s\n"
		"Output ONLY valid JSON: {\"line\":\"<简体中文台词，1-2句>\",\"mood\":\"Calm|Cooperative|Suspicious|Hostile\",\"options\":[\"<玩家下一步可说的话，<=18字>\"]}\n"
		"Strict Rules:\n"
		"1. Knowledge Isolation: You ONLY know LocalBeliefs, RelationNotes, RecentPerceivedEvents, RelatedQuests (Lifecycle + StakeHint), PlayerVisibleCarriedItems, and ItemHandoffs. Unlisted secrets are UNKNOWN—do NOT mention or guess them, and do NOT invent weather/seasons (e.g., snowstorms) or unlisted NPC names. If PlayerQuestion claims to hold an item/evidence NOT listed in PlayerVisibleCarriedItems or ItemHandoffs, treat it as an unverified verbal claim (you may demand proof or dismiss it).\n"
		"2. State Consistency & Grounding: If a related quest's Lifecycle is \"Resolved\", NEVER say its shortage/crisis is still unsolved; acknowledge it is handled. Conversely, NEVER claim any shortage, illness, blockade, or problem is solved/restored/supplied unless a RelatedQuests entry explicitly has Lifecycle==\"Resolved\"—when RelatedQuests is Active or empty, treat ongoing issues in LocalBeliefs/RelationNotes as UNRESOLVED. Map fearful/cornered reactions (e.g., Trait.Craven) to mood \"Suspicious\" (or \"Hostile\" when actively driving the player away).\n"
		"3. ItemHandoffs: For role==\"self_recipient\", YOU (SpeakerID) are the intended recipient—thank the player or ask them to hand it to YOU directly right now; NEVER tell them to give it to someone else. For role==\"other_recipient\", you are NOT the recipient—direct the player to delivery_target_name and never offer to buy/take it yourself. For role==\"related_only\", acknowledge it cautiously without inventing a delivery recipient.\n"
		"4. Options: Provide 1-2 short, natural Simplified Chinese player follow-up options that fit the current state. Never repeat resolved crises.\n"
		"5. Never output English IDs, markdown, or extra commentary."), *RoleBrief);

	const uint32 CapturedGen = LiveDialogueRequestGen;
	const FName CapturedNPCID = NPC->NPCID;
	TWeakObjectPtr<UCWDialogueSession> WeakThis(this);
	Transport->SendChatCompletionAsync(
		SysPrompt,
		UserPrompt,
		8.0f,
		320,
		0.4f,
		FString::Printf(TEXT("DLG-%s"), *CapturedNPCID.ToString()),
		[WeakThis, CapturedGen, CapturedNPCID, bIsOpening, bUpdateLine](const FGuid&, bool bHttpOk, int32, int32, const FString& Content)
		{
			if (!bHttpOk || !WeakThis.IsValid() || WeakThis->bIsEnded || WeakThis->LiveDialogueRequestGen != CapturedGen)
			{
				return;
			}
			ACWNPCCharacter* CurNPC = WeakThis->CachedNPC.Get();
			if (!CurNPC || CurNPC->NPCID != CapturedNPCID)
			{
				return;
			}
			FString CleanJson = Content.TrimStartAndEnd();
			const int32 BraceStart = CleanJson.Find(TEXT("{"));
			const int32 BraceEnd = CleanJson.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			if (BraceStart == INDEX_NONE || BraceEnd <= BraceStart)
			{
				return;
			}
			CleanJson = CleanJson.Mid(BraceStart, BraceEnd - BraceStart + 1);
			TSharedPtr<FJsonObject> Obj;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CleanJson);
			if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
			{
				return;
			}
			if (bUpdateLine)
			{
				FString NewLine;
				if (Obj->TryGetStringField(TEXT("line"), NewLine))
				{
					NewLine = NewLine.TrimStartAndEnd();
					if (!NewLine.IsEmpty())
					{
						ECWEmotion Mood = ECWEmotion::Calm;
						FString MoodStr;
						if (Obj->TryGetStringField(TEXT("mood"), MoodStr))
						{
							if (MoodStr.Equals(TEXT("Cooperative"), ESearchCase::IgnoreCase)) { Mood = ECWEmotion::Cooperative; }
							else if (MoodStr.Equals(TEXT("Suspicious"), ESearchCase::IgnoreCase)) { Mood = ECWEmotion::Suspicious; }
							else if (MoodStr.Equals(TEXT("Hostile"), ESearchCase::IgnoreCase)) { Mood = ECWEmotion::Hostile; }
						}
						WeakThis->ActiveTopicResponseText = NewLine;
						WeakThis->ActiveTopicEmotion = Mood;
						WeakThis->bHasActiveTopicResponse = true;
						if (bIsOpening && WeakThis->ConversationHistory.Num() > 0 && !WeakThis->ConversationHistory[0].bIsPlayerLine)
						{
							WeakThis->ConversationHistory[0].LineText = NewLine;
							WeakThis->ConversationHistory[0].Emotion = Mood;
						}
						else if (!bIsOpening && WeakThis->ConversationHistory.Num() > 0 && !WeakThis->ConversationHistory.Last().bIsPlayerLine)
						{
							WeakThis->ConversationHistory.Last().LineText = NewLine;
							WeakThis->ConversationHistory.Last().Emotion = Mood;
						}
					}
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* OptArr = nullptr;
			if (Obj->TryGetArrayField(TEXT("options"), OptArr) && OptArr)
			{
				WeakThis->DynamicAIOptions.Reset();
				for (const TSharedPtr<FJsonValue>& Val : *OptArr)
				{
					if (WeakThis->DynamicAIOptions.Num() >= 2) { break; }
					FString Label = Val.IsValid() ? Val->AsString().TrimStartAndEnd() : FString();
					if (UCWNPCStrategyService::IsSafeDynamicDialogueOption(Label))
					{
						WeakThis->DynamicAIOptions.Add(Label);
					}
				}
			}
		});
}

FString UCWDialogueSession::ResolveDynamicOpeningText() const
{
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC)
	{
		return TEXT("对方正打量着你，等待你开口。");
	}

	bool bMatchedConditionalGreeting = false;
	FString RuleGreeting;
	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (GM)
	{
		if (!GM->TextAssembler) { GM->TextAssembler = NewObject<UCWTextAssembler>(GM); }
		const int32 Rel = GM->WorldState ? GM->WorldState->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) : 0;
		const FString Tag = (Rel <= -50 || NPC->IsCombatActive()) ? TEXT("Greeting_Hostile")
			: ((Rel <= -10) ? TEXT("Greeting_Suspicious") : TEXT("Greeting_Default"));
		RuleGreeting = CWDialogueHelper::QueryRuleLineSafe(
			GM, NPC->NPCID, Tag, Rel, NPC->DialogueState, FString(), true, &bMatchedConditionalGreeting, GM->WorldState);
	}

	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(NPC);
	const FCWSceneNPCSpec* NSpec = Reg ? Reg->FindNPCSpec(NPC->NPCID) : nullptr;
	const CWDialogueHelper::FCWItemHandoffInfo OpeningHandoff = (GM && GM->WorldState && Reg)
		? CWDialogueHelper::ResolveActiveItemHandoff(GM->WorldState, Reg, NPC->NPCID, NSpec ? NSpec->FactionTag : FName())
		: CWDialogueHelper::FCWItemHandoffInfo();
	const bool bHasVisibleItem = !OpeningHandoff.bConcealed
		&& (OpeningHandoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
			|| OpeningHandoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient);

	FString StateAwareFallback;
	const bool bHasStateFallback = HasRelevantResolvedQuestOrVisibleItem(StateAwareFallback);
	FString CachedAIGreeting;
	if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
	{
		const uint32 QuestSig = (GM && GM->WorldState && Reg)
			? CWDialogueHelper::BuildQuestStateSignature(GM->WorldState, Reg, NPC->NPCID, NSpec ? NSpec->FactionTag : FName())
			: 0;
		CachedAIGreeting = (QuestSig != 0)
			? Cog->GetValidGreetingBriefForState(QuestSig)
			: Cog->GetValidGreetingBrief();
	}

	// 优先级：可见交付物引导 -> 新鲜有效的 AI 涌现台词/熟人传闻 -> 策划条件兜底 -> 通用兜底 -> 策划基线开场白
	FString Opening;
	if (bHasVisibleItem && bHasStateFallback)
	{
		Opening = StateAwareFallback;
	}
	else if (!CachedAIGreeting.IsEmpty())
	{
		Opening = CachedAIGreeting;
	}
	else if (bMatchedConditionalGreeting && !RuleGreeting.IsEmpty())
	{
		Opening = RuleGreeting;
	}
	else if (bHasStateFallback)
	{
		Opening = StateAwareFallback;
	}
	if (Opening.IsEmpty())
	{
		Opening = !RuleGreeting.IsEmpty() ? RuleGreeting : TEXT("有话请直说吧。");
	}

	if (!SessionDealTerms.IsEmpty())
	{
		const FString Label = Reg
			? Reg->GetMetadataString(FName(TEXT("HUD.Dialogue.DealTerms.Label")), TEXT("【当前要价/条款】"))
			: TEXT("【当前要价/条款】");
		Opening += FString::Printf(TEXT("\n%s%s"), *Label, *SessionDealTerms);
	}
	return Opening;
}

bool UCWDialogueSession::CanChooseOption(const FCWDialogueChoice& Choice, FString& OutDisabledReason) const
{
	OutDisabledReason.Empty();

	if (Choice.bIsSubmenuNavigation)
	{
		return true;
	}

	if (Choice.bOneShot && ChoicesTaken.Contains(Choice.ChoiceID))
	{
		OutDisabledReason = TEXT("该事项已办结");
		return false;
	}

	UCWWorldState* WS = nullptr;
	if (APawn* Player = CachedPlayer.Get())
	{
		if (UWorld* World = Player->GetWorld())
		{
			if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
			{
				WS = GM->WorldState;
			}
		}
	}

	if (!Choice.RequiredItemID.IsNone())
	{
		const bool bHasItem = WS && (WS->GetItemCount(FName(TEXT("Player_Inventory")), Choice.RequiredItemID) > 0);
		if (!bHasItem)
		{
			const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(CachedNPC.Get());
			const FString FriendlyName = Reg ? Reg->ResolveEntityDisplayName(Choice.RequiredItemID) : Choice.RequiredItemID.ToString();
			OutDisabledReason = FString::Printf(TEXT("缺少必要信物: 【%s】"), *FriendlyName);
			return false;
		}
	}

	if (!Choice.RequiredFactID.IsNone() && (!WS || !WS->HasGlobalFact(Choice.RequiredFactID)))
	{
		OutDisabledReason = TEXT("尚未掌握对应线索事实");
		return false;
	}

	if (!Choice.RequiredTruthKey.IsNone() && (!WS || !WS->IsWorldTruthTrue(Choice.RequiredTruthKey)))
	{
		OutDisabledReason = TEXT("世界状态尚未达成");
		return false;
	}

	if (!Choice.ForbiddenTruthKey.IsNone() && WS && WS->IsWorldTruthTrue(Choice.ForbiddenTruthKey))
	{
		OutDisabledReason = TEXT("当前情境下不再适用");
		return false;
	}

	if (!Choice.RequiredBeliefKey.IsNone())
	{
		const FName ScopeNPC = Choice.RequiredBeliefKey.ToString().StartsWith(TEXT("Belief.Player."))
			? FName(TEXT("Player"))
			: (CachedNPC.IsValid() ? CachedNPC->NPCID : FName(TEXT("Player")));
		if (!WS || !WS->IsNPCBeliefTrue(ScopeNPC, Choice.RequiredBeliefKey))
		{
			OutDisabledReason = TEXT("尚未印证对应认知");
			return false;
		}
	}

	if (!Choice.ForbiddenBeliefKey.IsNone())
	{
		const FName ScopeNPC = Choice.ForbiddenBeliefKey.ToString().StartsWith(TEXT("Belief.Player."))
			? FName(TEXT("Player"))
			: (CachedNPC.IsValid() ? CachedNPC->NPCID : FName(TEXT("Player")));
		if (WS && WS->IsNPCBeliefTrue(ScopeNPC, Choice.ForbiddenBeliefKey))
		{
			OutDisabledReason = TEXT("相关认知已经查明");
			return false;
		}
	}

	if (Choice.RequiredMinCoins > 0)
	{
		const int32 Coins = WS ? WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins"))) : 0;
		if (Coins < Choice.RequiredMinCoins)
		{
			OutDisabledReason = FString::Printf(TEXT("随身银币不足 (需 %d 枚，当前 %d 枚)"), Choice.RequiredMinCoins, Coins);
			return false;
		}
	}

	if (Choice.RequiredMinStatValue > 0 && !Choice.RequiredStatName.IsNone())
	{
		int32 CurrentVal = 0;
		if (APawn* Player = CachedPlayer.Get())
		{
			if (const UCWSpecialStatsComponent* Stats = Player->FindComponentByClass<UCWSpecialStatsComponent>())
			{
				CurrentVal = CWDialogueHelper::EvaluateSkillOrStatScore(Stats, Choice.RequiredStatName);
			}
		}
		if (CurrentVal < Choice.RequiredMinStatValue)
		{
			const FString StatLabel = CWDialogueLocalization::ResolveSkillDisplayName(Choice.RequiredStatName);
			OutDisabledReason = FString::Printf(TEXT("%s不足 (%d/%d)"),
				*StatLabel, CurrentVal, Choice.RequiredMinStatValue);
			return false;
		}
	}

	return true;
}

bool UCWDialogueSession::ChooseOption(int32 OptionIndex)
{
	if (bIsEnded)
	{
		return false;
	}

	const TArray<FCWDialogueChoice> Choices = GetAvailableChoices();
	if (!Choices.IsValidIndex(OptionIndex))
	{
		return false;
	}

	const FCWDialogueChoice& Choice = Choices[OptionIndex];
	FString DisabledReason;
	if (!CanChooseOption(Choice, DisabledReason))
	{
		UE_LOG(LogCW, Warning, TEXT("[DialogueSession] 选项 '%s' 条件不满足: %s"), *Choice.ChoiceID.ToString(), *DisabledReason);
		return false;
	}

	// 二级菜单层级切换：不追加伪对话历史、不触发 NPC 回复
	if (Choice.ChoiceID == SubmenuEvidenceActionsID)
	{
		EnterSubmenu(ECWDialogueMenuLevel::EvidenceAndActions);
		return true;
	}
	if (Choice.ChoiceID == SubmenuBackID)
	{
		ReturnToRootMenu();
		return true;
	}

	if (Choice.bIsExit)
	{
		EndSession();
		return true;
	}

	// 新选项一旦执行即废弃此前在途的开场白/旧话题 LLM 回调，防止迟到响应覆盖当前回复
	++LiveDialogueRequestGen;

	ACWNPCCharacter* NPC = CachedNPC.Get();
	UWorld* World = NPC ? NPC->GetWorld() : nullptr;
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	UCWSpecialStatsComponent* PlayerStats = CachedPlayer.IsValid() ? CachedPlayer->FindComponentByClass<UCWSpecialStatsComponent>() : nullptr;

	const FString NPCSpeakerName = (NPC && !NPC->DisplayName.IsEmpty()) ? NPC->DisplayName.ToString() : TEXT("对方");
	AppendHistoryEntry(TEXT("你"), Choice.ChoiceText.ToString(), ECWEmotion::Calm, true);

	if (GM && !GM->TextAssembler)
	{
		GM->TextAssembler = NewObject<UCWTextAssembler>(GM);
	}
	const int32 RelScore = (GM && GM->WorldState && NPC) ? GM->WorldState->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) : 0;

	FString ReactionLine;
	ECWEmotion ReactionMood = ECWEmotion::Calm;
	const FString ChoiceIDStr = Choice.ChoiceID.ToString();
	bool bActionSucceeded = true;

	if (Choice.ChoiceID == FName(TEXT("Dyn_AskStatus")))
	{
		ExecuteAskStatus(NPC, GM, Reg, QuestWeb, RelScore, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Anchor_")))
	{
		const FName AnchorID(*ChoiceIDStr.RightChop(7));
		ExecuteAnchorChoice(Choice, AnchorID, NPC, GM, Reg, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Hook_")))
	{
		const FName HookID(*ChoiceIDStr.RightChop(5));
		ExecuteHookChoice(Choice, HookID, NPC, World, GM, QuestWeb, PlayerStats, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Dyn_Present_")))
	{
		ExecutePresentItem(Choice, NPC, World, GM, Reg, RelScore, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Dyn_Claim_")))
	{
		ExecuteClaim(Choice, ChoiceIDStr, NPC, World, GM, Reg, RelScore, ReactionLine, ReactionMood);
	}
	else if (Choice.ChoiceID == FName(TEXT("Dyn_DealTerms_Accept")))
	{
		ExecuteDealTerms(Choice, NPC, World, GM, Reg, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Dyn_Action_")))
	{
		bActionSucceeded = ExecuteCapabilityAction(Choice, ChoiceIDStr, NPC, World, GM, Reg, RelScore, ReactionLine, ReactionMood);
	}

	// 执行完二级菜单内的实质动作后自动回到一级主菜单，便于玩家查看回复并继续主线对话
	if (IsInSubmenu())
	{
		ReturnToRootMenu();
	}

	if (QuestWeb)
	{
		QuestWeb->EvaluateAllActiveQuests();
	}
	if (NPC && ChoiceIDStr.StartsWith(TEXT("Hook_"))) { TryDeliverProactiveGiftOnOpen(NPC, World, GM, Reg, ReactionLine); }

	if (ReactionLine.IsEmpty())
	{
		ReactionLine = TEXT("我明白了，容我自行斟酌处理。");
	}
	ActiveTopicResponseText = ReactionLine;
	ActiveTopicEmotion = ReactionMood;
	bHasActiveTopicResponse = true;
	AppendHistoryEntry(NPCSpeakerName, ReactionLine, ReactionMood, false);

	// 自由追问（AIDyn_*）在玩家主动点击时才现场请求回复；
	// 交付/出示/告知等权威动作保留确定性回复，且不往当前打开的菜单强插按钮，改在后台预烘焙供下次对话使用。
	const bool bIsAIDynOption = ChoiceIDStr.StartsWith(TEXT("AIDyn_"));
	if (bIsAIDynOption)
	{
		const FString OptText = Choice.ChoiceText.ToString();
		if (!CachedGuidedDeliveryTargetName.IsEmpty() && OptText.Contains(TEXT("交给谁")))
		{
			ReactionLine = FString::Printf(
				TEXT("这正是%s急着要的东西！我做不了主收下，你赶紧拿去交给%s吧，别在我这儿耽搁了。"),
				*CachedGuidedDeliveryTargetName, *CachedGuidedDeliveryTargetName);
			ReactionMood = ECWEmotion::Cooperative;
			ActiveTopicResponseText = ReactionLine;
			ActiveTopicEmotion = ReactionMood;
			if (ConversationHistory.Num() > 0 && !ConversationHistory.Last().bIsPlayerLine)
			{
				ConversationHistory.Last().LineText = ReactionLine;
				ConversationHistory.Last().Emotion = ReactionMood;
			}
		}
		else
		{
			ActiveTopicResponseText = TEXT("（对方正沉吟着你的话……）");
			DynamicAIOptions.Reset();
			RequestLiveDialogueResponse(OptText, false, FString(), true);
		}
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Dyn_Present_")) || ChoiceIDStr.StartsWith(TEXT("Dyn_Claim_")))
	{
		DynamicAIOptions.Reset();
		if (UCWNPCStrategyService* StrategySvc = World ? World->GetSubsystem<UCWNPCStrategyService>() : nullptr)
		{
			StrategySvc->PrebakeDialogueForNPC(NPC, NAME_None, TEXT("PostDialogueAction"));
		}
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Hook_")))
	{
		DynamicAIOptions.Reset();
	}
	return bActionSucceeded;
}

FString UCWDialogueSession::GetCurrentDialogueFullText() const
{
	return !ActiveTopicResponseText.IsEmpty()
		? ActiveTopicResponseText
		: ResolveDynamicOpeningText();
}

void UCWDialogueSession::EndSession()
{
	if (bIsEnded)
	{
		return;
	}
	bIsEnded = true;
	++LiveDialogueRequestGen;
	DynamicAIOptions.Reset();
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
	UE_LOG(LogCW, Log, TEXT("[DialogueSession] 统一语境对话会话结束。"));
	OnSessionEnded.Broadcast();
}
