// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWQuestLogWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/CWLog.h"

UCWQuestLogWidget::UCWQuestLogWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWQuestLogWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (DossierHeader)
	{
		DossierHeader->OnTabSelected.AddUniqueDynamic(this, &UCWQuestLogWidget::HandleDossierTabSelected);
		DossierHeader->OnCloseClicked.AddUniqueDynamic(this, &UCWQuestLogWidget::HandleCloseClicked);
	}
	CollectCardWidgets();
}

void UCWQuestLogWidget::HandleDossierTabSelected(ECWDossierTab SelectedTab)
{
	switch (SelectedTab)
	{
	case ECWDossierTab::Inventory:
		OnQuestLogAction.Broadcast(ECWQuestLogAction::OpenInventory, NAME_None);
		break;
	case ECWDossierTab::Character:
		OnQuestLogAction.Broadcast(ECWQuestLogAction::OpenCharacterSheet, NAME_None);
		break;
	case ECWDossierTab::Map:
		OnQuestLogAction.Broadcast(ECWQuestLogAction::OpenMap, NAME_None);
		break;
	default:
		break;
	}
}

void UCWQuestLogWidget::HandleCloseClicked()
{
	OnQuestLogAction.Broadcast(ECWQuestLogAction::Close, NAME_None);
}

void UCWQuestLogWidget::CollectCardWidgets()
{
	QuestCardWidgets.Reset();
	QuestCardTitles.Reset();
	QuestCardLifecycles.Reset();
	QuestCardEpochs.Reset();
	QuestCardObjectives.Reset();
	if (!WidgetTree)
	{
		return;
	}

	auto FindWidget = [this](const FString& WidgetName) -> UWidget*
	{
		return WidgetTree->FindWidget(FName(*WidgetName));
	};

	for (int32 CardIdx = 0; CardIdx < MaxQuestCards; ++CardIdx)
	{
		UWidget* Card = FindWidget(FString::Printf(TEXT("QuestCard%d"), CardIdx));
		if (!Card)
		{
			continue;
		}
		QuestCardWidgets.Add(Card);
		QuestCardTitles.Add(Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("QuestCard%dTitle"), CardIdx))));
		QuestCardLifecycles.Add(Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("QuestCard%dLifecycle"), CardIdx))));
		UTextBlock* EpochBlock = Cast<UTextBlock>(FindWidget(FString::Printf(TEXT("QuestCard%dEpoch"), CardIdx)));
		if (EpochBlock)
		{
			EpochBlock->SetAutoWrapText(true);
		}
		QuestCardEpochs.Add(EpochBlock);
		for (int32 ObjIdx = 0; ObjIdx < MaxObjectivesPerCard; ++ObjIdx)
		{
			UTextBlock* ObjBlock = Cast<UTextBlock>(FindWidget(
				FString::Printf(TEXT("QuestCard%dObj%d"), CardIdx, ObjIdx)));
			if (ObjBlock)
			{
				ObjBlock->SetAutoWrapText(true);
			}
			QuestCardObjectives.Add(ObjBlock);
		}
	}

	// 运行时将 WBP 中的双列网格/行容器重排为单列满宽纵向列表，避免改动二进制 .uasset
	if (QuestListBox && QuestCardWidgets.Num() > 0)
	{
		TSet<UPanelWidget*> OldContainers;
		bool bNeedsReparent = false;
		for (UWidget* Card : QuestCardWidgets)
		{
			if (Card && Card->GetParent() && Card->GetParent() != QuestListBox)
			{
				OldContainers.Add(Card->GetParent());
				bNeedsReparent = true;
			}
		}

		if (bNeedsReparent)
		{
			for (UWidget* Card : QuestCardWidgets)
			{
				if (Card && Card->GetParent() && Card->GetParent() != QuestListBox)
				{
					Card->RemoveFromParent();
				}
			}

			// 清理已清空的旧双列行容器（最多向上清理两层，保留 QuestListBox 与 QuestListScroll）
			for (UPanelWidget* Container : OldContainers)
			{
				UPanelWidget* Cur = Container;
				for (int32 Depth = 0; Depth < 2 && Cur && Cur != QuestListBox && Cur != QuestListScroll; ++Depth)
				{
					if (Cur->GetChildrenCount() == 0)
					{
						UPanelWidget* NextParent = Cur->GetParent();
						Cur->RemoveFromParent();
						Cur = NextParent;
					}
					else
					{
						break;
					}
				}
			}

			for (UWidget* Card : QuestCardWidgets)
			{
				if (!Card)
				{
					continue;
				}
				if (Card->GetParent() == QuestListBox)
				{
					Card->RemoveFromParent();
				}
				if (UVerticalBoxSlot* VSlot = QuestListBox->AddChildToVerticalBox(Card))
				{
					VSlot->SetHorizontalAlignment(HAlign_Fill);
					VSlot->SetVerticalAlignment(VAlign_Top);
					VSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
					VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
				}
			}

			UE_LOG(LogCW, Log, TEXT("[QuestLog] Reparented %d quest cards into single-column QuestListBox."), QuestCardWidgets.Num());
		}
		else
		{
			for (UWidget* Card : QuestCardWidgets)
			{
				if (Card)
				{
					if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Card->Slot))
					{
						VSlot->SetHorizontalAlignment(HAlign_Fill);
						VSlot->SetVerticalAlignment(VAlign_Top);
						VSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
						VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
					}
				}
			}
		}
	}
}

