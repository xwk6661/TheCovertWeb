// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "Dialogue/CWTextAssembler.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

const FName UCWDialogueSession::SubmenuEvidenceActionsID(TEXT("Submenu_EvidenceAndActions"));
const FName UCWDialogueSession::SubmenuBackID(TEXT("Submenu_Back"));

UCWDialogueSession::UCWDialogueSession()
{
	bIsEnded = true;
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();
	MenuStack.Reset();
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
}

void UCWDialogueSession::SyncLegacyMenuLevelFromStack()
{
	CurrentMenuLevel = (MenuStack.Num() > 0 && MenuStack.Last() == SubmenuEvidenceActionsID)
		? ECWDialogueMenuLevel::EvidenceAndActions
		: ECWDialogueMenuLevel::Root;
}

void UCWDialogueSession::PushMenuLevel(FName MenuID)
{
	if (MenuID.IsNone()) { return; }
	if (MenuStack.Num() == 0 || MenuStack.Last() != MenuID)
	{
		CWDialogueHelper::PushMenuPromptAndRefresh(
			MenuID, SubmenuEvidenceActionsID, CachedNPC.Get(),
			MenuPromptStack, ActiveTopicResponseText, ActiveTopicEmotion);
		MenuStack.Add(MenuID);
		ClearChoiceSnapshot();
	}
	SyncLegacyMenuLevelFromStack();
}

bool UCWDialogueSession::PopMenuLevel() { return PopMenuLevelInternal(true); }

bool UCWDialogueSession::PopMenuLevelInternal(bool bRestorePrompt)
{
	if (MenuStack.Num() == 0) { MenuPromptStack.Reset(); CurrentMenuLevel = ECWDialogueMenuLevel::Root; return false; }
	MenuStack.Pop();
	ClearChoiceSnapshot();
	CWDialogueHelper::PopMenuPrompt(MenuPromptStack, bRestorePrompt, ActiveTopicResponseText, ActiveTopicEmotion);
	SyncLegacyMenuLevelFromStack();
	return true;
}

void UCWDialogueSession::EnterSubmenu(ECWDialogueMenuLevel TargetLevel)
{
	if (TargetLevel == ECWDialogueMenuLevel::Root) { ReturnToRootMenu(); return; }
	PushMenuLevel(SubmenuEvidenceActionsID);
}

