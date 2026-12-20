// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWDossierHeaderWidget.h"

#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "UI/CWUITheme.h"

UCWDossierHeaderWidget::UCWDossierHeaderWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWDossierHeaderWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (InventoryTabButton)
	{
		InventoryTabButton->OnClicked.AddUniqueDynamic(this, &UCWDossierHeaderWidget::HandleInventoryTabClicked);
	}
	if (CharacterTabButton)
	{
		CharacterTabButton->OnClicked.AddUniqueDynamic(this, &UCWDossierHeaderWidget::HandleCharacterTabClicked);
	}
	if (QuestsTabButton)
	{
		QuestsTabButton->OnClicked.AddUniqueDynamic(this, &UCWDossierHeaderWidget::HandleQuestsTabClicked);
	}
	if (MapTabButton)
	{
		MapTabButton->OnClicked.AddUniqueDynamic(this, &UCWDossierHeaderWidget::HandleMapTabClicked);
	}
	if (CloseButton)
	{
		CloseButton->OnClicked.AddUniqueDynamic(this, &UCWDossierHeaderWidget::HandleCloseButtonClicked);
	}
}

void UCWDossierHeaderWidget::ApplyHeader(const FText& BrandTitle, ECWDossierTab ActiveTab,
	const FText& StatusText, const FLinearColor& StatusColor, const FText& CloseLabel)
{
	if (BrandHeaderText && !BrandTitle.IsEmpty())
	{
		BrandHeaderText->SetText(BrandTitle);
	}

	const bool bInventoryActive = (ActiveTab == ECWDossierTab::Inventory);
	const bool bCharacterActive = (ActiveTab == ECWDossierTab::Character);
	const bool bQuestLogActive = (ActiveTab == ECWDossierTab::QuestLog);
	const bool bMapActive = (ActiveTab == ECWDossierTab::Map);

	if (InventoryTabText)
	{
		InventoryTabText->SetColorAndOpacity(FSlateColor(
			bInventoryActive ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
	}
	if (InventoryTabUnderline)
	{
		InventoryTabUnderline->SetVisibility(bInventoryActive
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (CharacterTabText)
	{
		CharacterTabText->SetColorAndOpacity(FSlateColor(
			bCharacterActive ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
	}
	if (CharacterTabUnderline)
	{
		CharacterTabUnderline->SetVisibility(bCharacterActive
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (QuestsTabText)
	{
		QuestsTabText->SetColorAndOpacity(FSlateColor(
			bQuestLogActive ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
	}
	if (QuestsTabUnderline)
	{
		QuestsTabUnderline->SetVisibility(bQuestLogActive
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (MapTabText)
	{
		MapTabText->SetColorAndOpacity(FSlateColor(
			bMapActive ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
	}
	if (MapTabUnderline)
	{
		MapTabUnderline->SetVisibility(bMapActive
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (StatusSummaryText)
	{
		StatusSummaryText->SetText(StatusText);
		StatusSummaryText->SetColorAndOpacity(FSlateColor(StatusColor));
	}

	if (CloseButtonText && !CloseLabel.IsEmpty())
	{
		CloseButtonText->SetText(CloseLabel);
	}
}

void UCWDossierHeaderWidget::HandleInventoryTabClicked()
{
	OnTabSelected.Broadcast(ECWDossierTab::Inventory);
}

void UCWDossierHeaderWidget::HandleCharacterTabClicked()
{
	OnTabSelected.Broadcast(ECWDossierTab::Character);
}

void UCWDossierHeaderWidget::HandleQuestsTabClicked()
{
	OnTabSelected.Broadcast(ECWDossierTab::QuestLog);
}

void UCWDossierHeaderWidget::HandleMapTabClicked()
{
	OnTabSelected.Broadcast(ECWDossierTab::Map);
}

void UCWDossierHeaderWidget::HandleCloseButtonClicked()
{
	OnCloseClicked.Broadcast();
}
