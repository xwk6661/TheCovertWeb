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
#include "UI/CWHUDCharacterSheetController.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "UI/CWCharacterSheetPanelWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

using namespace CWHUDRootWidgetInternal;
void UCWHUDRootWidget::BuildCharacterSheet()
{
	UCWCharacterSheetPanelWidget* SheetWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWCharacterSheetPanelWidget> SheetClass = Settings->ResolveCharacterSheetWidgetClass())
		{
			SheetWidget = CreateWidget<UCWCharacterSheetPanelWidget>(this, SheetClass);
		}
	}
	if (SheetWidget)
	{
		SheetWidget->OnCharacterSheetAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandleCharacterSheetPanelAction);
		SheetWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* SheetSlot = ModalLayer ? ModalLayer->AddChildToCanvas(SheetWidget) : nullptr)
		{
			SheetSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			SheetSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			SheetSlot->SetOffsets(FMargin(0.0f));
			CustomCharacterSheetWidget = SheetWidget;
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::RefreshCharacterSheet(
	const FCWCharacterSheetViewModel& ViewModel,
	bool bShow, float ViewW, float ViewH, float S)
{
	if (CustomCharacterSheetWidget)
	{
		const bool bVisible = bShow && ViewModel.bHasData;
		bLastCharacterSheetVisible = bVisible;
		bLastCharacterSheetUMGActive = bVisible;
		if (bVisible)
		{
			LastCharacterSheetName = ViewModel.NameText.ToString();
			LastCharacterSheetLevel = ViewModel.Progression.Level;
			LastCharacterSheetStatCount = ViewModel.Attributes.Num();
			LastCharacterSheetSkillCount = ViewModel.Skills.Num();
			LastCharacterSheetUnassignedStatPoints = ViewModel.Progression.UnassignedStatPoints;
			LastCharacterSheetUnassignedSkillPoints = ViewModel.Progression.UnassignedSkillPoints;
			LastCharacterSheetBounty = ViewModel.Progression.BountyAmount;
		}
		else
		{
			LastCharacterSheetName.Empty();
			LastCharacterSheetLevel = 0;
			LastCharacterSheetStatCount = 0;
			LastCharacterSheetSkillCount = 0;
			LastCharacterSheetUnassignedStatPoints = 0;
			LastCharacterSheetUnassignedSkillPoints = 0;
			LastCharacterSheetBounty = 0;
		}
		CustomCharacterSheetWidget->ApplyViewModel(ViewModel, bShow);
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

void UCWHUDRootWidget::HandleCharacterSheetPanelAction(ECWCharacterSheetPanelAction Action, FName TargetName)
{
	if (!CharacterSheetController)
	{
		return;
	}
	switch (Action)
	{
	case ECWCharacterSheetPanelAction::Close:
		CharacterSheetController->RequestClose();
		break;
	case ECWCharacterSheetPanelAction::SwitchToInventory:
		CharacterSheetController->RequestSwitchToInventory();
		break;
	case ECWCharacterSheetPanelAction::OpenQuestLog:
		CharacterSheetController->RequestOpenQuestLog();
		break;
	case ECWCharacterSheetPanelAction::OpenMap:
		CharacterSheetController->RequestOpenMap();
		break;
	case ECWCharacterSheetPanelAction::AllocateStat:
		CharacterSheetController->RequestAllocateStat(TargetName);
		break;
	case ECWCharacterSheetPanelAction::AllocateSkill:
		CharacterSheetController->RequestAllocateSkill(TargetName);
		break;
	default:
		break;
	}
}
