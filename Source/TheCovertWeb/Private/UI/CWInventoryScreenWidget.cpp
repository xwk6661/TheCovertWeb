#include "UI/CWInventoryScreenWidget.h"

#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "UI/CWDossierHeaderWidget.h"
#include "UI/CWInventorySlotWidget.h"
#include "UI/CWUIKitSubsystem.h"
#include "UI/CWUITheme.h"

namespace
{
	FLinearColor RarityColor(ECWInventoryRarityTone Tone)
	{
		switch (Tone)
		{
		case ECWInventoryRarityTone::KeyItem:  return FLinearColor(0.80f, 0.63f, 0.28f, 1.0f);
		case ECWInventoryRarityTone::Rare:     return FLinearColor(0.30f, 0.56f, 0.74f, 1.0f);
		case ECWInventoryRarityTone::Uncommon: return FLinearColor(0.24f, 0.58f, 0.38f, 1.0f);
		default:                              return CWUITheme::TextPrimary;
		}
	}
}

UCWInventoryScreenWidget::UCWInventoryScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWInventoryScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	FilterButtons = { FilterButton0, FilterButton1, FilterButton2, FilterButton3, FilterButton4 };
	FilterTexts = { FilterText0, FilterText1, FilterText2, FilterText3, FilterText4 };
	FilterIcons = { FilterIcon0, FilterIcon1, FilterIcon2, FilterIcon3, FilterIcon4 };

	if (DossierHeader)
	{
		DossierHeader->OnTabSelected.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleDossierTabSelected);
		DossierHeader->OnCloseClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleCloseClicked);
	}
	if (FilterButtons.IsValidIndex(0) && FilterButtons[0])
	{
		FilterButtons[0]->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleFilter0Clicked);
	}
	if (FilterButtons.IsValidIndex(1) && FilterButtons[1])
	{
		FilterButtons[1]->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleFilter1Clicked);
	}
	if (FilterButtons.IsValidIndex(2) && FilterButtons[2])
	{
		FilterButtons[2]->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleFilter2Clicked);
	}
	if (FilterButtons.IsValidIndex(3) && FilterButtons[3])
	{
		FilterButtons[3]->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleFilter3Clicked);
	}
	if (FilterButtons.IsValidIndex(4) && FilterButtons[4])
	{
		FilterButtons[4]->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleFilter4Clicked);
	}
	if (UseButton)
	{
		UseButton->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleUseClicked);
	}
	if (DropButton)
	{
		DropButton->OnClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleDropClicked);
	}
	if (InspectorIcon)
	{
		DefaultInspectorIconBrush = InspectorIcon->GetBrush();
		DefaultInspectorIconVisibility = InspectorIcon->GetVisibility();
		bInspectorIconCached = true;
	}

	SlotWidgets.Reset();
	if (SlotGrid)
	{
		for (UWidget* ChildWidget : SlotGrid->GetAllChildren())
		{
			if (!ChildWidget)
			{
				continue;
			}
			if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(ChildWidget->Slot))
			{
				VSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
				VSlot->SetHorizontalAlignment(HAlign_Fill);
				VSlot->SetVerticalAlignment(VAlign_Top);
				VSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 2.0f));
			}
			UCWInventorySlotWidget* SlotWidget = Cast<UCWInventorySlotWidget>(ChildWidget);
			if (SlotWidget)
			{
				SlotWidget->OnSlotClicked.AddUniqueDynamic(this, &UCWInventoryScreenWidget::HandleSlotClicked);
				SlotWidgets.Add(SlotWidget);
			}
		}
	}
}

