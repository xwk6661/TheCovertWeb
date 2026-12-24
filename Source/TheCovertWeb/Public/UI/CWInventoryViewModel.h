#pragma once

#include "CoreMinimal.h"
#include "CWInventoryViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWInventoryRarityTone : uint8
{
	Common,
	Uncommon,
	Rare,
	KeyItem
};

UENUM(BlueprintType)
enum class ECWInventoryAction : uint8
{
	Close,
	OpenCharacterSheet,
	OpenQuestLog,
	OpenMap,
	SetFilter,
	SelectSlot,
	UseSelected,
	DropSelected
};

USTRUCT(BlueprintType)
struct FCWInventoryWealthViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bOverweight = false;
};

USTRUCT(BlueprintType)
struct FCWInventoryFilterViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bSelected = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWInventorySlotViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	int32 SourceIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText CountText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bShowCount = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bStolen = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bSelected = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FName IconAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	ECWInventoryRarityTone RarityTone = ECWInventoryRarityTone::Common;
};

USTRUCT(BlueprintType)
struct FCWInventoryInspectorViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bHasSelection = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FName IconAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	ECWInventoryRarityTone RarityTone = ECWInventoryRarityTone::Common;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText NameText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText MetaText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText StolenText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bShowStolen = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText StatsText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText DescriptionText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bShowDescriptionTitle = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bShowUseButton = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FText UseButtonText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	bool bShowDropButton = false;
};

USTRUCT(BlueprintType)
struct FCWInventoryScreenViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FCWInventoryWealthViewModel Wealth;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	TArray<FCWInventoryFilterViewModel> Filters;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	TArray<FCWInventorySlotViewModel> Slots;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	FCWInventoryInspectorViewModel Inspector;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	int32 TotalCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	int32 FilteredCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory")
	int32 ActiveFilterIndex = 0;
};
