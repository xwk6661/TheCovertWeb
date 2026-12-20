// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWDossierHeaderWidget.h"
#include "UI/CWMapViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWMapWidget.generated.h"

class UCanvasPanel;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWMapActionSignature,
	ECWMapAction, Action,
	FName, TargetName);

/**
 * Peer-level survey map page (WBP_CWMap). Presentation only: every draggable
 * widget is designer-authored; ApplyViewModel positions pre-authored pins.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWMapWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWMapWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWMapViewModel& ViewModel);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|Map")
	FCWMapActionSignature OnMapAction;

protected:
	UFUNCTION() void HandleDossierTabSelected(ECWDossierTab SelectedTab);
	UFUNCTION() void HandleCloseClicked();

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidget))
	TObjectPtr<UCWDossierHeaderWidget> DossierHeader = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidget))
	TObjectPtr<UCanvasPanel> MapViewport = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidget))
	TObjectPtr<UTextBlock> LegendTitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidget))
	TObjectPtr<UTextBlock> FooterText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SubtitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LegendSubtitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LegendEmptyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerLabelText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PlayerRing = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Map", meta = (BindWidgetOptional))
	TObjectPtr<UImage> RouteArrow = nullptr;

private:
	static constexpr int32 MaxRows = 10;
	static constexpr float ViewportDesignW = 1176.0f;
	static constexpr float ViewportDesignH = 864.0f;

	void CollectDesignerRows();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> MarkerImages;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> MarkerLabels;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> LegendDots;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LegendNames;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LegendDistances;
};