void UCWInventoryScreenWidget::ApplyViewModel(const FCWInventoryScreenViewModel& ViewModel)
{
	if (DossierHeader)
	{
		DossierHeader->ApplyHeader(
			FText::FromString(TEXT("THE COVERT WEB // 行囊")),
			ECWDossierTab::Inventory,
			ViewModel.Wealth.Text,
			ViewModel.Wealth.bOverweight ? CWUITheme::VitalDanger : CWUITheme::GoldTitle,
			FText::FromString(TEXT("关闭")));
	}

	for (int32 FilterIndex = 0; FilterIndex < 5; ++FilterIndex)
	{
		const bool bHasFilter = ViewModel.Filters.IsValidIndex(FilterIndex);
		const bool bSelected = bHasFilter && ViewModel.Filters[FilterIndex].bSelected;
		if (FilterTexts.IsValidIndex(FilterIndex) && FilterTexts[FilterIndex])
		{
			if (bHasFilter && !ViewModel.Filters[FilterIndex].Label.IsEmpty())
			{
				FilterTexts[FilterIndex]->SetText(ViewModel.Filters[FilterIndex].Label);
			}
			FilterTexts[FilterIndex]->SetColorAndOpacity(FSlateColor(
				bSelected ? CWUITheme::GoldTitle : CWUITheme::TextSecondary));
		}
		if (bHasFilter && !ViewModel.Filters[FilterIndex].IconAssetId.IsNone()
			&& FilterIcons.IsValidIndex(FilterIndex) && FilterIcons[FilterIndex])
		{
			ApplyIcon(
				FilterIcons[FilterIndex],
				ViewModel.Filters[FilterIndex].IconAssetId,
				FilterIcons[FilterIndex]->GetBrush(),
				FilterIcons[FilterIndex]->GetVisibility(),
				true);
		}
		if (FilterButtons.IsValidIndex(FilterIndex) && FilterButtons[FilterIndex])
		{
			FilterButtons[FilterIndex]->SetBackgroundColor(bSelected
				? FLinearColor(1.0f, 0.82f, 0.42f, 1.0f)
				: FLinearColor(0.62f, 0.68f, 0.78f, 1.0f));
		}
	}

	if (ViewModel.ActiveFilterIndex != LastFilterIndex)
	{
		LastFilterIndex = ViewModel.ActiveFilterIndex;
		if (SlotScroll)
		{
			SlotScroll->ScrollToStart();
		}
	}

	const FCWInventorySlotViewModel HiddenSlot;
	for (int32 SlotIndex = 0; SlotIndex < SlotWidgets.Num(); ++SlotIndex)
	{
		if (UCWInventorySlotWidget* SlotWidget = SlotWidgets[SlotIndex])
		{
			SlotWidget->ApplyViewModel(
				ViewModel.Slots.IsValidIndex(SlotIndex) ? ViewModel.Slots[SlotIndex] : HiddenSlot);
		}
	}

	const FCWInventoryInspectorViewModel& Inspector = ViewModel.Inspector;
	ApplyIcon(InspectorIcon, Inspector.IconAssetId, DefaultInspectorIconBrush,
		DefaultInspectorIconVisibility, bInspectorIconCached);

	if (InspectorName)
	{
		InspectorName->SetText(Inspector.NameText);
		InspectorName->SetColorAndOpacity(FSlateColor(
			Inspector.bHasSelection
				? RarityColor(Inspector.RarityTone)
				: CWUITheme::TextSecondary));
	}
	if (InspectorMeta)
	{
		InspectorMeta->SetText(Inspector.MetaText);
	}
	if (InspectorStolen)
	{
		InspectorStolen->SetText(Inspector.StolenText);
		InspectorStolen->SetVisibility(Inspector.bShowStolen
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (InspectorStats)
	{
		InspectorStats->SetText(Inspector.StatsText);
	}
	if (InspectorDescTitle)
	{
		InspectorDescTitle->SetVisibility(Inspector.bShowDescriptionTitle
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (InspectorDesc)
	{
		InspectorDesc->SetText(Inspector.DescriptionText);
	}
	if (UseButton)
	{
		UseButton->SetVisibility(Inspector.bShowUseButton
			? ESlateVisibility::Visible
			: ESlateVisibility::Collapsed);
	}
	if (UseButtonText)
	{
		UseButtonText->SetText(Inspector.UseButtonText);
	}
	if (DropButton)
	{
		DropButton->SetVisibility(Inspector.bShowDropButton
			? ESlateVisibility::Visible
			: ESlateVisibility::Collapsed);
	}
}

void UCWInventoryScreenWidget::ApplyIcon(
	UImage* Image,
	FName AssetId,
	const FSlateBrush& DefaultBrush,
	ESlateVisibility DefaultVisibility,
	bool bHasDefaultBrush) const
{
	if (!Image)
	{
		return;
	}

	UTexture2D* Texture = nullptr;
	if (!AssetId.IsNone())
	{
		if (UCWUIKitSubsystem* Kit = UCWUIKitSubsystem::Get(this))
		{
			Texture = Kit->Resolve(AssetId);
		}
	}
	if (Texture)
	{
		FSlateBrush Brush = Image->GetBrush();
		Brush.SetResourceObject(Texture);
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.ImageType = ESlateBrushImageType::FullColor;
		Brush.Tiling = ESlateBrushTileType::NoTile;
		Brush.Mirroring = ESlateBrushMirrorType::NoMirror;
		Brush.TintColor = FSlateColor(FLinearColor::White);
		if (Brush.ImageSize.X <= 0.0f || Brush.ImageSize.Y <= 0.0f)
		{
			Brush.ImageSize = FVector2D(
				static_cast<float>(FMath::Max(1, Texture->GetSizeX())),
				static_cast<float>(FMath::Max(1, Texture->GetSizeY())));
		}
		Image->SetBrush(Brush);
		Image->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	else if (bHasDefaultBrush)
	{
		Image->SetBrush(DefaultBrush);
		Image->SetVisibility(DefaultVisibility);
	}
}

void UCWInventoryScreenWidget::EmitAction(ECWInventoryAction Action, int32 Value)
{
	OnInventoryAction.Broadcast(Action, Value);
}

void UCWInventoryScreenWidget::HandleDossierTabSelected(ECWDossierTab SelectedTab)
{
	if (SelectedTab == ECWDossierTab::Character)
	{
		EmitAction(ECWInventoryAction::OpenCharacterSheet, 0);
	}
	else if (SelectedTab == ECWDossierTab::QuestLog)
	{
		EmitAction(ECWInventoryAction::OpenQuestLog, 0);
	}
	else if (SelectedTab == ECWDossierTab::Map)
	{
		EmitAction(ECWInventoryAction::OpenMap, 0);
	}
}

void UCWInventoryScreenWidget::HandleCloseClicked()
{
	EmitAction(ECWInventoryAction::Close, 0);
}

void UCWInventoryScreenWidget::HandleCharacterTabClicked()
{
	EmitAction(ECWInventoryAction::OpenCharacterSheet, 0);
}

void UCWInventoryScreenWidget::HandleFilter0Clicked()
{
	EmitAction(ECWInventoryAction::SetFilter, 0);
}

void UCWInventoryScreenWidget::HandleFilter1Clicked()
{
	EmitAction(ECWInventoryAction::SetFilter, 1);
}

void UCWInventoryScreenWidget::HandleFilter2Clicked()
{
	EmitAction(ECWInventoryAction::SetFilter, 2);
}

void UCWInventoryScreenWidget::HandleFilter3Clicked()
{
	EmitAction(ECWInventoryAction::SetFilter, 3);
}

void UCWInventoryScreenWidget::HandleFilter4Clicked()
{
	EmitAction(ECWInventoryAction::SetFilter, 4);
}

void UCWInventoryScreenWidget::HandleSlotClicked(int32 SourceIndex)
{
	EmitAction(ECWInventoryAction::SelectSlot, SourceIndex);
}

void UCWInventoryScreenWidget::HandleUseClicked()
{
	EmitAction(ECWInventoryAction::UseSelected, 0);
}

void UCWInventoryScreenWidget::HandleDropClicked()
{
	EmitAction(ECWInventoryAction::DropSelected, 0);
}
