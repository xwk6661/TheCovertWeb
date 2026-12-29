// Copyright TheCovertWeb Project. All Rights Reserved.
// Split from CWCharacter.cpp: melee/combat actions & ICWCombatEntityInterface implementation.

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


void ACWCharacter::OnLeftClick()
{
	// 诊断锚点：一次物理点击应当只打印一行；若同一帧出现两行，说明键位被重复绑定（Action + Key）
	UE_LOG(LogCW, Log, TEXT("[Input] OnLeftClick 派发"));

	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD && AIHUD->IsAnyModalOpen())
	{
		AIHUD->HandleMouseClick();
		return;
	}
	if (IsDead())
	{
		return;
	}

	// 防抖动：防止点击关闭 UI 按钮的操作透传到主场景误触发近战挥砍
	if (LastUIClosedTimestamp > 0.0 && (FPlatformTime::Seconds() - LastUIClosedTimestamp < 0.25))
	{
		return;
	}

	OnLightAttack();
}

bool ACWCharacter::IsDuplicateCombatInput(float Window)
{
	const double Now = FPlatformTime::Seconds();
	if (LastCombatInputTime > 0.0 && (Now - LastCombatInputTime) < Window)
	{
		return true;
	}
	LastCombatInputTime = Now;
	return false;
}

void ACWCharacter::OnLightAttack()
{
	if (IsInputBlockedForUI()) return;
	if (IsDuplicateCombatInput()) return;

	// 刹停角色当前跑步/移动惯性，杜绝攻击起手在地面滑步
	if (GetCharacterMovement())
	{
		GetCharacterMovement()->StopMovementImmediately();
	}

	if (CombatComponent)
	{
		CombatComponent->RequestLightAttack();
	}
}

void ACWCharacter::OnHeavyAttack()
{
	if (IsInputBlockedForUI()) return;
	if (IsDuplicateCombatInput()) return;

	// 刹停角色当前跑步/移动惯性，杜绝蓄力重击起手在地面滑步
	if (GetCharacterMovement())
	{
		GetCharacterMovement()->StopMovementImmediately();
	}

	if (CombatComponent)
	{
		CombatComponent->RequestHeavyAttack();
	}
}

void ACWCharacter::OnStartBlock()
{
	if (IsInputBlockedForUI()) return;

	if (CombatComponent)
	{
		CombatComponent->RequestBlock(true);
	}
}

void ACWCharacter::OnStopBlock()
{
	if (CombatComponent)
	{
		CombatComponent->RequestBlock(false);
	}
}

void ACWCharacter::OnParry()
{
	if (IsInputBlockedForUI()) return;

	if (CombatComponent)
	{
		CombatComponent->RequestParry();
	}
}

void ACWCharacter::OnDodgeRoll()
{
	if (IsInputBlockedForUI()) return;

	if (CombatComponent)
	{
		FVector DodgeDir = GetLastMovementInputVector();
		if (DodgeDir.IsNearlyZero())
		{
			DodgeDir = GetActorForwardVector();
		}

		if (GetCharacterMovement())
		{
			GetCharacterMovement()->StopMovementImmediately();
		}

		if (CombatComponent->RequestDodge(DodgeDir))
		{
			TriggerBodyVisualFlash(FLinearColor(0.14f, 0.80f, 1.0f), 0.18f);
			TriggerCameraImpact(3.0f, 10.0f);
		}
	}
}

void ACWCharacter::OnToggleLockOn()
{
	if (IsInputBlockedForUI()) return;

	if (TargetingComponent)
	{
		TargetingComponent->ToggleLockOn();
		APlayerController* PC = Cast<APlayerController>(GetController());
		if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
		{
			if (TargetingComponent->IsLockedOn())
			{
				AActor* Target = TargetingComponent->GetLockedTarget();
				HUD->ShowNotification(FString::Printf(TEXT("【锁定镜头】目标：%s"), *Target->GetName()), FLinearColor(1.0f, 0.45f, 0.15f), 1.5f);
			}
			else
			{
				HUD->ShowNotification(TEXT("【解除锁定】恢复自由越肩视角"), FLinearColor(0.7f, 0.7f, 0.7f), 1.2f);
			}
		}
	}
}