void UCWQuestLogWidget::ApplyViewModel(const FCWQuestLogViewModel& ViewModel)
{
	SetVisibility(ViewModel.bVisible
		? ESlateVisibility::SelfHitTestInvisible
		: ESlateVisibility::Collapsed);

	if (!ViewModel.bVisible)
	{
		bWasVisible = false;
		return;
	}

	if (!bWasVisible)
	{
		if (QuestListScroll)
		{
			QuestListScroll->ScrollToStart();
		}
		if (Anim_OpenFade)
		{
			PlayAnimation(Anim_OpenFade);
		}
	}
	bWasVisible = true;

	if (DossierHeader)
	{
		DossierHeader->ApplyHeader(ViewModel.BrandText, ECWDossierTab::QuestLog,
			ViewModel.StatusText, ViewModel.StatusColor, FText::FromString(TEXT("✕ 关闭")));
	}

	if (TitleText)
	{
		TitleText->SetText(ViewModel.TitleText);
	}
	if (SubtitleText)
	{
		SubtitleText->SetText(ViewModel.SubtitleText);
	}
	if (EmptyText)
	{
		EmptyText->SetText(ViewModel.EmptyText);
		EmptyText->SetVisibility(ViewModel.bShowEmpty
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (FooterText)
	{
		FooterText->SetText(ViewModel.FooterText);
	}

	int32 VisibleCards = 0;
	for (const FCWQuestLogRowViewModel& Row : ViewModel.Rows)
	{
		if (!Row.bVisible)
		{
			continue;
		}
		if (!QuestCardWidgets.IsValidIndex(VisibleCards))
		{
			break;
		}

		QuestCardWidgets[VisibleCards]->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UTextBlock* CardTitle = QuestCardTitles.IsValidIndex(VisibleCards)
			? QuestCardTitles[VisibleCards].Get() : nullptr)
		{
			CardTitle->SetText(Row.Title);
			CardTitle->SetColorAndOpacity(FSlateColor(Row.TitleColor));
		}
		if (UTextBlock* CardLifecycle = QuestCardLifecycles.IsValidIndex(VisibleCards)
			? QuestCardLifecycles[VisibleCards].Get() : nullptr)
		{
			CardLifecycle->SetText(Row.LifecycleText);
			CardLifecycle->SetColorAndOpacity(FSlateColor(Row.LifecycleColor));
		}
		if (UTextBlock* CardEpoch = QuestCardEpochs.IsValidIndex(VisibleCards)
			? QuestCardEpochs[VisibleCards].Get() : nullptr)
		{
			CardEpoch->SetText(Row.EpochText);
			CardEpoch->SetVisibility(Row.EpochText.IsEmpty()
				? ESlateVisibility::Collapsed
				: ESlateVisibility::SelfHitTestInvisible);
		}

		int32 VisibleObjectives = 0;
		for (const FCWQuestLogObjectiveViewModel& Obj : Row.Objectives)
		{
			if (!Obj.bVisible)
			{
				continue;
			}
			if (VisibleObjectives >= MaxObjectivesPerCard)
			{
				break;
			}
			const int32 FlatIdx = VisibleCards * MaxObjectivesPerCard + VisibleObjectives;
			if (UTextBlock* ObjectiveText = QuestCardObjectives.IsValidIndex(FlatIdx)
				? QuestCardObjectives[FlatIdx].Get() : nullptr)
			{
				ObjectiveText->SetText(Obj.Text);
				ObjectiveText->SetColorAndOpacity(FSlateColor(Obj.TextColor));
				ObjectiveText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			}
			++VisibleObjectives;
		}
		for (int32 ObjIdx = VisibleObjectives; ObjIdx < MaxObjectivesPerCard; ++ObjIdx)
		{
			const int32 FlatIdx = VisibleCards * MaxObjectivesPerCard + ObjIdx;
			if (UTextBlock* ObjectiveText = QuestCardObjectives.IsValidIndex(FlatIdx)
				? QuestCardObjectives[FlatIdx].Get() : nullptr)
			{
				ObjectiveText->SetVisibility(ESlateVisibility::Collapsed);
			}
		}

		++VisibleCards;
	}

	for (int32 CardIdx = VisibleCards; CardIdx < QuestCardWidgets.Num(); ++CardIdx)
	{
		if (QuestCardWidgets[CardIdx])
		{
			QuestCardWidgets[CardIdx]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
