// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWLocomotionComponent.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "EngineUtils.h"

UCWLocomotionComponent::UCWLocomotionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

ACWCharacter* UCWLocomotionComponent::GetOwnerCharacter() const
{
	return Cast<ACWCharacter>(GetOwner());
}

void UCWLocomotionComponent::ToggleStealthMode()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->IsInputBlockedForUI()) return;
	Char->SetStealthMode(!Char->bIsStealthMode);
}

void UCWLocomotionComponent::SetStealthMode(bool bEnable)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	UCharacterMovementComponent* CMC = Char->GetCharacterMovement();
	if (bEnable)
	{
		if (Char->bIsStealthMode && Char->bIsCrouched)
		{
			return;
		}
		Char->Crouch(false);
		if (CMC && CMC->CanCrouchInCurrentState() && !Char->bIsCrouched)
		{
			CMC->Crouch(false);
		}
		if (!Char->bIsStealthMode && Char->bIsCrouched)
		{
			HandleCrouchStateChanged(true);
		}
		else if (!Char->bIsStealthMode && (!CMC || !CMC->CanCrouchInCurrentState()))
		{
			if (UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
			{
				const float OldHalf = Capsule->GetUnscaledCapsuleHalfHeight();
				if (OldHalf > 56.5f)
				{
					Capsule->SetCapsuleHalfHeight(56.0f, true);
					Char->AddActorWorldOffset(FVector(0.f, 0.f, -(OldHalf - 56.0f)), true);
				}
			}
			Char->SetIsCrouched(true);
			HandleCrouchStateChanged(true);
		}
	}
	else
	{
		if (!Char->bIsStealthMode && !Char->bIsCrouched)
		{
			return;
		}
		Char->UnCrouch(false);
		if (CMC && Char->bIsCrouched)
		{
			CMC->UnCrouch(false);
		}
		UCapsuleComponent* Capsule = Char->GetCapsuleComponent();
		const bool bStillCompressed = Capsule && !FMath::IsNearlyEqual(Capsule->GetUnscaledCapsuleHalfHeight(), 96.0f, 0.5f);
		if (Char->bIsCrouched || bStillCompressed)
		{
			// 检查是否被静态环境顶板(WorldStatic)阻挡；若仅与其它 Pawn 轻微重叠或由无地面的出生测试进入蹲伏，允许安全恢复站立
			if (Capsule)
			{
				const float CurrentHalfH = Capsule->GetScaledCapsuleHalfHeight();
				const float StandHalfH = 96.0f * Capsule->GetShapeScale();
				const float DeltaH = StandHalfH - CurrentHalfH;
				const FVector StandLoc = Char->GetActorLocation() + FVector(0.f, 0.f, DeltaH);
				FCollisionQueryParams Params(SCENE_QUERY_STAT(CWUnCrouchEnvCheck), false, Char);
				const bool bEnvBlocked = Char->GetWorld() && Char->GetWorld()->OverlapBlockingTestByChannel(
					StandLoc,
					FQuat::Identity,
					ECC_WorldStatic,
					FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), StandHalfH + 1.0f),
					Params);
				if (!bEnvBlocked)
				{
					if (bStillCompressed)
					{
						Char->AddActorWorldOffset(FVector(0.f, 0.f, DeltaH), false, nullptr, ETeleportType::TeleportPhysics);
						Capsule->SetCapsuleHalfHeight(96.0f, false);
					}
					Char->SetIsCrouched(false);
					HandleCrouchStateChanged(false);
				}
			}
		}
		else if (!Char->bIsCrouched && Char->bIsStealthMode)
		{
			HandleCrouchStateChanged(false);
		}
	}
}