void ACWCharacter::OnDropItem()
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;

	// 在搜刮尸体状态下，[R] 按键扮演老滚式一键“全部拿走 (Take All)”功能
	if (AIHUD && AIHUD->IsLootingOpen())
	{
		AIHUD->LootAllItems();
		return;
	}

	if (IsInputBlockedForUI()) return;
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (GM && GM->WorldState)
	{
		if (const FCWItemStackContainer* Inv = GM->WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			if (Inv->Stacks.Num() > 0)
			{
				if (AIHUD)
				{
					AIHUD->DropInventoryItem(0);
					return;
				}
			}
		}
	}
}

void ACWCharacter::StartMeleeAttack()
{
	if (bIsAttacking || IsDead())
	{
		return;
	}

	// 挥砍耐力消耗校验：每次挥刀扣除 15 点行动点 (AP)
	const float APCost = 15.0f;
	if (SpecialStats && !SpecialStats->ConsumeActionPoints(APCost))
	{
		UE_LOG(LogCW, Log, TEXT("[Player] Melee swing failed: Not enough stamina (AP: %.1f < %.1f)"),
			SpecialStats->CurrentActionPoints, APCost);
		return;
	}

	if (AttackMontage && GetMesh() && GetMesh()->GetAnimInstance())
	{
		PlayAnimMontage(AttackMontage);
	}

	bIsAttacking = true;
	AttackTimer = 0.0f;
	bHitAppliedThisSwing = false;
	UE_LOG(LogCW, Log, TEXT("[Player] Started melee slash swing (Moving cylinder)"));
}

UCWCombatComponent* ACWCharacter::GetCombatComponent() const
{
	// 指针自愈：蓝图 CDO 序列化残留时按组件类回查，确保攻击输入永远能拿到战斗组件
	if (CombatComponent)
	{
		return CombatComponent;
	}
	return FindComponentByClass<UCWCombatComponent>();
}

USceneComponent* ACWCharacter::GetWeaponMeshComponent() const
{
	// 动作系统极简解耦：移除所有物理武器网格体挂载，返回 nullptr 触发纯肢体解剖学骨骼扫掠 (右手拳峰/左勾拳/踢击脚尖)
	return nullptr;
}

TArray<FName> ACWCharacter::GetWeaponTraceSockets() const
{
	// 徒手攻击：由人体解剖学骨骼自适应判定（返回空让采样器自适应走人体解剖学精准骨骼采样）
	return TArray<FName>();
}

bool ACWCharacter::IsInvulnerable() const
{
	return CombatComponent && CombatComponent->bIsIFrameActive;
}

void ACWCharacter::OnAttackHitLanded(const FCWPrecisionHitResult& HitInfo)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->ShowHitMarker();
		HUD->RecordCombatTarget(HitInfo.VictimActor.Get());
		if (!HitInfo.bParried && !HitInfo.bBlocked && !HitInfo.bPoiseBroken && HitInfo.DamageDealt > 0.0f)
		{
			HUD->AddFloatingDamage(HitInfo.DamageDealt, HitInfo.DamageDealt >= 35.0f, HitInfo.HitLocation);
		}
	}
}

void ACWCharacter::OnParrySuccess(AActor* Attacker)
{
	UE_LOG(LogCW, Log, TEXT("[Player] Parry SUCCESS against attacker %s!"), Attacker ? *Attacker->GetName() : TEXT("None"));
	TriggerBodyVisualFlash(FLinearColor(1.0f, 0.82f, 0.14f), 0.24f);
	TriggerCameraImpact(-4.2f, 10.0f);
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->RecordCombatTarget(Attacker);
		HUD->ShowNotification(TEXT("弹反成功！按 [X] 处决"), FLinearColor(1.0f, 0.86f, 0.16f), 1.8f);
	}
}

