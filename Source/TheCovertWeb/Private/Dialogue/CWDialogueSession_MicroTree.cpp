// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"

namespace CWMicroTreeSessionDetail
{
	static void ShowSettlementToast(UWorld* World, const FString& Message, const FLinearColor& Color)
	{
		if (!World || Message.IsEmpty())
		{
			return;
		}
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				HUD->ShowNotification(Message, Color, 4.0f);
			}
		}
	}
}

void UCWDialogueSession::AppendMicroTreeChoices(TArray<FCWDialogueChoice>& OutChoices, FName FilterTopicID, bool bUnassignedOnly) const
{
	ACWNPCCharacter* NPC = CachedNPC.Get();
	const UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!Cog || !Cog->GetCachedMicroTree().HasNodes())
	{
		return;
	}

	// 抽屉 3（ask）与抽屉 4（commit）：ask 点击后置灰保留不销毁微树；commit 消耗后隐藏
	for (const FCWMicroTreeNode& Node : Cog->GetCachedMicroTree().Nodes)
	{
		if (Node.bConsumed)
		{
			continue;
		}
		if (!FilterTopicID.IsNone())
		{
			if (Node.TopicQuestID != FilterTopicID) { continue; }
		}
		else if (bUnassignedOnly && !Node.TopicQuestID.IsNone())
		{
			continue;
		}
		FCWDialogueChoice Opt;
		const bool bIsCommit = (Node.Kind == ECWMicroTreeNodeKind::Commit);
		Opt.ChoiceID = FName(*FString::Printf(
			TEXT("%s%s"),
			bIsCommit ? TEXT("MicroCommit_") : TEXT("MicroAsk_"),
			*Node.NodeID.ToString()));
		Opt.ChoiceText = FText::FromString(Node.PlayerText);
		Opt.RequiredItemID = Node.RequiredItemID;
		Opt.RequiredMinCoins = Node.RequiredMinCoins;
		Opt.EffectiveCoinCost = Node.RequiredMinCoins;
		Opt.RequiredAliveEntityID = Node.RequiredAliveEntityID;
		Opt.RequiredStatName = Node.SkillName;
		Opt.RequiredMinStatValue = 0; // 检定允许点击并触发成功或 0ms 预烘焙失败挽回分支
		Opt.SkillCheckDC = Node.SkillCheckDC;
		Opt.bIsVisited = (!bIsCommit && Node.bVisited);
		if (bIsCommit)
		{
			for (const FCWMicroTreeEffect& Eff : Node.OnSuccessEffects)
			{
				if (Eff.Op == ECWMicroTreePrimitiveOp::TransferItem &&
					Eff.SourceID == FName(TEXT("Player")) &&
					!Eff.ItemOrKeyID.IsNone() &&
					Eff.ItemOrKeyID != FName(TEXT("Item_PlayerCoins")))
				{
					Opt.bConsumesPlayerItem = true;
					break;
				}
			}
		}
		Opt.Channel = (Node.SkillCheckDC > 0)
			? ECWInteractionChannel::Channel2_AttributeCheck
			: (bIsCommit ? ECWInteractionChannel::Channel3_EvidenceLeverage : ECWInteractionChannel::Channel1_NativeDirect);
		OutChoices.Add(MoveTemp(Opt));
	}
}