void UCWLocomotionComponent::HandleCrouchStateChanged(bool bCrouched)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char || Char->bIsStealthMode == bCrouched)
	{
		return;
	}

	Char->bIsStealthMode = bCrouched;

	// 1. 骨骼与调试碰撞体严密贴地调校（站立半高 96cm <-> 蹲伏半高 56cm）
	if (USkeletalMeshComponent* MeshComp = Char->GetMesh())
	{
		FVector MeshLoc = MeshComp->GetRelativeLocation();
		MeshLoc.Z = bCrouched ? -56.0f : -96.0f;
		MeshComp->SetRelativeLocation(MeshLoc);
		// Super::OnStartCrouch/OnEndCrouch 直接改写 GetRelativeLocation_DirectMutable()，
		// 导致 SetRelativeLocation 因值相等提前返回；原地静止时必须显式刷新变换与渲染矩阵，否则网格体滞留旧偏移 40cm。
		MeshComp->UpdateComponentToWorld(EUpdateTransformFlags::SkipPhysicsUpdate, ETeleportType::TeleportPhysics);
		MeshComp->MarkRenderTransformDirty();
	}
	if (Char->AvatarMesh)
	{
		if (bCrouched)
		{
			Char->AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, -40.f));
			Char->AvatarMesh->SetRelativeScale3D(FVector(0.85f, 0.85f, 1.12f));
		}
		else
		{
			Char->AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
			Char->AvatarMesh->SetRelativeScale3D(FVector(0.85f, 0.85f, 1.92f));
		}
	}
	if (Char->MeleeWeaponMesh)
	{
		Char->MeleeWeaponMesh->SetRelativeLocation(bCrouched ? FVector(20.f, 32.f, -25.f) : FVector(20.f, 32.f, -10.f));
	}

	Char->UpdateMovementConstraints();
	Char->UpdateLocomotionAnimInstance();

	// 2. 分层蹲伏过渡（零 WASD 锁、零脚底滑步）：
	//    - 下半身与骨盆由 ABP_Unarmed 内 BlendListByBool(bCWIsCrouching) 在 Idle/Walk/Run 与 BS_Crouch_Locomotion 间 0.22s 平滑混入
	//    - 上半身通过 spine_01 以上 UpperBody 插槽轻度叠加下蹲沉肩动作，与下半身即时步态互不干扰
	if (USkeletalMeshComponent* MeshComp = Char->GetMesh())
	{
		if (UAnimInstance* AnimInst = MeshComp->GetAnimInstance())
		{
			if (bCrouched)
			{
				UAnimSequence* TransSeq = nullptr;
				if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
				{
					if (const UCWCharacterAnimSetDataAsset* AnimSet = Settings->ResolveCharacterAnimSet())
					{
						TransSeq = AnimSet->CrouchTransitionAnim.Get();
						if (!TransSeq)
						{
							if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(Char))
							{
								TransSeq = Streaming->GetOrRequestAsync(AnimSet->CrouchTransitionAnim, FName(TEXT("CoreAnimSet")));
							}
						}
					}
				}
				if (TransSeq)
				{
					AnimInst->PlaySlotAnimationAsDynamicMontage(
						TransSeq,
						FName(TEXT("UpperBody")),
						0.10f,
						0.18f,
						2.15f);
				}
			}
			else
			{
				AnimInst->StopSlotAnimation(0.14f, FName(TEXT("UpperBody")));
			}
		}
	}

	APlayerController* PC = Cast<APlayerController>(Char->GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		if (Char->bIsStealthMode)
		{
			AIHUD->ShowNotification(TEXT("【姿态切换】进入潜行模式 (脚步无声，隐匿感知生效)"), FLinearColor(0.2f, 0.85f, 0.95f), 2.0f);
		}
		else
		{
			AIHUD->ShowNotification(TEXT("【姿态切换】恢复站立行走"), FLinearColor(0.8f, 0.8f, 0.8f), 1.5f);
		}
	}

	UE_LOG(LogCW, Log, TEXT("[Player] 潜行状态变动: %s"), Char->bIsStealthMode ? TEXT("ENABLED") : TEXT("DISABLED"));
}

void UCWLocomotionComponent::UpdateStealthState(float DeltaTime)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	UWorld* World = Char->GetWorld();
	if (!World)
	{
		return;
	}

	ECWStealthState HighestState = ECWStealthState::Hidden;

	// 空间网格邻域内检测感知警戒级别（消除全图 TActorIterator）
	TArray<ACWNPCCharacter*> NearbyNPCs;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		Spatial->QueryNPCsInRadius(Char->GetActorLocation(), 1600.0f, NearbyNPCs, true);
	}
	for (ACWNPCCharacter* NPC : NearbyNPCs)
	{
		if (!NPC || NPC->IsDead())
		{
			continue;
		}

		// 判定是否有存活 NPC 能够直视玩家
		if (NPC->CanSeeActor(Char))
		{
			HighestState = ECWStealthState::Detected;
			break;
		}

		// 检查警戒状态：若有 NPC 处于战斗或警觉状态且在较近范围内
		const float Dist = FVector::Dist(Char->GetActorLocation(), NPC->GetActorLocation());
		if (Dist < NPC->PerceptionHearingRadius * 1.6f)
		{
			if (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee)
			{
				if (HighestState < ECWStealthState::Caution)
				{
					HighestState = ECWStealthState::Caution;
				}
			}
		}
	}

	Char->CurrentStealthState = HighestState;
}

