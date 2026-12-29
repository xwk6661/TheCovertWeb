// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWQuestLogController.h"

#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UI/CWUIKitMap.h"
#include "UI/CWUITheme.h"
#include "UI/CWHUDRootWidget.h"

namespace
{
	constexpr int32 MaxQuestRows = 12;
	constexpr int32 MaxObjectiveRows = 4;

	const TCHAR* LifecycleLabel(ECWQuestLifecycle Lifecycle)
	{
		switch (Lifecycle)
		{
		case ECWQuestLifecycle::Active:   return TEXT("进行中");
		case ECWQuestLifecycle::Resolved: return TEXT("已完成");
		case ECWQuestLifecycle::Failed:   return TEXT("已失败");
		default:                          return TEXT("未开始");
		}
	}

	FLinearColor LifecycleColor(ECWQuestLifecycle Lifecycle)
	{
		switch (Lifecycle)
		{
		case ECWQuestLifecycle::Resolved: return CWUITheme::VitalAP;
		case ECWQuestLifecycle::Failed:   return CWUITheme::VitalDanger;
		default:                          return CWUITheme::CyanAccent;
		}
	}

	const TCHAR* ObjectiveBadge(ECWQuestObjectiveState State)
	{
		switch (State)
		{
		case ECWQuestObjectiveState::Active:                        return TEXT("•");
		case ECWQuestObjectiveState::Completed:                     return TEXT("✓");
		case ECWQuestObjectiveState::Invalidated:                   return TEXT("✕");
		case ECWQuestObjectiveState::SkippedResolved:               return TEXT("✓");
		case ECWQuestObjectiveState::ActivePendingNarrativeCatchup: return TEXT("•");
		default:                                                    return TEXT("○");
		}
	}

	FString FormatLeadSourceTag(const FCWPlayerKnowledgeEntry& Entry, const UCWContentRegistrySubsystem* Reg)
	{
		if (Entry.FactKey.ToString().StartsWith(TEXT("LeadCommit.")))
		{
			return TEXT("[交涉] ");
		}
		if (Entry.SourceType == ECWBeliefSource::HeardFromNPC && !Entry.SourceEntityID.IsNone())
		{
			const FString Speaker = Reg
				? Reg->ResolveEntityDisplayName(Entry.SourceEntityID)
				: Entry.SourceEntityID.ToString();
			return FString::Printf(TEXT("[听%s说] "), *Speaker);
		}
		if (Entry.SourceType == ECWBeliefSource::DirectWitness || Entry.SourceType == ECWBeliefSource::PhysicalInspection)
		{
			return TEXT("[亲见] ");
		}
		return TEXT("[线索] ");
	}

	FString SanitizeMetaPlayerWord(FString Text)
	{
		Text.ReplaceInline(TEXT("委托玩家"), TEXT("委托你"));
		Text.ReplaceInline(TEXT("向玩家"), TEXT("向你"));
		Text.ReplaceInline(TEXT("给玩家"), TEXT("给你"));
		Text.ReplaceInline(TEXT("玩家"), TEXT("你"));
		return Text;
	}

	int32 ScoreUnscopedKnowledgeForQuest(
		const FCWPlayerKnowledgeEntry& Entry,
		const FCWContentQuestFrameSpec* Frame,
		const UCWContentRegistrySubsystem* Reg)
	{
		if (!Frame)
		{
			return 0;
		}
		int32 Score = 0;
		for (const FName& AnchorID : Entry.AnchorEntityIDs)
		{
			if (Frame->KeyItemTags.Contains(AnchorID))
			{
				Score += 50;
			}
			else if (Reg && AnchorID.ToString().StartsWith(TEXT("Item_")))
			{
				for (const FName& KeyTag : Frame->KeyItemTags)
				{
					if (!KeyTag.ToString().StartsWith(TEXT("Item_")) &&
						Reg->ItemHasCausalTag(AnchorID, KeyTag.ToString()))
					{
						Score += 40;
						break;
					}
				}
			}
			if (Frame->RequiredBeneficiaryNPCs.Contains(AnchorID))
			{
				Score += 20;
			}
			if (Frame->KeyZones.Contains(AnchorID))
			{
				Score += 15;
			}
			if (Frame->InvolvedNPCs.Contains(AnchorID))
			{
				Score += 10;
			}
		}
		return Score;
	}

