// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWHUDStatusViewModel.h"
#include "UI/CWUserWidget.h"
#include "CWHUDSubWidgets.generated.h"

class UBorder;
class UCanvasPanel;
class UImage;
class USizeBox;
class UTextBlock;
class UVerticalBox;

/**
 * Reusable HUD vital bar building block (icon + optional label + track + fill + value).
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDVitalBarWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDVitalBarWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	void ApplyViewModel(const FCWHUDCombatVitalViewModel& Data, bool bVisible);
	void SetIconAssetId(FName AssetId);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|UI|HUD")
	FName DefaultIconAssetId = NAME_None;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> VitalIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> VitalLabel = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> BarBg = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidget))
	TObjectPtr<UImage> BarFill = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidget))
	TObjectPtr<UTextBlock> VitalValue = nullptr;

private:
	float DesignFillMaxWidth = 204.0f;
	float TargetPercent = 1.0f;
	float DisplayedPercent = 1.0f;
	bool bHasAppliedOnce = false;
	bool bIsLowState = false;
	float LowPulseTime = 0.0f;
};

/**
 * Top-center compass functional sub-WBP.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDCompassWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDCompassWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWCompassSurfaceViewModel& ViewModel);
	int32 GetLastVisibleTickCount() const { return LastVisibleTickCount; }

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> CompassTrack = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> CompassPointer = nullptr;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> CompassTickMarks;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> CompassTickLabels;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> CompassPoiLabels;

	float DesignTrackWidth = 560.0f;
	float DesignTrackHeight = 28.0f;
	int32 LastVisibleTickCount = 0;
};

/**
 * Center crosshair + stealth eye badge functional sub-WBP.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDCenterReticleWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDCenterReticleWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWCrosshairSurfaceViewModel& Crosshair,
		const FCWStealthSurfaceViewModel& Stealth);

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> CrosshairCanvas = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrosshairTexture = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> StealthBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<USizeBox> StealthIconBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> StealthIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StealthText = nullptr;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> CrosshairLines;

	FName LastStealthIconAssetId = NAME_None;
};

/**
 * World-projected interaction prompt pill functional sub-WBP.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDInteractionPromptWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDInteractionPromptWidget(const FObjectInitializer& ObjectInitializer);

	void ApplyViewModel(const FCWPromptSurfaceViewModel& Prompt, float ViewW, float ViewH, float S);
	const FString& GetLastPromptText() const { return LastPromptText; }

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> PromptBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<USizeBox> PromptKeycapBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PromptKeycap = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptAnchorGlyph = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> PromptSubBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptSubText = nullptr;

private:
	FString LastPromptText;
};

/**
 * Top-right situation card + toggleable perception legend sub-WBP.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDSituationWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDSituationWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWHUDSituationViewModel& Situation);

	const FString& GetLastTitle() const { return LastSituationTitle; }
	const TArray<FString>& GetLastLines() const { return LastSituationLines; }

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> SituationBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SituationTitle = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> SituationDivider = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> SituationBodyBox = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SituationFooter = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> PerceptionLegendBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PerceptionLegendTitle = nullptr;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> SituationLines;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LegendLines;

	FString LastSituationTitle;
	TArray<FString> LastSituationLines;
};

/**
 * Bottom-left vitals stack (composes 4 WBP_CWHUDVitalBar) + combat state + controls help card.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDVitalsWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDVitalsWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	void ApplyViewModel(const FCWHUDCombatViewModel& Combat, bool bShowControlsHelp);
	const FString& GetLastCombatState() const { return LastCombatState; }

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CombatBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CombatStateBorder = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CombatStateText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ControlsHelpBorder = nullptr;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UCWHUDVitalBarWidget>> VitalBars;

	FString LastCombatState;
	bool bAllVitalsFullAndIdle = false;
	float IdleFullDuration = 0.0f;
	float CurrentVitalsOpacity = 1.0f;
};

/**
 * Enemy health/poise bar, lock-on indicator, and floating damage numbers sub-WBP.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDCombatOverlayWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDCombatOverlayWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const FCWHUDEnemyBarViewModel& EnemyBar,
		const FCWHUDLockOnViewModel& LockOn,
		const TArray<FCWHUDFloatingDamageViewModel>& FloatingDamages,
		bool bAdvanceLife, float S);
	bool IsEnemyBarVisible() const { return bLastEnemyVisible; }

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> EnemyBarCanvas = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> EnemyHpBg = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> EnemyHpFill = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> EnemyText = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> EnemyPoiseBg = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> EnemyPoiseFill = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UCanvasPanel> LockOnCanvas = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UImage> LockOnImage = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LockOnText = nullptr;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> FloatingDamageTexts;

	float DesignEnemyHpWidth = 276.0f;
	float DesignEnemyPoiseWidth = 276.0f;
	bool bLastEnemyVisible = false;
};

/**
 * Top-center toast notification stack functional sub-WBP.
 */
UCLASS(Blueprintable, BlueprintType)
class THECOVERTWEB_API UCWHUDNotificationStackWidget : public UCWUserWidget
{
	GENERATED_BODY()

public:
	UCWHUDNotificationStackWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeOnInitialized() override;
	void ApplyViewModel(const TArray<FCWHUDNotificationViewModel>& Notifications);
	int32 GetLastNotificationCount() const { return LastNotificationCount; }

protected:
	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD", meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> NotificationVBox = nullptr;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBorder>> NotificationBorders;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UImage>> NotificationStrips;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> NotificationTexts;

	int32 LastNotificationCount = 0;
};