void UCWLocomotionComponent::UpdateMovementConstraints()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (!Char->SpecialStats || !Char->GetCharacterMovement())
	{
		return;
	}

	float TargetBaseSpeed = -1.0f;
	if (Char->bIsStealthMode)
	{
		TargetBaseSpeed = Char->SpecialStats->SneakWalkSpeed;
	}
	else if (Char->bIsWalking)
	{
		TargetBaseSpeed = Char->SpecialStats->WalkSpeed;
	}
	else
	{
		TargetBaseSpeed = Char->SpecialStats->JogSpeed;
	}

	const float DerivedSpeed = Char->SpecialStats->CalculateDerivedMovementSpeed(TargetBaseSpeed, Char->bIsStealthMode);
	Char->GetCharacterMovement()->MaxWalkSpeed = DerivedSpeed;
	Char->GetCharacterMovement()->MaxWalkSpeedCrouched = Char->SpecialStats->CalculateDerivedMovementSpeed(Char->SpecialStats->SneakWalkSpeed, true);

	// 负重约束：当持有总重量超过 SPECIAL 最大负重时，移速削减，禁用跳跃；潜行时亦禁用跳跃以保隐匿
	if (Char->SpecialStats->IsOverencumbered())
	{
		Char->GetCharacterMovement()->JumpZVelocity = 0.0f;
		UE_LOG(LogCW, Warning, TEXT("[Player] OVERENCUMBERED! Current: %.1fkg / Max: %.1fkg (Walk Speed: %.1f cm/s, Jump disabled)"),
			Char->SpecialStats->CurrentCarryWeight, Char->SpecialStats->GetMaxCarryWeight(), DerivedSpeed);
	}
	else
	{
		Char->GetCharacterMovement()->JumpZVelocity = Char->bIsStealthMode ? 0.0f : 500.0f;
	}
}

void UCWLocomotionComponent::ToggleWalkRun()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->IsInputBlockedForUI()) return;
	Char->SetWalking(!Char->bIsWalking);
}

void UCWLocomotionComponent::SetWalking(bool bEnable)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	Char->bIsWalking = bEnable;
	Char->UpdateMovementConstraints();

	APlayerController* PC = Cast<APlayerController>(Char->GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		const float CurrentSpeed = Char->GetCharacterMovement() ? Char->GetCharacterMovement()->MaxWalkSpeed : 0.0f;
		if (Char->bIsWalking)
		{
			AIHUD->ShowNotification(FString::Printf(TEXT("【移动模式】已切换为：沉稳步行 (Walk: %.0f cm/s)"), CurrentSpeed), FLinearColor(0.3f, 0.85f, 0.45f), 2.0f);
		}
		else
		{
			AIHUD->ShowNotification(FString::Printf(TEXT("【移动模式】已切换为：标准慢跑 (Jog: %.0f cm/s)"), CurrentSpeed), FLinearColor(0.9f, 0.75f, 0.3f), 2.0f);
		}
	}
}

void UCWLocomotionComponent::AdjustCurrentMovementSpeed(float DeltaSpeed)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (!Char->SpecialStats) return;

	FString ModeName;
	float NewBase = 0.0f;

	if (Char->bIsStealthMode)
	{
		ModeName = TEXT("潜行 (Stealth)");
		Char->SpecialStats->SneakWalkSpeed = FMath::Clamp(Char->SpecialStats->SneakWalkSpeed + DeltaSpeed, 40.0f, 220.0f);
		NewBase = Char->SpecialStats->SneakWalkSpeed;
	}
	else if (Char->bIsWalking)
	{
		ModeName = TEXT("步行 (Walk)");
		Char->SpecialStats->WalkSpeed = FMath::Clamp(Char->SpecialStats->WalkSpeed + DeltaSpeed, 40.0f, 400.0f);
		NewBase = Char->SpecialStats->WalkSpeed;
	}
	else
	{
		ModeName = TEXT("慢跑 (Jog)");
		Char->SpecialStats->JogSpeed = FMath::Clamp(Char->SpecialStats->JogSpeed + DeltaSpeed, 100.0f, 1000.0f);
		NewBase = Char->SpecialStats->JogSpeed;
	}

	Char->UpdateMovementConstraints();

	const float Effective = Char->GetCharacterMovement() ? Char->GetCharacterMovement()->MaxWalkSpeed : NewBase;

	APlayerController* PC = Cast<APlayerController>(Char->GetController());
	ACWHUD* AIHUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	if (AIHUD)
	{
		AIHUD->ShowNotification(
			FString::Printf(TEXT("【移速微调】模式: %s | 设定: %.0f cm/s (实际派生: %.0f cm/s)"), *ModeName, NewBase, Effective),
			FLinearColor(0.25f, 0.85f, 1.0f), 
			1.5f
		);
	}
	UE_LOG(LogCW, Log, TEXT("[MovementSpeed] Mode: %s, Base: %.1f, Derived: %.1f"), *ModeName, NewBase, Effective);
}

