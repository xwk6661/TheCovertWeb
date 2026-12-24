// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Combat/CWTargetingComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Character/CWNPCCharacter.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CollisionQueryParams.h"

UCWTargetingComponent::UCWTargetingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	MaxLockOnDistance = 1800.0f;
	BreakLockDistance = 2400.0f;
	LockCameraInterpSpeed = 9.0f;
	TargetHeightOffset = 45.0f;
	bIsLockedOn = false;
	LineOfSightLostTimer = 0.0f;
}

void UCWTargetingComponent::BeginPlay()
{
	Super::BeginPlay();
}

void UCWTargetingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bIsLockedOn || !LockedTargetActor.IsValid())
	{
		if (bIsLockedOn)
		{
			BreakLock();
		}
		else
		{
			SetComponentTickEnabled(false);
		}
		return;
	}

	AActor* Target = LockedTargetActor.Get();
	ACharacter* PlayerChar = Cast<ACharacter>(GetOwner());
	if (!Target || !PlayerChar)
	{
		BreakLock();
		return;
	}

	// 1. 目标死亡判定
	if (ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(Target))
	{
		if (NPC->IsDead())
		{
			// 自动尝试寻找下一个活体目标，找不到则脱锁
			AActor* NextTarget = FindBestLockOnTarget(0.0f);
			if (NextTarget && NextTarget != Target)
			{
				LockedTargetActor = NextTarget;
				OnTargetLockChanged.Broadcast(NextTarget);
			}
			else
			{
				BreakLock();
			}
			return;
		}
	}

	// 2. 超出最大脱锁距离判定
	const float Dist = FVector::Dist(PlayerChar->GetActorLocation(), Target->GetActorLocation());
	if (Dist > BreakLockDistance)
	{
		BreakLock();
		return;
	}

	// 3. 视线遮挡判定 (持续 1.2s 完全无视线则脱锁)
	if (!HasLineOfSightTo(Target))
	{
		LineOfSightLostTimer += DeltaTime;
		if (LineOfSightLostTimer >= MaxLostSightDuration)
		{
			BreakLock();
			return;
		}
	}
	else
	{
		LineOfSightLostTimer = 0.0f;
	}

	// 4. 驱动相机与角色朝向锁定目标
	APlayerController* PC = Cast<APlayerController>(PlayerChar->GetController());
	if (PC)
	{
		FVector CamLoc;
		FRotator CamRot;
		PC->GetPlayerViewPoint(CamLoc, CamRot);

		FVector TargetAimLoc = Target->GetActorLocation() + FVector(0.f, 0.f, TargetHeightOffset);
		FRotator DesiredRot = (TargetAimLoc - CamLoc).Rotation();
		DesiredRot.Roll = 0.0f;

		// 限制上下俯仰角在 [-45, +30] 度，防止镜头贴地穿模
		DesiredRot.Pitch = FMath::Clamp(DesiredRot.Pitch, -45.0f, 30.0f);

		FRotator NewControlRot = FMath::RInterpTo(PC->GetControlRotation(), DesiredRot, DeltaTime, LockCameraInterpSpeed);
		PC->SetControlRotation(NewControlRot);

		// 角色朝向对齐锁定目标 (开启八向扫射位移)
		if (UCharacterMovementComponent* MoveComp = PlayerChar->GetCharacterMovement())
		{
			MoveComp->bOrientRotationToMovement = false;

			// 若角色正在执行攻击（如飞踢旋转蒙太奇），由根运动接管朝向，不要强行拉扯打架
			bool bIsAttacking = false;
			if (UCWCombatComponent* Combat = PlayerChar->FindComponentByClass<UCWCombatComponent>())
			{
				bIsAttacking = (Combat->CurrentCombatState == ECWCombatActionState::Windup ||
				                Combat->CurrentCombatState == ECWCombatActionState::ActiveDamage ||
				                Combat->CurrentCombatState == ECWCombatActionState::Executing);
			}

			if (!bIsAttacking)
			{
				FRotator TargetYaw(0.f, (Target->GetActorLocation() - PlayerChar->GetActorLocation()).Rotation().Yaw, 0.f);
				PlayerChar->SetActorRotation(FMath::RInterpTo(PlayerChar->GetActorRotation(), TargetYaw, DeltaTime, LockCameraInterpSpeed * 1.2f));
			}
		}
	}
}

void UCWTargetingComponent::ToggleLockOn()
{
	if (bIsLockedOn)
	{
		BreakLock();
	}
	else
	{
		AActor* BestTarget = FindBestLockOnTarget(0.0f);
		if (BestTarget)
		{
			bIsLockedOn = true;
			LockedTargetActor = BestTarget;
			LineOfSightLostTimer = 0.0f;
			SetComponentTickEnabled(true);
			OnTargetLockChanged.Broadcast(BestTarget);

			if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
			{
				if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
				{
					MoveComp->bOrientRotationToMovement = false;
				}
			}
		}
	}
}

