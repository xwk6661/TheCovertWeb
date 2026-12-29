// Copyright TheCovertWeb Project. All Rights Reserved.
// Split from CWCharacter.cpp: Enhanced Input binding, movement/UI/hotkey handlers & quick save/load.

#include "Character/CWCharacter.h"
#include "Character/CWInputConfigDataAsset.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Character/CWLocomotionComponent.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Core/CWProjectSettings.h"
#include "Character/CWCharacterDebugLibrary.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWSaveManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EngineUtils.h"
#include "Simulation/CWWorldSimulation.h"
#include "Character/CWNPCCharacter.h"
#include "Interaction/CWInteractionComponent.h"
#include "Inventory/CWItemActor.h"
#include "Core/CWHUD.h"
#include "Dialogue/CWDialogueSession.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWWorldState.h"
#include "Core/CWLog.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Kismet/GameplayStatics.h"


void ACWCharacter::RegisterEnhancedInputMappingContext(APlayerController* PC)
{
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!PC || !Settings || !Settings->bUseEnhancedInput)
	{
		return;
	}
	const UCWInputConfigDataAsset* Config = Settings->ResolveInputConfig();
	if (!Config || !Config->DefaultMappingContext)
	{
		return;
	}
	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			InputSubsystem->RemoveMappingContext(Config->DefaultMappingContext);
			InputSubsystem->AddMappingContext(Config->DefaultMappingContext, Config->DefaultMappingPriority);
			UE_LOG(LogCW, Log, TEXT("[CWInput] Enhanced Input IMC registered: %s (Priority=%d)"),
				*GetNameSafe(Config->DefaultMappingContext), Config->DefaultMappingPriority);
		}
	}
}

