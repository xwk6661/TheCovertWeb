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
#include "UI/CWLootingController.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWLootingViewModel.h"
#include "UI/CWLootingWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

using namespace CWHUDRootWidgetInternal;
void UCWHUDRootWidget::BuildLooting()
{
	UCWLootingWidget* LootingWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWLootingWidget> LootingClass = Settings->ResolveLootingWidgetClass())
		{
			LootingWidget = CreateWidget<UCWLootingWidget>(this, LootingClass);
		}
	}
	if (LootingWidget)
	{
		LootingWidget->OnLootingAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandleLootingWidgetAction);
		LootingWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* LootSlot = ModalLayer ? ModalLayer->AddChildToCanvas(LootingWidget) : nullptr)
		{
			LootSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			LootSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			LootSlot->SetOffsets(FMargin(0.0f));
			CustomLootingWidget = LootingWidget;
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::RefreshLooting(const FCWLootingViewModel& ViewModel,
	float ViewW, float ViewH, float S)
{
	if (CustomLootingWidget)
	{
		bLastLootVisible = ViewModel.bVisible;
		bLastLootUMGActive = ViewModel.bVisible;
		LastLootTitle = ViewModel.bVisible ? ViewModel.TitleText.ToString() : TEXT("");
		LastLootEmpty = ViewModel.bVisible ? ViewModel.EmptyText.ToString() : TEXT("");
		LastLootItemCount = ViewModel.bVisible ? ViewModel.TotalItemCount : 0;
		LastLootVisibleItemCount = ViewModel.bVisible ? FMath::Min(ViewModel.Rows.Num(), 8) : 0;
		CustomLootingWidget->ApplyLootingViewModel(ViewModel);
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

void UCWHUDRootWidget::RefreshPickpocketing(const FCWPickpocketViewModel& ViewModel,
	float ViewW, float ViewH, float S)
{
	if (CustomLootingWidget)
	{
		bLastPickpocketVisible = ViewModel.bVisible;
		bLastPickpocketUMGActive = ViewModel.bVisible;
		LastPickpocketTitle = ViewModel.bVisible ? ViewModel.TitleText.ToString() : TEXT("");
		LastPickpocketStealCount = ViewModel.bVisible ? ViewModel.StealCount : 0;
		LastPickpocketVisibleStealCount = ViewModel.bVisible ? FMath::Min(ViewModel.StealRows.Num(), 6) : 0;
		LastPickpocketPlantCount = ViewModel.bVisible ? ViewModel.PlantCount : 0;
		bLastPickpocketPlantTab = ViewModel.bVisible && ViewModel.bPlantTab;
		CustomLootingWidget->ApplyPickpocketViewModel(ViewModel);
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

void UCWHUDRootWidget::HandleLootingWidgetAction(ECWLootingAction Action, int32 Value)
{
	if (!LootingController)
	{
		return;
	}

	switch (Action)
	{
	case ECWLootingAction::Close:
		if (LootingController->GetPickpocketViewModel().bVisible)
		{
			LootingController->RequestClosePickpocket();
		}
		else
		{
			LootingController->RequestCloseLooting();
		}
		break;
	case ECWLootingAction::TakeAll:
		LootingController->RequestTakeAll();
		break;
	case ECWLootingAction::LootRow:
		LootingController->RequestLootRow(Value);
		break;
	case ECWLootingAction::SelectStealTab:
		LootingController->RequestPickpocketTab(false);
		break;
	case ECWLootingAction::SelectPlantTab:
		LootingController->RequestPickpocketTab(true);
		break;
	case ECWLootingAction::StealRow:
		LootingController->RequestStealRow(Value);
		break;
	case ECWLootingAction::PlantRow:
		LootingController->RequestPlantRow(Value);
		break;
	default:
		break;
	}
}