void ACWCharacter::OnPoiseBreak(AActor* Attacker)
{
	const ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker);
	const FString AttackerLabel = AttackerNPC
		? FString::Printf(TEXT("%s(%s)"), *AttackerNPC->NPCID.ToString(), *AttackerNPC->DisplayName.ToString())
		: (Attacker ? Attacker->GetName() : TEXT("None"));
	UE_LOG(LogCW, Warning, TEXT("[Player] Poise broken by %s!"), *AttackerLabel);
	TriggerBodyVisualFlash(FLinearColor(1.0f, 0.45f, 0.08f), 0.30f);
	TriggerCameraImpact(3.8f, 7.0f);
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->ShowNotification(TEXT("架势崩溃，陷入硬直"), FLinearColor(1.0f, 0.24f, 0.20f), 1.6f);
	}
}

void ACWCharacter::OnDeflected(const FVector& HitPoint, const FVector& HitNormal)
{
	UE_LOG(LogCW, Log, TEXT("[Player] Melee attack deflected!"));
	TriggerBodyVisualFlash(FLinearColor(0.20f, 0.65f, 1.0f), 0.22f);
	TriggerCameraImpact(2.0f, 8.5f);
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->AddCombatCallout(TEXT("弹刀!"), FLinearColor(1.0f, 0.62f, 0.20f), HitPoint + FVector(0.f, 0.f, 16.f), true);
	}
}

FVector ACWCharacter::GetLockOnTargetLocation() const
{
	return GetActorLocation() + FVector(0.f, 0.f, 40.f);
}

void ACWCharacter::OnWeaponArt()
{
	if (IsInputBlockedForUI()) return;

	// 刹停角色当前跑步/移动惯性，杜绝战技起手在地面滑步
	if (GetCharacterMovement())
	{
		GetCharacterMovement()->StopMovementImmediately();
	}

	if (CombatComponent)
	{
		if (CombatComponent->RequestWeaponArt())
		{
			APlayerController* PC = Cast<APlayerController>(GetController());
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				HUD->ShowNotification(TEXT("【武器战技】触发武器专属战技 (Weapon Art)"), FLinearColor(1.0f, 0.65f, 0.15f), 1.8f);
			}
		}
	}
}

void ACWCharacter::OnSwapWeapon()
{
	if (IsInputBlockedForUI()) return;

	// 动作系统极简解耦：仅保留空手搏击与肢体动作体系（服务于开放世界因果模拟与 0.5B 语义路由规划）
	// 直接移除外挂武器网格体与多武器挂载复杂性
	if (EquippedWeaponMesh)
	{
		EquippedWeaponMesh->SetStaticMesh(nullptr);
		EquippedWeaponMesh->SetVisibility(false);
		EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (MeleeWeaponMesh)
	{
		MeleeWeaponMesh->SetVisibility(false);
		MeleeWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	if (CombatComponent && DefaultMovesetAsset)
	{
		CombatComponent->EquipWeapon(DefaultMovesetAsset);
	}

	UpdateLocomotionAnimInstance();
}

void ACWCharacter::HandleWeaponEquipped(UCWWeaponDataAsset* WeaponData)
{
	if (!WeaponData) return;

	// 动作系统极简：物理武器网格体全部解耦移除，角色保持纯净 Manny 空手人体
	if (EquippedWeaponMesh)
	{
		EquippedWeaponMesh->SetStaticMesh(nullptr);
		EquippedWeaponMesh->SetVisibility(false);
		EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (MeleeWeaponMesh)
	{
		MeleeWeaponMesh->SetVisibility(false);
		MeleeWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	const FString MapName = GetWorld() ? GetWorld()->GetMapName() : TEXT("");
	if (MapName.Contains(TEXT("Arena")))
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
		{
			HUD->ShowNotification(
				TEXT("【格斗训练模式】徒手招式已就绪 (轻击三段 | 蓄力重击 | 闪避与弹反)"),
				FLinearColor(0.2f, 0.85f, 1.0f), 2.2f);
		}
	}

	UpdateLocomotionAnimInstance();
}
