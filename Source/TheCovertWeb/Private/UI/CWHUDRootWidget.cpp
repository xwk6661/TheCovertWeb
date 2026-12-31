// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/PanelWidget.h"
#include "Core/CWLog.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UI/CWCharacterSheetPanelWidget.h"
#include "UI/CWDialogueController.h"
#include "UI/CWDialogueWidget.h"
#include "UI/CWDocumentController.h"
#include "UI/CWDocumentReaderWidget.h"
#include "UI/CWHUDCharacterSheetController.h"
#include "UI/CWHUDStatusController.h"
#include "UI/CWHUDSubWidgets.h"
#include "UI/CWInventoryController.h"
#include "UI/CWInventoryScreenWidget.h"
#include "UI/CWLootingController.h"
#include "UI/CWLootingWidget.h"
#include "UI/CWMapController.h"
#include "UI/CWMapWidget.h"
#include "UI/CWOverheadBarkWidget.h"
#include "UI/CWPauseMenuController.h"
#include "UI/CWPauseMenuWidget.h"
#include "UI/CWQuestLogController.h"
#include "UI/CWQuestLogWidget.h"
#include "UI/CWTradeController.h"
#include "UI/CWTradeWidget.h"

UCWHUDRootWidget::UCWHUDRootWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TSharedRef<SWidget> UCWHUDRootWidget::RebuildWidget()
{
	EnsureDesignerWidgetTree();
	return Super::RebuildWidget();
}

void UCWHUDRootWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureDesignerWidgetTree();
}

void UCWHUDRootWidget::NativeDestruct()
{
	Super::NativeDestruct();
}

void UCWHUDRootWidget::EnsureControllersInitialized()
{
	if (!QuestLogController)
	{
		QuestLogController = NewObject<UCWQuestLogController>(this);
		QuestLogController->Initialize(this);
	}
	if (!LootingController)
	{
		LootingController = NewObject<UCWLootingController>(this);
		LootingController->Initialize(this);
	}
	if (!TradeController)
	{
		TradeController = NewObject<UCWTradeController>(this);
		TradeController->Initialize(this);
	}
	if (TradeController && CustomTradeWidget)
	{
		TradeController->BindTradeWidget(CustomTradeWidget);
	}
	if (!MapController)
	{
		MapController = NewObject<UCWMapController>(this);
		MapController->Initialize(this);
	}
	if (!PauseMenuController)
	{
		PauseMenuController = NewObject<UCWPauseMenuController>(this);
		PauseMenuController->Initialize(this);
	}
	if (!DocumentController)
	{
		DocumentController = NewObject<UCWDocumentController>(this);
		DocumentController->Initialize(this);
	}
	if (!CharacterSheetController)
	{
		CharacterSheetController = NewObject<UCWHUDCharacterSheetController>(this);
	}
	if (!StatusController)
	{
		StatusController = NewObject<UCWHUDStatusController>(this);
	}
}

void UCWHUDRootWidget::EnsureModalSubWidgetsMounted()
{
	if (!CustomQuestLogWidget) { BuildQuestLog(); }
	if (!CustomMapWidget) { BuildMap(); }
	if (!CustomDialogueWidget) { BuildDialogue(); }
	if (!CustomLootingWidget) { BuildLooting(); }
	if (!CustomTradeWidget) { BuildTrade(); }
	if (!CustomPauseMenuWidget) { BuildPauseMenu(); }
	if (!CustomInventoryScreenWidget) { BuildInventory(); }
	if (!CustomDocumentReaderWidget) { BuildDocument(); }
	if (!CustomCharacterSheetWidget) { BuildCharacterSheet(); }
}

