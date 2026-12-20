#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UI/CWInventoryViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWInventorySlotWidget.generated.h"

class UButton;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FCWInventorySlotClickedSignature,
	int32, SourceIndex);

UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWInventorySlotWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWInventorySlotWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWInventorySlotViewModel& ViewModel);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|Inventory")
	FCWInventorySlotClickedSignature OnSlotClicked;

protected:
	UFUNCTION()
	void HandleSlotButtonClicked();

	UFUNCTION()
	void HandleSlotHovered();

	UFUNCTION()
	void HandleSlotUnhovered();

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> SlotButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UImage> SlotIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> SlotName = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> SlotCount = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> StolenTag = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UImage> SelectedHighlight = nullptr;

private:
	void ApplyIcon(FName AssetId) const;

	int32 SourceIndex = INDEX_NONE;

	UPROPERTY(Transient)
	FSlateBrush DefaultSlotIconBrush;

	ESlateVisibility DefaultSlotIconVisibility = ESlateVisibility::Collapsed;
	bool bSlotIconCached = false;
	bool bIsSelected = false;
	bool bIsHovered = false;
};
