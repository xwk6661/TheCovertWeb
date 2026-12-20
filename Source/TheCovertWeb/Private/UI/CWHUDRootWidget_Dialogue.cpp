// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "UI/CWUITheme.h"
#include "UI/CWHUDRootWidgetInternal.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWDialogueController.h"
#include "UI/CWDialogueWidget.h"

using namespace CWHUDRootWidgetInternal;

void UCWHUDRootWidget::BuildDialogue()
{
	if (TSubclassOf<UCWDialogueWidget> DialogueWBPClass = UCWProjectSettings::Get()->ResolveDialogueWidgetClass())
	{
		CustomDialogueWidget = CreateWidget<UCWDialogueWidget>(this, DialogueWBPClass);
		if (!CustomDialogueWidget)
		{
			CustomDialogueWidget = WidgetTree->ConstructWidget<UCWDialogueWidget>(
				DialogueWBPClass, TEXT("WBP_CWDialoguePanel_Instance"));
			if (CustomDialogueWidget)
			{
				CustomDialogueWidget->SetPlayerContext(GetPlayerContext());
			}
		}
		if (CustomDialogueWidget)
		{
			CustomDialogueWidget->SetVisibility(ESlateVisibility::Collapsed);
			if (UCanvasPanelSlot* DialogueSlot = ModalLayer ? ModalLayer->AddChildToCanvas(CustomDialogueWidget) : nullptr)
			{
				DialogueSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
				DialogueSlot->SetAlignment(FVector2D(0.0f, 0.0f));
				DialogueSlot->SetOffsets(FMargin(0.0f));
			}
			CustomDialogueController = NewObject<UCWDialogueController>(this);
			CustomDialogueController->Initialize(CustomDialogueWidget);
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::RefreshDialogue(
	const FCWDialogueViewModel& ViewModel,
	float ViewW, float ViewH, float S)
{
	if (CustomDialogueWidget)
	{
		bLastDialogueVisible = ViewModel.bVisible;
		bLastDialogueUMGActive = ViewModel.bVisible;
		LastDialogueSpeaker = ViewModel.Speaker;
		LastDialogueSubtitle = ViewModel.Subtitle;
		LastDialogueBodyPreview = ViewModel.BodyPreview;
		LastDialogueChoiceCount = ViewModel.ChoiceCount;
		LastDialogueVisibleChoiceCount = ViewModel.VisibleChoiceCount;
		LastDialogueHistoryCount = ViewModel.HistoryCount;
		bLastDialogueSceneMode = ViewModel.bSceneMode;
		bLastDialogueHistoryOpen = ViewModel.bHistoryOpen;
		bLastDialogueTypewriterComplete = ViewModel.bTypewriterComplete;
		LastDialogueScale = ViewModel.UIScale;
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

