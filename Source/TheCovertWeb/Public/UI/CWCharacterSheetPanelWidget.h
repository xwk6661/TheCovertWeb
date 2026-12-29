// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "UI/CWDossierHeaderWidget.h"
#include "UI/CWUserWidget.h"
#include "CWCharacterSheetPanelWidget.generated.h"

class UImage;
class UTextBlock;
class UVerticalBox;
class UWidgetAnimation;
class UCWAttributeRowWidget;
class UCWSkillRowWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWCharacterSheetPanelActionSignature,
	ECWCharacterSheetPanelAction, Action,
	FName, TargetName);

UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWCharacterSheetPanelWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWCharacterSheetPanelWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWCharacterSheetViewModel& ViewModel, bool bShow);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|CharacterSheet")
	FCWCharacterSheetPanelActionSignature OnCharacterSheetAction;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UCWDossierHeaderWidget> DossierHeader = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> ClassText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> LevelText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> ReputationTitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> ReputationBodyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> TraitText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UTextBlock> FooterText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UVerticalBox> AttributeListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidget))
	TObjectPtr<UVerticalBox> SkillListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PortraitImage = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FactionIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AttributePointsText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillPointsText = nullptr;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "CW|UI|CharacterSheet", meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_OpenFade = nullptr;

private:
	static constexpr int32 MaxStatRows = 7;
	static constexpr int32 MaxSkillRows = 7;

	UFUNCTION() void HandleDossierTabSelected(ECWDossierTab SelectedTab);
	UFUNCTION() void HandleCloseClicked();
	UFUNCTION() void HandleStatPlusClicked(FName TargetName);
	UFUNCTION() void HandleSkillPlusClicked(FName TargetName);

	void CollectRows();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCWAttributeRowWidget>> AttributeRows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCWSkillRowWidget>> SkillRows;

	bool bWasVisible = false;
};