void UCWTargetingComponent::SwitchTarget(float Direction)
{
	if (!bIsLockedOn)
	{
		return;
	}

	AActor* NextTarget = FindBestLockOnTarget(Direction);
	if (NextTarget && NextTarget != LockedTargetActor.Get())
	{
		LockedTargetActor = NextTarget;
		LineOfSightLostTimer = 0.0f;
		OnTargetLockChanged.Broadcast(NextTarget);
	}
}

void UCWTargetingComponent::BreakLock()
{
	bIsLockedOn = false;
	LockedTargetActor = nullptr;
	LineOfSightLostTimer = 0.0f;
	SetComponentTickEnabled(false);
	OnTargetLockChanged.Broadcast(nullptr);

	// 恢复自由角色朝向
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			MoveComp->bOrientRotationToMovement = true;
		}
	}
}

AActor* UCWTargetingComponent::FindBestLockOnTarget(float SwitchDirection) const
{
	ACharacter* PlayerChar = Cast<ACharacter>(GetOwner());
	if (!PlayerChar) return nullptr;
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	APlayerController* PC = Cast<APlayerController>(PlayerChar->GetController());
	FVector CamLoc = PlayerChar->GetActorLocation();
	FVector CamFwd = PlayerChar->GetActorForwardVector();
	FVector CamRight = PlayerChar->GetActorRightVector();

	if (PC)
	{
		FRotator CamRot;
		PC->GetPlayerViewPoint(CamLoc, CamRot);
		CamFwd = CamRot.Vector();
		CamRight = FRotationMatrix(CamRot).GetScaledAxis(EAxis::Y);
	}

	AActor* BestCandidate = nullptr;
	float BestScore = 999999.0f;

	// [P1-4] 每帧热路径：锁定候选改走空间网格邻域查询（半径 = MaxLockOnDistance）
	TArray<ACWNPCCharacter*> Candidates;
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		Spatial->QueryNPCsInRadius(PlayerChar->GetActorLocation(), MaxLockOnDistance, Candidates, /*bAliveOnly*/ true);
	}

	for (ACWNPCCharacter* NPC : Candidates)
	{
		if (!NPC || NPC->IsDead() || NPC == PlayerChar)
		{
			continue;
		}

		if (LockedTargetActor.IsValid() && NPC == LockedTargetActor.Get())
		{
			continue; // 切锁时跳过当前已锁定目标
		}

		const float Dist = FVector::Dist(PlayerChar->GetActorLocation(), NPC->GetActorLocation());
		if (Dist > MaxLockOnDistance)
		{
			continue;
		}

		FVector ToTarget = (NPC->GetActorLocation() - CamLoc).GetSafeNormal();
		const float ForwardDot = FVector::DotProduct(CamFwd, ToTarget);

		// 必须在视口前方 120 度锥体之内 (Dot > 0.5)
		if (ForwardDot < 0.5f)
		{
			continue;
		}

		// 切锁方向过滤 (纯点积，置于昂贵物理射线检测之前减少无效 Trace)
		if (SwitchDirection != 0.0f)
		{
			const float RightDot = FVector::DotProduct(CamRight, ToTarget);
			if (SwitchDirection > 0.0f && RightDot < 0.15f)
			{
				continue;
			}
			if (SwitchDirection < 0.0f && RightDot > -0.15f)
			{
				continue;
			}
		}

		// 视线通畅性初检
		if (!HasLineOfSightTo(NPC))
		{
			continue;
		}

		// 评分公式：偏角惩罚 + 距离惩罚
		const float AnglePenalty = FMath::Acos(FMath::Clamp(ForwardDot, -1.0f, 1.0f)) * 57.2958f * 1.5f;
		const float DistPenalty = (Dist / MaxLockOnDistance) * 35.0f;
		const float Score = AnglePenalty + DistPenalty;

		if (Score < BestScore)
		{
			BestScore = Score;
			BestCandidate = NPC;
		}
	}

	return BestCandidate;
}

bool UCWTargetingComponent::HasLineOfSightTo(AActor* Target) const
{
	if (!Target) return false;
	UWorld* World = GetWorld();
	if (!World) return false;
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return false;

	FVector Start = OwnerActor->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	FVector End = Target->GetActorLocation() + FVector(0.f, 0.f, TargetHeightOffset);

	FCollisionQueryParams Params;
	Params.AddIgnoredActor(OwnerActor);
	Params.AddIgnoredActor(Target);

	FHitResult Hit;
	bool bHit = World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);
	return !bHit; // 没有静态遮挡即为有视线
}