void UCWLocomotionComponent::OnSpeedDecreaseKey()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->IsInputBlockedForUI()) return;
	Char->AdjustCurrentMovementSpeed(-20.0f);
}

void UCWLocomotionComponent::OnSpeedIncreaseKey()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->IsInputBlockedForUI()) return;
	Char->AdjustCurrentMovementSpeed(20.0f);
}

void UCWLocomotionComponent::SetWalkSpeed(float NewSpeed)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->SpecialStats && NewSpeed > 0.0f)
	{
		Char->SpecialStats->WalkSpeed = NewSpeed;
		Char->UpdateMovementConstraints();
		Char->AdjustCurrentMovementSpeed(0.0f);
	}
}

void UCWLocomotionComponent::SetJogSpeed(float NewSpeed)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->SpecialStats && NewSpeed > 0.0f)
	{
		Char->SpecialStats->JogSpeed = NewSpeed;
		Char->UpdateMovementConstraints();
		Char->AdjustCurrentMovementSpeed(0.0f);
	}
}

void UCWLocomotionComponent::SetCrouchSpeed(float NewSpeed)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->SpecialStats && NewSpeed > 0.0f)
	{
		Char->SpecialStats->SneakWalkSpeed = FMath::Clamp(NewSpeed, 40.0f, 220.0f);
		Char->UpdateMovementConstraints();
		Char->AdjustCurrentMovementSpeed(0.0f);
	}
}

void UCWLocomotionComponent::SetSpeedMultiplier(float NewMultiplier)
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	if (Char->SpecialStats && NewMultiplier > 0.0f)
	{
		Char->SpecialStats->CustomSpeedMultiplier = NewMultiplier;
		Char->UpdateMovementConstraints();
		Char->AdjustCurrentMovementSpeed(0.0f);
	}
}

void UCWLocomotionComponent::ApplyRootMotionMode()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInst)
	{
		return;
	}

	AnimInst->RootMotionMode = Char->bAllowMontageRootMotion
		? ERootMotionMode::RootMotionFromMontagesOnly
		: ERootMotionMode::IgnoreRootMotion;
	Char->bRootMotionModeApplied = true;

	UE_LOG(LogCW, Log, TEXT("[Combat] 根运动模式已同步: %s（关闭时动画不再驱动胶囊体，位移完全由代码控制）"),
		Char->bAllowMontageRootMotion ? TEXT("RootMotionFromMontagesOnly") : TEXT("IgnoreRootMotion"));
}

void UCWLocomotionComponent::UpdateLocomotionAnimInstance()
{
	ACWCharacter* Char = GetOwnerCharacter();
	if (!Char)
	{
		return;
	}

	USkeletalMeshComponent* MeshComp = Char->GetMesh();
	if (!MeshComp)
	{
		return;
	}

	// 统一使用已内嵌站立/蹲伏分层混合状态机的 ABP_Unarmed，杜绝 SetAnimInstanceClass 切换重置姿态造成瞬移抽帧
	// 动画蓝图类由 UCWProjectSettings::CharacterAnimSet -> ACWCharacter::ApplyProjectAnimSet() 注入；
	// 这里不再做硬编码 LoadClass 兜底，缺失时保持当前动画蓝图并告警。
	TSubclassOf<UAnimInstance> TargetClass = Char->UnarmedAnimBPClass;
	if (!TargetClass && !bWarnedMissingAnimBP)
	{
		bWarnedMissingAnimBP = true;
		UE_LOG(LogCW, Warning, TEXT("[Locomotion] UnarmedAnimBPClass 未配置（检查 CharacterAnimSet 动作集），跳过动画蓝图切换。"));
	}

	if (TargetClass && TargetClass != Char->CurrentAppliedAnimBPClass)
	{
		MeshComp->SetAnimInstanceClass(TargetClass);
		Char->CurrentAppliedAnimBPClass = TargetClass;
		Char->bRootMotionModeApplied = false;
		Char->ApplyRootMotionMode();
		UE_LOG(LogCW, Log, TEXT("[Combat] 角色移动动画蓝图已更新: %s (潜行=%s, 纯徒手基座)"),
			*TargetClass->GetName(),
			Char->bIsStealthMode ? TEXT("True") : TEXT("False"));
	}
}
