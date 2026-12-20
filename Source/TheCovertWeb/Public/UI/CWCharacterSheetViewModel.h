#pragma once

#include "CoreMinimal.h"
#include "CWCharacterSheetViewModel.generated.h"

UENUM(BlueprintType)
enum class ECWCharacterSheetPanelAction : uint8
{
	Close,
	SwitchToInventory,
	OpenQuestLog,
	OpenMap,
	AllocateStat,
	AllocateSkill
};

USTRUCT(BlueprintType)
struct FCWAttributeUIData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FName AttributeName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	int32 CurrentValue = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	bool bCanIncrease = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FText EffectText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWSkillUIData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FName SkillName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	int32 CurrentValue = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	bool bCanIncrease = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FText FormulaText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Stats")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWCharacterProgressionUIData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	int32 Level = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	int32 CurrentXP = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	int32 MaxXPForNextLevel = 100;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	int32 UnassignedStatPoints = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	int32 UnassignedSkillPoints = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	float CurrentHealth = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	float MaxHealth = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	float CurrentActionPoints = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	float MaxActionPoints = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	float CurrentCarryWeight = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	float MaxCarryWeight = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	bool bIsOverencumbered = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI|Progression")
	int32 BountyAmount = 0;
};

USTRUCT(BlueprintType)
struct FCWCharacterVitalUIData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText ValueText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	float Ratio = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FLinearColor Color = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FName IconAssetId = NAME_None;
};

USTRUCT(BlueprintType)
struct FCWCharacterCombatLineUIData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText Text;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FLinearColor Color = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct FCWCharacterSheetViewModel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	bool bHasData = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	TArray<FCWAttributeUIData> Attributes;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	TArray<FCWSkillUIData> Skills;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FCWCharacterProgressionUIData Progression;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText NameText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText ClassText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText CoinsText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText LevelText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FName PortraitAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FName FactionAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	TArray<FCWCharacterVitalUIData> Vitals;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	TArray<FCWCharacterCombatLineUIData> CombatLines;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	bool bWanted = false;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText ReputationTitle;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText ReputationBody;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FName ReputationBoxAssetId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FLinearColor ReputationBackgroundColor = FLinearColor::Transparent;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FLinearColor ReputationTitleColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText TraitText;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FLinearColor TraitColor = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "CW|UI|CharacterSheet")
	FText FooterText;
};
