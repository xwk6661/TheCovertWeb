#include "UI/CWDialogueWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Engine/Texture2D.h"
#include "UI/CWDialogueChoiceWidget.h"
#include "UI/CWUIKitSubsystem.h"
#include "UI/CWUITheme.h"

namespace
{
	void ApplyFontSize(UTextBlock* TextWidget, float Size)
	{
		if (!TextWidget)
		{
			return;
		}
		FSlateFontInfo FontInfo = TextWidget->GetFont();
		FontInfo.Size = FMath::Max(6, FMath::RoundToInt(Size));
		TextWidget->SetFont(FontInfo);
	}

	void SetHeaderSlotLeft(UWidget* Widget, float Left)
	{
		if (!Widget)
		{
			return;
		}
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
		{
			FMargin Offsets = CanvasSlot->GetOffsets();
			Offsets.Left = Left;
			CanvasSlot->SetOffsets(Offsets);
		}
	}
}

void UCWDialogueWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (CloseButton)
	{
		CloseButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleCloseClicked);
	}
	if (HistoryToggleButton)
	{
		HistoryToggleButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleHistoryToggleClicked);
	}
	if (SpeechSkipButton)
	{
		SpeechSkipButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleSpeechSkipClicked);
	}
	if (ScrollUpButton)
	{
		ScrollUpButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleScrollUpClicked);
	}
	if (ScrollDownButton)
	{
		ScrollDownButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleScrollDownClicked);
	}
	if (HistoryUpButton)
	{
		HistoryUpButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleHistoryUpClicked);
	}
	if (HistoryDownButton)
	{
		HistoryDownButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueWidget::HandleHistoryDownClicked);
	}

	CollectDesignerChildren();
}

void UCWDialogueWidget::CollectDesignerChildren()
{
	if (ChoiceWidgetPool.Num() == 0 && ChoicesContainer)
	{
		// Choice cards may sit inside sub-panels (e.g. the 2x2 row boxes).
		TFunction<void(UPanelWidget*)> CollectChoices = [this, &CollectChoices](UPanelWidget* Panel)
		{
			if (!Panel || ChoiceWidgetPool.Num() >= MaxChoiceSlots)
			{
				return;
			}
			for (UWidget* Child : Panel->GetAllChildren())
			{
				if (UCWDialogueChoiceWidget* ChoiceWidget = Cast<UCWDialogueChoiceWidget>(Child))
				{
					ChoiceWidget->OnChoiceSelected.AddUniqueDynamic(this, &UCWDialogueWidget::HandleChoiceSelected);
					ChoiceWidgetPool.Add(ChoiceWidget);
					if (ChoiceWidgetPool.Num() >= MaxChoiceSlots)
					{
						return;
					}
				}
				else if (UPanelWidget* SubPanel = Cast<UPanelWidget>(Child))
				{
					CollectChoices(SubPanel);
				}
			}
		};
		CollectChoices(ChoicesContainer);
	}
	if (HistoryRowTextPool.Num() == 0 && HistoryListContainer)
	{
		for (UWidget* Child : HistoryListContainer->GetAllChildren())
		{
			UTextBlock* RowText = Cast<UTextBlock>(Child);
			if (!RowText)
			{
				continue;
			}
			HistoryRowTextPool.Add(RowText);
			if (HistoryRowTextPool.Num() >= 6)
			{
				break;
			}
		}
	}
}

bool UCWDialogueWidget::ApplyUIKitTexture(
	UImage* TargetImage,
	FName AssetId,
	const FLinearColor& FallbackTint) const
{
	if (!TargetImage || AssetId.IsNone())
	{
		return false;
	}
	if (UCWUIKitSubsystem* UIKit = UCWUIKitSubsystem::Get(this))
	{
		if (UTexture2D* Tex = UIKit->Resolve(AssetId))
		{
			TargetImage->SetBrushFromTexture(Tex, false);
			TargetImage->SetColorAndOpacity(FLinearColor::White);
			return true;
		}
	}
	TargetImage->SetColorAndOpacity(FallbackTint);
	return false;
}