bool ACWCharacter::TryBindEnhancedInput(UInputComponent* PlayerInputComponent)
{
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!Settings || !Settings->bUseEnhancedInput)
	{
		return false;
	}
	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	const UCWInputConfigDataAsset* Config = Settings->ResolveInputConfig();
	if (!EIC || !Config)
	{
		return false;
	}

	auto BindTriggered = [this, EIC](const UInputAction* Action, void (ACWCharacter::*Func)())
	{
		if (Action)
		{
			EIC->BindAction(Action, ETriggerEvent::Started, this, Func);
		}
	};

	if (Config->IA_Move)
	{
		EIC->BindAction(Config->IA_Move, ETriggerEvent::Triggered, this, &ACWCharacter::HandleEnhancedMove);
	}
	if (Config->IA_Look)
	{
		EIC->BindAction(Config->IA_Look, ETriggerEvent::Triggered, this, &ACWCharacter::HandleEnhancedLook);
	}

	BindTriggered(Config->IA_ToggleStealth, &ACWCharacter::ToggleStealthMode);
	BindTriggered(Config->IA_ToggleWalkRun, &ACWCharacter::ToggleWalkRun);
	BindTriggered(Config->IA_SpeedDecrease, &ACWCharacter::OnSpeedDecreaseKey);
	BindTriggered(Config->IA_SpeedIncrease, &ACWCharacter::OnSpeedIncreaseKey);

	BindTriggered(Config->IA_Attack, &ACWCharacter::OnLeftClick);
	BindTriggered(Config->IA_HeavyAttack, &ACWCharacter::OnHeavyAttack);
	if (Config->IA_Block)
	{
		EIC->BindAction(Config->IA_Block, ETriggerEvent::Started, this, &ACWCharacter::OnStartBlock);
		EIC->BindAction(Config->IA_Block, ETriggerEvent::Completed, this, &ACWCharacter::OnStopBlock);
		EIC->BindAction(Config->IA_Block, ETriggerEvent::Canceled, this, &ACWCharacter::OnStopBlock);
	}
	BindTriggered(Config->IA_Parry, &ACWCharacter::OnParry);
	BindTriggered(Config->IA_Dodge, &ACWCharacter::OnDodgeRoll);
	BindTriggered(Config->IA_LockOn, &ACWCharacter::OnToggleLockOn);
	BindTriggered(Config->IA_WeaponArt, &ACWCharacter::OnWeaponArt);
	BindTriggered(Config->IA_SwapWeapon, &ACWCharacter::OnSwapWeapon);

	BindTriggered(Config->IA_Interact, &ACWCharacter::OnInteract);
	BindTriggered(Config->IA_DropItem, &ACWCharacter::OnDropItem);
	BindTriggered(Config->IA_ToggleInventory, &ACWCharacter::OnToggleInventory);
	BindTriggered(Config->IA_ToggleCharacterSheet, &ACWCharacter::OnToggleCharacterSheet);
	BindTriggered(Config->IA_ToggleJournal, &ACWCharacter::OnToggleJournal);
	PlayerInputComponent->BindKey(EKeys::M, IE_Pressed, this, &ACWCharacter::OnToggleMap).bExecuteWhenPaused = true;
	BindTriggered(Config->IA_CloseMenu, &ACWCharacter::OnKeyEscape);
	BindTriggered(Config->IA_DialogueChoice1, &ACWCharacter::OnKeyOne);
	BindTriggered(Config->IA_DialogueChoice2, &ACWCharacter::OnKeyTwo);
	BindTriggered(Config->IA_DialogueChoice3, &ACWCharacter::OnKeyThree);
	BindTriggered(Config->IA_DialogueChoice4, &ACWCharacter::OnKeyFour);
	if (Config->IA_DialogueChoice5)
	{
		BindTriggered(Config->IA_DialogueChoice5, &ACWCharacter::OnKeyFive);
	}
	else
	{
		PlayerInputComponent->BindKey(EKeys::Five, IE_Pressed, this, &ACWCharacter::OnKeyFive).bExecuteWhenPaused = true;
	}
	if (Config->IA_DialogueChoice6)
	{
		BindTriggered(Config->IA_DialogueChoice6, &ACWCharacter::OnKeySix);
	}
	else
	{
		PlayerInputComponent->BindKey(EKeys::Six, IE_Pressed, this, &ACWCharacter::OnKeySix).bExecuteWhenPaused = true;
	}
	BindTriggered(Config->IA_ScrollUp, &ACWCharacter::OnMouseScrollUp);
	BindTriggered(Config->IA_ScrollDown, &ACWCharacter::OnMouseScrollDown);

	BindTriggered(Config->IA_QuickSave, &ACWCharacter::QuickSaveGame);
	BindTriggered(Config->IA_QuickLoad, &ACWCharacter::QuickLoadGame);
	BindTriggered(Config->IA_ToggleTelemetry, &ACWCharacter::OnToggleCausalTelemetry);
	BindTriggered(Config->IA_TogglePerceptionDebug, &ACWCharacter::OnTogglePerceptionDebug);
	BindTriggered(Config->IA_ToggleCombatDebug, &ACWCharacter::OnToggleCombatDebug);
	BindTriggered(Config->IA_ToggleSlomo, &ACWCharacter::OnToggleSlomo);

	UE_LOG(LogCW, Log, TEXT("[CWInput] Enhanced Input bound via %s"), *GetNameSafe(Config));
	return true;
}

void ACWCharacter::HandleEnhancedMove(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (!FMath::IsNearlyZero(Axis.Y))
	{
		MoveForward(Axis.Y);
	}
	if (!FMath::IsNearlyZero(Axis.X))
	{
		MoveRight(Axis.X);
	}
}

void ACWCharacter::HandleEnhancedLook(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (!FMath::IsNearlyZero(Axis.X))
	{
		Turn(Axis.X);
	}
	if (!FMath::IsNearlyZero(Axis.Y))
	{
		LookUp(Axis.Y);
	}
}

void ACWCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (TryBindEnhancedInput(PlayerInputComponent))
	{
		return;
	}

	// 轴映射：WASD 移动与鼠标视口旋转
	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &ACWCharacter::MoveForward);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &ACWCharacter::MoveRight);
	PlayerInputComponent->BindAxis(TEXT("Turn"), this, &ACWCharacter::Turn);
	PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &ACWCharacter::LookUp);

	// 按键绑定：支持暂停状态下触发 (bExecuteWhenPaused = true)，用于模态 UI 窗口导航
	PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &ACWCharacter::OnInteract).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, this, &ACWCharacter::OnDropItem).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::I, IE_Pressed, this, &ACWCharacter::OnToggleInventory).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::K, IE_Pressed, this, &ACWCharacter::OnToggleCharacterSheet).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::J, IE_Pressed, this, &ACWCharacter::OnToggleJournal).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::M, IE_Pressed, this, &ACWCharacter::OnToggleMap).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &ACWCharacter::OnToggleInventory).bExecuteWhenPaused = true;

	// 对话通道数字键快速选择 (1~6，匹配 WBP_CWDialoguePanel 6 槽位)
	PlayerInputComponent->BindKey(EKeys::One, IE_Pressed, this, &ACWCharacter::OnKeyOne).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ACWCharacter::OnKeyTwo).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ACWCharacter::OnKeyThree).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ACWCharacter::OnKeyFour).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Five, IE_Pressed, this, &ACWCharacter::OnKeyFive).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Six, IE_Pressed, this, &ACWCharacter::OnKeySix).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ACWCharacter::OnKeyEscape).bExecuteWhenPaused = true;

	// 鼠标滚轮翻页
	PlayerInputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &ACWCharacter::OnMouseScrollUp).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &ACWCharacter::OnMouseScrollDown).bExecuteWhenPaused = true;

	// 调试与存档快捷键（采用避开引擎视口 F1-F8 快捷键的常规字符键：G=慢放, B=战斗碰撞盒, N=感知范围）
	// 双通道绑定（ActionMapping + BindKey）配合 100ms 去抖，确保在任何输入模式下 100% 触发且绝不重复翻转
	PlayerInputComponent->BindAction(TEXT("ToggleCombatDebug"), IE_Pressed, this, &ACWCharacter::OnToggleCombatDebug);
	PlayerInputComponent->BindAction(TEXT("ToggleSlomo"), IE_Pressed, this, &ACWCharacter::OnToggleSlomo);
	PlayerInputComponent->BindAction(TEXT("TogglePerceptionDebug"), IE_Pressed, this, &ACWCharacter::OnTogglePerceptionDebug);

	PlayerInputComponent->BindKey(EKeys::G, IE_Pressed, this, &ACWCharacter::OnToggleSlomo).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::B, IE_Pressed, this, &ACWCharacter::OnToggleCombatDebug).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::N, IE_Pressed, this, &ACWCharacter::OnTogglePerceptionDebug).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::F5, IE_Pressed, this, &ACWCharacter::QuickSaveGame).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::F8, IE_Pressed, this, &ACWCharacter::OnToggleCausalTelemetry).bExecuteWhenPaused = true;
	PlayerInputComponent->BindKey(EKeys::F9, IE_Pressed, this, &ACWCharacter::QuickLoadGame).bExecuteWhenPaused = true;

	// 潜行模式按键绑定 (C / Left Control)
	PlayerInputComponent->BindKey(EKeys::C, IE_Pressed, this, &ACWCharacter::ToggleStealthMode);
	PlayerInputComponent->BindKey(EKeys::LeftControl, IE_Pressed, this, &ACWCharacter::ToggleStealthMode);

	// 移动模式切换与手动调速按键 (CapsLock 步行/慢跑，[ 调低移速 / ] 调高移速)
	PlayerInputComponent->BindKey(EKeys::CapsLock, IE_Pressed, this, &ACWCharacter::ToggleWalkRun);
	PlayerInputComponent->BindKey(EKeys::LeftBracket, IE_Pressed, this, &ACWCharacter::OnSpeedDecreaseKey);
	PlayerInputComponent->BindKey(EKeys::RightBracket, IE_Pressed, this, &ACWCharacter::OnSpeedIncreaseKey);

	// ===== 类魂战斗按键 =====
	// 【重要】只允许「Action 映射」与「物理按键」其中之一绑定同一个键！
	// UPlayerInput::ProcessInputStack 会先把 ActionMappings 派生的 chord 与 KeyBindings 派生的 chord
	// 一起塞进 FoundChords 再统一派发，二者互不消费 —— 双绑必然导致"按一下左键出两刀"。
	// 本项目全部战斗键位已在 Config/DefaultInput.ini 中注册 ActionMapping，故统一走 Action 通道。
	PlayerInputComponent->BindAction(TEXT("Attack"), IE_Pressed, this, &ACWCharacter::OnLeftClick);

	PlayerInputComponent->BindAction(TEXT("LockOn"), IE_Pressed, this, &ACWCharacter::OnToggleLockOn);

	PlayerInputComponent->BindAction(TEXT("Block"), IE_Pressed, this, &ACWCharacter::OnStartBlock);
	PlayerInputComponent->BindAction(TEXT("Block"), IE_Released, this, &ACWCharacter::OnStopBlock);

	PlayerInputComponent->BindAction(TEXT("Parry"), IE_Pressed, this, &ACWCharacter::OnParry);

	PlayerInputComponent->BindAction(TEXT("Dodge"), IE_Pressed, this, &ACWCharacter::OnDodgeRoll);

	PlayerInputComponent->BindAction(TEXT("HeavyAttack"), IE_Pressed, this, &ACWCharacter::OnHeavyAttack);

	PlayerInputComponent->BindAction(TEXT("WeaponArt"), IE_Pressed, this, &ACWCharacter::OnWeaponArt);

	PlayerInputComponent->BindAction(TEXT("SwapWeapon"), IE_Pressed, this, &ACWCharacter::OnSwapWeapon);
}

