// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "UI/CWDialogueController.h"
#include "UI/CWDocumentController.h"
#include "UI/CWHUDCharacterSheetController.h"
#include "UI/CWHUDStatusController.h"
#include "UI/CWHUDSubWidgets.h"
#include "UI/CWInventoryController.h"
#include "UI/CWInventoryScreenWidget.h"
#include "UI/CWLootingController.h"
#include "UI/CWMapController.h"
#include "UI/CWPauseMenuController.h"
#include "UI/CWQuestLogController.h"
#include "UI/CWTradeController.h"
#include "UI/CWUITheme.h"

void UCWHUDRootWidget::SyncFromUIManager(
	ACWHUD* HUD,
	const FCWUIModalVisibilityState& ModalState,
	ECWUIDirtyFlags DirtyFlags)
{
	if (!HUD)
	{
		return;
	}

	EnsureDesignerWidgetTree();
	if (!bDesignerTreeBound || !HUDLayer || !ModalLayer || !NotificationLayer)
	{
		return;
	}

	float ViewW = 1920.0f;
	float ViewH = 1080.0f;
	const FVector2D LocalSize = GetCachedGeometry().GetLocalSize();
	if (LocalSize.X > 1.0f && LocalSize.Y > 1.0f)
	{
		ViewW = static_cast<float>(LocalSize.X);
		ViewH = static_cast<float>(LocalSize.Y);
	}
	else if (GEngine && GEngine->GameViewport)
	{
		FVector2D ViewportSize;
		GEngine->GameViewport->GetViewportSize(ViewportSize);
		if (ViewportSize.X > 0.0f && ViewportSize.Y > 0.0f)
		{
			const float DPIScale = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(this));
			ViewW = static_cast<float>(ViewportSize.X) / DPIScale;
			ViewH = static_cast<float>(ViewportSize.Y) / DPIScale;
		}
	}

	const float S = CWUITheme::ComputeUIScale(ViewW, ViewH) * FMath::Clamp(UIScaleMultiplier, 0.5f, 2.0f);
	const bool bAdvanceLife = !ModalState.bAnyModalOpen;

	LastViewSize = FVector2D(ViewW, ViewH);
	LastUIScale = S;
	bLastHUDVisible = !ModalState.bAnyModalOpen;

	HUDLayer->SetVisibility(ModalState.bAnyModalOpen ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	NotificationLayer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	const bool bShowQuestLogPanel = ModalState.bQuestLogOpen;
	const bool bShowMapPanel = ModalState.bMapOpen && CustomMapWidget != nullptr;
	const bool bShowDialoguePanel = ModalState.bDialogueOpen;
	const bool bShowLootPanel = ModalState.bLootingOpen;
	const bool bShowPickpocketPanel = ModalState.bPickpocketOpen;
	const bool bShowPausePanel = ModalState.bPauseOpen;
	const bool bShowInventoryPanel = ModalState.bInventoryOpen && !ModalState.bDocumentOpen;
	const bool bShowDocumentPanel = ModalState.bDocumentOpen;
	const bool bShowCharacterSheetPanel = ModalState.bCharacterSheetOpen;
	const bool bShowTradePanel = ModalState.bTradeOpen && CustomTradeWidget != nullptr;

	ModalLayer->SetVisibility((bShowQuestLogPanel || bShowDialoguePanel || bShowLootPanel ||
		bShowPickpocketPanel || bShowPausePanel || bShowInventoryPanel || bShowDocumentPanel ||
		bShowCharacterSheetPanel || bShowMapPanel || bShowTradePanel)
		? ESlateVisibility::SelfHitTestInvisible
		: ESlateVisibility::Collapsed);

	if (!bThemeAppliedOnce)
	{
		bThemeAppliedOnce = true;
		OnHUDThemeApplied();
	}

	// ---- 1. 常驻 HUD 模块化 WBP 子控件刷新 ----
	if (StatusController && EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::LiveHUD))
	{
		StatusController->Refresh(HUD, ViewW, ViewH, S, bAdvanceLife);
		const FCWHUDStatusViewModel& Status = StatusController->GetViewModel();

		if (CompassWidget)
		{
			CompassWidget->ApplyViewModel(Status.Compass);
			LastVisibleTickCount = CompassWidget->GetLastVisibleTickCount();
		}
		if (CenterReticleWidget)
		{
			CenterReticleWidget->ApplyViewModel(Status.Crosshair, Status.Stealth);
		}
		if (InteractionPromptWidget)
		{
			InteractionPromptWidget->ApplyViewModel(Status.Prompt, ViewW, ViewH, S);
			LastPromptText = InteractionPromptWidget->GetLastPromptText();
		}
		if (SituationWidget)
		{
			SituationWidget->ApplyViewModel(Status.Situation);
			LastSituationTitle = SituationWidget->GetLastTitle();
			LastSituationLines = SituationWidget->GetLastLines();
		}
		if (VitalsWidget)
		{
			VitalsWidget->ApplyViewModel(Status.Combat, Status.bShowControlsHelp);
			LastCombatState = VitalsWidget->GetLastCombatState();
		}
		if (CombatOverlayWidget)
		{
			CombatOverlayWidget->ApplyViewModel(Status.EnemyBar, Status.LockOn, Status.FloatingDamages, bAdvanceLife, S);
			bLastEnemyVisible = CombatOverlayWidget->IsEnemyBarVisible();
		}
		if (NotificationStackWidget)
		{
			NotificationStackWidget->ApplyViewModel(Status.Notifications);
			LastNotificationCount = NotificationStackWidget->GetLastNotificationCount();
		}
	}

	// ---- 2. 模态面板：严格按脏标记与显隐跃迁按需刷新 ----
	if (QuestLogController && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::QuestLog) || bShowQuestLogPanel || bLastQuestLogVisible))
	{
		QuestLogController->Refresh(HUD, bShowQuestLogPanel);
		RefreshQuestLog(QuestLogController->GetViewModel(), ViewW, ViewH, S);
	}

	if (CustomMapWidget && MapController)
	{
		if (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::Map) || bShowMapPanel != bLastMapVisible)
		{
			MapController->Refresh(HUD, bShowMapPanel);
			RefreshMap(MapController->GetViewModel());
			bLastMapVisible = bShowMapPanel;
		}
	}
	else
	{
		bLastMapVisible = false;
	}

	if (CustomDialogueWidget && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::Dialogue) || bShowDialoguePanel || bLastDialogueVisible))
	{
		if (!CustomDialogueController)
		{
			CustomDialogueController = NewObject<UCWDialogueController>(this);
			CustomDialogueController->Initialize(CustomDialogueWidget);
		}
		CustomDialogueController->Refresh(HUD, bShowDialoguePanel, S);
		RefreshDialogue(CustomDialogueController->GetViewModel(), ViewW, ViewH, S);
	}

	if (LootingController && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::Looting | ECWUIDirtyFlags::Pickpocket)
		|| bShowLootPanel || bLastLootVisible || bShowPickpocketPanel || bLastPickpocketVisible))
	{
		LootingController->Refresh(HUD, bShowLootPanel, bShowPickpocketPanel);
		RefreshLooting(LootingController->GetLootingViewModel(), ViewW, ViewH, S);
		RefreshPickpocketing(LootingController->GetPickpocketViewModel(), ViewW, ViewH, S);
	}

	if (TradeController && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::Trade) || bShowTradePanel || bLastTradeVisible))
	{
		if (CustomTradeWidget)
		{
			TradeController->BindTradeWidget(CustomTradeWidget);
		}
		TradeController->Refresh(HUD, bShowTradePanel);
		bLastTradeVisible = bShowTradePanel;
	}

	if (PauseMenuController && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::PauseMenu) || bShowPausePanel || bLastPauseVisible))
	{
		PauseMenuController->Refresh(HUD, bShowPausePanel);
		RefreshPauseMenu(PauseMenuController->GetViewModel(), ViewW, ViewH, S);
	}

	if (CustomInventoryScreenWidget && InventoryController)
	{
		if (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::Inventory) || bShowInventoryPanel != bLastInventoryVisible)
		{
			if (bShowInventoryPanel)
			{
				InventoryController->Refresh(HUD);
			}
			CustomInventoryScreenWidget->SetVisibility(
				bShowInventoryPanel ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
			bLastInventoryVisible = bShowInventoryPanel;
		}
	}

	if (DocumentController && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::Document) || bShowDocumentPanel || bLastDocumentVisible))
	{
		DocumentController->Refresh(HUD, bShowDocumentPanel);
		RefreshDocument(DocumentController->GetViewModel(), ViewW, ViewH, S);
	}

	if (CharacterSheetController && (EnumHasAnyFlags(DirtyFlags, ECWUIDirtyFlags::CharacterSheet) || bShowCharacterSheetPanel || bLastCharacterSheetVisible))
	{
		CharacterSheetController->Refresh(HUD);
		RefreshCharacterSheet(CharacterSheetController->GetViewModel(), bShowCharacterSheetPanel, ViewW, ViewH, S);
	}
}