bool UCWDialogueSession::ExecuteMicroTreeNodeChoice(
	const FCWDialogueChoice& Choice,
	const FString& ChoiceIDStr,
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	UCWSpecialStatsComponent* PlayerStats,
	FString& OutLine,
	ECWEmotion& OutMood)
{
	UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!NPC || !Cog)
	{
		return false;
	}

	const bool bIsCommit = ChoiceIDStr.StartsWith(TEXT("MicroCommit_"));
	const FName TargetNodeID(*ChoiceIDStr.RightChop(bIsCommit ? 12 : 9));
	const FCWMicroTreeNode* FoundNode = nullptr;
	for (const FCWMicroTreeNode& N : Cog->GetCachedMicroTree().Nodes)
	{
		if (N.NodeID == TargetNodeID)
		{
			FoundNode = &N;
			break;
		}
	}
	if (!FoundNode)
	{
		OutLine = TEXT("这事眼下暂且按下不表。");
		OutMood = ECWEmotion::Calm;
		return false;
	}

	const FCWMicroTreeNode NodeCopy = *FoundNode;

	// 抽屉 3（Ask）：纯问询，不执行世界原语、不销毁微树，仅置 bVisited 并按需记录高价值活线索
	if (!bIsCommit)
	{
		OutLine = NodeCopy.OnSuccessLine;
		OutMood = NodeCopy.OnSuccessMood;
		if (NodeCopy.OnSuccessJournalLead.IsValid() && GM && GM->WorldSimulation)
		{
			GM->WorldSimulation->UpsertPlayerKnowledge(
				NodeCopy.OnSuccessJournalLead.FactKey,
				NodeCopy.OnSuccessJournalLead.Summary,
				NodeCopy.OnSuccessJournalLead.SourceType,
				NodeCopy.OnSuccessJournalLead.SourceEntityID.IsNone() ? NPC->NPCID : NodeCopy.OnSuccessJournalLead.SourceEntityID,
				NodeCopy.OnSuccessJournalLead.AnchorEntityIDs,
				ECWPlayerKnowledgeState::Active);
			const bool bIsRumor = (NodeCopy.OnSuccessJournalLead.SourceType == ECWBeliefSource::HeardFromNPC);
			const FString LeadToast = bIsRumor
				? FString::Printf(TEXT("【记下传闻】%s"), *NodeCopy.OnSuccessJournalLead.Summary)
				: FString::Printf(TEXT("【记下新线索】%s"), *NodeCopy.OnSuccessJournalLead.Summary);
			CWMicroTreeSessionDetail::ShowSettlementToast(
				World,
				LeadToast,
				FLinearColor(0.42f, 0.80f, 1.0f));
		}
		Cog->MarkMicroTreeNodeVisited(NodeCopy.NodeID);
		UE_LOG(LogCW, Display, TEXT("[MicroTree] 执行抽屉 3 问询 NPC=%s Node=%s"), *NPC->NPCID.ToString(), *NodeCopy.NodeID.ToString());
		return true;
	}

	// 抽屉 4（Commit）：前置技能检定 -> 显式检定横幅 + 原子原语结算回执；失败播放 OnFailLine 并 0ms 推入预烘焙挽回子分支
	const bool bHasSkillCheck = !NodeCopy.SkillName.IsNone() && NodeCopy.SkillCheckDC > 0;
	bool bPassed = true;
	int32 EvaluatedScore = 0;
	FString CheckBanner;
	if (bHasSkillCheck)
	{
		EvaluatedScore = CWDialogueHelper::EvaluateSkillOrStatScore(PlayerStats, NodeCopy.SkillName);
		bPassed = (EvaluatedScore >= NodeCopy.SkillCheckDC);
		const FString SkillCN = CWDialogueLocalization::ResolveSkillDisplayName(NodeCopy.SkillName);
		CheckBanner = FString::Printf(
			TEXT("【%s检定%s %d/%d】"),
			*SkillCN,
			bPassed ? TEXT("成功") : TEXT("失败"),
			EvaluatedScore,
			NodeCopy.SkillCheckDC);
		if (GM && GM->WorldSimulation)
		{
			GM->WorldSimulation->RecordSkillCheckResult(NodeCopy.NodeID, FName(TEXT("Player")), bPassed);
		}
	}

	FString FailReason;
	FString SettlementSummary;
	if (bPassed)
	{
		if (!FCWMicroTreeEngine::ExecuteMicroTreeEffects(
			World, NPC, NodeCopy.OnSuccessEffects, NodeCopy.OnSuccessJournalLead, FailReason, &SettlementSummary))
		{
			OutLine = FailReason.IsEmpty() ? TEXT("眼下条件不足，这事办不成。") : FailReason;
			OutMood = ECWEmotion::Defensive;
			return false;
		}
		OutLine = CheckBanner.IsEmpty()
			? NodeCopy.OnSuccessLine
			: FString::Printf(TEXT("%s\n%s"), *CheckBanner, *NodeCopy.OnSuccessLine);
		if (!SettlementSummary.IsEmpty())
		{
			OutLine += FString::Printf(TEXT("\n（账本结算：%s）"), *SettlementSummary);
		}
		OutMood = NodeCopy.OnSuccessMood;
		Cog->MarkMicroTreeNodeConsumed(NodeCopy.NodeID);
		ChoicesTaken.Add(Choice.ChoiceID);

		if (!CheckBanner.IsEmpty() || !SettlementSummary.IsEmpty())
		{
			const FString ToastText = (!CheckBanner.IsEmpty() && !SettlementSummary.IsEmpty())
				? FString::Printf(TEXT("%s %s"), *CheckBanner, *SettlementSummary)
				: (!SettlementSummary.IsEmpty() ? FString::Printf(TEXT("【账本结算】%s"), *SettlementSummary) : CheckBanner);
			CWMicroTreeSessionDetail::ShowSettlementToast(World, ToastText, FLinearColor(0.38f, 0.92f, 0.56f));
		}
		UE_LOG(LogCW, Display, TEXT("[MicroTree] 执行抽屉 4 拍板成功 NPC=%s Node=%s Check=%s Settlement=%s"),
			*NPC->NPCID.ToString(), *NodeCopy.NodeID.ToString(), *CheckBanner, *SettlementSummary);
		return true;
	}

	// 检定失败分支：执行失败后果 + 0ms 压入预烘焙挽回子菜单（至多 2 条挽回选项）
	FCWMicroTreeEngine::ExecuteMicroTreeEffects(
		World, NPC, NodeCopy.OnFailEffects, FCWMicroTreeJournalLead(), FailReason, &SettlementSummary);
	const FString FailBody = !NodeCopy.OnFailLine.IsEmpty() ? NodeCopy.OnFailLine : TEXT("这套说辞糊弄不了我，你还有别的打算吗？");
	OutLine = CheckBanner.IsEmpty()
		? FailBody
		: FString::Printf(TEXT("%s\n%s"), *CheckBanner, *FailBody);
	if (!SettlementSummary.IsEmpty())
	{
		OutLine += FString::Printf(TEXT("\n（账本结算：%s）"), *SettlementSummary);
	}
	OutMood = NodeCopy.OnFailMood;
	CWMicroTreeSessionDetail::ShowSettlementToast(
		World,
		CheckBanner.IsEmpty() ? TEXT("【交涉受挫】对方拒绝了你的提议") : CheckBanner,
		FLinearColor(0.96f, 0.48f, 0.32f));
	UE_LOG(LogCW, Display, TEXT("[MicroTree] 执行抽屉 4 拍板失败 NPC=%s Node=%s Check=%s RecoveryCount=%d"),
		*NPC->NPCID.ToString(), *NodeCopy.NodeID.ToString(), *CheckBanner, NodeCopy.OnFailRecoveryOptions.Num());

	// 检定失败即刻消耗父节点，彻底杜绝退出重开无限重掷；挽回子菜单按 ParentNodeID 仍可在当前会话 0ms 执行
	Cog->MarkMicroTreeNodeConsumed(NodeCopy.NodeID);
	ChoicesTaken.Add(Choice.ChoiceID);
	if (NodeCopy.OnFailRecoveryOptions.Num() > 0)
	{
		PushMenuLevel(FName(*FString::Printf(TEXT("Recovery_%s"), *NodeCopy.NodeID.ToString())));
	}
	return true;
}

