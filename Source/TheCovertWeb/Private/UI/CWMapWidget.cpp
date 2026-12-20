// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWMapWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Slate/WidgetTransform.h"

namespace
{
	float EstimateMapLabelWidth(const FString& Label)
	{
		float Width = 0.0f;
		for (const TCHAR Character : Label)
		{
			Width += Character > 0x7f ? 12.0f : 7.0f;
		}
		return FMath::Max(44.0f, Width + 12.0f);
	}

	bool RectanglesOverlap(const FBox2D& A, const FBox2D& B)
	{
		return A.Min.X < B.Max.X && A.Max.X > B.Min.X
			&& A.Min.Y < B.Max.Y && A.Max.Y > B.Min.Y;
	}
}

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
	TArray<FBox2D> OccupiedRects;
	OccupiedRects.Reserve(MaxRows * 2);
	for (int32 RowIndex = 0; RowIndex < MaxRows; ++RowIndex)
	{
		if (!ViewModel.Pois.IsValidIndex(RowIndex) || !ViewModel.Pois[RowIndex].bVisible)
		{
			continue;
		}
		const FVector2D Px(
			ViewModel.Pois[RowIndex].NormalizedPosition.X * ViewportDesignW,
			ViewModel.Pois[RowIndex].NormalizedPosition.Y * ViewportDesignH);
		OccupiedRects.Emplace(Px - FVector2D(9.0, 9.0), Px + FVector2D(9.0, 9.0));
	}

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
				const float LabelWidth = EstimateMapLabelWidth(Poi.Name.ToString());
				const FVector2D CandidateOffsets[] = {
					FVector2D(12.0, 8.0),
					FVector2D(12.0, -26.0),
					FVector2D(-LabelWidth - 12.0, 8.0),
					FVector2D(-LabelWidth - 12.0, -26.0),
					FVector2D(12.0, 34.0),
					FVector2D(-LabelWidth - 12.0, 34.0),
					FVector2D(12.0, -52.0),
					FVector2D(-LabelWidth - 12.0, -52.0),
				};

				auto BuildLabelRect = [LabelWidth](const FVector2D& Position) -> FBox2D
				{
					return FBox2D(Position - FVector2D(10.0, 4.0),
						Position + FVector2D(LabelWidth + 10.0, 22.0));
				};
				auto IsInsideViewport = [this, LabelWidth](const FVector2D& Position) -> bool
				{
					return Position.X >= 6.0f
						&& Position.Y >= 6.0f
						&& Position.X + LabelWidth <= ViewportDesignW - 6.0f
						&& Position.Y + 22.0f <= ViewportDesignH - 6.0f;
				};

				FVector2D LabelPos = Px + CandidateOffsets[0];
				bool bPlaced = false;
				for (const FVector2D& CandidateOffset : CandidateOffsets)
				{
					const FVector2D Candidate = Px + CandidateOffset;
					if (!IsInsideViewport(Candidate))
					{
						continue;
					}
					const FBox2D CandidateRect = BuildLabelRect(Candidate);
					const bool bCollides = OccupiedRects.ContainsByPredicate(
						[&CandidateRect](const FBox2D& Occupied)
						{
							return RectanglesOverlap(CandidateRect, Occupied);
						});
					if (!bCollides)
					{
						LabelPos = Candidate;
						bPlaced = true;
						break;
					}
				}
				if (!bPlaced)
				{
					for (int32 Attempt = 0; Attempt < 8; ++Attempt)
					{
						const FVector2D Candidate = Px + FVector2D(
							Attempt % 2 == 0 ? 12.0 : -LabelWidth - 12.0,
							66.0 + Attempt * 22.0);
						if (IsInsideViewport(Candidate))
						{
							LabelPos = Candidate;
							break;
						}
					}
				}
				OccupiedRects.Add(BuildLabelRect(LabelPos));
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
