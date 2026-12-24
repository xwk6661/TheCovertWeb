// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/CWBarkViewModel.h"
#include "CWHUDStatusViewModel.generated.h"

USTRUCT(BlueprintType)
struct FCWCompassHeadingViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float Angle = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bMajor = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bIsNorth = false;
};

USTRUCT(BlueprintType)
struct FCWCompassMarkerViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor Color = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float RelativeYaw = 0.0f;
};

USTRUCT(BlueprintType)
struct FCWCompassSurfaceViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float CameraYaw = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float HalfFOV = 45.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWCompassHeadingViewModel> Headings;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWCompassMarkerViewModel> Markers;
};

USTRUCT(BlueprintType)
struct FCWCrosshairSurfaceViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bVisible = true;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bUseTexture = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float HitMarkerAlpha = 0.0f;
};

USTRUCT(BlueprintType)
struct FCWStealthSurfaceViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText LabelText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText FallbackText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FName IconAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor Color = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bShowIcon = false;
};

USTRUCT(BlueprintType)
struct FCWPromptSurfaceViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bProjected = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bKeycap = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText SubText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bShowSub = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor TextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor BorderColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor SubTextColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float AnchorSize = 7.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FVector2D ScreenPosition = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct FCWHUDSituationLineViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor Color = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct FCWHUDSituationViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Title;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWHUDSituationLineViewModel> Lines;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Footer;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bShowPerceptionLegend = false;
};

USTRUCT(BlueprintType)
struct FCWHUDCombatVitalViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Value;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float Percent = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bLow = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor FillColor = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct FCWHUDCombatViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWHUDCombatVitalViewModel> Vitals;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bShowState = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText StateText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor StateColor = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct FCWHUDEnemyBarViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText NameText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float HealthPercent = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor HealthColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bHasPoise = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float PoisePercent = 0.0f;
};

USTRUCT(BlueprintType)
struct FCWHUDLockOnViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FVector2D ScreenPosition = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct FCWHUDFloatingDamageViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bCritical = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor Color = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float Opacity = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FVector2D ScreenPosition = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct FCWHUDBarkPlacementViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWBarkViewModel Presentation;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FVector2D Position = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct FCWHUDNotificationViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FLinearColor Color = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	float Opacity = 1.0f;
};

USTRUCT(BlueprintType)
struct FCWHUDStatusViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWCompassSurfaceViewModel Compass;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWCrosshairSurfaceViewModel Crosshair;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWStealthSurfaceViewModel Stealth;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWPromptSurfaceViewModel Prompt;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWHUDSituationViewModel Situation;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWHUDCombatViewModel Combat;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWHUDEnemyBarViewModel EnemyBar;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FCWHUDLockOnViewModel LockOn;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWHUDFloatingDamageViewModel> FloatingDamages;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWHUDBarkPlacementViewModel> Barks;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	TArray<FCWHUDNotificationViewModel> Notifications;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	bool bShowControlsHelp = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|HUD")
	FVector2D FallbackViewSize = FVector2D(1920.0f, 1080.0f);
};