	bool IsKnowledgeRelevantToQuest(
		const FCWPlayerKnowledgeEntry& Entry,
		FName QuestID,
		const TArray<FCWQuestRuntimeState>& VisibleQuests,
		const UCWQuestWebSubsystem* QuestWeb,
		const UCWContentRegistrySubsystem* Reg)
	{
		// 1. Explicit quest ID anchor / FactKey prefix takes strict priority (zero cross-quest bleed).
		const FString FactKeyStr = Entry.FactKey.ToString();
		bool bHasAnyExplicitQuest = false;
		bool bMatchesThisQuest = false;
		for (const FCWQuestRuntimeState& Q : VisibleQuests)
		{
			const FString QStr = Q.QuestID.ToString();
			if (Entry.AnchorEntityIDs.Contains(Q.QuestID) || FactKeyStr.Contains(QStr))
			{
				bHasAnyExplicitQuest = true;
				if (Q.QuestID == QuestID)
				{
					bMatchesThisQuest = true;
				}
			}
		}
		if (bHasAnyExplicitQuest)
		{
			return bMatchesThisQuest;
		}

		// 2. Legacy unscoped leads: assign strictly to the single highest-scoring visible quest.
		FName BestQuestID = NAME_None;
		int32 BestScore = 0;
		for (const FCWQuestRuntimeState& Q : VisibleQuests)
		{
			const FCWContentQuestFrameSpec* QFrame = QuestWeb ? QuestWeb->FindQuestFrameSpec(Q.QuestID) : nullptr;
			const int32 Score = ScoreUnscopedKnowledgeForQuest(Entry, QFrame, Reg);
			if (Score > BestScore)
			{
				BestScore = Score;
				BestQuestID = Q.QuestID;
			}
		}
		return BestScore > 0 && BestQuestID == QuestID;
	}
}

void UCWQuestLogController::Initialize(UCWHUDRootWidget* InView)
{
	View = InView;
}

void UCWQuestLogController::Refresh(ACWHUD* InHUD, bool bOpen)
{
	BoundHUD = InHUD;
	BuildViewModel(BoundHUD, bOpen, ViewModel);
}

void UCWQuestLogController::RequestAction(ECWQuestLogAction Action)
{
	APlayerController* PC = View ? View->GetOwningPlayer() : nullptr;
	ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (!HUD)
	{
		return;
	}
	HUD->CloseQuestLog();
	switch (Action)
	{
	case ECWQuestLogAction::OpenInventory:
		HUD->OpenInventory();
		break;
	case ECWQuestLogAction::OpenCharacterSheet:
		HUD->OpenCharacterSheet();
		break;
	case ECWQuestLogAction::OpenMap:
		HUD->OpenMap();
		break;
	default:
		break;
	}
}

