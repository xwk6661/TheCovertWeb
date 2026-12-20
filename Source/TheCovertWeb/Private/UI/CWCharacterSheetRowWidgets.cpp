// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWCharacterSheetRowWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "UI/CWUIKitSubsystem.h"

namespace
{
	const FLinearColor GPipFilledColor(0.80f, 0.63f, 0.28f, 1.0f);
	const FLinearColor GPipEmptyColor(0.18f, 0.22f, 0.28f, 0.55f);
}

UCWAttributeRowWidget::UCWAttributeRowWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWAttributeRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (PlusButton)
	{
		PlusButton->OnClicked.AddUniqueDynamic(this, &UCWAttributeRowWidget::HandlePlusClicked);
	}

	PipImages.Reset();
	if (WidgetTree)
	{
		for (int32 PipIdx = 0; PipIdx < MaxAttributePips; ++PipIdx)
		{
			PipImages.Add(Cast<UImage>(WidgetTree->FindWidget(
				FName(*FString::Printf(TEXT("Pip%d"), PipIdx)))));
		}
	}
}

void UCWAttributeRowWidget::ApplyViewModel(const FCWAttributeUIData& Data, bool bVisible)
{
	SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bVisible)
	{
		BoundName = NAME_None;
		return;
	}

	BoundName = Data.AttributeName;
	if (RowLabel)
	{
		RowLabel->SetText(Data.DisplayName);
	}
	if (RowValue)
	{
		RowValue->SetText(FText::AsNumber(Data.CurrentValue));
	}
	if (RowIcon && !Data.IconAssetId.IsNone())
	{
		if (UCWUIKitSubsystem* UIKit = UCWUIKitSubsystem::Get(this))
		{
			if (UTexture2D* Tex = UIKit->Resolve(Data.IconAssetId))
			{
				FSlateBrush Brush = RowIcon->GetBrush();
				Brush.SetResourceObject(Tex);
				Brush.TintColor = FSlateColor(FLinearColor::White);
				RowIcon->SetBrush(Brush);
			}
		}
	}
	for (int32 PipIdx = 0; PipIdx < PipImages.Num(); ++PipIdx)
	{
		if (UImage* Pip = PipImages[PipIdx].Get())
		{
			Pip->SetColorAndOpacity(PipIdx < Data.CurrentValue ? GPipFilledColor : GPipEmptyColor);
		}
	}
	if (PlusButton)
	{
		PlusButton->SetVisibility(Data.bCanIncrease
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UCWAttributeRowWidget::HandlePlusClicked()
{
	if (!BoundName.IsNone())
	{
		OnPlusClicked.Broadcast(BoundName);
	}
}

UCWSkillRowWidget::UCWSkillRowWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWSkillRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (PlusButton)
	{
		PlusButton->OnClicked.AddUniqueDynamic(this, &UCWSkillRowWidget::HandlePlusClicked);
	}

	bool bGotBgWidth = false;
	if (BarBg)
	{
		if (const UCanvasPanelSlot* BgSlot = Cast<UCanvasPanelSlot>(BarBg->Slot))
		{
			const float BgW = static_cast<float>(BgSlot->GetSize().X);
			if (BgW > 5.0f)
			{
				MaxBarWidth = BgW - 4.0f;
				bGotBgWidth = true;
			}
		}
	}
	if (BarFill)
	{
		if (const UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(BarFill->Slot))
		{
			if (!bGotBgWidth)
			{
				const float W = static_cast<float>(FillSlot->GetSize().X);
				if (W > 1.0f)
				{
					MaxBarWidth = W;
				}
			}
			BarStartX = static_cast<float>(FillSlot->GetPosition().X);
		}
	}
}

void UCWSkillRowWidget::ApplyViewModel(const FCWSkillUIData& Data, bool bVisible)
{
	SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bVisible)
	{
		BoundName = NAME_None;
		return;
	}

	BoundName = Data.SkillName;
	if (RowLabel)
	{
		RowLabel->SetText(Data.DisplayName);
	}
	if (RowValue)
	{
		RowValue->SetText(FText::FromString(FString::Printf(TEXT("%d / 100"), Data.CurrentValue)));
	}
	TargetRatio = FMath::Clamp(static_cast<float>(Data.CurrentValue) / 100.0f, 0.0f, 1.0f);
	if (BarFill && FMath::IsNearlyEqual(DisplayedRatio, TargetRatio, 0.001f))
	{
		if (UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(BarFill->Slot))
		{
			const float FillW = MaxBarWidth * TargetRatio;
			FVector2D Size = FillSlot->GetSize();
			Size.X = FillW;
			FillSlot->SetSize(Size);
			if (BarCap)
			{
				if (UCanvasPanelSlot* CapSlot = Cast<UCanvasPanelSlot>(BarCap->Slot))
				{
					FVector2D CapPos = CapSlot->GetPosition();
					CapPos.X = BarStartX + FillW;
					CapSlot->SetPosition(CapPos);
				}
			}
		}
	}
	if (PlusButton)
	{
		PlusButton->SetVisibility(Data.bCanIncrease
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UCWSkillRowWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!BarFill || FMath::IsNearlyEqual(DisplayedRatio, TargetRatio, 0.001f))
	{
		return;
	}
	DisplayedRatio = FMath::FInterpTo(DisplayedRatio, TargetRatio, FMath::Clamp(InDeltaTime, 0.0f, 0.05f), 10.0f);
	const float FillW = MaxBarWidth * FMath::Clamp(DisplayedRatio, 0.0f, 1.0f);
	if (UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(BarFill->Slot))
	{
		FVector2D Size = FillSlot->GetSize();
		Size.X = FillW;
		FillSlot->SetSize(Size);
	}
	if (BarCap)
	{
		if (UCanvasPanelSlot* CapSlot = Cast<UCanvasPanelSlot>(BarCap->Slot))
		{
			FVector2D CapPos = CapSlot->GetPosition();
			CapPos.X = BarStartX + FillW;
			CapSlot->SetPosition(CapPos);
		}
	}
}

void UCWSkillRowWidget::HandlePlusClicked()
{
	if (!BoundName.IsNone())
	{
		OnPlusClicked.Broadcast(BoundName);
	}
}
