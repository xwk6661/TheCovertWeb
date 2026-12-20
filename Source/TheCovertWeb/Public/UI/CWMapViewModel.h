// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CWMapViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWMapAction : uint8
{
	Close,
	OpenInventory,
	OpenCharacterSheet,
	OpenQuestLog
};

USTRUCT(BlueprintType)
struct FCWMapPoiViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FLinearColor Color = FLinearColor::White;

	/** Design-space normalized position inside the map viewport (0..1). */
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FVector2D NormalizedPosition = FVector2D(0.5, 0.5);

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText DistanceText;
};

USTRUCT(BlueprintType)
struct FCWMapViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText BrandText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText SubtitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText StatusText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FLinearColor StatusColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText LegendTitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText LegendSubtitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText LegendEmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText FooterText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FText PlayerLabelText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	FVector2D PlayerNormalized = FVector2D(0.5, 0.5);

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	bool bShowPlayer = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map")
	TArray<FCWMapPoiViewModel> Pois;
};
