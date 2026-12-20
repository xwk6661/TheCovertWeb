// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWMapWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Slate/WidgetTransform.h"

UCWMapWidget::UCWMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWMapWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (DossierHeader)
	{
		DossierHeader->OnTabSelected.AddUniqueDynamic(this, &UCWMapWidget::HandleDossierTabSelected);
		DossierHeader->OnCloseClicked.AddUniqueDynamic(this, &UCWMapWidget::HandleCloseClicked);
	}
	CollectDesignerRows();
}

void UCWMapWidget::CollectDesignerRows()
{
	if (MarkerImages.Num() == MaxRows || !WidgetTree)
	{
		return;
	}
	MarkerImages.Reset();
	MarkerLabels.Reset();
	LegendDots.Reset();
	LegendNames.Reset();
	LegendDistances.Reset();
	for (int32 RowIndex = 0; RowIndex < MaxRows; ++RowIndex)
	{
		const FName MarkerName(*FString::Printf(TEXT("POIMarker%d"), RowIndex));
		const FName LabelName(*FString::Printf(TEXT("POILabel%d"), RowIndex));
		const FName DotName(*FString::Printf(TEXT("LegendDot%d"), RowIndex));
		const FName NameName(*FString::Printf(TEXT("LegendName%d"), RowIndex));
		const FName DistName(*FString::Printf(TEXT("LegendDist%d"), RowIndex));
		MarkerImages.Add(Cast<UImage>(WidgetTree->FindWidget(MarkerName)));
		MarkerLabels.Add(Cast<UTextBlock>(WidgetTree->FindWidget(LabelName)));
		LegendDots.Add(Cast<UImage>(WidgetTree->FindWidget(DotName)));
		LegendNames.Add(Cast<UTextBlock>(WidgetTree->FindWidget(NameName)));
		LegendDistances.Add(Cast<UTextBlock>(WidgetTree->FindWidget(DistName)));
	}
}

