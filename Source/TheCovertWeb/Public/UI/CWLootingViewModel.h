#pragma once

#include "CoreMinimal.h"
#include "CWLootingViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWLootingAction : uint8
{
	Close,
	TakeAll,
	LootRow,
	SelectStealTab,
	SelectPlantTab,
	StealRow,
	PlantRow
};

USTRUCT(BlueprintType)
struct FCWLootRowViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	int32 SourceIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FText NameText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FText DetailText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FText ActionText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FLinearColor NameColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FLinearColor ActionColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FName IconAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	bool bWillSteal = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	bool bWitnessedBountyRisk = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	int32 EstimatedBounty = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FName OwnerID = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWLootingViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	FText EmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	bool bShowEmpty = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	TArray<FCWLootRowViewModel> Rows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Looting")
	int32 TotalItemCount = 0;
};

USTRUCT(BlueprintType)
struct FCWPickpocketRowViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	int32 SourceIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText NameText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText DetailText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText ActionText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FLinearColor ActionColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWPickpocketViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText StatsText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	bool bPlantTab = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FLinearColor StealTabColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FLinearColor PlantTabColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText EmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	bool bShowEmpty = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	FText FooterText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	TArray<FCWPickpocketRowViewModel> StealRows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	TArray<FCWPickpocketRowViewModel> PlantRows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	int32 StealCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Pickpocket")
	int32 PlantCount = 0;
};
