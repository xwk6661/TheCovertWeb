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
#include "Core/CWProjectSettings.h"
#include "UI/CWQuestLogViewModel.h"
#include "UI/CWQuestLogController.h"
#include "UI/CWQuestLogWidget.h"
#include "UI/CWHUDRootWidgetInternal.h"

using namespace CWHUDRootWidgetInternal;
void UCWHUDRootWidget::BuildQuestLog()
{
	UCWQuestLogWidget* QuestWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWQuestLogWidget> QuestClass = Settings->ResolveQuestLogWidgetClass())
		{
			QuestWidget = CreateWidget<UCWQuestLogWidget>(this, QuestClass);
		}
	}
	if (QuestWidget)
	{
		QuestWidget->OnQuestLogAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandleQuestLogAction);
		QuestWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* QuestSlot = ModalLayer ? ModalLayer->AddChildToCanvas(QuestWidget) : nullptr)
		{
			QuestSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			QuestSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			QuestSlot->SetOffsets(FMargin(0.0f));
			CustomQuestLogWidget = QuestWidget;
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::HandleQuestLogAction(ECWQuestLogAction Action, FName TargetName)
{
	if (QuestLogController)
	{
		QuestLogController->RequestAction(Action);
	}
}

void UCWHUDRootWidget::RefreshQuestLog(const FCWQuestLogViewModel& ViewModel,
	float ViewW, float ViewH, float S)
{
	if (CustomQuestLogWidget)
	{
		bLastQuestLogVisible = ViewModel.bVisible;
		bLastQuestLogUMGActive = ViewModel.bVisible;
		LastQuestLogQuestCount = ViewModel.Rows.Num();
		LastQuestLogObjectiveCount = 0;
		for (const FCWQuestLogRowViewModel& Row : ViewModel.Rows)
		{
			LastQuestLogObjectiveCount += Row.Objectives.Num();
		}
		CustomQuestLogWidget->ApplyViewModel(ViewModel);
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

