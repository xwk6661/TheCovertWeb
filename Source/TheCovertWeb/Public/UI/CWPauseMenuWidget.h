// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWPauseMenuViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWPauseMenuWidget.generated.h"

class UButton;
class UPanelWidget;
class UTextBlock;
class UVerticalBox;
class UWidget;
class UWidgetAnimation;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWPauseMenuActionSignature,
	ECWPauseMenuAction, Action,
	int32, Value);

UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWPauseMenuWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWPauseMenuWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	void ApplyViewModel(const FCWPauseMenuViewModel& ViewModel);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|PauseMenu")
	FCWPauseMenuActionSignature OnPauseMenuAction;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UPanelWidget> MainPageContainer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UPanelWidget> SavePageContainer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UPanelWidget> LoadPageContainer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UTextBlock> SummaryText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PauseTitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidgetOptional))
	TObjectPtr<UButton> RestartLevelButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UTextBlock> SaveEmptyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UTextBlock> LoadEmptyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UVerticalBox> SaveListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UVerticalBox> LoadListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> ResumeButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> CharacterSheetButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> InventoryButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> SaveBrowserButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> LoadBrowserButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> QuickSaveButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> QuickLoadButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> QuitButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> SaveBackButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> SaveNewButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidget))
	TObjectPtr<UButton> LoadBackButton = nullptr;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "CW|UI|PauseMenu", meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_OpenFade = nullptr;

private:
	static constexpr int32 MaxSaveSlotRows = 5;
	static constexpr int32 MaxLoadSlotRows = 6;

	UFUNCTION() void HandleResumeClicked();
	UFUNCTION() void HandleCharacterSheetClicked();
	UFUNCTION() void HandleInventoryClicked();
	UFUNCTION() void HandleSaveBrowserClicked();
	UFUNCTION() void HandleLoadBrowserClicked();
	UFUNCTION() void HandleQuickSaveClicked();
	UFUNCTION() void HandleQuickLoadClicked();
	UFUNCTION() void HandleRestartLevelClicked();
	UFUNCTION() void HandleQuitClicked();
	UFUNCTION() void HandleBackToMainClicked();
	UFUNCTION() void HandleNewSaveClicked();

	UFUNCTION() void HandleSaveRow0Clicked();
	UFUNCTION() void HandleSaveRow1Clicked();
	UFUNCTION() void HandleSaveRow2Clicked();
	UFUNCTION() void HandleSaveRow3Clicked();
	UFUNCTION() void HandleSaveRow4Clicked();

	UFUNCTION() void HandleLoadRow0Clicked();
	UFUNCTION() void HandleLoadRow1Clicked();
	UFUNCTION() void HandleLoadRow2Clicked();
	UFUNCTION() void HandleLoadRow3Clicked();
	UFUNCTION() void HandleLoadRow4Clicked();
	UFUNCTION() void HandleLoadRow5Clicked();

	UFUNCTION() void HandleLoadDelete0Clicked();
	UFUNCTION() void HandleLoadDelete1Clicked();
	UFUNCTION() void HandleLoadDelete2Clicked();
	UFUNCTION() void HandleLoadDelete3Clicked();
	UFUNCTION() void HandleLoadDelete4Clicked();
	UFUNCTION() void HandleLoadDelete5Clicked();

	void CollectRows();
	void ApplySaveRows(const TArray<FCWSaveSlotRowViewModel>& Rows);
	void ApplyLoadRows(const TArray<FCWSaveSlotRowViewModel>& Rows);
	void EmitSaveRow(int32 RowIdx);
	void EmitLoadRow(int32 RowIdx);
	void EmitDeleteRow(int32 RowIdx);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> SaveRowButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> SaveRowNameTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> SaveRowTimeTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> LoadRowContainers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> LoadRowButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LoadRowNameTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LoadRowTimeTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> LoadDeleteButtons;

	TArray<int32> SaveRowSourceIndices;
	TArray<int32> LoadRowSourceIndices;
	bool bWasVisible = false;
	float PanelFadeElapsed = 1.0f;
};
