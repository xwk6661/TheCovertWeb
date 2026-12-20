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

	auto AddFill = [this](UCanvasPanel* Parent, UWidget* Child)
	{
		if (!Parent || !Child)
		{
			return;
		}
		if (UCanvasPanelSlot* FillSlot = Parent->AddChildToCanvas(Child))
		{
			FillSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			FillSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			FillSlot->SetOffsets(FMargin(0.0f));
		}
	};

	QuestLogScrim = MakeImage(TEXT("QuestLogScrim"), CWUITheme::ScreenScrim);
	AddFill(ModalLayer, QuestLogScrim);

	QuestLogPanel = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("QuestLogPanel"));
	QuestLogPanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	AddToPanel(ModalLayer, QuestLogPanel, FAnchors(0.5f, 0.5f, 0.5f, 0.5f),
		FVector2D(0.5f, 0.5f), FVector2D::ZeroVector, FVector2D(780.0f, 540.0f));

	QuestLogPanelBg = MakeImage(TEXT("QuestLogPanelBg"), CWUITheme::FallbackPanelBg);
	AddFill(QuestLogPanel, QuestLogPanelBg);

	QuestLogHeaderBg = MakeImage(TEXT("QuestLogHeaderBg"), CWUITheme::FallbackCardBg);
	AddToPanel(QuestLogPanel, QuestLogHeaderBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(24.0f, 28.0f), FVector2D(0.0f, 46.0f));

	QuestLogSubBg = MakeImage(TEXT("QuestLogSubBg"), CWUITheme::FallbackSubBg);
	AddToPanel(QuestLogPanel, QuestLogSubBg, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(24.0f, 82.0f), FVector2D(0.0f, 0.0f));

	QuestLogTitle = MakeText(TEXT("QuestLogTitle"), 22, CWUITheme::GoldTitle);
	QuestLogTitle->SetText(FText::FromString(TEXT("因果任务图谱")));
	AddToPanel(QuestLogPanel, QuestLogTitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(38.0f, 40.0f), FVector2D(360.0f, 30.0f));

	QuestLogSubtitle = MakeText(TEXT("QuestLogSubtitle"), 11, CWUITheme::TextMuted);
	QuestLogSubtitle->SetText(FText::FromString(TEXT("Dynamic Quest Web")));
	QuestLogSubtitle->SetJustification(ETextJustify::Right);
	AddToPanel(QuestLogPanel, QuestLogSubtitle, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(400.0f, 46.0f), FVector2D(280.0f, 20.0f));

	QuestLogScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("QuestLogScroll"));
	QuestLogScroll->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	QuestLogScroll->SetScrollBarVisibility(ESlateVisibility::Visible);
	AddToPanel(QuestLogPanel, QuestLogScroll, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(38.0f, 94.0f), FVector2D(-76.0f, -148.0f));

	QuestLogList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("QuestLogList"));
	QuestLogList->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	QuestLogScroll->AddChild(QuestLogList);

	QuestLogEmpty = MakeText(TEXT("QuestLogEmpty"), 13, CWUITheme::TextMuted);
	QuestLogEmpty->SetText(FText::FromString(TEXT("当前没有可追踪的任务。")));
	QuestLogEmpty->SetVisibility(ESlateVisibility::Collapsed);
	QuestLogList->AddChildToVerticalBox(QuestLogEmpty);

	constexpr int32 RowPoolSize = 12;
	constexpr int32 ObjectivePoolSize = 4;
	QuestLogRows.Reserve(RowPoolSize);
	for (int32 RowIndex = 0; RowIndex < RowPoolSize; ++RowIndex)
	{
		FQuestLogRowWidgets Row;
		Row.RootSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
			*FString::Printf(TEXT("QuestLogRowSize_%d"), RowIndex));
		Row.RootSize->SetHeightOverride(76.0f);
		Row.RootSize->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* RowSlot = QuestLogList->AddChildToVerticalBox(Row.RootSize))
		{
			RowSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
		}

		Row.Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),
			*FString::Printf(TEXT("QuestLogRowCanvas_%d"), RowIndex));
		Row.Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		Row.RootSize->SetContent(Row.Canvas);

		Row.CardBg = MakeImage(*FString::Printf(TEXT("QuestLogRowBg_%d"), RowIndex), CWUITheme::FallbackCardBg);
		AddFill(Row.Canvas, Row.CardBg);

		Row.QuestIcon = MakeImage(*FString::Printf(TEXT("QuestLogRowIcon_%d"), RowIndex), CWUITheme::GoldTitle);
		Row.QuestIcon->SetVisibility(ESlateVisibility::Collapsed);
		AddToPanel(Row.Canvas, Row.QuestIcon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(10.0f, 7.0f), FVector2D(20.0f, 20.0f));

		Row.Title = MakeText(*FString::Printf(TEXT("QuestLogRowTitle_%d"), RowIndex), 16, CWUITheme::GoldTitle);
		AddToPanel(Row.Canvas, Row.Title, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(36.0f, 7.0f), FVector2D(520.0f, 24.0f));

		Row.Epoch = MakeText(*FString::Printf(TEXT("QuestLogRowEpoch_%d"), RowIndex), 11, CWUITheme::TextMuted);
		AddToPanel(Row.Canvas, Row.Epoch, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
			FVector2D(0.0f, 0.0f), FVector2D(180.0f, 11.0f), FVector2D::ZeroVector, true);

		Row.Pill = MakeBorder(*FString::Printf(TEXT("QuestLogRowPill_%d"), RowIndex),
			CWUITheme::ObsidianPanelBg, FMargin(8.0f, 2.0f));
		AddToPanel(Row.Canvas, Row.Pill, FAnchors(1.0f, 0.0f, 1.0f, 0.0f),
			FVector2D(1.0f, 0.0f), FVector2D(-12.0f, 8.0f), FVector2D::ZeroVector, true);

		Row.PillText = MakeText(*FString::Printf(TEXT("QuestLogRowPillText_%d"), RowIndex), 11, CWUITheme::CyanAccent);
		Row.PillText->SetJustification(ETextJustify::Center);
		Row.Pill->SetContent(Row.PillText);

		Row.Objectives.Reserve(ObjectivePoolSize);
		for (int32 ObjIndex = 0; ObjIndex < ObjectivePoolSize; ++ObjIndex)
		{
			FQuestLogObjectiveWidgets Obj;
			Obj.Icon = MakeImage(*FString::Printf(TEXT("QuestLogObjIcon_%d_%d"), RowIndex, ObjIndex),
				CWUITheme::TextPrimary);
			Obj.Icon->SetVisibility(ESlateVisibility::Collapsed);
			AddToPanel(Row.Canvas, Obj.Icon, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
				FVector2D(0.0f, 0.0f), FVector2D(24.0f, 0.0f), FVector2D(15.0f, 15.0f));

			Obj.Text = MakeText(*FString::Printf(TEXT("QuestLogObjText_%d_%d"), RowIndex, ObjIndex),
				12, CWUITheme::TextPrimary);
			Obj.Text->SetClipping(EWidgetClipping::ClipToBounds);
			AddToPanel(Row.Canvas, Obj.Text, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
				FVector2D(0.0f, 0.0f), FVector2D(46.0f, 0.0f), FVector2D(400.0f, 18.0f));
			Row.Objectives.Add(Obj);
		}

		QuestLogRows.Add(Row);
	}

	QuestLogFooter = MakeText(TEXT("QuestLogFooter"), 12, CWUITheme::TextSecondary);
	QuestLogFooter->SetText(FText::FromString(TEXT("[J / Esc] 关闭任务日志")));
	AddToPanel(QuestLogPanel, QuestLogFooter, FAnchors(0.0f, 0.0f, 0.0f, 0.0f),
		FVector2D(0.0f, 0.0f), FVector2D(30.0f, 500.0f), FVector2D(320.0f, 20.0f));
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

	if (!ModalLayer || !QuestLogScrim || !QuestLogPanel || !QuestLogScroll || !QuestLogList)
	{
		return;
	}

	const bool bWasVisible = bLastQuestLogVisible;
	const bool bShow = ViewModel.bVisible;
	bLastQuestLogVisible = bShow;
	bLastQuestLogUMGActive = bShow;
	QuestLogScrim->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	QuestLogPanel->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShow)
	{
		LastQuestLogQuestCount = 0;
		LastQuestLogObjectiveCount = 0;
		return;
	}

	QuestLogTitle->SetText(ViewModel.TitleText);
	QuestLogSubtitle->SetText(ViewModel.SubtitleText);
	QuestLogEmpty->SetText(ViewModel.EmptyText);
	QuestLogFooter->SetText(ViewModel.FooterText);

	const float ModalW = FMath::Min(780.0f * S, FMath::Max(320.0f * S, ViewW - 80.0f * S));
	const float ModalH = FMath::Min(540.0f * S, FMath::Max(260.0f * S, ViewH - 80.0f * S));
	SetSlotPosSize(QuestLogPanel, FVector2D::ZeroVector, FVector2D(ModalW, ModalH));

	const FCWModalChromeLayout L = FCWModalChromeLayout::Build(
		0.0f, 0.0f, ModalW, ModalH, 46.0f, 26.0f, 24.0f, 40.0f, S);

	SetSlotPosSize(QuestLogHeaderBg, FVector2D(L.BannerX, L.BannerY), FVector2D(L.BannerW, L.BannerH));
	SetSlotPosSize(QuestLogSubBg, FVector2D(L.ContentX, L.ContentY), FVector2D(L.ContentW, L.ContentH));
	SetSlotPosSize(QuestLogTitle, FVector2D(L.HeaderLeftX, L.BannerY + 10.0f * S),
		FVector2D(FMath::Min(360.0f * S, L.BannerW * 0.55f), 30.0f * S));
	SetSlotPosSize(QuestLogSubtitle, FVector2D(L.HeaderRightX - 280.0f * S, L.BannerY + 16.0f * S),
		FVector2D(280.0f * S, 20.0f * S));

	const float ScrollW = FMath::Max(180.0f * S, L.ContentW - 20.0f * S);
	const float ScrollH = FMath::Max(100.0f * S, L.ContentH - 26.0f * S);
	SetSlotPosSize(QuestLogScroll, FVector2D(L.ContentX + 10.0f * S, L.ContentY + 12.0f * S),
		FVector2D(ScrollW, ScrollH));
	SetSlotPosSize(QuestLogFooter, FVector2D(L.ContentX + 4.0f * S, L.FooterY),
		FVector2D(320.0f * S, 20.0f * S));

	SetFontSize(QuestLogTitle, 22.0f * S);
	SetFontSize(QuestLogSubtitle, 11.0f * S);
	SetFontSize(QuestLogFooter, 12.0f * S);
	SetFontSize(QuestLogEmpty, 13.0f * S);

	FString Signature = FString::Printf(TEXT("%d|%.3f|%.1f|%.1f|%s|%s|%s|%s"),
		ViewModel.Rows.Num(), S, ModalW, ModalH,
		*ViewModel.TitleText.ToString(), *ViewModel.SubtitleText.ToString(),
		*ViewModel.EmptyText.ToString(), *ViewModel.FooterText.ToString());
	LastQuestLogObjectiveCount = 0;
	for (const FCWQuestLogRowViewModel& Row : ViewModel.Rows)
	{
		Signature += FString::Printf(TEXT("|%s:%s:%s:%s"),
			*Row.Title.ToString(), *Row.IconAssetId.ToString(),
			*Row.EpochText.ToString(), *Row.LifecycleText.ToString());
		for (const FCWQuestLogObjectiveViewModel& Objective : Row.Objectives)
		{
			++LastQuestLogObjectiveCount;
			Signature += FString::Printf(TEXT(":%s:%s"),
				*Objective.Text.ToString(), *Objective.IconAssetId.ToString());
		}
	}
	LastQuestLogQuestCount = ViewModel.Rows.Num();

	const bool bNeedsRebuild = Signature != LastQuestLogSignature
		|| !FMath::IsNearlyEqual(LastQuestLogScale, S, 0.001f)
		|| QuestLogRows.Num() == 0;

	if (!bWasVisible)
	{
		QuestLogScroll->ScrollToStart();
	}
	QuestLogEmpty->SetVisibility(ViewModel.bShowEmpty
		? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	if (!bNeedsRebuild)
	{
		return;
	}

	const float CardW = FMath::Max(220.0f * S, L.ContentW - 44.0f * S);
	for (int32 RowIndex = 0; RowIndex < QuestLogRows.Num(); ++RowIndex)
	{
		FQuestLogRowWidgets& Row = QuestLogRows[RowIndex];
		if (!ViewModel.Rows.IsValidIndex(RowIndex))
		{
			Row.ObjectiveCount = 0;
			Row.RootSize->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}

		const FCWQuestLogRowViewModel& RowModel = ViewModel.Rows[RowIndex];
		const FString Title = RowModel.Title.ToString();
		const bool bHasIcon = ApplyTextureOrTint(Row.QuestIcon, RowModel.IconAssetId, CWUITheme::GoldTitle);
		Row.QuestIcon->SetVisibility(bHasIcon ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

		const FString TitleLine = bHasIcon ? Title : FString::Printf(TEXT("◆ %s"), *Title);
		Row.Title->SetText(FText::FromString(TitleLine));
		SetTextColor(Row.Title, RowModel.TitleColor);
		SetFontSize(Row.Title, 16.0f * S);

		const float TitleX = (bHasIcon ? 36.0f : 12.0f) * S;
		SetSlotPosSize(Row.Title, FVector2D(TitleX, 7.0f * S),
			FVector2D(FMath::Max(80.0f * S, CardW - TitleX - 100.0f * S), 24.0f * S));

		Row.Epoch->SetText(RowModel.EpochText);
		SetTextColor(Row.Epoch, CWUITheme::TextMuted);
		SetFontSize(Row.Epoch, 11.0f * S);
		const float EpochX = FMath::Min(TitleX + EstimateTextWidth(TitleLine, 16.0f * S) + 10.0f * S,
			FMath::Max(TitleX, CardW - 120.0f * S));
		SetSlotPosSize(Row.Epoch, FVector2D(EpochX, 11.0f * S), FVector2D(110.0f * S, 18.0f * S));

		Row.Pill->SetBrushColor(CWUITheme::ObsidianPanelBg);
		Row.Pill->SetPadding(FMargin(8.0f * S, 2.0f * S));
		Row.PillText->SetText(RowModel.LifecycleText);
		SetTextColor(Row.PillText, RowModel.LifecycleColor);
		SetFontSize(Row.PillText, 11.0f * S);

		const int32 ObjCount = FMath::Min(RowModel.Objectives.Num(), Row.Objectives.Num());
		Row.ObjectiveCount = ObjCount;
		Row.RootSize->SetHeightOverride(34.0f * S + ObjCount * 21.0f * S + 6.0f * S);
		if (UVerticalBoxSlot* RowSlot = Cast<UVerticalBoxSlot>(Row.RootSize->Slot))
		{
			RowSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f * S));
		}

		for (int32 ObjIndex = 0; ObjIndex < Row.Objectives.Num(); ++ObjIndex)
		{
			FQuestLogObjectiveWidgets& ObjWidgets = Row.Objectives[ObjIndex];
			if (!RowModel.Objectives.IsValidIndex(ObjIndex))
			{
				ObjWidgets.Icon->SetVisibility(ESlateVisibility::Collapsed);
				ObjWidgets.Text->SetVisibility(ESlateVisibility::Collapsed);
				continue;
			}

			const FCWQuestLogObjectiveViewModel& Objective = RowModel.Objectives[ObjIndex];
			const bool bObjIcon = ApplyTextureOrTint(
				ObjWidgets.Icon, Objective.IconAssetId, Objective.TextColor);
			ObjWidgets.Icon->SetVisibility(bObjIcon ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

			const float ObjY = (34.0f + ObjIndex * 21.0f) * S;
			const float ObjX = (bObjIcon ? 46.0f : 26.0f) * S;
			SetSlotPosSize(ObjWidgets.Icon, FVector2D(24.0f * S, ObjY + 1.0f * S), FVector2D(15.0f * S, 15.0f * S));
			SetSlotPosSize(ObjWidgets.Text, FVector2D(ObjX, ObjY),
				FVector2D(FMath::Max(80.0f * S, CardW - ObjX - 12.0f * S), 18.0f * S));
			ObjWidgets.Text->SetText(Objective.Text);
			ObjWidgets.Text->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
			SetTextColor(ObjWidgets.Text, Objective.TextColor);
			SetFontSize(ObjWidgets.Text, 12.0f * S);
			ObjWidgets.Text->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}

		Row.RootSize->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}

	for (int32 RowIndex = ViewModel.Rows.Num(); RowIndex < QuestLogRows.Num(); ++RowIndex)
	{
		QuestLogRows[RowIndex].RootSize->SetVisibility(ESlateVisibility::Collapsed);
	}

	LastQuestLogSignature = Signature;
	LastQuestLogScale = S;
}