void ACWCharacter::MoveForward(float Value)
{
	if (IsInputBlockedForUI()) return;

	// 攻击前摇与判定期间锁定移动；进入后摇末段（>=72%）允许平滑移动取消，提升走位跟手度
	if (CombatComponent)
	{
		const ECWCombatActionState State = CombatComponent->CurrentCombatState;
		const bool bRecoveryCancelable = (State == ECWCombatActionState::Recovery && CombatComponent->GetActiveAttackProgress() >= 0.72f);
		if (State == ECWCombatActionState::Windup ||
			State == ECWCombatActionState::ActiveDamage ||
			State == ECWCombatActionState::Executing ||
			(State == ECWCombatActionState::Recovery && !bRecoveryCancelable) ||
			State == ECWCombatActionState::Parrying ||
			State == ECWCombatActionState::Staggered ||
			State == ECWCombatActionState::PoiseBroken)
		{
			return;
		}
	}

	if ((Controller != nullptr) && (Value != 0.0f))
	{
		const FRotator Rotation = Controller->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);
		const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
		AddMovementInput(Direction, Value);
	}
}

void ACWCharacter::MoveRight(float Value)
{
	if (IsInputBlockedForUI()) return;

	// 攻击前摇与判定期间锁定移动；进入后摇末段（>=72%）允许平滑移动取消，提升走位跟手度
	if (CombatComponent)
	{
		const ECWCombatActionState State = CombatComponent->CurrentCombatState;
		const bool bRecoveryCancelable = (State == ECWCombatActionState::Recovery && CombatComponent->GetActiveAttackProgress() >= 0.72f);
		if (State == ECWCombatActionState::Windup ||
			State == ECWCombatActionState::ActiveDamage ||
			State == ECWCombatActionState::Executing ||
			(State == ECWCombatActionState::Recovery && !bRecoveryCancelable) ||
			State == ECWCombatActionState::Parrying ||
			State == ECWCombatActionState::Staggered ||
			State == ECWCombatActionState::PoiseBroken)
		{
			return;
		}
	}

	if ((Controller != nullptr) && (Value != 0.0f))
	{
		const FRotator Rotation = Controller->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);
		const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
		AddMovementInput(Direction, Value);
	}
}

void ACWCharacter::Turn(float Value)
{
	if (IsInputBlockedForUI()) return;
	AddControllerYawInput(Value);
}

void ACWCharacter::LookUp(float Value)
{
	if (IsInputBlockedForUI()) return;
	AddControllerPitchInput(Value);
}

