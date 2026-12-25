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

	FLinearColor ObjectiveColor(ECWQuestObjectiveState State)
	{
		switch (State)
		{
		case ECWQuestObjectiveState::Completed:   return CWUITheme::VitalAP;
		case ECWQuestObjectiveState::Invalidated: return CWUITheme::VitalDanger;
		default:                                  return CWUITheme::TextPrimary;
		}
	}

	FName ObjectiveIcon(ECWQuestObjectiveState State)
	{
		switch (State)
		{
		case ECWQuestObjectiveState::Completed:   return FName(TEXT("UI_QuestObj_Completed"));
		case ECWQuestObjectiveState::Invalidated: return FName(TEXT("UI_QuestObj_Invalidated"));
		default:                                  return FName(TEXT("UI_QuestObj_Active"));
		}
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

	const TArray<FCWQuestRuntimeState> Quests = QuestWeb->GetAllQuestsSnapshot(GameMode->WorldState);
	OutModel.bShowEmpty = Quests.Num() == 0;
	OutModel.StatusText = FText::FromString(FString::Printf(TEXT("共 %d 项任务"), Quests.Num()));

	const int32 RowCount = FMath::Min(Quests.Num(), MaxQuestRows);
	OutModel.Rows.Reserve(RowCount);
	for (int32 QuestIndex = 0; QuestIndex < RowCount; ++QuestIndex)
	{
		const FCWQuestRuntimeState& Quest = Quests[QuestIndex];
		FCWQuestLogRowViewModel Row;
		Row.bVisible = true;
		Row.Title = FText::FromString(QuestWeb->GetQuestTitle(Quest.QuestID));
		Row.TitleColor = (Quest.Lifecycle == ECWQuestLifecycle::Resolved)
			? CWUITheme::VitalAP
			: ((Quest.Lifecycle == ECWQuestLifecycle::Failed)
				? CWUITheme::VitalDanger
				: CWUITheme::GoldTitle);
		Row.IconAssetId = CWUIKitMap::QuestIcon(Quest.QuestID);
		Row.EpochText = FText::FromString(FString::Printf(TEXT("阶段 %d"), Quest.QuestEpoch));
		Row.LifecycleText = FText::FromString(LifecycleLabel(Quest.Lifecycle));
		Row.LifecycleColor = LifecycleColor(Quest.Lifecycle);

		const int32 ObjectiveCount = FMath::Min(Quest.Objectives.Num(), MaxObjectiveRows);
		Row.Objectives.Reserve(ObjectiveCount);
		for (int32 ObjectiveIndex = 0; ObjectiveIndex < ObjectiveCount; ++ObjectiveIndex)
		{
			const FCWQuestObjectiveRecord& Objective = Quest.Objectives[ObjectiveIndex];
			FCWQuestLogObjectiveViewModel ObjectiveModel;
			ObjectiveModel.bVisible = true;
			ObjectiveModel.Text = FText::FromString(FString::Printf(TEXT("%s %s%s"),
				ObjectiveBadge(Objective.State),
				Objective.bIsDynamic ? TEXT("[★动态] ") : TEXT(""),
				*Objective.LogSummary.ToString()));
			ObjectiveModel.TextColor = ObjectiveColor(Objective.State);
			ObjectiveModel.IconAssetId = ObjectiveIcon(Objective.State);
			Row.Objectives.Add(ObjectiveModel);
		}
		OutModel.Rows.Add(Row);
	}
}
