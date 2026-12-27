// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDRootWidget.h"

#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/CWLog.h"
#include "Core/CWProjectSettings.h"
#include "UI/CWTradeController.h"
#include "UI/CWTradeWidget.h"

void UCWHUDRootWidget::BuildTrade()
{
	if (CustomTradeWidget || !ModalLayer)
	{
		return;
	}

	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	TSubclassOf<UCWTradeWidget> TradeClass = Settings ? Settings->ResolveTradeWidgetClass() : nullptr;
	if (!TradeClass)
	{
		return;
	}

	if (UCWTradeWidget* Created = CreateWidget<UCWTradeWidget>(this, TradeClass))
	{
		CustomTradeWidget = Created;
		if (UCanvasPanelSlot* TradeSlot = ModalLayer->AddChildToCanvas(CustomTradeWidget))
		{
			TradeSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			TradeSlot->SetOffsets(FMargin(0.0f));
			TradeSlot->SetZOrder(24);
		}
		CustomTradeWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (TradeController)
		{
			TradeController->BindTradeWidget(CustomTradeWidget);
		}
		UE_LOG(LogCW, Log, TEXT("[CWUMG] 已挂载交易/以物易物 WBP 资产：%s"), *TradeClass->GetPathName());
	}
}
