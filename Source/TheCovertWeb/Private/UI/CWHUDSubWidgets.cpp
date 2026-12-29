// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDSubWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Texture2D.h"
#include "UI/CWUIKitSubsystem.h"
#include "UI/CWUITheme.h"

namespace
{
	void SetSlotPosLocal(UWidget* Widget, const FVector2D& Pos)
	{
		if (UCanvasPanelSlot* Slot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
		{
			Slot->SetPosition(Pos);
		}
	}

	void SetSlotPosSizeLocal(UWidget* Widget, const FVector2D& Pos, const FVector2D& Size)
	{
		if (UCanvasPanelSlot* Slot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
		{
			Slot->SetPosition(Pos);
			Slot->SetSize(Size);
		}
	}

	void SetFontSizeLocal(UTextBlock* Text, float Size)
	{
		if (!Text) { return; }
		FSlateFontInfo FontInfo = Text->GetFont();
		FontInfo.Size = Size;
		Text->SetFont(FontInfo);
	}

	float EstimateTextWidthLocal(const FString& Text, float FontSize)
	{
		float Units = 0.0f;
		for (TCHAR Ch : Text)
		{
			Units += (Ch > 0x7F) ? 1.0f : 0.56f;
		}
		return Units * FontSize;
	}
}

// =========================================================================
// UCWHUDVitalBarWidget
// =========================================================================

UCWHUDVitalBarWidget::UCWHUDVitalBarWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDVitalBarWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	bool bGotFill = false;
	if (BarFill)
	{
		if (const UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(BarFill->Slot))
		{
			const float W = static_cast<float>(FillSlot->GetSize().X);
			if (W > 1.0f)
			{
				DesignFillMaxWidth = W;
				bGotFill = true;
			}
		}
	}
	if (!bGotFill && BarBg)
	{
		if (const UCanvasPanelSlot* BgSlot = Cast<UCanvasPanelSlot>(BarBg->Slot))
		{
			const float W = static_cast<float>(BgSlot->GetSize().X) - 6.0f;
			if (W > 1.0f)
			{
				DesignFillMaxWidth = W;
			}
		}
	}
	if (!DefaultIconAssetId.IsNone())
	{
		SetIconAssetId(DefaultIconAssetId);
	}
}

void UCWHUDVitalBarWidget::SetIconAssetId(FName AssetId)
{
	if (!VitalIcon || AssetId.IsNone())
	{
		return;
	}
	if (UCWUIKitSubsystem* UIKit = UCWUIKitSubsystem::Get(this))
	{
		if (UTexture2D* Tex = UIKit->Resolve(AssetId))
		{
			FSlateBrush Brush = VitalIcon->GetBrush();
			Brush.SetResourceObject(Tex);
			Brush.TintColor = FSlateColor(FLinearColor::White);
			VitalIcon->SetBrush(Brush);
		}
	}
}

void UCWHUDVitalBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const float SafeDt = FMath::Clamp(InDeltaTime, 0.0f, 0.05f);
	if (BarFill && !FMath::IsNearlyEqual(DisplayedPercent, TargetPercent, 0.001f))
	{
		DisplayedPercent = FMath::FInterpTo(DisplayedPercent, TargetPercent, SafeDt, 11.0f);
		if (UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(BarFill->Slot))
		{
			FVector2D FillSize = FillSlot->GetSize();
			FillSize.X = DesignFillMaxWidth * FMath::Clamp(DisplayedPercent, 0.0f, 1.0f);
			FillSlot->SetSize(FillSize);
		}
	}
	if (bIsLowState && BarFill)
	{
		LowPulseTime += SafeDt;
		BarFill->SetRenderOpacity(0.72f + 0.28f * (0.5f + 0.5f * FMath::Sin(LowPulseTime * 6.5f)));
	}
	else if (BarFill && BarFill->GetRenderOpacity() < 0.99f)
	{
		BarFill->SetRenderOpacity(1.0f);
	}
}