bool UCWHUDRootWidget::BindDesignerWidgetTree()
{
	if (bDesignerTreeBound)
	{
		return true;
	}
	if (!WidgetTree || !WidgetTree->RootWidget)
	{
		return false;
	}

	auto FindTyped = [this]<typename T>(const TCHAR* Name) -> T*
	{
		return WidgetTree ? Cast<T>(WidgetTree->FindWidget(FName(Name))) : nullptr;
	};

	if (!HUDRootCanvas) { HUDRootCanvas = FindTyped.template operator()<UCanvasPanel>(TEXT("HUDRootCanvas")); }
	if (!HUDRootCanvas) { HUDRootCanvas = Cast<UCanvasPanel>(WidgetTree->RootWidget); }
	if (!HUDLayer) { HUDLayer = FindTyped.template operator()<UCanvasPanel>(TEXT("HUDLayer")); }
	if (!ModalLayer) { ModalLayer = FindTyped.template operator()<UCanvasPanel>(TEXT("ModalLayer")); }
	if (!NotificationLayer) { NotificationLayer = FindTyped.template operator()<UCanvasPanel>(TEXT("NotificationLayer")); }

	if (!HUDRootCanvas || !HUDLayer || !ModalLayer || !NotificationLayer)
	{
		return false;
	}

	RootCanvas = HUDRootCanvas;

	if (!CompassWidget) { CompassWidget = FindTyped.template operator()<UCWHUDCompassWidget>(TEXT("CompassWidget")); }
	if (!CenterReticleWidget) { CenterReticleWidget = FindTyped.template operator()<UCWHUDCenterReticleWidget>(TEXT("CenterReticleWidget")); }
	if (!InteractionPromptWidget) { InteractionPromptWidget = FindTyped.template operator()<UCWHUDInteractionPromptWidget>(TEXT("InteractionPromptWidget")); }
	if (!SituationWidget) { SituationWidget = FindTyped.template operator()<UCWHUDSituationWidget>(TEXT("SituationWidget")); }
	if (!VitalsWidget) { VitalsWidget = FindTyped.template operator()<UCWHUDVitalsWidget>(TEXT("VitalsWidget")); }
	if (!CombatOverlayWidget) { CombatOverlayWidget = FindTyped.template operator()<UCWHUDCombatOverlayWidget>(TEXT("CombatOverlayWidget")); }
	if (!NotificationStackWidget) { NotificationStackWidget = FindTyped.template operator()<UCWHUDNotificationStackWidget>(TEXT("NotificationStackWidget")); }

	EnsureControllersInitialized();
	EnsureModalSubWidgetsMounted();

	bDesignerTreeBound = true;
	return true;
}

void UCWHUDRootWidget::EnsureDesignerWidgetTree()
{
	if (bDesignerTreeBound)
	{
		return;
	}
	if (!BindDesignerWidgetTree())
	{
		UE_LOG(LogCW, Error,
			TEXT("[CWUMG] WBP_CWHUDRoot 设计器树绑定失败：请确认 DefaultGame.ini 中 HUDRootWidgetClass 已指向有效的 WBP_CWHUDRoot_C。"));
	}
}

void UCWHUDRootWidget::RefreshThemeBrushes()
{
	bThemeAppliedOnce = false;
	OnHUDThemeApplied();
	bThemeAppliedOnce = true;
}

namespace
{
	int32 CountWidgetsRecursive(UWidget* Node)
	{
		if (!Node)
		{
			return 0;
		}
		int32 Count = 1;
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Node))
		{
			const int32 NumChildren = Panel->GetChildrenCount();
			for (int32 i = 0; i < NumChildren; ++i)
			{
				Count += CountWidgetsRecursive(Panel->GetChildAt(i));
			}
		}
		return Count;
	}
}

int32 UCWHUDRootWidget::CountWidgets() const
{
	return WidgetTree ? CountWidgetsRecursive(WidgetTree->RootWidget) : 0;
}