void UCWDialogueWidget::ApplyViewModel(const FCWDialogueViewModel& ViewModel)
{
	const float SafeScale = FMath::Clamp(ViewModel.UIScale, 0.5f, 2.5f);
	ProbeSnapshot.bVisible = ViewModel.bVisible;
	ProbeSnapshot.Scale = SafeScale;

	SetVisibility(ViewModel.bVisible
		? ESlateVisibility::SelfHitTestInvisible
		: ESlateVisibility::Collapsed);
	if (!ViewModel.bVisible)
	{
		if (bWasVisible)
		{
			bWasVisible = false;
			BP_OnDialogueClosed();
		}
		bWasTypewriterComplete = true;
		ProbeSnapshot = FCWDialogueProbeSnapshot();
		ProbeSnapshot.Scale = SafeScale;
		return;
	}

	CollectDesignerChildren();

	if (!bWasVisible)
	{
		bWasVisible = true;
		PanelOpenElapsed = 0.0f;
		SetRenderOpacity(0.0f);
		SetRenderTranslation(FVector2D(0.0f, 12.0f));
		BP_OnDialogueOpened(ViewModel.TitleText, ViewModel.bSceneMode);
	}

	if (TitleText)
	{
		TitleText->SetText(ViewModel.TitleText);
		ApplyFontSize(TitleText, 26.0f * SafeScale);
	}
	if (SubtitleText)
	{
		SubtitleText->SetText(ViewModel.SubtitleText);
		ApplyFontSize(SubtitleText, 13.0f * SafeScale);
	}

	const bool bPortraitDrawn = PortraitImage
		&& ViewModel.bShowPortrait
		&& ApplyUIKitTexture(PortraitImage, ViewModel.PortraitAssetId, CWUITheme::GoldTitle);
	if (PortraitImage)
	{
		PortraitImage->SetVisibility(bPortraitDrawn
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (PortraitFrameImage)
	{
		PortraitFrameImage->SetVisibility(bPortraitDrawn
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	const bool bCrestDrawn = CrestImage
		&& !bPortraitDrawn
		&& ViewModel.bShowCrest
		&& ApplyUIKitTexture(CrestImage, ViewModel.CrestAssetId, CWUITheme::GoldTitle);
	if (CrestImage)
	{
		CrestImage->SetVisibility(bCrestDrawn
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	if (HeaderBadgeBorder)
	{
		const bool bShowFallbackBadge = ViewModel.bShowFallbackBadge
			&& !bPortraitDrawn
			&& !bCrestDrawn;
		HeaderBadgeBorder->SetVisibility(bShowFallbackBadge
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (bShowFallbackBadge && HeaderBadgeText)
		{
			HeaderBadgeText->SetText(ViewModel.HeaderBadgeText);
		}
	}

	// Header identity block: portrait > faction crest > letter badge. The text
	// column shifts right by exactly one identity block so the crest never
	// collides with the opening quote of the body copy.
	const bool bShowFallbackBadge = ViewModel.bShowFallbackBadge
		&& !bPortraitDrawn
		&& !bCrestDrawn;
	const float HeaderWidth = bPortraitDrawn
		? 68.0f
		: ((bCrestDrawn || bShowFallbackBadge) ? 52.0f : 0.0f);
	const float HeaderGap = HeaderWidth > 0.0f ? 14.0f : 0.0f;
	const float HeaderLeft = HeaderWidth + HeaderGap;
	SetHeaderSlotLeft(TitleText, HeaderLeft);
	SetHeaderSlotLeft(EmotionIcon, HeaderLeft);
	SetHeaderSlotLeft(SubtitleText, HeaderLeft + 22.0f);

	const bool bEmotionDrawn = EmotionIcon
		&& ViewModel.bShowEmotion
		&& ApplyUIKitTexture(EmotionIcon, ViewModel.EmotionAssetId, CWUITheme::TextSecondary);
	if (EmotionIcon)
	{
		EmotionIcon->SetVisibility(bEmotionDrawn
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	if (HistoryToggleText)
	{
		HistoryToggleText->SetText(ViewModel.HistoryToggleText);
		HistoryToggleText->SetColorAndOpacity(FSlateColor(ViewModel.HistoryToggleColor));
	}
	if (SpeechAccentBar)
	{
		SpeechAccentBar->SetColorAndOpacity(ViewModel.AccentBarColor);
	}
	if (CueText)
	{
		CueText->SetVisibility(ViewModel.bShowCue
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (ViewModel.bShowCue)
		{
			CueText->SetText(ViewModel.CueText);
			ApplyFontSize(CueText, 13.0f * SafeScale);
		}
	}
	if (BodyText)
	{
		BodyText->SetText(ViewModel.BodyText);
		BodyText->SetColorAndOpacity(FSlateColor(ViewModel.BodyTextColor));
		ApplyFontSize(BodyText, 19.0f * SafeScale);
	}

	if (bWasTypewriterComplete && !ViewModel.bTypewriterComplete)
	{
		bWasTypewriterComplete = false;
		bChoicesAnimActive = false;
		SkipPulseTime = 0.0f;
	}
	if (ViewModel.bTypewriterComplete && !bWasTypewriterComplete)
	{
		bWasTypewriterComplete = true;
		bChoicesAnimActive = true;
		ChoicesRevealElapsed = 0.0f;
		for (UCWDialogueChoiceWidget* ChoiceWidget : ChoiceWidgetPool)
		{
			if (ChoiceWidget)
			{
				ChoiceWidget->SetRenderOpacity(0.0f);
				ChoiceWidget->SetRenderTranslation(FVector2D(14.0f, 0.0f));
			}
		}
		BP_OnTypewriterCompleted();
	}

	if (SkipHintText)
	{
		SkipHintText->SetVisibility(ViewModel.bShowSkipHint
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (SpeechSkipButton)
	{
		SpeechSkipButton->SetVisibility(ViewModel.bHistoryOpen
			? ESlateVisibility::Collapsed
			: ESlateVisibility::Visible);
	}
	if (ChoicesContainer)
	{
		ChoicesContainer->SetVisibility(ViewModel.bShowChoices
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	const FCWDialogueChoiceViewModel HiddenChoice;
	for (int32 SlotIndex = 0; SlotIndex < ChoiceWidgetPool.Num(); ++SlotIndex)
	{
		if (UCWDialogueChoiceWidget* ChoiceWidget = ChoiceWidgetPool[SlotIndex])
		{
			ChoiceWidget->ApplyViewModel(
				ViewModel.Choices.IsValidIndex(SlotIndex)
					? ViewModel.Choices[SlotIndex]
					: HiddenChoice);
		}
	}

	if (ScrollUpButton)
	{
		ScrollUpButton->SetVisibility(ViewModel.bShowScrollControls
			? ESlateVisibility::Visible
			: ESlateVisibility::Collapsed);
	}
	if (ScrollDownButton)
	{
		ScrollDownButton->SetVisibility(ViewModel.bShowScrollControls
			? ESlateVisibility::Visible
			: ESlateVisibility::Collapsed);
	}
	if (ScrollHintText)
	{
		ScrollHintText->SetVisibility(ViewModel.bShowScrollControls
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (ViewModel.bShowScrollControls)
		{
			ScrollHintText->SetText(ViewModel.ScrollHintText);
		}
	}

	if (HistoryPanel)
	{
		HistoryPanel->SetVisibility(ViewModel.bShowHistoryPanel
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (HistoryEmptyText)
	{
		HistoryEmptyText->SetVisibility(ViewModel.bShowHistoryEmpty
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (ViewModel.bShowHistoryEmpty)
		{
			HistoryEmptyText->SetText(ViewModel.HistoryEmptyText);
		}
	}
	for (int32 RowIndex = 0; RowIndex < HistoryRowTextPool.Num(); ++RowIndex)
	{
		UTextBlock* RowText = HistoryRowTextPool[RowIndex];
		if (!RowText)
		{
			continue;
		}
		const FCWDialogueHistoryRowViewModel* RowModel =
			ViewModel.HistoryRows.IsValidIndex(RowIndex) ? &ViewModel.HistoryRows[RowIndex] : nullptr;
		if (!RowModel || !RowModel->bVisible)
		{
			RowText->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		RowText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		RowText->SetText(RowModel->Text);
		RowText->SetColorAndOpacity(FSlateColor(RowModel->TextColor));
		ApplyFontSize(RowText, 12.0f * FMath::Clamp(RowModel->UIScale, 0.5f, 2.5f));
	}

	ProbeSnapshot.Speaker = ViewModel.Speaker;
	ProbeSnapshot.Subtitle = ViewModel.Subtitle;
	ProbeSnapshot.BodyPreview = ViewModel.BodyPreview;
	ProbeSnapshot.ChoiceCount = ViewModel.ChoiceCount;
	ProbeSnapshot.VisibleChoiceCount = ViewModel.VisibleChoiceCount;
	ProbeSnapshot.HistoryCount = ViewModel.HistoryCount;
	ProbeSnapshot.bSceneMode = ViewModel.bSceneMode;
	ProbeSnapshot.bHistoryOpen = ViewModel.bHistoryOpen;
	ProbeSnapshot.bTypewriterComplete = ViewModel.bTypewriterComplete;
}

void UCWDialogueWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!bWasVisible)
	{
		return;
	}

	const float SafeDt = FMath::Clamp(InDeltaTime, 0.0f, 0.05f);

	// 1. Smooth dialogue panel open fade + subtle upward glide (0.18s)
	if (PanelOpenElapsed < 0.18f)
	{
		PanelOpenElapsed = FMath::Min(0.18f, PanelOpenElapsed + SafeDt);
		const float Alpha = FMath::InterpEaseOut(0.0f, 1.0f, PanelOpenElapsed / 0.18f, 2.2f);
		SetRenderOpacity(Alpha);
		SetRenderTranslation(FVector2D(0.0f, FMath::Lerp(12.0f, 0.0f, Alpha)));
	}

	// 2. Gentle breathing pulse on SkipHintText while typewriter is running
	if (!bWasTypewriterComplete && SkipHintText && SkipHintText->GetVisibility() != ESlateVisibility::Collapsed)
	{
		SkipPulseTime += SafeDt;
		const float Pulse = 0.48f + 0.42f * (0.5f + 0.5f * FMath::Sin(SkipPulseTime * 4.2f));
		SkipHintText->SetRenderOpacity(Pulse);
	}

	// 3. Disco Elysium-style staggered choice reveal after text finishes playing
	if (bChoicesAnimActive)
	{
		ChoicesRevealElapsed += SafeDt;
		constexpr float BeatDelay = 0.05f;
		constexpr float StaggerStep = 0.045f;
		constexpr float ItemDuration = 0.18f;
		bool bAllFinished = true;

		for (int32 i = 0; i < ChoiceWidgetPool.Num(); ++i)
		{
			UCWDialogueChoiceWidget* ChoiceWidget = ChoiceWidgetPool[i];
			if (!ChoiceWidget || ChoiceWidget->GetVisibility() == ESlateVisibility::Collapsed)
			{
				continue;
			}
			const float LocalT = (ChoicesRevealElapsed - BeatDelay - i * StaggerStep) / ItemDuration;
			if (LocalT < 1.0f)
			{
				bAllFinished = false;
			}
			const float Clamped = FMath::Clamp(LocalT, 0.0f, 1.0f);
			const float Eased = FMath::InterpEaseOut(0.0f, 1.0f, Clamped, 2.4f);
			ChoiceWidget->SetRenderOpacity(Eased);
			ChoiceWidget->SetRenderTranslation(FVector2D(FMath::Lerp(14.0f, 0.0f, Eased), 0.0f));
		}

		if (bAllFinished)
		{
			bChoicesAnimActive = false;
		}
	}
}

void UCWDialogueWidget::HandleCloseClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::Close, 0);
}

void UCWDialogueWidget::HandleHistoryToggleClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::ToggleHistory, 0);
}

void UCWDialogueWidget::HandleSpeechSkipClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::SkipTypewriter, 0);
}

void UCWDialogueWidget::HandleScrollUpClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::ScrollUp, 0);
}

void UCWDialogueWidget::HandleScrollDownClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::ScrollDown, 0);
}

void UCWDialogueWidget::HandleHistoryUpClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::HistoryUp, 0);
}

void UCWDialogueWidget::HandleHistoryDownClicked()
{
	OnDialogueAction.Broadcast(ECWDialogueAction::HistoryDown, 0);
}

void UCWDialogueWidget::HandleChoiceSelected(int32 SlotIndex)
{
	OnDialogueAction.Broadcast(ECWDialogueAction::SelectChoice, SlotIndex);
}
