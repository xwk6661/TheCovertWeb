// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWDialogueChoiceWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"

namespace CWDialogueChoiceWidgetDetail
{
	static void ApplyFontSize(UTextBlock* TextWidget, float Size)
	{
		if (!TextWidget)
		{
			return;
		}
		FSlateFontInfo FontInfo = TextWidget->GetFont();
		FontInfo.Size = FMath::Max(6, FMath::RoundToInt(Size));
		TextWidget->SetFont(FontInfo);
	}
}

void UCWDialogueChoiceWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (ChoiceButton)
	{
		ChoiceButton->OnClicked.AddUniqueDynamic(this, &UCWDialogueChoiceWidget::HandleChoiceButtonClicked);
		ChoiceButton->OnHovered.AddUniqueDynamic(this, &UCWDialogueChoiceWidget::HandleChoiceHovered);
		ChoiceButton->OnUnhovered.AddUniqueDynamic(this, &UCWDialogueChoiceWidget::HandleChoiceUnhovered);
	}
}

void UCWDialogueChoiceWidget::ApplyViewModel(const FCWDialogueChoiceViewModel& ViewModel)
{
	BoundSlotIndex = ViewModel.SlotIndex;
	const float SafeScale = FMath::Clamp(ViewModel.UIScale, 0.5f, 2.5f);
	SetVisibility(ViewModel.bVisible
		? ESlateVisibility::Visible
		: ESlateVisibility::Collapsed);
	if (!ViewModel.bVisible)
	{
		bIsHovered = false;
		HoverAlpha = 0.0f;
		return;
	}

	BaseButtonTint = ViewModel.ButtonTint;
	bBaseShowAccent = ViewModel.bShowAccent;
	if (!ViewModel.bEnabled)
	{
		bIsHovered = false;
		HoverAlpha = 0.0f;
	}

	if (ChoiceButton)
	{
		ChoiceButton->SetIsEnabled(ViewModel.bEnabled);
		const FLinearColor WarmHover(1.16f, 1.08f, 0.90f, 1.0f);
		ChoiceButton->SetBackgroundColor(ViewModel.bEnabled
			? FMath::Lerp(BaseButtonTint, WarmHover, HoverAlpha)
			: BaseButtonTint);
		if (!ViewModel.bEnabled)
		{
			ChoiceButton->SetRenderTranslation(FVector2D::ZeroVector);
		}
	}

	if (ChoiceText)
	{
		ChoiceText->SetText(ViewModel.ChoiceText);
		ChoiceText->SetColorAndOpacity(FSlateColor(ViewModel.BodyTextColor));
		CWDialogueChoiceWidgetDetail::ApplyFontSize(ChoiceText, 14.0f * SafeScale);
	}

	if (AccentBar)
	{
		const bool bShowBar = ViewModel.bShowAccent || (bIsHovered && ViewModel.bEnabled);
		AccentBar->SetVisibility(bShowBar
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		if (bShowBar)
		{
			AccentBar->SetColorAndOpacity(ViewModel.bShowAccent
				? ViewModel.AccentColor
				: FLinearColor(0.88f, 0.72f, 0.36f, 0.95f));
		}
	}

	if (HotkeyBg)
	{
		HotkeyBg->SetColorAndOpacity(ViewModel.HotkeyBackgroundTint);
	}

	if (HotkeyText)
	{
		HotkeyText->SetText(FText::FromString(FString::FromInt(ViewModel.SlotIndex + 1)));
		HotkeyText->SetColorAndOpacity(FSlateColor(ViewModel.HotkeyTextColor));
		CWDialogueChoiceWidgetDetail::ApplyFontSize(HotkeyText, 13.0f * SafeScale);
	}

	if (TagPill)
	{
		const bool bHasTag = !ViewModel.TagText.IsEmpty();
		TagPill->SetVisibility(bHasTag ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (bHasTag)
		{
			TagPill->SetBrushColor(ViewModel.TagBackgroundColor);
			if (TagText)
			{
				TagText->SetText(ViewModel.TagText);
				TagText->SetColorAndOpacity(FSlateColor(ViewModel.TagTextColor));
				CWDialogueChoiceWidgetDetail::ApplyFontSize(TagText, 11.0f * SafeScale);
			}
		}
	}

	BP_OnChoiceVisualUpdated(
		ViewModel.SlotIndex,
		ViewModel.bShowAccent,
		ViewModel.AccentColor,
		ViewModel.TagText.ToString());
}

void UCWDialogueChoiceWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const float Target = bIsHovered ? 1.0f : 0.0f;
	if (FMath::IsNearlyEqual(HoverAlpha, Target, 0.005f))
	{
		return;
	}
	HoverAlpha = FMath::FInterpTo(HoverAlpha, Target, FMath::Clamp(InDeltaTime, 0.0f, 0.05f), 16.0f);
	if (ChoiceButton)
	{
		ChoiceButton->SetRenderTranslation(FVector2D(HoverAlpha * 5.0f, 0.0f));
		const FLinearColor WarmHover(1.16f, 1.08f, 0.90f, 1.0f);
		ChoiceButton->SetBackgroundColor(FMath::Lerp(BaseButtonTint, WarmHover, HoverAlpha));
	}
}

void UCWDialogueChoiceWidget::HandleChoiceHovered()
{
	if (ChoiceButton && !ChoiceButton->GetIsEnabled())
	{
		return;
	}
	bIsHovered = true;
	if (AccentBar && !bBaseShowAccent)
	{
		AccentBar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		AccentBar->SetColorAndOpacity(FLinearColor(0.88f, 0.72f, 0.36f, 0.95f));
	}
}

void UCWDialogueChoiceWidget::HandleChoiceUnhovered()
{
	bIsHovered = false;
	if (AccentBar && !bBaseShowAccent)
	{
		AccentBar->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UCWDialogueChoiceWidget::HandleChoiceButtonClicked()
{
	if (ChoiceButton && !ChoiceButton->GetIsEnabled())
	{
		return;
	}
	OnChoiceSelected.Broadcast(BoundSlotIndex);
}
