// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWPauseMenuWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"

UCWPauseMenuWidget::UCWPauseMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWPauseMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (ResumeButton)
	{
		ResumeButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleResumeClicked);
	}
	if (CharacterSheetButton)
	{
		CharacterSheetButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleCharacterSheetClicked);
	}
	if (InventoryButton)
	{
		InventoryButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleInventoryClicked);
	}
	if (SaveBrowserButton)
	{
		SaveBrowserButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleSaveBrowserClicked);
	}
	if (LoadBrowserButton)
	{
		LoadBrowserButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadBrowserClicked);
	}
	if (QuickSaveButton)
	{
		QuickSaveButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleQuickSaveClicked);
	}
	if (QuickLoadButton)
	{
		QuickLoadButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleQuickLoadClicked);
	}
	if (RestartLevelButton)
	{
		RestartLevelButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleRestartLevelClicked);
	}
	if (QuitButton)
	{
		QuitButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleQuitClicked);
	}
	if (SaveBackButton)
	{
		SaveBackButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleBackToMainClicked);
	}
	if (SaveNewButton)
	{
		SaveNewButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleNewSaveClicked);
	}
	if (LoadBackButton)
	{
		LoadBackButton->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleBackToMainClicked);
	}

	CollectRows();
}

void UCWPauseMenuWidget::CollectRows()
{
	SaveRowButtons.Reset();
	SaveRowNameTexts.Reset();
	SaveRowTimeTexts.Reset();
	LoadRowContainers.Reset();
	LoadRowButtons.Reset();
	LoadRowNameTexts.Reset();
	LoadRowTimeTexts.Reset();
	LoadDeleteButtons.Reset();
	if (!WidgetTree)
	{
		return;
	}

	auto FindWidget = [this](const FString& WidgetName) -> UWidget*
	{
		return WidgetTree->FindWidget(FName(*WidgetName));
	};

	for (int32 RowIdx = 0; RowIdx < MaxSaveSlotRows; ++RowIdx)
	{
		UButton* RowButton = Cast<UButton>(FindWidget(FString::Printf(TEXT("SaveRow%d"), RowIdx)));
		if (!RowButton)
		{
			continue;
		}
		SaveRowButtons.Add(RowButton);
		SaveRowNameTexts.Add(Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("SaveRow%dName"), RowIdx))));
		SaveRowTimeTexts.Add(Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("SaveRow%dTime"), RowIdx))));
	}
	if (SaveRowButtons.IsValidIndex(0)) { SaveRowButtons[0]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleSaveRow0Clicked); }
	if (SaveRowButtons.IsValidIndex(1)) { SaveRowButtons[1]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleSaveRow1Clicked); }
	if (SaveRowButtons.IsValidIndex(2)) { SaveRowButtons[2]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleSaveRow2Clicked); }
	if (SaveRowButtons.IsValidIndex(3)) { SaveRowButtons[3]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleSaveRow3Clicked); }
	if (SaveRowButtons.IsValidIndex(4)) { SaveRowButtons[4]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleSaveRow4Clicked); }

	for (int32 RowIdx = 0; RowIdx < MaxLoadSlotRows; ++RowIdx)
	{
		UWidget* RowContainer = FindWidget(FString::Printf(TEXT("LoadRow%d"), RowIdx));
		UButton* LoadButton = Cast<UButton>(FindWidget(FString::Printf(TEXT("LoadRow%dButton"), RowIdx)));
		UButton* DeleteButton = Cast<UButton>(FindWidget(FString::Printf(TEXT("LoadRow%dDelete"), RowIdx)));
		if (!RowContainer || !LoadButton || !DeleteButton)
		{
			continue;
		}
		LoadRowContainers.Add(RowContainer);
		LoadRowButtons.Add(LoadButton);
		LoadRowNameTexts.Add(Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("LoadRow%dName"), RowIdx))));
		LoadRowTimeTexts.Add(Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("LoadRow%dTime"), RowIdx))));
		LoadDeleteButtons.Add(DeleteButton);
	}
	if (LoadRowButtons.IsValidIndex(0)) { LoadRowButtons[0]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadRow0Clicked); }
	if (LoadRowButtons.IsValidIndex(1)) { LoadRowButtons[1]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadRow1Clicked); }
	if (LoadRowButtons.IsValidIndex(2)) { LoadRowButtons[2]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadRow2Clicked); }
	if (LoadRowButtons.IsValidIndex(3)) { LoadRowButtons[3]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadRow3Clicked); }
	if (LoadRowButtons.IsValidIndex(4)) { LoadRowButtons[4]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadRow4Clicked); }
	if (LoadRowButtons.IsValidIndex(5)) { LoadRowButtons[5]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadRow5Clicked); }
	if (LoadDeleteButtons.IsValidIndex(0)) { LoadDeleteButtons[0]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadDelete0Clicked); }
	if (LoadDeleteButtons.IsValidIndex(1)) { LoadDeleteButtons[1]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadDelete1Clicked); }
	if (LoadDeleteButtons.IsValidIndex(2)) { LoadDeleteButtons[2]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadDelete2Clicked); }
	if (LoadDeleteButtons.IsValidIndex(3)) { LoadDeleteButtons[3]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadDelete3Clicked); }
	if (LoadDeleteButtons.IsValidIndex(4)) { LoadDeleteButtons[4]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadDelete4Clicked); }
	if (LoadDeleteButtons.IsValidIndex(5)) { LoadDeleteButtons[5]->OnClicked.AddUniqueDynamic(this, &UCWPauseMenuWidget::HandleLoadDelete5Clicked); }
}

