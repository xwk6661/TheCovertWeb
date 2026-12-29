#pragma once

#include "CoreMinimal.h"
#include "CWPauseMenuViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWPauseMenuPage : uint8
{
	None,
	Main,
	Save,
	Load
};

UENUM(BlueprintType)
enum class ECWPauseMenuAction : uint8
{
	Resume,
	OpenCharacterSheet,
	OpenInventory,
	OpenSaveBrowser,
	OpenLoadBrowser,
	QuickSave,
	QuickLoad,
	RestartLevel,
	Quit,
	BackToMain,
	NewSave,
	SaveSlot,
	LoadSlot,
	DeleteSlot
};

USTRUCT(BlueprintType)
struct FCWSaveSlotRowViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	int32 SourceIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText BadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FLinearColor BadgeColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText NameText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText DetailText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText TimeText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWPauseMenuViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	ECWPauseMenuPage Page = ECWPauseMenuPage::None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	bool bPlayerDead = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText SummaryText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText SaveEmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	FText LoadEmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	TArray<FCWSaveSlotRowViewModel> SaveRows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	TArray<FCWSaveSlotRowViewModel> LoadRows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	int32 SaveSlotCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu")
	int32 LoadSlotCount = 0;
};
