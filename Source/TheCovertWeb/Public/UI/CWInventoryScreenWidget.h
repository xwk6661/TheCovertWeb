#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UI/CWDossierHeaderWidget.h"
#include "UI/CWInventoryViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWInventoryScreenWidget.generated.h"

class UButton;
class UImage;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UCWDossierHeaderWidget;
class UCWInventorySlotWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWInventoryActionSignature,
	ECWInventoryAction, Action,
	int32, Value);

UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWInventoryScreenWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWInventoryScreenWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWInventoryScreenViewModel& ViewModel);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|Inventory")
	FCWInventoryActionSignature OnInventoryAction;

protected:
	UFUNCTION() void HandleDossierTabSelected(ECWDossierTab SelectedTab);
	UFUNCTION() void HandleCloseClicked();
	UFUNCTION() void HandleCharacterTabClicked();
	UFUNCTION() void HandleFilter0Clicked();
	UFUNCTION() void HandleFilter1Clicked();
	UFUNCTION() void HandleFilter2Clicked();
	UFUNCTION() void HandleFilter3Clicked();
	UFUNCTION() void HandleFilter4Clicked();
	UFUNCTION() void HandleSlotClicked(int32 SourceIndex);
	UFUNCTION() void HandleUseClicked();
	UFUNCTION() void HandleDropClicked();

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UCWDossierHeaderWidget> DossierHeader = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FooterText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> FilterButton0 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> FilterButton1 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> FilterButton2 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> FilterButton3 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> FilterButton4 = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FilterIcon0 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FilterIcon1 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FilterIcon2 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FilterIcon3 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FilterIcon4 = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> FilterText0 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> FilterText1 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> FilterText2 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> FilterText3 = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> FilterText4 = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> SlotScroll = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UVerticalBox> SlotGrid = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UImage> InspectorIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> InspectorName = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> InspectorMeta = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> InspectorStolen = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> InspectorStats = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> InspectorDescTitle = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> InspectorDesc = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> UseButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> UseButtonText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UButton> DropButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Inventory", meta = (BindWidget))
	TObjectPtr<UTextBlock> DropButtonText = nullptr;

private:
	void EmitAction(ECWInventoryAction Action, int32 Value);
	void ApplyIcon(UImage* Image, FName AssetId, const FSlateBrush& DefaultBrush,
		ESlateVisibility DefaultVisibility, bool bHasDefaultBrush) const;

	TArray<TObjectPtr<UCWInventorySlotWidget>> SlotWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> FilterButtons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> FilterTexts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> FilterIcons;

	int32 LastFilterIndex = INDEX_NONE;

	UPROPERTY(Transient)
	FSlateBrush DefaultInspectorIconBrush;

	ESlateVisibility DefaultInspectorIconVisibility = ESlateVisibility::Collapsed;
	bool bInspectorIconCached = false;
};
