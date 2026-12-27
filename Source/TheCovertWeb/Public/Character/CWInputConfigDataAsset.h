// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "CWInputConfigDataAsset.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * @class UCWInputConfigDataAsset
 * @brief Stage 3（P2）：Enhanced Input 统一映射配置数据资产（DA_CW_InputConfig）
 *
 * 将 ACWCharacter::SetupPlayerInputComponent 中硬编码的 30+ 键位迁移为资产驱动：
 * - 由 UCWProjectSettings::InputConfig 软引用下发，零 C++ 路径硬编码；
 * - 受 UCWProjectSettings::bUseEnhancedInput 灰度开关控制，关闭或资产未就位时自动回退旧版输入绑定。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWInputConfigDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	// ---- 映射上下文 ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Context")
	TObjectPtr<UInputMappingContext> DefaultMappingContext = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Context")
	int32 DefaultMappingPriority = 0;

	// ---- 移动与镜头（Axis2D）----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Locomotion")
	TObjectPtr<UInputAction> IA_Move = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Locomotion")
	TObjectPtr<UInputAction> IA_Look = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Locomotion")
	TObjectPtr<UInputAction> IA_ToggleStealth = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Locomotion")
	TObjectPtr<UInputAction> IA_ToggleWalkRun = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Locomotion")
	TObjectPtr<UInputAction> IA_SpeedDecrease = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Locomotion")
	TObjectPtr<UInputAction> IA_SpeedIncrease = nullptr;

	// ---- 战斗 ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_Attack = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_HeavyAttack = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_Block = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_Parry = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_Dodge = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_LockOn = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_WeaponArt = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|Combat")
	TObjectPtr<UInputAction> IA_SwapWeapon = nullptr;

	// ---- 交互与界面（建议对应 IA 勾选 bTriggerWhenPaused）----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_Interact = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DropItem = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_ToggleInventory = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_ToggleCharacterSheet = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_ToggleJournal = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_CloseMenu = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DialogueChoice1 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DialogueChoice2 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DialogueChoice3 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DialogueChoice4 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DialogueChoice5 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_DialogueChoice6 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_ScrollUp = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|UI")
	TObjectPtr<UInputAction> IA_ScrollDown = nullptr;

	// ---- 存档与调试 ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|System")
	TObjectPtr<UInputAction> IA_QuickSave = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|System")
	TObjectPtr<UInputAction> IA_QuickLoad = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|System")
	TObjectPtr<UInputAction> IA_ToggleTelemetry = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|System")
	TObjectPtr<UInputAction> IA_TogglePerceptionDebug = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|System")
	TObjectPtr<UInputAction> IA_ToggleCombatDebug = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CW|Input|System")
	TObjectPtr<UInputAction> IA_ToggleSlomo = nullptr;
};