bool ACWCharacter::IsInputBlockedForUI() const
{
	if (IsDead())
	{
		return true;
	}
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ACWHUD* AIHUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			if (AIHUD->IsAnyModalOpen())
			{
				return true;
			}
		}
	}
	return false;
}

void ACWCharacter::NotifyUIClosed()
{
	LastUIClosedTimestamp = FPlatformTime::Seconds();
}

void ACWCharacter::OnInteract()
{
	if (IsDead())
	{
		return;
	}
	// 250ms 防误触防抖动
	if (FPlatformTime::Seconds() - LastUIClosedTimestamp < 0.25)
	{
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;

	// 若当前有模态 UI 开启，按 [E] 优先关闭对应模态窗口
	if (AIHUD)
	{
		if (AIHUD->IsQuestLogOpen())
		{
			AIHUD->CloseQuestLog();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed quest log."));
			return;
		}
		else if (AIHUD->IsMapOpen())
		{
			AIHUD->CloseMap();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed map."));
			return;
		}
		else if (AIHUD->IsReadingDocumentOpen())
		{
			AIHUD->CloseDocumentReader();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed document reader modal."));
			return;
		}
		else if (AIHUD->IsPickpocketOpen())
		{
			AIHUD->ClosePickpocketing();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed pickpocket modal."));
			return;
		}
		if (AIHUD->IsTradeOpen())
		{
			AIHUD->CloseTrade();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed trade modal."));
			return;
		}
		if (AIHUD->IsLootingOpen())
		{
			AIHUD->CloseLooting();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed looting modal."));
			return;
		}
		if (AIHUD->IsPauseMenuOpen())
		{
			AIHUD->ClosePauseMenu();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed pause menu."));
			return;
		}
		if (AIHUD->IsDialogueOpen())
		{
			AIHUD->CloseDialogue();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed dialogue modal."));
			return;
		}
		if (AIHUD->IsInventoryOpen())
		{
			AIHUD->CloseInventory();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [E] closed inventory modal."));
			return;
		}
	}

	// 触发空间视线交互探测
	if (InteractionComponent)
	{
		bool bSuccess = InteractionComponent->TryInteract();
		UE_LOG(LogCW, Log, TEXT("[Player] Key [E] pressed -> Interaction result: %s"), bSuccess ? TEXT("SUCCESS") : TEXT("NONE"));
	}
}

void ACWCharacter::OnKeyOne()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ExecuteChannelOption(1);
		UE_LOG(LogCW, Log, TEXT("[Player] Selected Channel 1 in dialogue."));
	}
}

void ACWCharacter::OnKeyTwo()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ExecuteChannelOption(2);
		UE_LOG(LogCW, Log, TEXT("[Player] Selected Channel 2 in dialogue."));
	}
}

void ACWCharacter::OnKeyThree()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ExecuteChannelOption(3);
		UE_LOG(LogCW, Log, TEXT("[Player] Selected Channel 3 in dialogue."));
	}
}

void ACWCharacter::OnKeyFour()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ExecuteChannelOption(4);
		UE_LOG(LogCW, Log, TEXT("[Player] Selected Option 4 in dialogue."));
	}
}

void ACWCharacter::OnKeyFive()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ExecuteChannelOption(5);
		UE_LOG(LogCW, Log, TEXT("[Player] Selected Option 5 in dialogue."));
	}
}

void ACWCharacter::OnKeySix()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ExecuteChannelOption(6);
		UE_LOG(LogCW, Log, TEXT("[Player] Selected Option 6 in dialogue."));
	}
}

