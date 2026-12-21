// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

const FName UCWDialogueSession::SubmenuEvidenceActionsID(TEXT("Submenu_EvidenceAndActions"));
const FName UCWDialogueSession::SubmenuBackID(TEXT("Submenu_Back"));

UCWDialogueSession::UCWDialogueSession()
{
	bIsEnded = true;
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
}

void UCWDialogueSession::StartSession(ACWNPCCharacter* InNPC, APawn* InPlayer)
{
	if (CachedNPC.Get() != InNPC)
	{
		ChoicesTaken.Empty();
	}
	CachedNPC = InNPC;
	CachedPlayer = InPlayer;
	bIsEnded = false;
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
	ActiveTopicEmotion = ECWEmotion::Calm;
	ConversationHistory.Reset();

	ActiveTopicResponseText = ResolveDynamicOpeningText();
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

FString UCWDialogueSession::ResolveDynamicOpeningText() const
{
	ACWNPCCharacter* NPC = CachedNPC.Get();
	if (!NPC)
	{
		return TEXT("对方正打量着你，等待你开口。");
	}

	FString Opening;
	if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
	{
		const FString Brief = Cog->GetValidGreetingBrief();
		if (!Brief.IsEmpty())
		{
			Opening = Brief;
		}
	}

	if (Opening.IsEmpty())
	{
		if (UWorld* World = NPC->GetWorld())
		{
			if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
			{
				if (!GM->TextAssembler)
				{
					GM->TextAssembler = NewObject<UCWTextAssembler>(GM);
				}
				const int32 Rel = GM->WorldState ? GM->WorldState->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0) : 0;
				FString Tag = TEXT("Greeting_Default");
				if (Rel <= -50 || NPC->IsCombatActive())
				{
					Tag = TEXT("Greeting_Hostile");
				}
				else if (Rel <= -10)
				{
					Tag = TEXT("Greeting_Suspicious");
				}
				Opening = CWDialogueHelper::QueryRuleLineSafe(GM, NPC->NPCID, Tag, Rel, NPC->DialogueState, FString());
			}
		}
	}
	if (Opening.IsEmpty())
	{
		Opening = TEXT("有话请直说吧。");
	}

	if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
	{
		const FString DealTerms = Cog->ActiveDealTerms.TrimStartAndEnd();
		if (!DealTerms.IsEmpty())
		{
			const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(NPC);
			const FString Label = Reg
				? Reg->GetMetadataString(FName(TEXT("HUD.Dialogue.DealTerms.Label")), TEXT("【当前要价/条款】"))
				: TEXT("【当前要价/条款】");
			Opening += FString::Printf(TEXT("\n%s%s"), *Label, *DealTerms);
		}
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

	if (ReactionLine.IsEmpty())
	{
		ReactionLine = TEXT("我明白了，容我自行斟酌处理。");
	}
	ActiveTopicResponseText = ReactionLine;
	ActiveTopicEmotion = ReactionMood;
	bHasActiveTopicResponse = true;
	AppendHistoryEntry(NPCSpeakerName, ReactionLine, ReactionMood, false);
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
	CurrentMenuLevel = ECWDialogueMenuLevel::Root;
	UE_LOG(LogCW, Log, TEXT("[DialogueSession] 统一语境对话会话结束。"));
	OnSessionEnded.Broadcast();
}
