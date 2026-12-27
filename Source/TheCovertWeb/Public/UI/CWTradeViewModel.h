// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CWTradeViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWTradeAction : uint8
{
	Close           UMETA(DisplayName = "Close"),
	ToggleBuyRow    UMETA(DisplayName = "ToggleBuyRow"),
	ToggleSellRow   UMETA(DisplayName = "ToggleSellRow"),
	ConfirmDeal     UMETA(DisplayName = "ConfirmDeal"),
	ResetOffer      UMETA(DisplayName = "ResetOffer"),
};

USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWTradeRowViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FName ItemID = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText PriceAndQtyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText ActionBadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	int32 AvailableCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	int32 StagedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	int32 UnitPrice = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	bool bIsStolenOrContraband = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	bool bCanStage = true;
};

USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWTradeViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	bool bIsOutlawFence = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText MerchantTitle;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText MerchantCoinsText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText PlayerCoinsText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText BarterRatesText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText BalanceSummaryText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	FText StatusFeedbackText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	bool bCanConfirm = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	TArray<FCWTradeRowViewModel> MerchantRows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Trade")
	TArray<FCWTradeRowViewModel> PlayerRows;
};