void ACWCharacter::OnKeyEscape()
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		if (AIHUD->IsQuestLogOpen())
		{
			AIHUD->CloseQuestLog();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed quest log."));
			return;
		}
		else if (AIHUD->IsMapOpen())
		{
			AIHUD->CloseMap();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed map."));
			return;
		}
		else if (AIHUD->IsReadingDocumentOpen())
		{
			AIHUD->CloseDocumentReader();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed document reader modal."));
			return;
		}
		else if (AIHUD->IsPickpocketOpen())
		{
			AIHUD->ClosePickpocketing();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed pickpocket modal."));
		}
		else if (AIHUD->IsLootingOpen())
		{
			AIHUD->CloseLooting();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed looting modal."));
		}
		else if (AIHUD->IsInventoryOpen())
		{
			AIHUD->CloseInventory();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed inventory modal."));
		}
		else if (AIHUD->IsCharacterSheetOpen())
		{
			AIHUD->CloseCharacterSheet();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed character sheet modal."));
		}
		else if (AIHUD->IsDialogueOpen())
		{
			if (AIHUD->CurrentDialogueNPC && AIHUD->CurrentDialogueNPC->DialogueSession &&
				AIHUD->CurrentDialogueNPC->DialogueSession->IsInSubmenu())
			{
				AIHUD->CurrentDialogueNPC->DialogueSession->PopMenuLevel();
				AIHUD->DialogueScrollOffset = 0;
				UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] popped one dialogue menu level."));
			}
			else
			{
				AIHUD->CloseDialogue();
				UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed dialogue modal."));
			}
		}
		else if (AIHUD->IsTradeOpen())
		{
			AIHUD->CloseTrade();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed trade modal."));
		}
		else if (AIHUD->IsPauseMenuOpen())
		{
			if (AIHUD->bDeathScreenMode)
			{
				if (AIHUD->PauseSubMenuMode != ECWPauseSubMenuMode::Main)
				{
					AIHUD->BackToPauseMainMenu();
				}
				return;
			}
			AIHUD->ClosePauseMenu();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] closed pause menu."));
		}
		else
		{
			AIHUD->OpenPauseMenu();
			UE_LOG(LogCW, Log, TEXT("[Player] Key [Escape] opened pause menu."));
		}
	}
}

void ACWCharacter::OnMouseScrollUp()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ScrollDialogueOptions(-1);
	}
}

void ACWCharacter::OnMouseScrollDown()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsDialogueOpen())
	{
		AIHUD->ScrollDialogueOptions(1);
	}
}

void ACWCharacter::OnToggleInventory()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		AIHUD->ToggleInventory();
	}
}

void ACWCharacter::OnToggleCharacterSheet()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		AIHUD->ToggleCharacterSheet();
	}
}

void ACWCharacter::OnToggleJournal()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		AIHUD->ToggleQuestLog();
	}
}

void ACWCharacter::OnToggleMap()
{
	if (IsDead()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		AIHUD->ToggleMap();
	}
}

void ACWCharacter::OnToggleCausalTelemetry()
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		AIHUD->ToggleCausalTelemetry();
	}
}


void ACWCharacter::QuickSaveGame()
{
	if (IsDead())
	{
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				HUD->ShowNotification(TEXT("阵亡状态下无法保存进度。"), FLinearColor(1.0f, 0.45f, 0.25f), 2.5f);
			}
		}
		return;
	}
	if (UCWSaveManager* SaveMgr = UCWSaveManager::Get(this))
	{
		SaveMgr->QuickSave();
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		UE_LOG(LogCW, Warning, TEXT("[QuickSave] WorldSimulation not ready"));
		return;
	}

	// 降级回退序列化
	FString DeltaJson;
	if (GM->WorldSimulation->ExportDeltaSave(DeltaJson))
	{
		FString SaveFilePath = FPaths::ProjectSavedDir() / TEXT("SaveGames/QuickSave.json");
		FFileHelper::SaveStringToFile(DeltaJson, *SaveFilePath);
	}
}

void ACWCharacter::QuickLoadGame()
{
	if (UCWSaveManager* SaveMgr = UCWSaveManager::Get(this))
	{
		SaveMgr->QuickLoad();
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		UE_LOG(LogCW, Warning, TEXT("[QuickLoad] WorldSimulation not ready"));
		return;
	}

	FString SaveFilePath = FPaths::ProjectSavedDir() / TEXT("SaveGames/QuickSave.json");
	FString DeltaJson;
	if (FFileHelper::LoadFileToString(DeltaJson, *SaveFilePath))
	{
		GM->WorldSimulation->ImportDeltaSave(DeltaJson);
	}
}
