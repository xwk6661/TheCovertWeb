// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CWQuestLogViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWQuestLogAction : uint8
{
	Close,
	OpenInventory,
	OpenCharacterSheet,
	OpenMap
};

USTRUCT(BlueprintType)
struct FCWQuestLogObjectiveViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FLinearColor TextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWQuestLogRowViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText Title;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FLinearColor TitleColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FName IconAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText EpochText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText LifecycleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FLinearColor LifecycleColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	TArray<FCWQuestLogObjectiveViewModel> Objectives;
};

USTRUCT(BlueprintType)
struct FCWQuestLogViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	bool bShowEmpty = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText SubtitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText EmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText FooterText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText BrandText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FText StatusText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	FLinearColor StatusColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog")
	TArray<FCWQuestLogRowViewModel> Rows;
};