void UCWPauseMenuWidget::ApplyViewModel(const FCWPauseMenuViewModel& ViewModel)
{
	const bool bShow = ViewModel.bVisible && ViewModel.Page != ECWPauseMenuPage::None;
	SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	if (!bShow)
	{
		bWasVisible = false;
		SetRenderOpacity(1.0f);
		SetRenderTranslation(FVector2D::ZeroVector);
		return;
	}

	if (!bWasVisible)
	{
		PanelFadeElapsed = 0.0f;
		SetRenderOpacity(0.0f);
		SetRenderTranslation(FVector2D(0.0f, 8.0f));
		if (Anim_OpenFade)
		{
			PlayAnimation(Anim_OpenFade);
		}
	}
	bWasVisible = true;

	const bool bMain = ViewModel.Page == ECWPauseMenuPage::Main;
	const bool bSave = ViewModel.Page == ECWPauseMenuPage::Save;
	const bool bLoad = ViewModel.Page == ECWPauseMenuPage::Load;

	if (MainPageContainer)
	{
		MainPageContainer->SetVisibility(bMain ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (SavePageContainer)
	{
		SavePageContainer->SetVisibility(bSave ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (LoadPageContainer)
	{
		LoadPageContainer->SetVisibility(bLoad ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (PauseTitleText && !ViewModel.TitleText.IsEmpty())
	{
		PauseTitleText->SetText(ViewModel.TitleText);
		PauseTitleText->SetColorAndOpacity(FSlateColor(ViewModel.bPlayerDead
			? FLinearColor(0.95f, 0.25f, 0.22f, 1.0f)
			: FLinearColor(0.92f, 0.78f, 0.45f, 1.0f)));
	}
	if (SummaryText)
	{
		SummaryText->SetText(ViewModel.SummaryText);
	}
	const ESlateVisibility LivingBtnVis = ViewModel.bPlayerDead
		? ESlateVisibility::Collapsed
		: ESlateVisibility::Visible;
	if (ResumeButton)
	{
		ResumeButton->SetVisibility(LivingBtnVis);
		ResumeButton->SetIsEnabled(!ViewModel.bPlayerDead);
	}
	if (CharacterSheetButton)
	{
		CharacterSheetButton->SetVisibility(LivingBtnVis);
		CharacterSheetButton->SetIsEnabled(!ViewModel.bPlayerDead);
	}
	if (InventoryButton)
	{
		InventoryButton->SetVisibility(LivingBtnVis);
		InventoryButton->SetIsEnabled(!ViewModel.bPlayerDead);
	}
	if (SaveBrowserButton)
	{
		SaveBrowserButton->SetVisibility(LivingBtnVis);
		SaveBrowserButton->SetIsEnabled(!ViewModel.bPlayerDead);
	}
	if (QuickSaveButton)
	{
		QuickSaveButton->SetVisibility(LivingBtnVis);
		QuickSaveButton->SetIsEnabled(!ViewModel.bPlayerDead);
	}
	if (RestartLevelButton)
	{
		RestartLevelButton->SetVisibility(ViewModel.bPlayerDead ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		RestartLevelButton->SetIsEnabled(ViewModel.bPlayerDead);
	}
	if (SaveEmptyText)
	{
		SaveEmptyText->SetText(ViewModel.SaveEmptyText);
		SaveEmptyText->SetVisibility(ViewModel.SaveSlotCount == 0
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (LoadEmptyText)
	{
		LoadEmptyText->SetText(ViewModel.LoadEmptyText);
		LoadEmptyText->SetVisibility(ViewModel.LoadSlotCount == 0
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	ApplySaveRows(ViewModel.SaveRows);
	ApplyLoadRows(ViewModel.LoadRows);
}

void UCWPauseMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!bWasVisible || PanelFadeElapsed >= 0.16f)
	{
		return;
	}
	const float SafeDt = FMath::Clamp(InDeltaTime, 0.0f, 0.05f);
	PanelFadeElapsed = FMath::Min(0.16f, PanelFadeElapsed + SafeDt);
	const float Alpha = FMath::InterpEaseOut(0.0f, 1.0f, PanelFadeElapsed / 0.16f, 2.2f);
	SetRenderOpacity(Alpha);
	SetRenderTranslation(FVector2D(0.0f, FMath::Lerp(8.0f, 0.0f, Alpha)));
}

void UCWPauseMenuWidget::ApplySaveRows(const TArray<FCWSaveSlotRowViewModel>& Rows)
{
	SaveRowSourceIndices.Reset();
	int32 VisibleIdx = 0;
	for (const FCWSaveSlotRowViewModel& Row : Rows)
	{
		if (!Row.bVisible)
		{
			continue;
		}
		if (!SaveRowButtons.IsValidIndex(VisibleIdx))
		{
			break;
		}
		if (UTextBlock* NameText = SaveRowNameTexts.IsValidIndex(VisibleIdx)
			? SaveRowNameTexts[VisibleIdx].Get() : nullptr)
		{
			NameText->SetText(Row.NameText);
		}
		if (UTextBlock* TimeText = SaveRowTimeTexts.IsValidIndex(VisibleIdx)
			? SaveRowTimeTexts[VisibleIdx].Get() : nullptr)
		{
			TimeText->SetText(Row.TimeText);
		}
		SaveRowButtons[VisibleIdx]->SetVisibility(ESlateVisibility::Visible);
		SaveRowSourceIndices.Add(Row.SourceIndex);
		++VisibleIdx;
	}
	for (int32 RowIdx = VisibleIdx; RowIdx < SaveRowButtons.Num(); ++RowIdx)
	{
		if (SaveRowButtons[RowIdx])
		{
			SaveRowButtons[RowIdx]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UCWPauseMenuWidget::ApplyLoadRows(const TArray<FCWSaveSlotRowViewModel>& Rows)
{
	LoadRowSourceIndices.Reset();
	int32 VisibleIdx = 0;
	for (const FCWSaveSlotRowViewModel& Row : Rows)
	{
		if (!Row.bVisible)
		{
			continue;
		}
		if (!LoadRowContainers.IsValidIndex(VisibleIdx))
		{
			break;
		}
		if (UTextBlock* NameText = LoadRowNameTexts.IsValidIndex(VisibleIdx)
			? LoadRowNameTexts[VisibleIdx].Get() : nullptr)
		{
			NameText->SetText(Row.NameText);
		}
		if (UTextBlock* TimeText = LoadRowTimeTexts.IsValidIndex(VisibleIdx)
			? LoadRowTimeTexts[VisibleIdx].Get() : nullptr)
		{
			TimeText->SetText(Row.TimeText);
		}
		LoadRowContainers[VisibleIdx]->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		LoadRowSourceIndices.Add(Row.SourceIndex);
		++VisibleIdx;
	}
	for (int32 RowIdx = VisibleIdx; RowIdx < LoadRowContainers.Num(); ++RowIdx)
	{
		if (LoadRowContainers[RowIdx])
		{
			LoadRowContainers[RowIdx]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UCWPauseMenuWidget::EmitSaveRow(int32 RowIdx)
{
	if (SaveRowSourceIndices.IsValidIndex(RowIdx))
	{
		OnPauseMenuAction.Broadcast(ECWPauseMenuAction::SaveSlot, SaveRowSourceIndices[RowIdx]);
	}
}

void UCWPauseMenuWidget::EmitLoadRow(int32 RowIdx)
{
	if (LoadRowSourceIndices.IsValidIndex(RowIdx))
	{
		OnPauseMenuAction.Broadcast(ECWPauseMenuAction::LoadSlot, LoadRowSourceIndices[RowIdx]);
	}
}

void UCWPauseMenuWidget::EmitDeleteRow(int32 RowIdx)
{
	if (LoadRowSourceIndices.IsValidIndex(RowIdx))
	{
		OnPauseMenuAction.Broadcast(ECWPauseMenuAction::DeleteSlot, LoadRowSourceIndices[RowIdx]);
	}
}

void UCWPauseMenuWidget::HandleResumeClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::Resume, 0); }
void UCWPauseMenuWidget::HandleCharacterSheetClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::OpenCharacterSheet, 0); }
void UCWPauseMenuWidget::HandleInventoryClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::OpenInventory, 0); }
void UCWPauseMenuWidget::HandleSaveBrowserClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::OpenSaveBrowser, 0); }
void UCWPauseMenuWidget::HandleLoadBrowserClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::OpenLoadBrowser, 0); }
void UCWPauseMenuWidget::HandleQuickSaveClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::QuickSave, 0); }
void UCWPauseMenuWidget::HandleQuickLoadClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::QuickLoad, 0); }
void UCWPauseMenuWidget::HandleRestartLevelClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::RestartLevel, 0); }
void UCWPauseMenuWidget::HandleQuitClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::Quit, 0); }
void UCWPauseMenuWidget::HandleBackToMainClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::BackToMain, 0); }
void UCWPauseMenuWidget::HandleNewSaveClicked() { OnPauseMenuAction.Broadcast(ECWPauseMenuAction::NewSave, 0); }

