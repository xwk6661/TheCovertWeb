// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueSessionInternal.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"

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

	// 抽屉 3（Ask）：纯问询，不执行世界原语、不销毁微树，仅置 bVisited 并记录可选线索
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
		}
		Cog->MarkMicroTreeNodeVisited(NodeCopy.NodeID);
		return true;
	}

	// 抽屉 4（Commit）：前置技能检定 -> 成功落盘原语；失败播放 OnFailLine 并 0ms 推入预烘焙挽回子分支
	bool bPassed = true;
	if (!NodeCopy.SkillName.IsNone() && NodeCopy.SkillCheckDC > 0)
	{
		const int32 Score = CWDialogueHelper::EvaluateSkillOrStatScore(PlayerStats, NodeCopy.SkillName);
		bPassed = (Score >= NodeCopy.SkillCheckDC);
		if (GM && GM->WorldSimulation)
		{
			GM->WorldSimulation->RecordSkillCheckResult(NodeCopy.NodeID, FName(TEXT("Player")), bPassed);
		}
	}

	FString FailReason;
	if (bPassed)
	{
		if (!FCWMicroTreeEngine::ExecuteMicroTreeEffects(World, NPC, NodeCopy.OnSuccessEffects, NodeCopy.OnSuccessJournalLead, FailReason))
		{
			OutLine = FailReason.IsEmpty() ? TEXT("眼下条件不足，这事办不成。") : FailReason;
			OutMood = ECWEmotion::Defensive;
			return false;
		}
		OutLine = NodeCopy.OnSuccessLine;
		OutMood = NodeCopy.OnSuccessMood;
		Cog->MarkMicroTreeNodeConsumed(NodeCopy.NodeID);
		ChoicesTaken.Add(Choice.ChoiceID);
		return true;
	}

	// 检定失败分支：执行失败后果 + 0ms 压入预烘焙挽回子菜单（至多 2 条挽回选项）
	FCWMicroTreeEngine::ExecuteMicroTreeEffects(World, NPC, NodeCopy.OnFailEffects, FCWMicroTreeJournalLead(), FailReason);
	OutLine = !NodeCopy.OnFailLine.IsEmpty() ? NodeCopy.OnFailLine : TEXT("这套说辞糊弄不了我，你还有别的打算吗？");
	OutMood = NodeCopy.OnFailMood;
	if (NodeCopy.OnFailRecoveryOptions.Num() > 0)
	{
		PushMenuLevel(FName(*FString::Printf(TEXT("Recovery_%s"), *NodeCopy.NodeID.ToString())));
	}
	else
	{
		Cog->MarkMicroTreeNodeConsumed(NodeCopy.NodeID);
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
	if (RecCopy.Effects.Num() > 0 &&
		!FCWMicroTreeEngine::ExecuteMicroTreeEffects(World, NPC, RecCopy.Effects, FCWMicroTreeJournalLead(), FailReason))
	{
		OutLine = FailReason.IsEmpty() ? TEXT("眼下条件不够，这法子也行不通。") : FailReason;
		OutMood = ECWEmotion::Defensive;
		return false;
	}

	OutLine = !RecCopy.NPCResponse.IsEmpty() ? RecCopy.NPCResponse : TEXT("既如此，那就按你说的办吧。");
	OutMood = RecCopy.Mood;
	Cog->MarkMicroTreeNodeConsumed(ParentNodeID);
	PopMenuLevel();
	bOutShouldEndSession = RecCopy.bIsExit;
	(void)Choice;
	(void)GM;
	return true;
}