void UCWHUDVitalBarWidget::ApplyViewModel(const FCWHUDCombatVitalViewModel& Data, bool bVisible)
{
	SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bVisible)
	{
		return;
	}

	const bool bIsPoiseBar = (DefaultIconAssetId == FName(TEXT("UI_Vital_Poise")));
	TargetPercent = FMath::Clamp(Data.Percent, 0.0f, 1.0f);
	bIsLowState = Data.bLow;
	if (!bHasAppliedOnce)
	{
		DisplayedPercent = TargetPercent;
		bHasAppliedOnce = true;
		if (bIsPoiseBar)
		{
			if (UCanvasPanelSlot* BgSlot = BarBg ? Cast<UCanvasPanelSlot>(BarBg->Slot) : nullptr)
			{
				BgSlot->SetSize(FVector2D(BgSlot->GetSize().X, 5.0f));
			}
			if (UCanvasPanelSlot* FillSlot = BarFill ? Cast<UCanvasPanelSlot>(BarFill->Slot) : nullptr)
			{
				FillSlot->SetSize(FVector2D(DesignFillMaxWidth * DisplayedPercent, 3.0f));
			}
		}
	}

	const FLinearColor LabelColor = Data.bLow ? CWUITheme::VitalDanger : CWUITheme::TextPrimary;
	if (BarFill)
	{
		if (UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(BarFill->Slot))
		{
			FVector2D FillSize = FillSlot->GetSize();
			FillSize.X = DesignFillMaxWidth * FMath::Clamp(DisplayedPercent, 0.0f, 1.0f);
			FillSlot->SetSize(FillSize);
		}
		BarFill->SetColorAndOpacity(Data.FillColor);
	}
	if (VitalLabel)
	{
		VitalLabel->SetText(Data.Label);
		VitalLabel->SetColorAndOpacity(FSlateColor(LabelColor));
	}
	if (VitalValue)
	{
		// Match 01_HUD.jpg: 4th poise bar is a sleek accent bar without cluttered trailing digits
		if (bIsPoiseBar)
		{
			VitalValue->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			VitalValue->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			VitalValue->SetText(Data.Value);
			VitalValue->SetColorAndOpacity(FSlateColor(
				Data.bLow ? CWUITheme::VitalDanger : FLinearColor(0.95f, 0.93f, 0.88f, 1.0f)));
		}
	}
}

// =========================================================================
// UCWHUDCompassWidget
// =========================================================================

UCWHUDCompassWidget::UCWHUDCompassWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDCompassWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (CompassTrack)
	{
		if (const UCanvasPanelSlot* TrackSlot = Cast<UCanvasPanelSlot>(CompassTrack->Slot))
		{
			const FVector2D TrackSize = TrackSlot->GetSize();
			if (TrackSize.X > 1.0f && TrackSize.Y > 1.0f)
			{
				DesignTrackWidth = static_cast<float>(TrackSize.X);
				DesignTrackHeight = static_cast<float>(TrackSize.Y);
			}
		}
	}

	CompassTickMarks.Reset();
	CompassTickLabels.Reset();
	CompassPoiLabels.Reset();
	if (WidgetTree)
	{
		for (int32 i = 0; i < 8; ++i)
		{
			if (UImage* Mark = Cast<UImage>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("CompassTickMark_%d"), i)))))
			{
				Mark->SetVisibility(ESlateVisibility::Collapsed);
				CompassTickMarks.Add(Mark);
			}
			if (UTextBlock* Label = Cast<UTextBlock>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("CompassTickLabel_%d"), i)))))
			{
				Label->SetVisibility(ESlateVisibility::Collapsed);
				CompassTickLabels.Add(Label);
			}
			if (UTextBlock* Poi = Cast<UTextBlock>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("CompassPoiLabel_%d"), i)))))
			{
				Poi->SetVisibility(ESlateVisibility::Collapsed);
				CompassPoiLabels.Add(Poi);
			}
		}
	}
}

