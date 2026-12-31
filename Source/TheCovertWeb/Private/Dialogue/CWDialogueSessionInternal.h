// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/CWTypes.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWDialogueTypes.h"

class FJsonObject;
class ACWCharacter;
class ACWGameModeBase;
class ACWNPCCharacter;
class UCWContentRegistrySubsystem;
class UCWDialogueSession;
class UCWQuestWebSubsystem;
class UCWSpecialStatsComponent;
class UCWWorldSimulation;
class UCWWorldState;
class UWorld;
struct FCWContentNPCHookSpec;
struct FCWContentNPCSpec;
struct FCWLocalBelief;
struct FCWPlayerKnowledgeEntry;
class UCWNPCCognitiveComponent;
struct FCWContentQuestFrameSpec;
struct FCWDynamicInteractionHook;
struct FCWNPCDialogueState;
struct FCWSceneNPCSpec;
struct FCWStructuredPredicate;

namespace CWDialogueHelper
{
	FName ResolveZoneIDForLocation(const FVector& Location, const UCWContentRegistrySubsystem* Reg);

	bool IsHostileLocked(const UCWWorldState* WS, const UCWContentRegistrySubsystem* Reg, const ACWNPCCharacter* NPC);

	bool IsBarterMerchantNPC(const UCWContentRegistrySubsystem* Reg, FName NPCID);

	/**
	 * 仅解析紧跟货币单位（银币/金币/铜币/钱/coin/coins/silver/gold）的整数金额，
	 * 允许数字与货币单位之间存在中文量词（如 "20 枚银币" / "40 两银子"），
	 * 防止将 "3天"/"2份货物" 等非价格数字误当成银币扣款。
	 */
	int32 ParseCurrencyAmount(const FString& Text);

	int32 ResolveHookBaseCoinCost(
		const UCWContentRegistrySubsystem* Reg,
		FName NPCID,
		FName HookID);

	int32 EvaluateSkillOrStatScore(const UCWSpecialStatsComponent* Stats, FName StatOrSkillName);

	void ApplyAnchorPredicateEffect(
		const FCWStructuredPredicate& Pred,
		FName DefaultTargetNPCID,
		UCWWorldSimulation* Sim);

	FString QueryRuleLineSafe(
		ACWGameModeBase* GM,
		FName NPCID,
		const FString& RuleTag,
		int32 RelScore,
		FCWNPCDialogueState& DialogueState,
		const FString& FallbackLine,
		bool bAllowGenericFallback = true,
		bool* bOutMatchedConditional = nullptr,
		const UCWWorldState* ExplicitWS = nullptr);

	void AppendPlayerAndShopContext(
		const TSharedRef<FJsonObject>& Ctx,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const FCWSceneNPCSpec* NSpec);

	FString FormatBountyStatusSuffix(
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const ACWNPCCharacter* NPC);

	bool TryExecutePayBountyAction(
		ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg,
		const ACWNPCCharacter* NPC,
		FString& OutLine,
		ECWEmotion& OutMood);

	bool TryExecuteSurrenderBountyAction(
		ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg,
		ACWNPCCharacter* NPC,
		FString& OutLine,
		ECWEmotion& OutMood);

	bool FilterLocalBeliefForLiveDialogue(
		const UCWContentRegistrySubsystem* Reg,
		FName BeliefKey,
		const FString& Value,
		FString& OutLine);

	bool ShouldSuppressDuplicateAIOption(
		const FString& AIOption,
		const UCWContentRegistrySubsystem* Reg,
		const TArray<FCWDynamicInteractionHook>& ActiveHooks);

	bool ShouldShowInPresentSubmenu(
		const UCWContentRegistrySubsystem* Reg,
		FName ItemID,
		const TArray<FCWItemHandoffInfo>& ActiveHandoffs);

	FString BuildSubmenuEntryLabel(const TArray<FCWDialogueChoice>& SecondaryActions);

	void AppendSurrenderBountyChoiceIfUnaffordable(
		const UCWWorldState* WS,
		int32 Bounty,
		TArray<FCWDialogueChoice>& OutChoices);

	void AppendOpenTradeChoiceIfEligible(
		const ACWGameModeBase* GM,
		FName NPCID,
		bool bHostileLocked,
		TArray<FCWDialogueChoice>& OutChoices);

	void ShowHookCheckToast(UWorld* World, const FString& Line, bool bSkillPassed);

	FString FormatSelfRecipientPresentLine(
		const UCWContentRegistrySubsystem* Reg,
		const FCWItemHandoffInfo& Handoff,
		FName CurrentMenuID,
		bool bFoldedIntoTopic);

	bool ShouldNotifyPresentEvidenceToStrategy(const UCWContentRegistrySubsystem* Reg, FName ItemID);

	FString BuildAskStatusMainAnswer(
		ACWNPCCharacter* NPC,
		const ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg,
		const UCWQuestWebSubsystem* QuestWeb,
		int32 RelScore,
		FName MyFaction,
		const FString& ActiveTopicResponseText,
		ECWEmotion& OutMood);

	bool ShouldShowInspectTargetChoice(
		const ACWNPCCharacter* SpeakerNPC,
		const FCWSceneNPCSpec& OtherSpec,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg);

	bool HasAnyVisibleTopicContent(
		const FCWContentQuestFrameSpec& QSpec,
		const FCWSceneNPCSpec* Spec,
		FName NPCID,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		const TArray<FCWDynamicInteractionHook>& ActiveHooks,
		const UCWNPCCognitiveComponent* Cog,
		const TSet<FName>& ChoicesTaken);

	void RecordMetNPCFact(const ACWNPCCharacter* NPC, ACWGameModeBase* GM);

	bool PushMenuPromptAndRefresh(
		FName MenuID,
		FName SubmenuEvidenceID,
		const ACWNPCCharacter* NPC,
		TArray<TPair<FString, ECWEmotion>>& InOutPromptStack,
		FString& InOutResponseText,
		ECWEmotion& InOutEmotion);

	bool PopMenuPrompt(
		TArray<TPair<FString, ECWEmotion>>& InOutPromptStack,
		bool bRestorePrompt,
		FString& InOutResponseText,
		ECWEmotion& InOutEmotion);
} // namespace CWDialogueHelper