void UCWDialogueSession::ReturnToRootMenu()
{
	MenuStack.Reset();
	MenuPromptStack.Reset();
	ClearChoiceSnapshot();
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
	MenuStack.Reset();
	MenuPromptStack.Reset();
	ClearChoiceSnapshot();
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
	ActiveTopicEmotion = ECWEmotion::Calm;
	bOpeningFromColdFallback = false;
	ConversationHistory.Reset();
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();

	// 严格 0ms 读取：优先消费通道 1 纯 NPC 视角开场白或事件预烘焙缓存；纯感谢赠礼开场主动递交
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
	const FName StartFaction = StartSpec ? StartSpec->FactionTag : FName();

	// 若后台微树脏或尚未完成双通道预热，顺手按状态指纹防抖发起异步刷新（不阻塞当前 0ms 打开）
	if (Cog &&
		(Cog->IsDialogueDirty() || !Cog->GetCachedMicroTree().HasValidOpening() || !Cog->GetCachedMicroTree().HasNodes()) &&
		StartWorld)
	{
		if (UCWNPCStrategyService* StrategySvc = StartWorld->GetSubsystem<UCWNPCStrategyService>())
		{
			StrategySvc->RequestDualChannelMicroTreeForNPC(InNPC, TEXT("SessionOpenRefresh"), 20);
		}
	}

	const CWDialogueHelper::FCWItemHandoffInfo Handoff = (InNPC && StartGM && StartGM->WorldState && StartReg)
		? CWDialogueHelper::ResolveActiveItemHandoff(StartGM->WorldState, StartReg, InNPC->NPCID, StartFaction)
		: CWDialogueHelper::FCWItemHandoffInfo();
	const uint32 StartQuestSig = (InNPC && StartGM && StartGM->WorldState && StartReg)
		? CWDialogueHelper::BuildQuestStateSignature(StartGM->WorldState, StartReg, InNPC->NPCID, StartFaction) : 0;
	const bool bWantedAuthority = InNPC && StartGM && StartGM->WorldState
		&& CWDialogueHelper::IsPlayerWanted(StartGM->WorldState)
		&& CWDialogueHelper::IsNPCAuthorityRole(StartReg, InNPC->RoleTags);
	const bool bIsHighPriorityCached = Cog && Cog->IsHighPriorityEventGreeting();
	const bool bHasFreshCausalGreeting = Cog && !(bIsHighPriorityCached
		? Cog->GetValidGreetingBrief()
		: ((StartQuestSig != 0) ? Cog->GetValidGreetingBriefForState(StartQuestSig) : Cog->GetValidGreetingBrief())).IsEmpty();
	const bool bHighPriorityEvent = bIsHighPriorityCached && bHasFreshCausalGreeting;
	const bool bActionableHandoff = !bWantedAuthority && !bHighPriorityEvent && !Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff
		&& (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient
			|| Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient);

	const bool bHostileLocked = CWDialogueHelper::IsHostileLocked(StartGM ? StartGM->WorldState : nullptr, StartReg, InNPC);
	FString OpeningLine;
	if (bWantedAuthority)
	{
		OpeningLine = StartReg
			? StartReg->GetMetadataString(FName(TEXT("Dialogue.Wanted.AuthorityRefuse")), TEXT("你身上背着当众命案的通缉，官方关防绝不会为你开任何方便之门！"))
			: TEXT("你身上背着当众命案的通缉，官方关防绝不会为你开任何方便之门！");
		ActiveTopicEmotion = ECWEmotion::Hostile;
	}
	else if (bHostileLocked)
	{
		OpeningLine = ResolveDynamicOpeningText();
		ActiveTopicEmotion = ECWEmotion::Hostile;
	}
	else if (bHighPriorityEvent)
	{
		OpeningLine = Cog->GetValidGreetingBrief();
	}
	else if (Cog && Cog->GetCachedMicroTree().HasValidOpening())
	{
		OpeningLine = Cog->GetCachedMicroTree().OpeningLine;
		ActiveTopicEmotion = Cog->GetCachedMicroTree().OpeningMood;
	}
	else if (bActionableHandoff || (!Handoff.bConcealed && !Handoff.bSpeakerIsAdverseToHandoff && Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::QuestKeyItemNoHook && !bHasFreshCausalGreeting))
	{
		if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::SelfIsRecipient)
		{
			OpeningLine = FString::Printf(TEXT("咦，你把「%s」带来了？这正是我急着要的，快交给我吧。"), *Handoff.ItemDisplayName);
		}
		else if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient)
		{
			OpeningLine = FString::Printf(TEXT("咦，你带着「%s」？这正是%s急着要的，快拿去交给%s吧。"), *Handoff.ItemDisplayName, *Handoff.RecipientDisplayName, *Handoff.RecipientDisplayName);
		}
		else
		{
			OpeningLine = FString::Printf(TEXT("咦，你带着「%s」？这东西跟眼下的风波牵扯不小，你可得收好了。"), *Handoff.ItemDisplayName);
		}
	}
	else
	{
		OpeningLine = ResolveDynamicOpeningText();
		bOpeningFromColdFallback = !bHasFreshCausalGreeting;
	}

	TryDeliverProactiveGiftOnOpen(InNPC, StartWorld, StartGM, StartReg, OpeningLine);
	CWDialogueHelper::RecordMetNPCFact(InNPC, StartGM);
	ActiveTopicResponseText = OpeningLine;
	bHasActiveTopicResponse = !ActiveTopicResponseText.IsEmpty();
	AppendHistoryEntry(
		(InNPC && !InNPC->DisplayName.IsEmpty()) ? InNPC->DisplayName.ToString() : TEXT("对方"),
		ActiveTopicResponseText,
		ActiveTopicEmotion,
		false);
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

