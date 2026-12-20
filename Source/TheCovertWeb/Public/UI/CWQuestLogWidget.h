// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWDossierHeaderWidget.h"
#include "UI/CWQuestLogViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWQuestLogWidget.generated.h"

class UImage;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UWidget;
class UWidgetAnimation;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCWQuestLogActionSignature,
	ECWQuestLogAction, Action,
	FName, TargetName);

UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWQuestLogWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWQuestLogWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWQuestLogViewModel& ViewModel);

	UPROPERTY(BlueprintAssignable, Category = "CW|UI|QuestLog")
	FCWQuestLogActionSignature OnQuestLogAction;

protected:
	UFUNCTION() void HandleDossierTabSelected(ECWDossierTab SelectedTab);
	UFUNCTION() void HandleCloseClicked();

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidgetOptional))
	TObjectPtr<UCWDossierHeaderWidget> DossierHeader = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidget))
	TObjectPtr<UTextBlock> SubtitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidget))
	TObjectPtr<UTextBlock> EmptyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidget))
	TObjectPtr<UTextBlock> FooterText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidget))
	TObjectPtr<UScrollBox> QuestListScroll = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidget))
	TObjectPtr<UVerticalBox> QuestListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PanelBgImage = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidgetOptional))
	TObjectPtr<UImage> HeaderBgImage = nullptr;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "CW|UI|QuestLog", meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_OpenFade = nullptr;

private:
	static constexpr int32 MaxQuestCards = 12;
	static constexpr int32 MaxObjectivesPerCard = 4;

	void CollectCardWidgets();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> QuestCardWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> QuestCardTitles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> QuestCardLifecycles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> QuestCardEpochs;

	// Flat table: card index * MaxObjectivesPerCard + objective index.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> QuestCardObjectives;

	bool bWasVisible = false;
};