void UCWHUDCompassWidget::ApplyViewModel(const FCWCompassSurfaceViewModel& ViewModel)
{
	const float BarWidth = DesignTrackWidth;
	const float BarHeight = DesignTrackHeight;
	const float HalfFOV = FMath::Max(1.0f, ViewModel.HalfFOV);
	const float HalfWidth = BarWidth * 0.5f;
	const float TrackInnerHalf = FMath::Max(1.0f, HalfWidth - 26.0f);
	LastVisibleTickCount = 0;

	for (int32 Index = 0; Index < ViewModel.Headings.Num() && Index < CompassTickLabels.Num() && Index < CompassTickMarks.Num(); ++Index)
	{
		const FCWCompassHeadingViewModel& Heading = ViewModel.Headings[Index];
		const float DeltaYaw = FRotator::NormalizeAxis(Heading.Angle - ViewModel.CameraYaw);
		if (FMath::Abs(DeltaYaw) > HalfFOV)
		{
			CompassTickLabels[Index]->SetVisibility(ESlateVisibility::Collapsed);
			CompassTickMarks[Index]->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}

		const float Norm = DeltaYaw / HalfFOV;
		const float EdgeAlpha = FMath::Clamp((1.0f - FMath::Abs(Norm)) * 3.5f, 0.0f, 1.0f);
		const float X = Norm * TrackInnerHalf;
		const float TickH = Heading.bMajor ? 8.0f : 4.0f;
		const FLinearColor TickColor = Heading.bIsNorth ? CWUITheme::VitalDanger : FLinearColor(0.95f, 0.93f, 0.88f, 1.0f);
		CompassTickMarks[Index]->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		CompassTickMarks[Index]->SetColorAndOpacity(TickColor);
		CompassTickMarks[Index]->SetRenderOpacity(EdgeAlpha);
		SetSlotPosSizeLocal(CompassTickMarks[Index], FVector2D(X, 38.0f - TickH), FVector2D(1.5f, TickH));
		CompassTickLabels[Index]->SetText(Heading.Label);
		CompassTickLabels[Index]->SetColorAndOpacity(FSlateColor(TickColor));
		CompassTickLabels[Index]->SetRenderOpacity(EdgeAlpha);
		CompassTickLabels[Index]->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		SetSlotPosLocal(CompassTickLabels[Index], FVector2D(X, 14.0f));
		++LastVisibleTickCount;
	}

	float LastRow0Right = -9999.0f;
	float LastRow1Right = -9999.0f;
	int32 UsedLabels = 0;
	for (const FCWCompassMarkerViewModel& Marker : ViewModel.Markers)
	{
		if (UsedLabels >= CompassPoiLabels.Num())
		{
			break;
		}
		const float ScreenX = (Marker.RelativeYaw / HalfFOV) * TrackInnerHalf;
		const float LabelWidth = EstimateTextWidthLocal(Marker.Label.ToString(), 12.0f);
		const float LabelLeft = ScreenX - LabelWidth * 0.5f;
		int32 TargetRow = 0;
		if (LabelLeft < LastRow0Right + 18.0f)
		{
			if (LabelLeft < LastRow1Right + 18.0f)
			{
				continue;
			}
			TargetRow = 1;
		}
		const float LabelY = (TargetRow == 0) ? 54.0f : 72.0f;
		UTextBlock* Label = CompassPoiLabels[UsedLabels];
		Label->SetText(Marker.Label);
		Label->SetColorAndOpacity(FSlateColor(Marker.Color));
		Label->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		SetSlotPosLocal(Label, FVector2D(ScreenX, LabelY));
		if (TargetRow == 0)
		{
			LastRow0Right = LabelLeft + LabelWidth;
		}
		else
		{
			LastRow1Right = LabelLeft + LabelWidth;
		}
		++UsedLabels;
	}
	for (int32 Index = UsedLabels; Index < CompassPoiLabels.Num(); ++Index)
	{
		CompassPoiLabels[Index]->SetVisibility(ESlateVisibility::Collapsed);
	}
}

// =========================================================================
// UCWHUDCenterReticleWidget
// =========================================================================

UCWHUDCenterReticleWidget::UCWHUDCenterReticleWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDCenterReticleWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	CrosshairLines.Reset();
	if (WidgetTree)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			if (UImage* Line = Cast<UImage>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("CrosshairLine_%d"), i)))))
			{
				CrosshairLines.Add(Line);
			}
		}
	}
}