FString UCWDialogueSession::ResolveDynamicOpeningText() const
{
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC)
	{
		return TEXT("对方正打量着你，等待你开口。");
	}

	bool bMatchedConditionalGreeting = false;
	bool bHostileGreeting = false;
	FString RuleGreeting;
	UWorld* World = NPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (GM)
	{
		if (!GM->TextAssembler) { GM->TextAssembler = NewObject<UCWTextAssembler>(GM); }
		const int32 Rel = GM->WorldState ? GM->WorldState->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) : 0;
		bHostileGreeting = CWDialogueHelper::IsHostileLocked(GM->WorldState, UCWContentRegistrySubsystem::Get(NPC), NPC);
		const FString Tag = bHostileGreeting ? TEXT("Greeting_Hostile")
			: ((Rel <= -10) ? TEXT("Greeting_Suspicious") : TEXT("Greeting_Default"));
		RuleGreeting = CWDialogueHelper::QueryRuleLineSafe(
			GM, NPC->NPCID, Tag, Rel, NPC->DialogueState, FString(), true, &bMatchedConditionalGreeting, GM->WorldState);
	}
	if (bHostileGreeting)
	{
		return !RuleGreeting.IsEmpty() ? RuleGreeting : TEXT("我们已经撕破脸了，没什么好谈的！");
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
		if (Cog->GetCachedMicroTree().HasValidOpening())
		{
			CachedAIGreeting = Cog->GetCachedMicroTree().OpeningLine;
		}
		else
		{
			const uint32 QuestSig = (GM && GM->WorldState && Reg)
				? CWDialogueHelper::BuildQuestStateSignature(GM->WorldState, Reg, NPC->NPCID, NSpec ? NSpec->FactionTag : FName())
				: 0;
			CachedAIGreeting = (QuestSig != 0)
				? Cog->GetValidGreetingBriefForState(QuestSig)
				: Cog->GetValidGreetingBrief();
		}
	}

	// 优先级：可见交付物引导 -> 新鲜有效的 AI 涌现开场白 -> 策划条件兜底 -> 通用兜底 -> 基线开场白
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

	if (!Choice.ExplicitDisabledReason.IsEmpty())
	{
		OutDisabledReason = Choice.ExplicitDisabledReason;
		return false;
	}

	// [v2] 0ms 客户端本地重验：目标存活断言
	if (!Choice.RequiredAliveEntityID.IsNone() && WS && WS->IsEntityDead(Choice.RequiredAliveEntityID))
	{
		const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(CachedNPC.Get());
		const FString TargetName = Reg ? Reg->ResolveEntityDisplayName(Choice.RequiredAliveEntityID) : Choice.RequiredAliveEntityID.ToString();
		OutDisabledReason = FString::Printf(TEXT("「%s」已身亡，无法执行"), *TargetName);
		return false;
	}

	if (!Choice.RequiredItemID.IsNone())
	{
		const bool bHasItem = WS && (WS->GetItemCount(FName(TEXT("Player_Inventory")), Choice.RequiredItemID) > 0);
		if (!bHasItem)
		{
			const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(CachedNPC.Get());
			const FString FriendlyName = Reg ? Reg->ResolveEntityDisplayName(Choice.RequiredItemID) : Choice.RequiredItemID.ToString();
			OutDisabledReason = FString::Printf(TEXT("缺少必要物品: 【%s】"), *FriendlyName);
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
		const bool bIsPlayerKey = Choice.RequiredBeliefKey.ToString().StartsWith(TEXT("Belief.Player."));
		const bool bSatisfied = WS && (bIsPlayerKey
			? (WS->HasPlayerKnowledge(Choice.RequiredBeliefKey) || WS->IsNPCBeliefTrue(FName(TEXT("Player")), Choice.RequiredBeliefKey))
			: WS->IsNPCBeliefTrue(CachedNPC.IsValid() ? CachedNPC->NPCID : FName(TEXT("Player")), Choice.RequiredBeliefKey));
		if (!bSatisfied)
		{
			OutDisabledReason = TEXT("尚未印证对应认知");
			return false;
		}
	}

	if (!Choice.ForbiddenBeliefKey.IsNone())
	{
		const bool bIsPlayerKey = Choice.ForbiddenBeliefKey.ToString().StartsWith(TEXT("Belief.Player."));
		const bool bMatched = WS && (bIsPlayerKey
			? (WS->HasPlayerKnowledge(Choice.ForbiddenBeliefKey) || WS->IsNPCBeliefTrue(FName(TEXT("Player")), Choice.ForbiddenBeliefKey))
			: WS->IsNPCBeliefTrue(CachedNPC.IsValid() ? CachedNPC->NPCID : FName(TEXT("Player")), Choice.ForbiddenBeliefKey));
		if (bMatched)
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

	const TArray<FCWDialogueChoice> Choices =
		(bHasPresentedChoicesSnapshot && LastPresentedMenuID == GetCurrentMenuID() && LastPresentedChoices.Num() > 0)
			? LastPresentedChoices
			: GetAvailableChoices();
	ClearChoiceSnapshot();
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

	const FString ChoiceIDStr = Choice.ChoiceID.ToString();

	// 菜单路径栈导航：不追加伪对话历史、不重置 NPC 回复
	if (Choice.ChoiceID == SubmenuEvidenceActionsID || ChoiceIDStr.StartsWith(TEXT("Topic_")) && Choice.bIsSubmenuNavigation)
	{
		PushMenuLevel(Choice.ChoiceID);
		return true;
	}
	if (Choice.ChoiceID == SubmenuBackID)
	{
		PopMenuLevel();
		return true;
	}

	if (Choice.bIsExit)
	{
		EndSession();
		return true;
	}

	ACWNPCCharacter* NPC = CachedNPC.Get();
	UWorld* World = NPC ? NPC->GetWorld() : nullptr;
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	UCWSpecialStatsComponent* PlayerStats = CachedPlayer.IsValid() ? CachedPlayer->FindComponentByClass<UCWSpecialStatsComponent>() : nullptr;

	const FString NPCSpeakerName = (NPC && !NPC->DisplayName.IsEmpty()) ? NPC->DisplayName.ToString() : TEXT("对方");
	bOpeningFromColdFallback = false;
	AppendHistoryEntry(TEXT("你"), Choice.ChoiceText.ToString(), ECWEmotion::Calm, true);

	if (GM && !GM->TextAssembler)
	{
		GM->TextAssembler = NewObject<UCWTextAssembler>(GM);
	}
	const int32 RelScore = (GM && GM->WorldState && NPC) ? GM->WorldState->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) : 0;

	// 记录执行前的活跃任务集合，用于精准感知本次选项是否促成任务终局收敛
	TSet<FName> ActiveQuestsBefore;
	if (GM && GM->WorldState)
	{
		for (const TPair<FName, FCWQuestRuntimeState>& QPair : GM->WorldState->GetQuestWebLedger())
		{
			if (QPair.Value.Lifecycle == ECWQuestLifecycle::Active || QPair.Value.Lifecycle == ECWQuestLifecycle::Latent)
			{
				ActiveQuestsBefore.Add(QPair.Key);
			}
		}
	}

	FString ReactionLine;
	ECWEmotion ReactionMood = ECWEmotion::Calm;
	bool bActionSucceeded = true;
	bool bShouldEndAfterRecovery = false;
	bool bPushedRecoveryMenu = false;

	if (Choice.ChoiceID == FName(TEXT("Dyn_AskStatus")))
	{
		ExecuteAskStatus(NPC, GM, Reg, QuestWeb, RelScore, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("MicroAsk_")) || ChoiceIDStr.StartsWith(TEXT("MicroCommit_")))
	{
		if (ChoiceIDStr.StartsWith(TEXT("MicroCommit_")) && World && NPC)
		{
			if (UCWNPCStrategyService* StratSvc = World->GetSubsystem<UCWNPCStrategyService>())
			{
				StratSvc->SetLastMilestoneActorNPC(NPC->NPCID, Choice.ChoiceText.ToString());
			}
		}
		const int32 StackDepthBefore = MenuStack.Num();
		bActionSucceeded = ExecuteMicroTreeNodeChoice(Choice, ChoiceIDStr, NPC, World, GM, PlayerStats, ReactionLine, ReactionMood);
		bPushedRecoveryMenu = (MenuStack.Num() > StackDepthBefore);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("MicroRec_")))
	{
		bActionSucceeded = ExecuteMicroTreeRecoveryChoice(Choice, ChoiceIDStr, NPC, World, GM, ReactionLine, ReactionMood, bShouldEndAfterRecovery);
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
	else if (Choice.ChoiceID == FName(TEXT("Dyn_DealTerms_Accept")))
	{
		ExecuteDealTerms(Choice, NPC, World, GM, Reg, ReactionLine, ReactionMood);
	}
	else if (ChoiceIDStr.StartsWith(TEXT("Dyn_Action_")))
	{
		bActionSucceeded = ExecuteCapabilityAction(Choice, ChoiceIDStr, NPC, World, GM, Reg, RelScore, ReactionLine, ReactionMood);
	}

	if (QuestWeb)
	{
		QuestWeb->EvaluateAllActiveQuests();
	}

	// 检测本次动作是否促成任意任务收敛（Resolved / Failed）：展示明确达成提示、清理已过期的旧阶段微树节点，并在信念/区域态全部落盘后异步刷新新阶段对话
	bool bAnyQuestConvergedNow = false;
	if (QuestWeb && GM && GM->WorldState && ActiveQuestsBefore.Num() > 0)
	{
		for (const FName& QID : ActiveQuestsBefore)
		{
			const FCWQuestRuntimeState* QAfter = GM->WorldState->FindQuestState(QID);
			if (!QAfter) { continue; }
			if (QAfter->Lifecycle == ECWQuestLifecycle::Resolved || QAfter->Lifecycle == ECWQuestLifecycle::Failed)
			{
				bAnyQuestConvergedNow = true;
				const FString QTitle = QuestWeb->GetQuestTitle(QID);
				const bool bRes = (QAfter->Lifecycle == ECWQuestLifecycle::Resolved);
				const FString ConvergeTag = FString::Printf(
					TEXT("【%s：%s】"),
					bRes ? TEXT("任务达成") : TEXT("任务受挫"),
					*QTitle);
				if (!ReactionLine.Contains(ConvergeTag))
				{
					ReactionLine = ReactionLine.IsEmpty()
						? ConvergeTag
						: FString::Printf(TEXT("%s\n%s"), *ReactionLine, *ConvergeTag);
				}
				if (World)
				{
					if (APlayerController* PC = World->GetFirstPlayerController())
					{
						if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
						{
							HUD->ShowNotification(
								ConvergeTag,
								bRes ? FLinearColor(0.98f, 0.86f, 0.34f) : FLinearColor(0.96f, 0.38f, 0.32f),
								5.0f);
						}
					}
				}
			}
		}
	}
	if (bAnyQuestConvergedNow && NPC)
	{
		if (UCWNPCCognitiveComponent* ConvCog = NPC->GetCognitiveComponent())
		{
			ConvCog->GetMutableCachedMicroTree().Nodes.Reset();
			ConvCog->GetMutableCachedMicroTree().SourceStateHash = 0;
			ConvCog->GetMutableCachedMicroTree().OpeningBeliefHash = 0;
			ConvCog->MarkDialogueDirty();
			ConvCog->LastMicroTreeRequestWorldTime = -100.0;
		}
		if (World)
		{
			if (UCWNPCStrategyService* StratSvc = World->GetSubsystem<UCWNPCStrategyService>())
			{
				StratSvc->RequestDualChannelMicroTreeForNPC(NPC, TEXT("PostQuestConverged"), 20);
			}
		}
	}

	// 若动作执行期间已主动结束会话（例如打开商店切换模态），直接返回，避免改写已关闭会话的台词与历史记录
	if (bIsEnded)
	{
		return bActionSucceeded;
	}

	// 若刚进入预烘焙失败挽回分支，则留在当前栈层；
	// 1) 执行完二级物证/行动子菜单内的实质动作后自动弹出；
	// 2) 若当前所在话题目录（Topic_<QuestID>）对应的任务刚刚收敛（Resolved/Failed），自动退回上级菜单避免空壳滞留。
	if (!bPushedRecoveryMenu)
	{
		const FName CurMenu = GetCurrentMenuID();
		if (CurMenu == SubmenuEvidenceActionsID)
		{
			PopMenuLevelInternal(false);
		}
		else if (GM && GM->WorldState && CurMenu.ToString().StartsWith(TEXT("Topic_")))
		{
			const FName TopicQuestID(*CurMenu.ToString().RightChop(6));
			const FCWQuestRuntimeState* TopicQ = GM->WorldState->FindQuestState(TopicQuestID);
			if (!TopicQ || TopicQ->Lifecycle == ECWQuestLifecycle::Resolved || TopicQ->Lifecycle == ECWQuestLifecycle::Failed)
			{
				PopMenuLevel();
			}
		}
	}
	if (NPC && ChoiceIDStr.StartsWith(TEXT("Hook_")))
	{
		TryDeliverProactiveGiftOnOpen(NPC, World, GM, Reg, ReactionLine);
	}

	if (ReactionLine.IsEmpty())
	{
		ReactionLine = TEXT("我明白了，容我自行斟酌处理。");
	}
	ActiveTopicResponseText = ReactionLine;
	ActiveTopicEmotion = ReactionMood;
	bHasActiveTopicResponse = true;
	AppendHistoryEntry(NPCSpeakerName, ReactionLine, ReactionMood, false);

	if (ChoiceIDStr.StartsWith(TEXT("Dyn_Present_")) && NPC)
	{
		if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
		{
			Cog->MarkDialogueDirty();
		}
	}

	if (bShouldEndAfterRecovery)
	{
		EndSession();
	}
	return bActionSucceeded;
}

