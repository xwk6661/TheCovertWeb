// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWTradeWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"

UCWTradeWidget::UCWTradeWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWTradeWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (TradeCloseButton)
	{
		TradeCloseButton->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleCloseClicked);
	}
	if (TradeConfirmButton)
	{
		TradeConfirmButton->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleConfirmClicked);
	}
	if (TradeResetButton)
	{
		TradeResetButton->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleResetClicked);
	}

	CollectRows();
	SetVisibility(ESlateVisibility::Collapsed);
}

void UCWTradeWidget::CollectRows()
{
	if (bRowsCollected || !WidgetTree)
	{
		return;
	}
	bRowsCollected = true;

	MerchantRowButtons.SetNum(MaxTradeRows);
	MerchantRowNameTexts.SetNum(MaxTradeRows);
	MerchantRowPriceTexts.SetNum(MaxTradeRows);
	MerchantRowBadgeTexts.SetNum(MaxTradeRows);

	PlayerRowButtons.SetNum(MaxTradeRows);
	PlayerRowNameTexts.SetNum(MaxTradeRows);
	PlayerRowPriceTexts.SetNum(MaxTradeRows);
	PlayerRowBadgeTexts.SetNum(MaxTradeRows);

	for (int32 i = 0; i < MaxTradeRows; ++i)
	{
		MerchantRowButtons[i] = Cast<UButton>(WidgetTree->FindWidget(*FString::Printf(TEXT("MerchantRowBtn_%d"), i)));
		MerchantRowNameTexts[i] = Cast<UTextBlock>(WidgetTree->FindWidget(*FString::Printf(TEXT("MerchantRowName_%d"), i)));
		MerchantRowPriceTexts[i] = Cast<UTextBlock>(WidgetTree->FindWidget(*FString::Printf(TEXT("MerchantRowPrice_%d"), i)));
		MerchantRowBadgeTexts[i] = Cast<UTextBlock>(WidgetTree->FindWidget(*FString::Printf(TEXT("MerchantRowBadge_%d"), i)));
		if (MerchantRowButtons[i]) { MerchantRowButtons[i]->SetVisibility(ESlateVisibility::Collapsed); }

		PlayerRowButtons[i] = Cast<UButton>(WidgetTree->FindWidget(*FString::Printf(TEXT("PlayerRowBtn_%d"), i)));
		PlayerRowNameTexts[i] = Cast<UTextBlock>(WidgetTree->FindWidget(*FString::Printf(TEXT("PlayerRowName_%d"), i)));
		PlayerRowPriceTexts[i] = Cast<UTextBlock>(WidgetTree->FindWidget(*FString::Printf(TEXT("PlayerRowPrice_%d"), i)));
		PlayerRowBadgeTexts[i] = Cast<UTextBlock>(WidgetTree->FindWidget(*FString::Printf(TEXT("PlayerRowBadge_%d"), i)));
		if (PlayerRowButtons[i]) { PlayerRowButtons[i]->SetVisibility(ESlateVisibility::Collapsed); }
	}

	if (MerchantRowButtons[0]) { MerchantRowButtons[0]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow0Clicked); }
	if (MerchantRowButtons[1]) { MerchantRowButtons[1]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow1Clicked); }
	if (MerchantRowButtons[2]) { MerchantRowButtons[2]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow2Clicked); }
	if (MerchantRowButtons[3]) { MerchantRowButtons[3]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow3Clicked); }
	if (MerchantRowButtons[4]) { MerchantRowButtons[4]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow4Clicked); }
	if (MerchantRowButtons[5]) { MerchantRowButtons[5]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow5Clicked); }
	if (MerchantRowButtons[6]) { MerchantRowButtons[6]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow6Clicked); }
	if (MerchantRowButtons[7]) { MerchantRowButtons[7]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow7Clicked); }

	if (PlayerRowButtons[0]) { PlayerRowButtons[0]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow0Clicked); }
	if (PlayerRowButtons[1]) { PlayerRowButtons[1]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow1Clicked); }
	if (PlayerRowButtons[2]) { PlayerRowButtons[2]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow2Clicked); }
	if (PlayerRowButtons[3]) { PlayerRowButtons[3]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow3Clicked); }
	if (PlayerRowButtons[4]) { PlayerRowButtons[4]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow4Clicked); }
	if (PlayerRowButtons[5]) { PlayerRowButtons[5]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow5Clicked); }
	if (PlayerRowButtons[6]) { PlayerRowButtons[6]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow6Clicked); }
	if (PlayerRowButtons[7]) { PlayerRowButtons[7]->OnClicked.AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow7Clicked); }
}

