// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/CWHUD.h"
#include "Core/CWProjectSettings.h"
#include "GameFramework/PlayerController.h"
#include "UI/CWHUDRootWidgetInternal.h"
#include "UI/CWMapController.h"
#include "UI/CWMapWidget.h"

void UCWHUDRootWidget::BuildMap()
{
	UCWMapWidget* MapWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWMapWidget> MapClass = Settings->ResolveMapWidgetClass())
		{
			MapWidget = CreateWidget<UCWMapWidget>(this, MapClass);
		}
	}
	if (!MapWidget)
	{
		return;
	}
	MapWidget->OnMapAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandleMapAction);
	MapWidget->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* MapSlot = ModalLayer ? ModalLayer->AddChildToCanvas(MapWidget) : nullptr)
	{
		MapSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		MapSlot->SetAlignment(FVector2D(0.0f, 0.0f));
		MapSlot->SetOffsets(FMargin(0.0f));
		CustomMapWidget = MapWidget;
	}
}

void UCWHUDRootWidget::RefreshMap(const FCWMapViewModel& ViewModel)
{
	if (CustomMapWidget)
	{
		CustomMapWidget->ApplyViewModel(ViewModel);
	}
}

void UCWHUDRootWidget::HandleMapAction(ECWMapAction Action, FName TargetName)
{
	APlayerController* PC = GetOwningPlayer();
	ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (!HUD)
	{
		return;
	}
	switch (Action)
	{
	case ECWMapAction::Close:
		HUD->CloseMap();
		break;
	case ECWMapAction::OpenInventory:
		HUD->CloseMap();
		HUD->OpenInventory();
		break;
	case ECWMapAction::OpenCharacterSheet:
		HUD->CloseMap();
		HUD->OpenCharacterSheet();
		break;
	case ECWMapAction::OpenQuestLog:
		HUD->CloseMap();
		HUD->OpenQuestLog();
		break;
	default:
		break;
	}
}