void UCWHUDCenterReticleWidget::ApplyViewModel(const FCWCrosshairSurfaceViewModel& Crosshair,
	const FCWStealthSurfaceViewModel& Stealth)
{
	const bool bVisible = Crosshair.bVisible;
	const bool bUseTexture = bVisible && Crosshair.bUseTexture;
	const float HitAlpha = FMath::Clamp(Crosshair.HitMarkerAlpha, 0.0f, 1.0f);
	const FLinearColor ReticleTint = FMath::Lerp(
		FLinearColor::White,
		FLinearColor(1.0f, 0.72f, 0.18f, 1.0f),
		HitAlpha);
	if (CrosshairTexture)
	{
		CrosshairTexture->SetVisibility(bUseTexture
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		CrosshairTexture->SetColorAndOpacity(ReticleTint);
		CrosshairTexture->SetRenderScale(FVector2D(1.0f + HitAlpha * 0.28f));
	}
	for (TObjectPtr<UImage>& Line : CrosshairLines)
	{
		if (Line)
		{
			Line->SetVisibility(bVisible && !bUseTexture
				? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
			Line->SetColorAndOpacity(ReticleTint);
			Line->SetRenderScale(FVector2D(1.0f + HitAlpha * 0.25f));
		}
	}

	if (!StealthBorder)
	{
		return;
	}
	if (!Stealth.bVisible)
	{
		StealthBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	if (StealthIcon && LastStealthIconAssetId != Stealth.IconAssetId)
	{
		if (UCWUIKitSubsystem* UIKit = UCWUIKitSubsystem::Get(this))
		{
			if (UTexture2D* Tex = !Stealth.IconAssetId.IsNone() ? UIKit->Resolve(Stealth.IconAssetId) : nullptr)
			{
				FSlateBrush Brush = StealthIcon->GetBrush();
				Brush.SetResourceObject(Tex);
				Brush.TintColor = FSlateColor(FLinearColor::White);
				StealthIcon->SetBrush(Brush);
			}
			else
			{
				StealthIcon->SetColorAndOpacity(Stealth.Color);
			}
		}
		LastStealthIconAssetId = Stealth.IconAssetId;
	}
	if (StealthIconBox)
	{
		StealthIconBox->SetVisibility(Stealth.bShowIcon
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (StealthText)
	{
		StealthText->SetText(Stealth.bShowIcon ? Stealth.LabelText : Stealth.FallbackText);
		StealthText->SetColorAndOpacity(FSlateColor(Stealth.Color));
	}
	StealthBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

// =========================================================================
// UCWHUDInteractionPromptWidget
// =========================================================================

UCWHUDInteractionPromptWidget::UCWHUDInteractionPromptWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDInteractionPromptWidget::ApplyViewModel(const FCWPromptSurfaceViewModel& Prompt,
	float ViewW, float ViewH, float S)
{
	(void)ViewH;
	if (!PromptBorder)
	{
		return;
	}
	if (!Prompt.bVisible)
	{
		PromptBorder->SetVisibility(ESlateVisibility::Collapsed);
		if (PromptAnchorGlyph) { PromptAnchorGlyph->SetVisibility(ESlateVisibility::Collapsed); }
		if (PromptSubBorder) { PromptSubBorder->SetVisibility(ESlateVisibility::Collapsed); }
		LastPromptText.Reset();
		return;
	}

	const float X = Prompt.ScreenPosition.X;
	const float Y = Prompt.ScreenPosition.Y;
	const float DiaSize = Prompt.AnchorSize;
	if (PromptKeycapBox)
	{
		PromptKeycapBox->SetVisibility(Prompt.bKeycap
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (PromptText)
	{
		PromptText->SetText(Prompt.Text);
		PromptText->SetColorAndOpacity(FSlateColor(Prompt.TextColor));
	}
	PromptBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	SetSlotPosLocal(PromptBorder, FVector2D(X, Y - DiaSize * S - 8.0f * S));

	if (PromptAnchorGlyph)
	{
		PromptAnchorGlyph->SetVisibility(Prompt.bProjected
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		PromptAnchorGlyph->SetColorAndOpacity(FSlateColor(Prompt.BorderColor));
		SetSlotPosLocal(PromptAnchorGlyph, FVector2D(X, Y));
	}

	if (PromptSubBorder)
	{
		PromptSubBorder->SetVisibility(Prompt.bShowSub
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (Prompt.bShowSub)
		{
			if (PromptSubText)
			{
				PromptSubText->SetText(Prompt.SubText);
				PromptSubText->SetColorAndOpacity(FSlateColor(Prompt.SubTextColor));
			}
			SetSlotPosLocal(PromptSubBorder, FVector2D(
				FMath::Clamp(X, 140.0f * S, ViewW - 140.0f * S), Y + 12.0f * S));
		}
	}
	LastPromptText = Prompt.Text.ToString();
}

// =========================================================================
// UCWHUDSituationWidget
// =========================================================================

UCWHUDSituationWidget::UCWHUDSituationWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDSituationWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	SituationLines.Reset();
	LegendLines.Reset();
	if (WidgetTree)
	{
		for (int32 i = 0; i < 6; ++i)
		{
			if (UTextBlock* Line = Cast<UTextBlock>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("SituationLine_%d"), i)))))
			{
				Line->SetVisibility(ESlateVisibility::Collapsed);
				SituationLines.Add(Line);
			}
		}
		for (int32 i = 0; i < 4; ++i)
		{
			if (UTextBlock* Line = Cast<UTextBlock>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("PerceptionLegendLine_%d"), i)))))
			{
				LegendLines.Add(Line);
			}
		}
	}
}

void UCWHUDSituationWidget::ApplyViewModel(const FCWHUDSituationViewModel& Situation)
{
	if (SituationTitle)
	{
		SituationTitle->SetText(Situation.Title);
	}
	LastSituationTitle = Situation.Title.ToString();

	if (SituationFooter)
	{
		SituationFooter->SetText(Situation.Footer);
	}

	LastSituationLines.Reset();
	for (int32 Index = 0; Index < SituationLines.Num(); ++Index)
	{
		if (!SituationLines[Index])
		{
			continue;
		}
		if (Situation.Lines.IsValidIndex(Index))
		{
			const FCWHUDSituationLineViewModel& Line = Situation.Lines[Index];
			SituationLines[Index]->SetText(Line.Text);
			SituationLines[Index]->SetColorAndOpacity(FSlateColor(Line.Color));
			SituationLines[Index]->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			LastSituationLines.Add(Line.Text.ToString());
		}
		else
		{
			SituationLines[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (PerceptionLegendBorder)
	{
		PerceptionLegendBorder->SetVisibility(Situation.bShowPerceptionLegend
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

// =========================================================================
// UCWHUDVitalsWidget
// =========================================================================

UCWHUDVitalsWidget::UCWHUDVitalsWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDVitalsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	VitalBars.Reset();
	if (WidgetTree)
	{
		const FName DefaultIcons[4] = {
			TEXT("UI_Vital_HP"),
			TEXT("UI_Vital_AP"),
			TEXT("UI_Vital_Stamina"),
			TEXT("UI_Vital_Poise"),
		};
		for (int32 i = 0; i < 4; ++i)
		{
			UCWHUDVitalBarWidget* Bar = Cast<UCWHUDVitalBarWidget>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("VitalBar_%d"), i))));
			if (Bar && Bar->DefaultIconAssetId.IsNone())
			{
				Bar->SetIconAssetId(DefaultIcons[i]);
			}
			VitalBars.Add(Bar);
		}
	}
}

void UCWHUDVitalsWidget::ApplyViewModel(const FCWHUDCombatViewModel& Combat, bool bShowControlsHelp)
{
	if (ControlsHelpBorder)
	{
		ControlsHelpBorder->SetVisibility(bShowControlsHelp
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (!Combat.bVisible)
	{
		if (CombatBorder) { CombatBorder->SetVisibility(ESlateVisibility::Collapsed); }
		if (CombatStateBorder) { CombatStateBorder->SetVisibility(ESlateVisibility::Collapsed); }
		return;
	}

	if (CombatBorder)
	{
		CombatBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	for (int32 Index = 0; Index < VitalBars.Num(); ++Index)
	{
		if (UCWHUDVitalBarWidget* Bar = VitalBars[Index].Get())
		{
			if (Combat.Vitals.IsValidIndex(Index))
			{
				Bar->ApplyViewModel(Combat.Vitals[Index], true);
			}
			else
			{
				FCWHUDCombatVitalViewModel Empty;
				Bar->ApplyViewModel(Empty, false);
			}
		}
	}

	LastCombatState = Combat.StateText.ToString();
	if (CombatStateBorder)
	{
		CombatStateBorder->SetVisibility(Combat.bShowState
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (CombatStateText)
	{
		CombatStateText->SetText(Combat.StateText);
		CombatStateText->SetColorAndOpacity(FSlateColor(Combat.StateColor));
	}

	bool bAllFull = !Combat.bShowState && !bShowControlsHelp;
	for (const FCWHUDCombatVitalViewModel& V : Combat.Vitals)
	{
		if (V.Percent < 0.995f || V.bLow)
		{
			bAllFull = false;
			break;
		}
	}
	bAllVitalsFullAndIdle = bAllFull;
	if (!bAllVitalsFullAndIdle)
	{
		IdleFullDuration = 0.0f;
	}
}

void UCWHUDVitalsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!CombatBorder || CombatBorder->GetVisibility() == ESlateVisibility::Collapsed)
	{
		return;
	}
	const float SafeDt = FMath::Clamp(InDeltaTime, 0.0f, 0.05f);
	if (bAllVitalsFullAndIdle)
	{
		IdleFullDuration += SafeDt;
	}
	const float TargetOpacity = (bAllVitalsFullAndIdle && IdleFullDuration >= 2.5f) ? 0.42f : 1.0f;
	if (!FMath::IsNearlyEqual(CurrentVitalsOpacity, TargetOpacity, 0.005f))
	{
		CurrentVitalsOpacity = FMath::FInterpTo(CurrentVitalsOpacity, TargetOpacity, SafeDt, bAllVitalsFullAndIdle ? 2.5f : 12.0f);
		CombatBorder->SetRenderOpacity(CurrentVitalsOpacity);
	}
}

// =========================================================================
// UCWHUDCombatOverlayWidget
// =========================================================================

UCWHUDCombatOverlayWidget::UCWHUDCombatOverlayWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDCombatOverlayWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (EnemyHpBg)
	{
		if (const UCanvasPanelSlot* BgSlot = Cast<UCanvasPanelSlot>(EnemyHpBg->Slot))
		{
			const float W = static_cast<float>(BgSlot->GetSize().X) - 4.0f;
			if (W > 1.0f) { DesignEnemyHpWidth = W; }
		}
	}
	if (EnemyPoiseBg)
	{
		if (const UCanvasPanelSlot* BgSlot = Cast<UCanvasPanelSlot>(EnemyPoiseBg->Slot))
		{
			const float W = static_cast<float>(BgSlot->GetSize().X) - 4.0f;
			if (W > 1.0f) { DesignEnemyPoiseWidth = W; }
		}
	}

	FloatingDamageTexts.Reset();
	if (WidgetTree)
	{
		for (int32 i = 0; i < 8; ++i)
		{
			if (UTextBlock* Dmg = Cast<UTextBlock>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("FloatingDamage_%d"), i)))))
			{
				Dmg->SetVisibility(ESlateVisibility::Collapsed);
				FloatingDamageTexts.Add(Dmg);
			}
		}
	}
}

