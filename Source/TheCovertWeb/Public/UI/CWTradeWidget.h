// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWTradeViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWTradeWidget.generated.h"

class UButton;
class UPanelWidget;
class UTextBlock;
class UVerticalBox;
class UWidgetAnimation;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWTradeActionSignature,
	ECWTradeAction, Action,
	int32, Value);

/**
 * 商店 / 交易 / 以物易物双栏面板 (FNV / Skyrim 风格，WBP 资产权威驱动)
 * 左栏：商人货架；右栏：玩家背包；底部：议价/好感系数、净差额结算与确认/重置按钮。
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWTradeWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWTradeWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyTradeViewModel(const FCWTradeViewModel& ViewModel);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|Trade")
	FCWTradeActionSignature OnTradeAction;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UPanelWidget> TradePanelContainer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UTextBlock> TradeTitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UTextBlock> BarterRatesText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UTextBlock> MerchantCoinsText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UTextBlock> PlayerCoinsText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UVerticalBox> MerchantListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UVerticalBox> PlayerListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UTextBlock> BalanceSummaryText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusFeedbackText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UButton> TradeConfirmButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UButton> TradeResetButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidget))
	TObjectPtr<UButton> TradeCloseButton = nullptr;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "CW|UI|Trade", meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_OpenFade = nullptr;

private:
	static constexpr int32 MaxTradeRows = 8;

	UFUNCTION() void HandleCloseClicked();
	UFUNCTION() void HandleConfirmClicked();
	UFUNCTION() void HandleResetClicked();

	UFUNCTION() void HandleMerchantRow0Clicked();
	UFUNCTION() void HandleMerchantRow1Clicked();
	UFUNCTION() void HandleMerchantRow2Clicked();
	UFUNCTION() void HandleMerchantRow3Clicked();
	UFUNCTION() void HandleMerchantRow4Clicked();
	UFUNCTION() void HandleMerchantRow5Clicked();
	UFUNCTION() void HandleMerchantRow6Clicked();
	UFUNCTION() void HandleMerchantRow7Clicked();

	UFUNCTION() void HandlePlayerRow0Clicked();
	UFUNCTION() void HandlePlayerRow1Clicked();
	UFUNCTION() void HandlePlayerRow2Clicked();
	UFUNCTION() void HandlePlayerRow3Clicked();
	UFUNCTION() void HandlePlayerRow4Clicked();
	UFUNCTION() void HandlePlayerRow5Clicked();
	UFUNCTION() void HandlePlayerRow6Clicked();
	UFUNCTION() void HandlePlayerRow7Clicked();

	void CollectRows();
	void EmitMerchantRow(int32 RowIdx);
	void EmitPlayerRow(int32 RowIdx);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> MerchantRowButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> MerchantRowNameTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> MerchantRowPriceTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> MerchantRowBadgeTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> PlayerRowButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> PlayerRowNameTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> PlayerRowPriceTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> PlayerRowBadgeTexts;

	bool bRowsCollected = false;
	bool bWasVisible = false;
};