void UCWMapWidget::ApplyViewModel(const FCWMapViewModel& ViewModel)
{
	SetVisibility(ViewModel.bVisible
		? ESlateVisibility::SelfHitTestInvisible
		: ESlateVisibility::Collapsed);
	if (!ViewModel.bVisible)
	{
		return;
	}

	CollectDesignerRows();

	if (DossierHeader)
	{
		DossierHeader->ApplyHeader(ViewModel.BrandText, ECWDossierTab::Map,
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
	if (LegendTitleText)
	{
		LegendTitleText->SetText(ViewModel.LegendTitleText);
	}
	if (LegendSubtitleText)
	{
		LegendSubtitleText->SetText(ViewModel.LegendSubtitleText);
	}
	if (FooterText)
	{
		FooterText->SetText(ViewModel.FooterText);
	}

	const FVector2D PlayerPx(
		ViewModel.PlayerNormalized.X * ViewportDesignW,
		ViewModel.PlayerNormalized.Y * ViewportDesignH);
	if (PlayerRing)
	{
		PlayerRing->SetVisibility(ViewModel.bShowPlayer
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* RingSlot = Cast<UCanvasPanelSlot>(PlayerRing->Slot))
		{
			RingSlot->SetPosition(PlayerPx - FVector2D(18.0, 18.0));
		}
	}
	if (PlayerLabelText)
	{
		PlayerLabelText->SetText(ViewModel.PlayerLabelText);
		PlayerLabelText->SetVisibility(ViewModel.bShowPlayer
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* LabelSlot = Cast<UCanvasPanelSlot>(PlayerLabelText->Slot))
		{
			LabelSlot->SetPosition(PlayerPx + FVector2D(22.0, -12.0));
		}
	}

	int32 VisibleCount = 0;
	TArray<FVector2D> PlacedLabelOffsets;
	for (int32 RowIndex = 0; RowIndex < MaxRows; ++RowIndex)
	{
		const bool bHasRow = ViewModel.Pois.IsValidIndex(RowIndex) && ViewModel.Pois[RowIndex].bVisible;
		UImage* Marker = MarkerImages.IsValidIndex(RowIndex) ? MarkerImages[RowIndex].Get() : nullptr;
		UTextBlock* Label = MarkerLabels.IsValidIndex(RowIndex) ? MarkerLabels[RowIndex].Get() : nullptr;
		UImage* Dot = LegendDots.IsValidIndex(RowIndex) ? LegendDots[RowIndex].Get() : nullptr;
		UTextBlock* NameText = LegendNames.IsValidIndex(RowIndex) ? LegendNames[RowIndex].Get() : nullptr;
		UTextBlock* DistText = LegendDistances.IsValidIndex(RowIndex) ? LegendDistances[RowIndex].Get() : nullptr;

		if (!bHasRow)
		{
			for (UWidget* Widget : { static_cast<UWidget*>(Marker), static_cast<UWidget*>(Label),
				static_cast<UWidget*>(Dot), static_cast<UWidget*>(NameText), static_cast<UWidget*>(DistText) })
			{
				if (Widget)
				{
					Widget->SetVisibility(ESlateVisibility::Collapsed);
				}
			}
			continue;
		}

		const FCWMapPoiViewModel& Poi = ViewModel.Pois[RowIndex];
		++VisibleCount;
		const FVector2D Px(Poi.NormalizedPosition.X * ViewportDesignW, Poi.NormalizedPosition.Y * ViewportDesignH);
		if (Marker)
		{
			Marker->SetColorAndOpacity(Poi.Color);
			Marker->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			if (UCanvasPanelSlot* MarkerSlot = Cast<UCanvasPanelSlot>(Marker->Slot))
			{
				MarkerSlot->SetPosition(Px - FVector2D(6.0, 6.0));
			}
		}
		if (Label)
		{
			Label->SetText(Poi.Name);
			Label->SetColorAndOpacity(Poi.Color);
			Label->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			if (UCanvasPanelSlot* LabelSlot = Cast<UCanvasPanelSlot>(Label->Slot))
			{
				FVector2D LabelPos = Px + FVector2D(14.0, -11.0);
				for (int32 Attempt = 0; Attempt < 6; ++Attempt)
				{
					const bool bCollides = PlacedLabelOffsets.ContainsByPredicate(
						[&LabelPos](const FVector2D& Other)
						{
							return FMath::Abs(Other.X - LabelPos.X) < 150.0
								&& FMath::Abs(Other.Y - LabelPos.Y) < 18.0;
						});
					if (!bCollides)
					{
						break;
					}
					LabelPos.Y += 20.0;
					if (LabelPos.Y > ViewportDesignH - 24.0)
					{
						LabelPos = Px + FVector2D(14.0, -11.0 - (Attempt + 1) * 20.0);
					}
				}
				PlacedLabelOffsets.Add(LabelPos);
				LabelSlot->SetPosition(LabelPos);
			}
		}
		if (Dot)
		{
			Dot->SetColorAndOpacity(Poi.Color);
			Dot->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		if (NameText)
		{
			NameText->SetText(Poi.Name);
			NameText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		if (DistText)
		{
			DistText->SetText(Poi.DistanceText);
			DistText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
	}

	if (LegendEmptyText)
	{
		LegendEmptyText->SetText(ViewModel.LegendEmptyText);
		LegendEmptyText->SetVisibility(VisibleCount == 0
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	if (RouteArrow)
	{
		const bool bShowRoute = ViewModel.bShowPlayer
			&& ViewModel.Pois.IsValidIndex(0) && ViewModel.Pois[0].bVisible;
		RouteArrow->SetVisibility(bShowRoute
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (bShowRoute)
		{
			const FVector2D TargetPx(
				ViewModel.Pois[0].NormalizedPosition.X * ViewportDesignW - 18.0,
				ViewModel.Pois[0].NormalizedPosition.Y * ViewportDesignH - 18.0);
			const FVector2D Delta = TargetPx - PlayerPx;
			FWidgetTransform Transform;
			Transform.Angle = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
			RouteArrow->SetRenderTransform(Transform);
			if (UCanvasPanelSlot* ArrowSlot = Cast<UCanvasPanelSlot>(RouteArrow->Slot))
			{
				ArrowSlot->SetPosition(PlayerPx);
			}
		}
	}
}

void UCWMapWidget::HandleDossierTabSelected(ECWDossierTab SelectedTab)
{
	switch (SelectedTab)
	{
	case ECWDossierTab::Inventory:
		OnMapAction.Broadcast(ECWMapAction::OpenInventory, NAME_None);
		break;
	case ECWDossierTab::Character:
		OnMapAction.Broadcast(ECWMapAction::OpenCharacterSheet, NAME_None);
		break;
	case ECWDossierTab::QuestLog:
		OnMapAction.Broadcast(ECWMapAction::OpenQuestLog, NAME_None);
		break;
	default:
		break;
	}
}

void UCWMapWidget::HandleCloseClicked()
{
	OnMapAction.Broadcast(ECWMapAction::Close, NAME_None);
}
