#pragma once

#include "CoreMinimal.h"
#include "CWDialogueViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWDialogueAction : uint8
{
	Close,
	ToggleHistory,
	SkipTypewriter,
	ScrollUp,
	ScrollDown,
	HistoryUp,
	HistoryDown,
	SelectChoice
};

struct FCWDialogueProbeSnapshot
{
	FString Speaker;
	FString Subtitle;
	FString BodyPreview;
	int32 ChoiceCount = 0;
	int32 VisibleChoiceCount = 0;
	int32 HistoryCount = 0;
	bool bVisible = false;
	bool bSceneMode = false;
	bool bHistoryOpen = false;
	bool bTypewriterComplete = true;
	float Scale = 1.0f;
};

USTRUCT(BlueprintType)
struct FCWDialogueChoiceViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	int32 SlotIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bEnabled = true;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bIsVisited = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bIsSubmenuNavigation = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText ChoiceText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor BodyTextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor ButtonTint = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowAccent = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor AccentColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor HotkeyBackgroundTint = FLinearColor::Black;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor HotkeyTextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText TagText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor TagBackgroundColor = FLinearColor::Black;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor TagTextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	float UIScale = 1.0f;
};

USTRUCT(BlueprintType)
struct FCWDialogueHistoryRowViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText SpeakerText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText LineText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor TextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor SpeakerColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	float UIScale = 1.0f;
};

USTRUCT(BlueprintType)
struct FCWDialogueViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bSceneMode = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bInSubmenu = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bHistoryOpen = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bTypewriterComplete = true;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	float UIScale = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText SubtitleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText CueText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText BodyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText HeaderBadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText HistoryToggleText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText ScrollHintText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FText HistoryEmptyText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FName PortraitAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FName CrestAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FName EmotionAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowPortrait = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowCrest = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowEmotion = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowFallbackBadge = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowCue = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowSkipHint = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowScrollControls = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bCanScrollUp = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bCanScrollDown = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bCanHistoryScrollUp = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bCanHistoryScrollDown = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowChoices = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowHistoryPanel = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	bool bShowHistoryEmpty = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor AccentBarColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor BodyTextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FLinearColor HistoryToggleColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	TArray<FCWDialogueChoiceViewModel> Choices;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	TArray<FCWDialogueHistoryRowViewModel> HistoryRows;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FString Speaker;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FString Subtitle;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	FString BodyPreview;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	int32 ChoiceCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	int32 VisibleChoiceCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|Dialogue")
	int32 HistoryCount = 0;
};
