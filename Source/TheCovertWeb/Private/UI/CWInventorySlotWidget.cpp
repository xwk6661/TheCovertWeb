#include "UI/CWInventorySlotWidget.h"

#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "UI/CWUIKitSubsystem.h"
#include "UI/CWUITheme.h"

UCWInventorySlotWidget::UCWInventorySlotWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UCWInventorySlotWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (SlotButton)
	{
		SlotButton->OnClicked.AddUniqueDynamic(this, &UCWInventorySlotWidget::HandleSlotButtonClicked);
		SlotButton->OnHovered.AddUniqueDynamic(this, &UCWInventorySlotWidget::HandleSlotHovered);
		SlotButton->OnUnhovered.AddUniqueDynamic(this, &UCWInventorySlotWidget::HandleSlotUnhovered);
	}
	if (SlotIcon)
	{
		DefaultSlotIconBrush = SlotIcon->GetBrush();
		DefaultSlotIconVisibility = SlotIcon->GetVisibility();
		bSlotIconCached = true;
	}
}

void UCWInventorySlotWidget::HandleSlotHovered()
{
	bIsHovered = true;
	SetRenderTranslation(FVector2D(4.0f, 0.0f));
	if (SlotName) { SlotName->SetColorAndOpacity(FSlateColor(CWUITheme::GoldTitle)); }
	if (SlotButton && !bIsSelected) { SlotButton->SetBackgroundColor(FLinearColor(1.06f, 1.02f, 0.94f, 1.0f)); }
}

void UCWInventorySlotWidget::HandleSlotUnhovered()
{
	bIsHovered = false;
	SetRenderTranslation(FVector2D::ZeroVector);
	if (SlotName) { SlotName->SetColorAndOpacity(FSlateColor(bIsSelected ? CWUITheme::GoldTitle : CWUITheme::TextPrimary)); }
	if (SlotButton && !bIsSelected) { SlotButton->SetBackgroundColor(FLinearColor::White); }
}

void UCWInventorySlotWidget::HandleSlotButtonClicked()
{
	if (SourceIndex != INDEX_NONE)
	{
		OnSlotClicked.Broadcast(SourceIndex);
	}
}

void UCWInventorySlotWidget::ApplyViewModel(const FCWInventorySlotViewModel& ViewModel)
{
	SourceIndex = ViewModel.bVisible ? ViewModel.SourceIndex : INDEX_NONE;
	bIsSelected = ViewModel.bSelected;
	SetVisibility(ViewModel.bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (SlotButton)
	{
		SlotButton->SetBackgroundColor(bIsSelected
			? FLinearColor(1.12f, 1.04f, 0.88f, 1.0f)
			: (bIsHovered ? FLinearColor(1.06f, 1.02f, 0.94f, 1.0f) : FLinearColor::White));
	}

	if (SlotName)
	{
		SlotName->SetText(ViewModel.DisplayName);
		SlotName->SetColorAndOpacity(FSlateColor(
			ViewModel.bSelected ? CWUITheme::GoldTitle : CWUITheme::TextPrimary));
	}
	if (SlotCount)
	{
		SlotCount->SetText(ViewModel.CountText);
		SlotCount->SetVisibility(ViewModel.bShowCount
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (StolenTag)
	{
		StolenTag->SetVisibility(ViewModel.bStolen
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (SelectedHighlight)
	{
		SelectedHighlight->SetVisibility(ViewModel.bSelected
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}

	ApplyIcon(ViewModel.IconAssetId);
}

void UCWInventorySlotWidget::ApplyIcon(FName AssetId) const
{
	if (!SlotIcon)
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
		FSlateBrush Brush = SlotIcon->GetBrush();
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
		SlotIcon->SetBrush(Brush);
		SlotIcon->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	else if (bSlotIconCached)
	{
		SlotIcon->SetBrush(DefaultSlotIconBrush);
		SlotIcon->SetVisibility(DefaultSlotIconVisibility);
	}
}
