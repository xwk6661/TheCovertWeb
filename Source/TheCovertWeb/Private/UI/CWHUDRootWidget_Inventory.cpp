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
#include "UI/CWInventoryController.h"
#include "UI/CWInventoryScreenWidget.h"
#include "UI/CWDocumentController.h"
#include "UI/CWDocumentReaderWidget.h"
#include "UI/CWDocumentViewModel.h"
#include "UI/CWHUDRootWidgetInternal.h"

using namespace CWHUDRootWidgetInternal;

void UCWHUDRootWidget::BuildInventory()
{
	// Stage 4：优先使用所见即所得的背包主界面 WBP（内部嵌套 WBP_CWInventorySlot 子部件）；
	// 仅当配置缺失/加载失败时才回退下方旧的 C++ 程序化构建。
	UCWInventoryScreenWidget* InventoryScreenWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWInventoryScreenWidget> ScreenClass = Settings->ResolveInventoryScreenWidgetClass())
		{
			InventoryScreenWidget = CreateWidget<UCWInventoryScreenWidget>(this, ScreenClass);
		}
	}
	if (InventoryScreenWidget)
	{
		InventoryScreenWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* ScreenSlot = ModalLayer ? ModalLayer->AddChildToCanvas(InventoryScreenWidget) : nullptr)
		{
			ScreenSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			ScreenSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			ScreenSlot->SetOffsets(FMargin(0.0f));
			CustomInventoryScreenWidget = InventoryScreenWidget;
			InventoryController = NewObject<UCWInventoryController>(this);
			InventoryController->Initialize(CustomInventoryScreenWidget);
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::BuildDocument()
{
	UCWDocumentReaderWidget* ReaderWidget = nullptr;
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const TSubclassOf<UCWDocumentReaderWidget> ReaderClass = Settings->ResolveDocumentReaderWidgetClass())
		{
			ReaderWidget = CreateWidget<UCWDocumentReaderWidget>(this, ReaderClass);
		}
	}
	if (ReaderWidget)
	{
		ReaderWidget->OnDocumentAction.AddUniqueDynamic(this, &UCWHUDRootWidget::HandleDocumentReaderAction);
		ReaderWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* ReaderSlot = ModalLayer ? ModalLayer->AddChildToCanvas(ReaderWidget) : nullptr)
		{
			ReaderSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			ReaderSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			ReaderSlot->SetOffsets(FMargin(0.0f));
			CustomDocumentReaderWidget = ReaderWidget;
			return;
		}
	}
	// WBP-authoritative: programmatic fallback tree removed.
}

void UCWHUDRootWidget::RefreshInventory(
	const FCWInventoryScreenViewModel& ViewModel,
	bool bShow, float ViewW, float ViewH, float S)
{
	if (CustomInventoryScreenWidget && InventoryController)
	{
		bLastInventoryVisible = bShow;
		bLastInventoryUMGActive = bShow;
		CustomInventoryScreenWidget->SetVisibility(bShow
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (!bShow)
		{
			LastInventorySelectedName.Empty();
		}
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

void UCWHUDRootWidget::RefreshDocument(const FCWDocumentViewModel& ViewModel,
	float ViewW, float ViewH, float S)
{
	if (CustomDocumentReaderWidget)
	{
		bLastDocumentVisible = ViewModel.bVisible;
		bLastDocumentUMGActive = ViewModel.bVisible;
		CustomDocumentReaderWidget->ApplyViewModel(ViewModel);
		if (!ViewModel.bVisible)
		{
			LastDocumentTitle.Empty();
			LastDocumentBodyPreview.Empty();
			bLastDocumentThreat = false;
		}
		else
		{
			LastDocumentTitle = ViewModel.TitleText.ToString();
			LastDocumentBodyPreview = ViewModel.BodyText.ToString().Left(160);
			bLastDocumentThreat = ViewModel.bShowThreat;
		}
		return;
	}
	(void)ViewW; (void)ViewH; (void)S;
}

void UCWHUDRootWidget::HandleDocumentReaderAction(ECWDocumentAction Action)
{
	if (Action == ECWDocumentAction::Close && DocumentController)
	{
		DocumentController->RequestClose();
	}
}