void UCWTradeWidget::ApplyTradeViewModel(const FCWTradeViewModel& ViewModel)
{
	CollectRows();

	if (!ViewModel.bVisible)
	{
		bWasVisible = false;
		SetVisibility(ESlateVisibility::Collapsed);
		if (TradePanelContainer)
		{
			TradePanelContainer->SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}

	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (TradePanelContainer)
	{
		TradePanelContainer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	if (!bWasVisible && Anim_OpenFade)
	{
		PlayAnimation(Anim_OpenFade);
	}
	bWasVisible = true;

	if (TradeTitleText) { TradeTitleText->SetText(ViewModel.MerchantTitle); }
	if (BarterRatesText) { BarterRatesText->SetText(ViewModel.BarterRatesText); }
	if (MerchantCoinsText) { MerchantCoinsText->SetText(ViewModel.MerchantCoinsText); }
	if (PlayerCoinsText) { PlayerCoinsText->SetText(ViewModel.PlayerCoinsText); }
	if (BalanceSummaryText) { BalanceSummaryText->SetText(ViewModel.BalanceSummaryText); }
	if (StatusFeedbackText) { StatusFeedbackText->SetText(ViewModel.StatusFeedbackText); }
	if (TradeConfirmButton) { TradeConfirmButton->SetIsEnabled(ViewModel.bCanConfirm); }

	for (int32 i = 0; i < MaxTradeRows; ++i)
	{
		if (MerchantRowButtons[i])
		{
			if (i < ViewModel.MerchantRows.Num())
			{
				const FCWTradeRowViewModel& Row = ViewModel.MerchantRows[i];
				MerchantRowButtons[i]->SetVisibility(ESlateVisibility::Visible);
				MerchantRowButtons[i]->SetIsEnabled(Row.bCanStage);
				if (MerchantRowNameTexts[i]) { MerchantRowNameTexts[i]->SetText(Row.DisplayName); }
				if (MerchantRowPriceTexts[i]) { MerchantRowPriceTexts[i]->SetText(Row.PriceAndQtyText); }
				if (MerchantRowBadgeTexts[i]) { MerchantRowBadgeTexts[i]->SetText(Row.ActionBadgeText); }
			}
			else
			{
				MerchantRowButtons[i]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}

		if (PlayerRowButtons[i])
		{
			if (i < ViewModel.PlayerRows.Num())
			{
				const FCWTradeRowViewModel& Row = ViewModel.PlayerRows[i];
				PlayerRowButtons[i]->SetVisibility(ESlateVisibility::Visible);
				PlayerRowButtons[i]->SetIsEnabled(Row.bCanStage);
				if (PlayerRowNameTexts[i]) { PlayerRowNameTexts[i]->SetText(Row.DisplayName); }
				if (PlayerRowPriceTexts[i]) { PlayerRowPriceTexts[i]->SetText(Row.PriceAndQtyText); }
				if (PlayerRowBadgeTexts[i]) { PlayerRowBadgeTexts[i]->SetText(Row.ActionBadgeText); }
			}
			else
			{
				PlayerRowButtons[i]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
}

void UCWTradeWidget::HandleCloseClicked() { OnTradeAction.Broadcast(ECWTradeAction::Close, 0); }
void UCWTradeWidget::HandleConfirmClicked() { OnTradeAction.Broadcast(ECWTradeAction::ConfirmDeal, 0); }
void UCWTradeWidget::HandleResetClicked() { OnTradeAction.Broadcast(ECWTradeAction::ResetOffer, 0); }

void UCWTradeWidget::EmitMerchantRow(int32 RowIdx) { OnTradeAction.Broadcast(ECWTradeAction::ToggleBuyRow, RowIdx); }
void UCWTradeWidget::EmitPlayerRow(int32 RowIdx) { OnTradeAction.Broadcast(ECWTradeAction::ToggleSellRow, RowIdx); }

void UCWTradeWidget::HandleMerchantRow0Clicked() { EmitMerchantRow(0); }
void UCWTradeWidget::HandleMerchantRow1Clicked() { EmitMerchantRow(1); }
void UCWTradeWidget::HandleMerchantRow2Clicked() { EmitMerchantRow(2); }
void UCWTradeWidget::HandleMerchantRow3Clicked() { EmitMerchantRow(3); }
void UCWTradeWidget::HandleMerchantRow4Clicked() { EmitMerchantRow(4); }
void UCWTradeWidget::HandleMerchantRow5Clicked() { EmitMerchantRow(5); }
void UCWTradeWidget::HandleMerchantRow6Clicked() { EmitMerchantRow(6); }
void UCWTradeWidget::HandleMerchantRow7Clicked() { EmitMerchantRow(7); }

void UCWTradeWidget::HandlePlayerRow0Clicked() { EmitPlayerRow(0); }
void UCWTradeWidget::HandlePlayerRow1Clicked() { EmitPlayerRow(1); }
void UCWTradeWidget::HandlePlayerRow2Clicked() { EmitPlayerRow(2); }
void UCWTradeWidget::HandlePlayerRow3Clicked() { EmitPlayerRow(3); }
void UCWTradeWidget::HandlePlayerRow4Clicked() { EmitPlayerRow(4); }
void UCWTradeWidget::HandlePlayerRow5Clicked() { EmitPlayerRow(5); }
void UCWTradeWidget::HandlePlayerRow6Clicked() { EmitPlayerRow(6); }
void UCWTradeWidget::HandlePlayerRow7Clicked() { EmitPlayerRow(7); }