void UCWQuestLogController::BuildViewModel(
	ACWHUD* HUD,
	bool bOpen,
	FCWQuestLogViewModel& OutModel) const
{
	OutModel = FCWQuestLogViewModel();
	OutModel.bVisible = bOpen;
	OutModel.BrandText = FText::FromString(TEXT("THE COVERT WEB // 任务"));
	OutModel.TitleText = FText::FromString(TEXT("任务日志"));
	const FString QuestSubtitle = HUD
		? UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.QuestLog.Subtitle")), TEXT("当前委托与线索"))
		: TEXT("当前委托与线索");
	OutModel.SubtitleText = FText::FromString(QuestSubtitle);
	OutModel.EmptyText = FText::FromString(TEXT("当前没有进行中的任务。"));
	OutModel.FooterText = FText::FromString(TEXT("[J / Esc] 关闭任务日志"));
	OutModel.StatusText = FText::FromString(TEXT("共 0 项任务"));
	OutModel.StatusColor = CWUITheme::GoldTitle;
	if (!HUD || !bOpen)
	{
		return;
	}

	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GameMode = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
	if (!GameMode || !GameMode->WorldState || !QuestWeb)
	{
		OutModel.bShowEmpty = true;
		return;
	}

	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	const UCWWorldState* WS = GameMode->WorldState;

	const TArray<FCWQuestRuntimeState> Quests = QuestWeb->GetVisibleQuestsSnapshot(WS);
	OutModel.bShowEmpty = Quests.Num() == 0;
	OutModel.StatusText = FText::FromString(FString::Printf(TEXT("共 %d 项任务"), Quests.Num()));

	const int32 RowCount = FMath::Min(Quests.Num(), MaxQuestRows);
	OutModel.Rows.Reserve(RowCount);
	for (int32 QuestIndex = 0; QuestIndex < RowCount; ++QuestIndex)
	{
		const FCWQuestRuntimeState& Quest = Quests[QuestIndex];
		const FCWContentQuestFrameSpec* Frame = QuestWeb->FindQuestFrameSpec(Quest.QuestID);
		FCWQuestLogRowViewModel Row;
		Row.bVisible = true;
		Row.Title = FText::FromString(QuestWeb->GetQuestTitle(Quest.QuestID));
		Row.TitleColor = (Quest.Lifecycle == ECWQuestLifecycle::Resolved)
			? CWUITheme::VitalAP
			: ((Quest.Lifecycle == ECWQuestLifecycle::Failed)
				? CWUITheme::VitalDanger
				: CWUITheme::GoldTitle);
		Row.IconAssetId = CWUIKitMap::QuestIcon(Quest.QuestID);

		// [v2 锚点化任务栏投影] Epoch 槽位显示稳定一句主目标（已运行时开启自动换行）
		const FString MainObj = QuestWeb->GetQuestMainObjectiveText(Quest.QuestID);
		Row.EpochText = !MainObj.IsEmpty()
			? FText::FromString(FString::Printf(TEXT("主目标：%s"), *MainObj))
			: FText::FromString(FString::Printf(TEXT("阶段 %d"), Quest.QuestEpoch));
		Row.LifecycleText = FText::FromString(LifecycleLabel(Quest.Lifecycle));
		Row.LifecycleColor = LifecycleColor(Quest.Lifecycle);

		// 零改 .uasset 4 槽同色归并投影：
		// Slot 0 = 活线索/当前目标 (•) | Slot 1 = 已达成 (✓) | Slot 2 = 已失效 (✕) | Slot 3 = 已发生笔记（去重）
		TArray<FString> ActiveLines;
		TArray<FString> ResolvedLines;
		TArray<FString> InvalidatedLines;
		TArray<FString> HistoryNotes;
		TSet<FString> SeenLines;

		auto AddUniqueLine = [&SeenLines](TArray<FString>& Bucket, const FString& Line)
		{
			if (!Line.IsEmpty() && !SeenLines.Contains(Line))
			{
				SeenLines.Add(Line);
				Bucket.Add(Line);
			}
		};

		// 1. 投影锚点化 PlayerKnowledge 活线索（附来源标注 [亲见]/[听XX说]）
		TArray<const FCWPlayerKnowledgeEntry*> SortedLeads;
		for (const TPair<FName, FCWPlayerKnowledgeEntry>& KVP : WS->GetPlayerKnowledge().Entries)
		{
			if (IsKnowledgeRelevantToQuest(KVP.Value, Quest.QuestID, Quests, QuestWeb, Reg))
			{
				SortedLeads.Add(&KVP.Value);
			}
		}
		SortedLeads.Sort([](const FCWPlayerKnowledgeEntry& A, const FCWPlayerKnowledgeEntry& B)
		{
			return A.FirstAcquiredSeqID < B.FirstAcquiredSeqID;
		});

		for (const FCWPlayerKnowledgeEntry* Lead : SortedLeads)
		{
			if (!Lead || Lead->Summary.IsEmpty()) { continue; }
			const FString SrcTag = FormatLeadSourceTag(*Lead, Reg);
			const FString CleanSummary = SanitizeMetaPlayerWord(Lead->Summary);
			switch (Lead->State)
			{
			case ECWPlayerKnowledgeState::Active:
				AddUniqueLine(ActiveLines, FString::Printf(TEXT("• %s%s"), *SrcTag, *CleanSummary));
				break;
			case ECWPlayerKnowledgeState::Resolved:
				AddUniqueLine(ResolvedLines, FString::Printf(TEXT("✓ %s%s"), *SrcTag, *CleanSummary));
				break;
			case ECWPlayerKnowledgeState::Invalidated:
				AddUniqueLine(InvalidatedLines, FString::Printf(TEXT("✕ %s%s（已失效）"), *SrcTag, *CleanSummary));
				break;
			}
		}

		// 2. 投影确定性任务目标（兼顾仍在使用的精简目标骨架）
		for (const FCWQuestObjectiveRecord& Objective : Quest.Objectives)
		{
			const FString Summary = Objective.LogSummary.ToString();
			if (Summary.IsEmpty()) { continue; }
			const FString Line = FString::Printf(TEXT("%s %s"), ObjectiveBadge(Objective.State), *Summary);
			if (Objective.State == ECWQuestObjectiveState::Completed ||
				Objective.State == ECWQuestObjectiveState::SkippedResolved)
			{
				AddUniqueLine(ResolvedLines, Line);
			}
			else if (Objective.State == ECWQuestObjectiveState::Invalidated)
			{
				AddUniqueLine(InvalidatedLines, Line);
			}
			else if (Objective.State == ECWQuestObjectiveState::Active ||
				Objective.State == ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
			{
				AddUniqueLine(ActiveLines, Line);
			}
		}

		// 3. 投影去重历史笔记（仅记录首次取得的关键物品持握态及重要已发生事实，反复拿放不刷屏）
		if (Frame)
		{
			TSet<FName> RelevantItems;
			for (const FName& KeyTag : Frame->KeyItemTags)
			{
				if (KeyTag.ToString().StartsWith(TEXT("Item_")))
				{
					RelevantItems.Add(KeyTag);
				}
				else if (Reg)
				{
					for (const TPair<FName, FCWContentItemSpec>& IP : Reg->GetItemSpecMap())
					{
						if (Reg->ItemHasCausalTag(IP.Key, KeyTag.ToString()))
						{
							RelevantItems.Add(IP.Key);
						}
					}
				}
			}
			for (const FName& ItemID : RelevantItems)
			{
				const FString Disp = Reg ? Reg->ResolveEntityDisplayName(ItemID) : ItemID.ToString();
				const FCWContentItemSpec* ISpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr;
				if (ISpec && !ISpec->OnDestroyTruthKey.IsNone() && WS->IsWorldTruthTrue(ISpec->OnDestroyTruthKey))
				{
					AddUniqueLine(HistoryNotes, FString::Printf(TEXT("▪ 笔记：「%s」已被毁"), *Disp));
				}
				else if (WS->HasItem(FName(TEXT("Player_Inventory")), ItemID, 1))
				{
					AddUniqueLine(HistoryNotes, FString::Printf(TEXT("▪ 笔记：已取得「%s」（持有中）"), *Disp));
				}
			}
			for (const FName& WatchFact : Frame->WatchedFacts)
			{
				if (WatchFact.ToString().StartsWith(TEXT("Fact.")) && WS->HasGlobalFact(WatchFact))
				{
					const FCWSemanticEntry* FactPtr = WS->GetGlobalFacts().Find(WatchFact);
					const FString Desc = (FactPtr && !FactPtr->DisplayName.IsEmpty())
						? FactPtr->DisplayName.ToString()
						: WatchFact.ToString();
					if (!Desc.StartsWith(TEXT("Fact.")))
					{
						AddUniqueLine(HistoryNotes, FString::Printf(TEXT("▪ 笔记：%s"), *Desc));
					}
				}
			}
		}

		auto PushGroupSlot = [&Row](const TArray<FString>& Lines, const FLinearColor& Color, FName IconId)
		{
			if (Lines.Num() == 0 || Row.Objectives.Num() >= MaxObjectiveRows) { return; }
			FCWQuestLogObjectiveViewModel Slot;
			Slot.bVisible = true;
			Slot.Text = FText::FromString(FString::Join(Lines, TEXT("\n")));
			Slot.TextColor = Color;
			Slot.IconAssetId = IconId;
			Row.Objectives.Add(MoveTemp(Slot));
		};

		PushGroupSlot(ActiveLines, CWUITheme::TextPrimary, FName(TEXT("UI_QuestObj_Active")));
		PushGroupSlot(ResolvedLines, CWUITheme::VitalAP, FName(TEXT("UI_QuestObj_Completed")));
		PushGroupSlot(InvalidatedLines, CWUITheme::VitalDanger, FName(TEXT("UI_QuestObj_Invalidated")));
		PushGroupSlot(HistoryNotes, CWUITheme::TextSecondary, FName(TEXT("UI_QuestObj_Completed")));

		OutModel.Rows.Add(MoveTemp(Row));
	}
}
