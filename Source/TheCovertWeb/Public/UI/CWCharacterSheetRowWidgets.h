// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWCharacterSheetRowWidgets.generated.h"

class UButton;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FCWRowPlusClickedSignature,
	FName, TargetName);

/**
 * Reusable attribute row WBP (icon + label + numeric value + 10 pips + plus button).
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWAttributeRowWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWAttributeRowWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;

	void ApplyViewModel(const FCWAttributeUIData& Data, bool bVisible);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|CharacterSheet")
	FCWRowPlusClickedSignature OnPlusClicked;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UImage> RowIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> RowLabel = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> RowValue = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UButton> PlusButton = nullptr;

private:
	static constexpr int32 MaxAttributePips = 10;

	UFUNCTION() void HandlePlusClicked();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> PipImages;

	FName BoundName = NAME_None;
	float TargetRatio = 0.0f;
	float DisplayedRatio = 0.0f;
};

/**
 * Reusable skill progress row WBP (label + N/100 + plus button + track + fill + cap).
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWSkillRowWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWSkillRowWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	void ApplyViewModel(const FCWSkillUIData& Data, bool bVisible);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|CharacterSheet")
	FCWRowPlusClickedSignature OnPlusClicked;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> RowLabel = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> RowValue = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UButton> PlusButton = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UImage> BarBg = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UImage> BarFill = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UImage> BarCap = nullptr;

private:
	UFUNCTION() void HandlePlusClicked();

	float MaxBarWidth = 586.0f;
	float BarStartX = 2.0f;
	float TargetRatio = 0.0f;
	float DisplayedRatio = 0.0f;
	FName BoundName = NAME_None;
};