void UCWPauseMenuWidget::HandleSaveRow0Clicked() { EmitSaveRow(0); }
void UCWPauseMenuWidget::HandleSaveRow1Clicked() { EmitSaveRow(1); }
void UCWPauseMenuWidget::HandleSaveRow2Clicked() { EmitSaveRow(2); }
void UCWPauseMenuWidget::HandleSaveRow3Clicked() { EmitSaveRow(3); }
void UCWPauseMenuWidget::HandleSaveRow4Clicked() { EmitSaveRow(4); }

void UCWPauseMenuWidget::HandleLoadRow0Clicked() { EmitLoadRow(0); }
void UCWPauseMenuWidget::HandleLoadRow1Clicked() { EmitLoadRow(1); }
void UCWPauseMenuWidget::HandleLoadRow2Clicked() { EmitLoadRow(2); }
void UCWPauseMenuWidget::HandleLoadRow3Clicked() { EmitLoadRow(3); }
void UCWPauseMenuWidget::HandleLoadRow4Clicked() { EmitLoadRow(4); }
void UCWPauseMenuWidget::HandleLoadRow5Clicked() { EmitLoadRow(5); }

void UCWPauseMenuWidget::HandleLoadDelete0Clicked() { EmitDeleteRow(0); }
void UCWPauseMenuWidget::HandleLoadDelete1Clicked() { EmitDeleteRow(1); }
void UCWPauseMenuWidget::HandleLoadDelete2Clicked() { EmitDeleteRow(2); }
void UCWPauseMenuWidget::HandleLoadDelete3Clicked() { EmitDeleteRow(3); }
void UCWPauseMenuWidget::HandleLoadDelete4Clicked() { EmitDeleteRow(4); }
void UCWPauseMenuWidget::HandleLoadDelete5Clicked() { EmitDeleteRow(5); }