void UCWHUDRootWidget::DumpProbeJson(const TSharedRef<FJsonObject>& Out) const
{
	Out->SetBoolField(TEXT("tree_built"), bDesignerTreeBound);
	Out->SetBoolField(TEXT("hud_root_wbp_active"), bDesignerTreeBound);
	Out->SetNumberField(TEXT("widget_count"), CountWidgets());
	Out->SetNumberField(TEXT("viewport_w"), LastViewSize.X);
	Out->SetNumberField(TEXT("viewport_h"), LastViewSize.Y);
	Out->SetNumberField(TEXT("ui_scale"), LastUIScale);
	Out->SetNumberField(TEXT("visible_compass_ticks"), LastVisibleTickCount);
	Out->SetNumberField(TEXT("notification_count"), LastNotificationCount);
	Out->SetBoolField(TEXT("enemy_bar_visible"), bLastEnemyVisible);
	Out->SetBoolField(TEXT("hud_visible"), bLastHUDVisible);
	Out->SetBoolField(TEXT("quest_log_visible"), bLastQuestLogVisible);
	Out->SetBoolField(TEXT("quest_log_umg_active"), bLastQuestLogUMGActive);
	Out->SetNumberField(TEXT("quest_log_quest_count"), LastQuestLogQuestCount);
	Out->SetNumberField(TEXT("quest_log_objective_count"), LastQuestLogObjectiveCount);
	Out->SetBoolField(TEXT("dialogue_visible"), bLastDialogueVisible);
	Out->SetBoolField(TEXT("dialogue_umg_active"), bLastDialogueUMGActive);
	Out->SetBoolField(TEXT("dialogue_scene_mode"), bLastDialogueSceneMode);
	Out->SetBoolField(TEXT("dialogue_history_open"), bLastDialogueHistoryOpen);
	Out->SetBoolField(TEXT("dialogue_typewriter_complete"), bLastDialogueTypewriterComplete);
	Out->SetNumberField(TEXT("dialogue_choice_count"), LastDialogueChoiceCount);
	Out->SetNumberField(TEXT("dialogue_visible_choice_count"), LastDialogueVisibleChoiceCount);
	Out->SetNumberField(TEXT("dialogue_history_count"), LastDialogueHistoryCount);
	Out->SetStringField(TEXT("dialogue_speaker"), LastDialogueSpeaker);
	Out->SetStringField(TEXT("dialogue_subtitle"), LastDialogueSubtitle);
	Out->SetStringField(TEXT("dialogue_body_preview"), LastDialogueBodyPreview);
	Out->SetBoolField(TEXT("dialogue_wbp_active"), CustomDialogueWidget != nullptr);
	Out->SetBoolField(TEXT("inventory_wbp_active"), CustomInventoryScreenWidget != nullptr);
	Out->SetBoolField(TEXT("document_wbp_active"), CustomDocumentReaderWidget != nullptr);
	Out->SetBoolField(TEXT("quest_log_wbp_active"), CustomQuestLogWidget != nullptr);
	Out->SetBoolField(TEXT("map_visible"), bLastMapVisible);
	Out->SetBoolField(TEXT("map_wbp_active"), CustomMapWidget != nullptr);
	Out->SetBoolField(TEXT("pause_menu_wbp_active"), CustomPauseMenuWidget != nullptr);
	Out->SetBoolField(TEXT("looting_wbp_active"), CustomLootingWidget != nullptr);
	Out->SetBoolField(TEXT("trade_wbp_active"), CustomTradeWidget != nullptr);
	Out->SetBoolField(TEXT("trade_visible"), bLastTradeVisible);
	Out->SetBoolField(TEXT("character_sheet_wbp_active"), CustomCharacterSheetWidget != nullptr);
	Out->SetBoolField(TEXT("all_modal_wbp_active"),
		CustomDialogueWidget != nullptr
		&& CustomInventoryScreenWidget != nullptr
		&& CustomDocumentReaderWidget != nullptr
		&& CustomQuestLogWidget != nullptr
		&& CustomPauseMenuWidget != nullptr
		&& CustomLootingWidget != nullptr
		&& CustomTradeWidget != nullptr
		&& CustomCharacterSheetWidget != nullptr);
	Out->SetNumberField(TEXT("overhead_bark_wbp_count"), CustomOverheadBarkWidgets.Num());
	int32 VisibleOverheadBarkCount = 0;
	for (const TObjectPtr<UCWOverheadBarkWidget>& BarkWidget : CustomOverheadBarkWidgets)
	{
		if (BarkWidget && BarkWidget->GetVisibility() != ESlateVisibility::Collapsed)
		{
			++VisibleOverheadBarkCount;
		}
	}
	Out->SetNumberField(TEXT("visible_overhead_bark_count"), VisibleOverheadBarkCount);
	Out->SetBoolField(TEXT("looting_visible"), bLastLootVisible);
	Out->SetBoolField(TEXT("looting_umg_active"), bLastLootUMGActive);
	Out->SetStringField(TEXT("looting_title"), LastLootTitle);
	Out->SetStringField(TEXT("looting_empty"), LastLootEmpty);
	Out->SetNumberField(TEXT("looting_item_count"), LastLootItemCount);
	Out->SetNumberField(TEXT("looting_visible_item_count"), LastLootVisibleItemCount);
	Out->SetBoolField(TEXT("pickpocket_visible"), bLastPickpocketVisible);
	Out->SetBoolField(TEXT("pickpocket_umg_active"), bLastPickpocketUMGActive);
	Out->SetBoolField(TEXT("pickpocket_plant_tab"), bLastPickpocketPlantTab);
	Out->SetStringField(TEXT("pickpocket_title"), LastPickpocketTitle);
	Out->SetNumberField(TEXT("pickpocket_steal_count"), LastPickpocketStealCount);
	Out->SetNumberField(TEXT("pickpocket_visible_steal_count"), LastPickpocketVisibleStealCount);
	Out->SetNumberField(TEXT("pickpocket_plant_count"), LastPickpocketPlantCount);
	Out->SetBoolField(TEXT("pause_visible"), bLastPauseVisible);
	Out->SetBoolField(TEXT("pause_umg_active"), bLastPauseUMGActive);
	Out->SetStringField(TEXT("pause_mode"), LastPauseMode);
	Out->SetStringField(TEXT("pause_summary"), LastPauseSummary);
	Out->SetNumberField(TEXT("pause_button_count"), LastPauseButtonCount);
	Out->SetBoolField(TEXT("save_browser_visible"), bLastSaveBrowserVisible);
	Out->SetNumberField(TEXT("save_slot_count"), LastSaveSlotCount);
	Out->SetNumberField(TEXT("save_visible_slot_count"), LastSaveVisibleSlotCount);
	Out->SetBoolField(TEXT("load_browser_visible"), bLastLoadBrowserVisible);
	Out->SetNumberField(TEXT("load_slot_count"), LastLoadSlotCount);
	Out->SetNumberField(TEXT("load_visible_slot_count"), LastLoadVisibleSlotCount);
	Out->SetBoolField(TEXT("inventory_visible"), bLastInventoryVisible);
	Out->SetBoolField(TEXT("inventory_umg_active"), bLastInventoryUMGActive);
	Out->SetStringField(TEXT("inventory_selected_name"), LastInventorySelectedName);
	Out->SetNumberField(TEXT("inventory_total_count"), LastInventoryTotalCount);
	Out->SetNumberField(TEXT("inventory_filtered_count"), LastInventoryFilteredCount);
	Out->SetNumberField(TEXT("inventory_visible_slot_count"), LastInventoryVisibleSlotCount);
	Out->SetNumberField(TEXT("inventory_filter_index"), LastInventoryFilterIndex);
	Out->SetBoolField(TEXT("document_visible"), bLastDocumentVisible);
	Out->SetBoolField(TEXT("document_umg_active"), bLastDocumentUMGActive);
	Out->SetStringField(TEXT("document_title"), LastDocumentTitle);
	Out->SetStringField(TEXT("document_body_preview"), LastDocumentBodyPreview);
	Out->SetBoolField(TEXT("document_threat"), bLastDocumentThreat);
	Out->SetBoolField(TEXT("character_sheet_visible"), bLastCharacterSheetVisible);
	Out->SetBoolField(TEXT("character_sheet_umg_active"), bLastCharacterSheetUMGActive);
	Out->SetStringField(TEXT("character_sheet_name"), LastCharacterSheetName);
	Out->SetNumberField(TEXT("character_sheet_level"), LastCharacterSheetLevel);
	Out->SetNumberField(TEXT("character_sheet_stat_count"), LastCharacterSheetStatCount);
	Out->SetNumberField(TEXT("character_sheet_skill_count"), LastCharacterSheetSkillCount);
	Out->SetNumberField(TEXT("character_sheet_unassigned_stat_points"), LastCharacterSheetUnassignedStatPoints);
	Out->SetNumberField(TEXT("character_sheet_unassigned_skill_points"), LastCharacterSheetUnassignedSkillPoints);
	Out->SetNumberField(TEXT("character_sheet_bounty"), LastCharacterSheetBounty);
	Out->SetStringField(TEXT("situation_title"), LastSituationTitle);
	Out->SetStringField(TEXT("prompt_text"), LastPromptText);
	Out->SetStringField(TEXT("combat_state"), LastCombatState);

	TArray<TSharedPtr<FJsonValue>> LineArray;
	for (const FString& Line : LastSituationLines)
	{
		LineArray.Add(MakeShared<FJsonValueString>(Line));
	}
	Out->SetArrayField(TEXT("situation_lines"), LineArray);
}