FString UCWDialogueSession::GetCurrentDialogueFullText() const
{
	return !ActiveTopicResponseText.IsEmpty()
		? ActiveTopicResponseText
		: ResolveDynamicOpeningText();
}

bool UCWDialogueSession::TryRefreshFromLiveMicroTree()
{
	if (bIsEnded || !bOpeningFromColdFallback || ConversationHistory.Num() > 1)
	{
		return false;
	}
	ACWNPCCharacter* NPC = CachedNPC.Get();
	UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!NPC || !Cog || !Cog->GetCachedMicroTree().HasValidOpening())
	{
		return false;
	}

	const FString LiveOpening = Cog->GetCachedMicroTree().OpeningLine.TrimStartAndEnd();
	if (LiveOpening.IsEmpty())
	{
		return false;
	}

	ActiveTopicResponseText = LiveOpening;
	ActiveTopicEmotion = Cog->GetCachedMicroTree().OpeningMood;
	bHasActiveTopicResponse = true;
	bOpeningFromColdFallback = false;

	if (ConversationHistory.Num() == 1 && !ConversationHistory[0].bIsPlayerLine)
	{
		ConversationHistory[0].LineText = LiveOpening;
		ConversationHistory[0].Emotion = ActiveTopicEmotion;
	}
	else if (ConversationHistory.Num() == 0)
	{
		AppendHistoryEntry(
			!NPC->DisplayName.IsEmpty() ? NPC->DisplayName.ToString() : TEXT("对方"),
			LiveOpening,
			ActiveTopicEmotion,
			false);
	}
	return true;
}

void UCWDialogueSession::EndSession()
{
	if (bIsEnded) { return; }
	bIsEnded = true;
	bOpeningFromColdFallback = false;
	SessionDealTerms.Empty();
	SessionDealProposal = FCWDealProposal();
	MenuStack.Reset();
	ClearChoiceSnapshot();
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
	UE_LOG(LogCW, Log, TEXT("[DialogueSession] 四抽屉对话会话结束。"));
	OnSessionEnded.Broadcast();
}
