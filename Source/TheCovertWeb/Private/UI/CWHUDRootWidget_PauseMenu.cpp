// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "UI/CWUITheme.h"
#include "UI/CWPauseMenuController.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWPauseMenuViewModel.h"
#include "UI/CWPauseMenuWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

using namespace CWHUDRootWidgetInternal;
void UCWHUDRootWidget::BuildPauseMenu()
{
	UCWPauseMenuWidget* PauseWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWPauseMenuWidget> PauseClass = Settings->ResolvePauseMenuWidgetClass())
		{
			PauseWidget = CreateWidget<UCWPauseMenuWidget>(this, PauseClass);
		}
	}
	if (PauseWidget)
	{
		PauseWidget->OnPauseMenuAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandlePauseMenuWidgetAction);
		PauseWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* PauseSlot = ModalLayer ? ModalLayer->AddChildToCanvas(PauseWidget) : nullptr)
		{
			PauseSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			PauseSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			PauseSlot->SetOffsets(FMargin(0.0f));
			CustomPauseMenuWidget = PauseWidget;
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::RefreshPauseMenu(const FCWPauseMenuViewModel& ViewModel,
	float ViewW, float ViewH, float S)
{
	if (CustomPauseMenuWidget)
	{
		const bool bShow = ViewModel.bVisible && ViewModel.Page != ECWPauseMenuPage::None;
		const bool bMain = bShow && ViewModel.Page == ECWPauseMenuPage::Main;
		const bool bSave = bShow && ViewModel.Page == ECWPauseMenuPage::Save;
		const bool bLoad = bShow && ViewModel.Page == ECWPauseMenuPage::Load;
		bLastPauseVisible = bShow;
		bLastPauseUMGActive = bShow;
		bLastSaveBrowserVisible = bSave;
		bLastLoadBrowserVisible = bLoad;
		LastPauseMode = bMain ? TEXT("Main") : (bSave ? TEXT("Save") : (bLoad ? TEXT("Load") : TEXT("")));
		LastPauseSummary = bShow ? ViewModel.SummaryText.ToString() : TEXT("");
		LastPauseButtonCount = bMain ? 8 : 0;
		LastSaveSlotCount = bShow ? ViewModel.SaveSlotCount : 0;
		LastSaveVisibleSlotCount = bSave ? FMath::Min(ViewModel.SaveRows.Num(), 5) : 0;
		LastLoadSlotCount = bShow ? ViewModel.LoadSlotCount : 0;
		LastLoadVisibleSlotCount = bLoad ? FMath::Min(ViewModel.LoadRows.Num(), 6) : 0;
		CustomPauseMenuWidget->ApplyViewModel(ViewModel);
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

void UCWHUDRootWidget::HandlePauseMenuWidgetAction(ECWPauseMenuAction Action, int32 Value)
{
	if (PauseMenuController)
	{
		PauseMenuController->Dispatch(Action, Value);
	}
}