void UCWHUDCombatOverlayWidget::ApplyViewModel(const FCWHUDEnemyBarViewModel& EnemyBar,
	const FCWHUDLockOnViewModel& LockOn,
	const TArray<FCWHUDFloatingDamageViewModel>& FloatingDamages,
	bool bAdvanceLife, float S)
{
	if (EnemyBarCanvas)
	{
		if (!EnemyBar.bVisible)
		{
			EnemyBarCanvas->SetVisibility(ESlateVisibility::Collapsed);
			bLastEnemyVisible = false;
		}
		else
		{
			if (EnemyHpFill)
			{
				if (UCanvasPanelSlot* HpFillSlot = Cast<UCanvasPanelSlot>(EnemyHpFill->Slot))
				{
					FVector2D Size = HpFillSlot->GetSize();
					Size.X = DesignEnemyHpWidth * FMath::Clamp(EnemyBar.HealthPercent, 0.0f, 1.0f);
					HpFillSlot->SetSize(Size);
				}
				EnemyHpFill->SetColorAndOpacity(EnemyBar.HealthColor);
			}
			if (EnemyText) { EnemyText->SetText(EnemyBar.NameText); }
			if (EnemyPoiseBg)
			{
				EnemyPoiseBg->SetVisibility(EnemyBar.bHasPoise
					? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
			}
			if (EnemyPoiseFill)
			{
				EnemyPoiseFill->SetVisibility(EnemyBar.bHasPoise
					? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
				if (EnemyBar.bHasPoise)
				{
					if (UCanvasPanelSlot* PoiseFillSlot = Cast<UCanvasPanelSlot>(EnemyPoiseFill->Slot))
					{
						FVector2D Size = PoiseFillSlot->GetSize();
						Size.X = DesignEnemyPoiseWidth * FMath::Clamp(EnemyBar.PoisePercent, 0.0f, 1.0f);
						PoiseFillSlot->SetSize(Size);
					}
				}
			}
			EnemyBarCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			bLastEnemyVisible = true;
		}
	}

	if (LockOnCanvas)
	{
		if (!LockOn.bVisible)
		{
			LockOnCanvas->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			LockOnCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			SetSlotPosLocal(LockOnCanvas,
				FVector2D(LockOn.ScreenPosition.X - 50.0f * S, LockOn.ScreenPosition.Y - 30.0f * S));
		}
	}

	if (!bAdvanceLife)
	{
		for (TObjectPtr<UTextBlock>& Text : FloatingDamageTexts)
		{
			if (Text) { Text->SetVisibility(ESlateVisibility::Collapsed); }
		}
		return;
	}

	int32 Used = 0;
	for (int32 Index = 0; Index < FloatingDamages.Num() && Used < FloatingDamageTexts.Num(); ++Index)
	{
		const FCWHUDFloatingDamageViewModel& Damage = FloatingDamages[Index];
		if (UTextBlock* Text = FloatingDamageTexts[Used].Get())
		{
			Text->SetText(Damage.Text);
			Text->SetColorAndOpacity(FSlateColor(Damage.Color));
			Text->SetRenderOpacity(Damage.Opacity);
			SetFontSizeLocal(Text, (Damage.bCritical ? 21.0f : 17.0f) * S);
			Text->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			SetSlotPosLocal(Text, Damage.ScreenPosition);
		}
		++Used;
	}
	for (int32 Index = Used; Index < FloatingDamageTexts.Num(); ++Index)
	{
		if (FloatingDamageTexts[Index])
		{
			FloatingDamageTexts[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

// =========================================================================
// UCWHUDNotificationStackWidget
// =========================================================================

UCWHUDNotificationStackWidget::UCWHUDNotificationStackWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWHUDNotificationStackWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	NotificationBorders.Reset();
	NotificationStrips.Reset();
	NotificationTexts.Reset();
	if (WidgetTree)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			UBorder* Border = Cast<UBorder>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("NotificationBorder_%d"), i))));
			UImage* Strip = Cast<UImage>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("NotificationStrip_%d"), i))));
			UTextBlock* Text = Cast<UTextBlock>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("NotificationText_%d"), i))));
			if (Border) { Border->SetVisibility(ESlateVisibility::Collapsed); }
			NotificationBorders.Add(Border);
			NotificationStrips.Add(Strip);
			NotificationTexts.Add(Text);
		}
	}
}

void UCWHUDNotificationStackWidget::ApplyViewModel(const TArray<FCWHUDNotificationViewModel>& Notifications)
{
	int32 Used = 0;
	for (int32 Index = 0; Index < Notifications.Num() && Used < NotificationBorders.Num(); ++Index)
	{
		const FCWHUDNotificationViewModel& Notification = Notifications[Index];
		if (UBorder* Border = NotificationBorders[Used].Get())
		{
			if (Notification.Opacity <= 0.03f)
			{
				Border->SetVisibility(ESlateVisibility::Collapsed);
				continue;
			}
			Border->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			Border->SetRenderOpacity(Notification.Opacity);
		}
		if (UTextBlock* Text = NotificationTexts[Used].Get())
		{
			Text->SetText(Notification.Text);
			Text->SetColorAndOpacity(FSlateColor(CWUITheme::TextPrimary));
		}
		if (UImage* Strip = NotificationStrips[Used].Get())
		{
			Strip->SetColorAndOpacity(Notification.Color);
		}
		++Used;
	}
	for (int32 Index = Used; Index < NotificationBorders.Num(); ++Index)
	{
		if (UBorder* Border = NotificationBorders[Index].Get())
		{
			Border->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	LastNotificationCount = Notifications.Num();
}