bool UCWDialogueSession::ExecuteMicroTreeRecoveryChoice(
	const FCWDialogueChoice& Choice,
	const FString& ChoiceIDStr,
	ACWNPCCharacter* NPC,
	UWorld* World,
	ACWGameModeBase* GM,
	FString& OutLine,
	ECWEmotion& OutMood,
	bool& bOutShouldEndSession)
{
	bOutShouldEndSession = false;
	UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
	if (!NPC || !Cog)
	{
		return false;
	}

	const FString Tail = ChoiceIDStr.RightChop(9);
	int32 LastUnderscore = INDEX_NONE;
	if (!Tail.FindLastChar(TEXT('_'), LastUnderscore) || LastUnderscore <= 0)
	{
		return false;
	}
	const FName ParentNodeID(*Tail.Left(LastUnderscore));
	const int32 RecIndex = FCString::Atoi(*Tail.Mid(LastUnderscore + 1));

	FCWMicroTreeRecoveryOption RecCopy;
	bool bFound = false;
	for (const FCWMicroTreeNode& N : Cog->GetCachedMicroTree().Nodes)
	{
		if (N.NodeID == ParentNodeID && N.OnFailRecoveryOptions.IsValidIndex(RecIndex))
		{
			RecCopy = N.OnFailRecoveryOptions[RecIndex];
			bFound = true;
			break;
		}
	}
	if (!bFound)
	{
		PopMenuLevel();
		return false;
	}

	FString FailReason;
	FString SettlementSummary;
	if (RecCopy.Effects.Num() > 0 &&
		!FCWMicroTreeEngine::ExecuteMicroTreeEffects(
			World, NPC, RecCopy.Effects, FCWMicroTreeJournalLead(), FailReason, &SettlementSummary))
	{
		OutLine = FailReason.IsEmpty() ? TEXT("眼下条件不够，这法子也行不通。") : FailReason;
		OutMood = ECWEmotion::Defensive;
		return false;
	}

	OutLine = !RecCopy.NPCResponse.IsEmpty() ? RecCopy.NPCResponse : TEXT("既如此，那就按你说的办吧。");
	if (!SettlementSummary.IsEmpty())
	{
		OutLine += FString::Printf(TEXT("\n（账本结算：%s）"), *SettlementSummary);
		CWMicroTreeSessionDetail::ShowSettlementToast(
			World,
			FString::Printf(TEXT("【挽回落账】%s"), *SettlementSummary),
			FLinearColor(0.96f, 0.80f, 0.34f));
	}
	OutMood = RecCopy.Mood;
	Cog->MarkMicroTreeNodeConsumed(ParentNodeID);
	PopMenuLevel();
	bOutShouldEndSession = RecCopy.bIsExit;
	UE_LOG(LogCW, Display, TEXT("[MicroTree] 执行预烘焙挽回 NPC=%s Parent=%s Rec=%d Settlement=%s"),
		*NPC->NPCID.ToString(), *ParentNodeID.ToString(), RecIndex, *SettlementSummary);
	(void)Choice;
	(void)GM;
	return true;
}
