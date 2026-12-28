// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Combat/CWCombatComponent.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Core/CWProjectSettings.h"
#include "Combat/CWCombatTraceSolver.h"
#include "Combat/CWCombatAnimationLibrary.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Combat/CWTargetingComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "Simulation/CWWorldSimulation.h"
#include "Core/CWGameModeBase.h"
#include "GameplayTagContainer.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Core/CWLog.h"
#include "DrawDebugHelpers.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"

// Split from CWCombatComponent.cpp: offensive/defensive combat actions and delegation wrappers.

namespace
{
	/**
	 * @brief 战斗动作状态的可读名称，用于出招被拒时的诊断日志
	 * 注意：Shipping 开启 Unity Build 后本文件与 CWCombatComponent.cpp 会并入同一编译单元，
	 * 匿名命名空间内不能与其中的 CombatStateToText 同名，故改名区分。
	 */
	const TCHAR* CombatActionStateToText(ECWCombatActionState State)
	{
		switch (State)
		{
		case ECWCombatActionState::Idle:         return TEXT("Idle");
		case ECWCombatActionState::Windup:       return TEXT("Windup");
		case ECWCombatActionState::ActiveDamage: return TEXT("ActiveDamage");
		case ECWCombatActionState::Recovery:     return TEXT("Recovery");
		case ECWCombatActionState::Dodge:        return TEXT("Dodge");
		case ECWCombatActionState::Blocking:     return TEXT("Blocking");
		case ECWCombatActionState::Parrying:     return TEXT("Parrying");
		case ECWCombatActionState::Staggered:    return TEXT("Staggered");
		case ECWCombatActionState::PoiseBroken:  return TEXT("PoiseBroken");
		case ECWCombatActionState::Deflected:    return TEXT("Deflected");
		case ECWCombatActionState::Executing:    return TEXT("Executing");
		default:                                 return TEXT("Unknown");
		}
	}
}

bool UCWCombatComponent::RequestLightAttack()
{
	const TArray<FCWAttackData>& ActiveCombo = (CurrentWeapon && CurrentWeapon->LightAttackCombo.Num() > 0) ?
		CurrentWeapon->LightAttackCombo : LightAttackCombo;

	if (ActiveCombo.Num() == 0)
	{
		return false;
	}

	// 连招取消窗口：普通段落在 65%~70% 后允许衔接；踢腿终结技禁止提前打断，确保腿完全踢出再收招
	const float CancelGate = FMath::Max(ComboCancelRatio, 0.65f);
	const bool bInAttackState =
		(CurrentCombatState == ECWCombatActionState::Windup ||
		 CurrentCombatState == ECWCombatActionState::ActiveDamage ||
		 CurrentCombatState == ECWCombatActionState::Recovery);
	const bool bCanChainEarly = bInAttackState && !IsAttackKickType(PendingAttackData) && IsAttackMontagePlaying() && GetActiveAttackProgress() >= CancelGate;

	if (CanPerformAttack() || bCanChainEarly)
	{
		int32 TotalSteps = ActiveCombo.Num();
		if (TotalSteps == 1 && ActiveCombo[0].Montage && ActiveCombo[0].Montage->CompositeSections.Num() > 1)
		{
			TotalSteps = ActiveCombo[0].Montage->CompositeSections.Num();
		}

		const int32 DataIndex = FMath::Clamp(CurrentComboIndex, 0, ActiveCombo.Num() - 1);
		FCWAttackData AttackToExecute = ActiveCombo[DataIndex];

		if (AttackToExecute.Montage && AttackToExecute.Montage->CompositeSections.Num() > 1 && AttackToExecute.MontageSectionName.IsNone())
		{
			const int32 SecIdx = FMath::Clamp(CurrentComboIndex, 0, AttackToExecute.Montage->CompositeSections.Num() - 1);
			AttackToExecute.MontageSectionName = AttackToExecute.Montage->CompositeSections[SecIdx].SectionName;
		}

		if (!ExecuteAttack(AttackToExecute))
		{
			return false;
		}
		CurrentComboIndex = (CurrentComboIndex + 1) % TotalSteps;
		ComboResetTimer = 0.0f;
		return true;
	}
	else if (CurrentCombatState == ECWCombatActionState::ActiveDamage || CurrentCombatState == ECWCombatActionState::Windup)
	{
		BufferedAttack = ECWAttackType::Light1;
		BufferTimer = MaxBufferTime;
		EnsureCombatTickEnabled();
	}
	else
	{
		// 诊断日志：明确告知出招被拒的原因（状态锁 / 精力不足 / 无招式表）
		UE_LOG(LogCW, Warning, TEXT("[Combat] 轻击被拒绝: 状态=%s 精力=%.1f/%.1f 连招窗口=%s 招式表=%d 段"),
			CombatActionStateToText(CurrentCombatState), CurrentStamina, MaxStamina,
			bIsComboWindowOpen ? TEXT("OPEN") : TEXT("CLOSED"), ActiveCombo.Num());
	}

	return false;
}

bool UCWCombatComponent::RequestHeavyAttack()
{
	const FCWAttackData& Heavy = (CurrentWeapon && (CurrentWeapon->HeavyAttack.Montage || CurrentWeapon->HeavyAttack.AnimSequence)) ?
		CurrentWeapon->HeavyAttack : HeavyAttack;

	if (CanPerformAttack())
	{
		if (ExecuteAttack(Heavy))
		{
			CurrentComboIndex = 0;
			return true;
		}
		return false;
	}
	else if (CurrentCombatState == ECWCombatActionState::ActiveDamage || CurrentCombatState == ECWCombatActionState::Windup)
	{
		BufferedAttack = ECWAttackType::Heavy1;
		BufferTimer = MaxBufferTime;
		EnsureCombatTickEnabled();
	}
	else
	{
		UE_LOG(LogCW, Warning, TEXT("[Combat] 重击被拒绝: 状态=%s 精力=%.1f/%.1f 动画=%s"),
			CombatActionStateToText(CurrentCombatState), CurrentStamina, MaxStamina,
			(Heavy.Montage || Heavy.AnimSequence) ? TEXT("已配置") : TEXT("缺失"));
	}
	return false;
}

bool UCWCombatComponent::RequestWeaponArt()
{
	if (!CurrentWeapon || (!CurrentWeapon->WeaponArt.Montage && !CurrentWeapon->WeaponArt.AnimSequence))
	{
		UE_LOG(LogCW, Warning,
			TEXT("[Combat] 战技被拒绝: %s"),
			!CurrentWeapon ? TEXT("当前没有装配任何武器数据资产 (CurrentWeapon = nullptr)，请在角色蓝图指定 DefaultWeapon / AvailableWeapons")
			              : TEXT("武器数据资产的 WeaponArt 蒙太奇与动画序列均为空"));
		return false;
	}

	const FCWAttackData& Art = CurrentWeapon->WeaponArt;
	if (CanPerformAttack())
	{
		if (ExecuteAttack(Art))
		{
			CurrentComboIndex = 0;
			return true;
		}
		return false;
	}
	else if (CurrentCombatState == ECWCombatActionState::ActiveDamage || CurrentCombatState == ECWCombatActionState::Windup)
	{
		BufferedAttack = ECWAttackType::WeaponArt;
		BufferTimer = MaxBufferTime;
		EnsureCombatTickEnabled();
	}
	return false;
}

bool UCWCombatComponent::EquipWeapon(UCWWeaponDataAsset* NewWeapon)
{
	if (!NewWeapon)
	{
		return false;
	}

	SaveBaselineMovesetIfNeeded();
	RestoreBaselineMoveset();

	CurrentWeapon = NewWeapon;
	CurrentComboIndex = 0;
	EnsureCombatTickEnabled();
	if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(GetOwner()))
	{
		Streaming->PreloadWeaponPresentationAsync(NewWeapon);
	}

	if (NewWeapon->LightAttackCombo.Num() > 0)
	{
		LightAttackCombo = NewWeapon->LightAttackCombo;
	}
	if (NewWeapon->HeavyAttack.Montage || NewWeapon->HeavyAttack.AnimSequence)
	{
		HeavyAttack = NewWeapon->HeavyAttack;
	}
	if (NewWeapon->DodgeAttack.Montage || NewWeapon->DodgeAttack.AnimSequence)
	{
		DodgeAttack = NewWeapon->DodgeAttack;
	}
	if (NewWeapon->RiposteAttack.Montage || NewWeapon->RiposteAttack.AnimSequence)
	{
		RiposteAttack = NewWeapon->RiposteAttack;
	}
	if (NewWeapon->BlockAnimSequence)
	{
		BlockAnimSequence = NewWeapon->BlockAnimSequence;
	}
	if (NewWeapon->ParryAnimSequence)
	{
		ParryAnimSequence = NewWeapon->ParryAnimSequence;
	}

	// 切换武器时打断旧武器待战姿态，以便新武器待战姿态顺利接管
	if (ActiveIdleMontage)
	{
		if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
			{
				AnimInst->Montage_Stop(0.15f, ActiveIdleMontage);
			}
		}
		ActiveIdleMontage = nullptr;
	}

	OnWeaponEquipped.Broadcast(NewWeapon);
	return true;
}

bool UCWCombatComponent::RequestDodge(const FVector& Direction)
{
	if (!CanPerformDodge())
	{
		if (CurrentCombatState == ECWCombatActionState::Windup || CurrentCombatState == ECWCombatActionState::ActiveDamage || CurrentCombatState == ECWCombatActionState::Recovery)
		{
			bBufferedDodge = true;
			bBufferedParry = false;
			BufferedAttack = ECWAttackType::None;
			BufferedDodgeDirection = Direction;
			BufferTimer = MaxBufferTime;
			EnsureCombatTickEnabled();
		}
		return false;
	}

	if (!ConsumeStamina(DodgeStaminaCost))
	{
		return false;
	}

	SetCombatState(ECWCombatActionState::Dodge);

	float DodgeDuration = 0.55f;

	// 冲刺与物理位移
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		if (DodgeMontage)
		{
			float Length = Char->PlayAnimMontage(DodgeMontage);
			if (Length > 0.0f) DodgeDuration = Length;
		}
		else if (DodgeAnimSequence)
		{
			if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
			{
				UAnimMontage* DynMontage = AnimInst->PlaySlotAnimationAsDynamicMontage(
					DodgeAnimSequence,
					FName(TEXT("DefaultSlot")),
					0.15f, 0.15f, 1.0f
				);
				if (DynMontage)
				{
					DodgeDuration = DynMontage->GetPlayLength();
				}
			}
		}

		FVector DodgeDir = Direction.GetSafeNormal2D();
		if (DodgeDir.IsNearlyZero())
		{
			DodgeDir = Char->GetActorForwardVector().GetSafeNormal2D();
		}
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			MoveComp->Velocity.X = DodgeDir.X * 460.0f;
			MoveComp->Velocity.Y = DodgeDir.Y * 460.0f;
			if (MoveComp->IsMovingOnGround() && MoveComp->Velocity.Z > 0.0f)
			{
				MoveComp->Velocity.Z = 0.0f;
			}
		}
	}

	bIsIFrameActive = true;
	if (UWorld* World = GetWorld())
	{
		TWeakObjectPtr<UCWCombatComponent> WeakSelf(this);
		World->GetTimerManager().ClearTimer(IFrameTimerHandle);
		World->GetTimerManager().SetTimer(IFrameTimerHandle, [WeakSelf]()
		{
			if (UCWCombatComponent* Self = WeakSelf.Get())
			{
				Self->bIsIFrameActive = false;
			}
		}, FMath::Min(0.35f, DodgeDuration * 0.7f), false);

		World->GetTimerManager().ClearTimer(DodgeTimerHandle);
		// 收敛闪避状态锁上限至 0.65s，防止长动画蒙太奇导致玩家翻滚后重击/轻击长期被拒绝
		const float EffectiveDodgeStateDuration = FMath::Clamp(DodgeDuration, 0.35f, 0.65f);
		World->GetTimerManager().SetTimer(DodgeTimerHandle, [WeakSelf]()
		{
			if (UCWCombatComponent* Self = WeakSelf.Get())
			{
				if (ACharacter* OwnerChar = Cast<ACharacter>(Self->GetOwner()))
				{
					if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
					{
						MoveComp->Velocity.X = 0.0f;
						MoveComp->Velocity.Y = 0.0f;
					}
				}
				if (Self->CurrentCombatState == ECWCombatActionState::Dodge)
				{
					Self->SetCombatState(ECWCombatActionState::Idle);
				}
			}
		}, EffectiveDodgeStateDuration, false);
	}

	return true;
}

void UCWCombatComponent::RequestBlock(bool bEnable)
{
	if (bEnable)
	{
		if (CanBlock())
		{
			SetCombatState(ECWCombatActionState::Blocking);

			// 格挡防御姿态：支持蒙太奇与动画序列动态循环播放，松开右键即刻收招（绝不调用 Montage_Pause 导致全身定格与滑步）
			if (BlockMontage)
			{
				if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
				{
					Char->PlayAnimMontage(BlockMontage, 1.0f, BlockSectionName);
				}
			}
			else if (BlockAnimSequence)
			{
				if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
				{
					if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
					{
						ActiveBlockMontage = AnimInst->PlaySlotAnimationAsDynamicMontage(
							BlockAnimSequence,
							FName(TEXT("DefaultSlot")),
							0.15f, 0.15f, 1.0f,
							0 // 0 = 循环播放保持防御姿态
						);
					}
				}
			}
		}
	}
	else if (CurrentCombatState == ECWCombatActionState::Blocking)
	{
		SetCombatState(ECWCombatActionState::Idle);
	}
}

bool UCWCombatComponent::RequestParry()
{
	if (!CanParry())
	{
		if (CurrentCombatState == ECWCombatActionState::ActiveDamage || CurrentCombatState == ECWCombatActionState::Recovery)
		{
			bBufferedParry = true;
			bBufferedDodge = false;
			BufferedAttack = ECWAttackType::None;
			BufferTimer = MaxBufferTime;
			EnsureCombatTickEnabled();
		}
		return false;
	}

	if (!ConsumeStamina(ParryStaminaCost))
	{
		return false;
	}

	SetCombatState(ECWCombatActionState::Parrying);

	// 可选招架动画：若有蒙太奇则播放蒙太奇，若有招架序列则动态播放，否则仅使用时间窗口
	if (ParryMontage)
	{
		if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			Char->PlayAnimMontage(ParryMontage, ParryPlayRate, ParrySectionName);
			if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
			{
				if (!ParrySectionName.IsNone())
				{
					AnimInst->Montage_SetNextSection(ParrySectionName, NAME_None, ParryMontage);
				}
			}
		}
	}
	else if (ParryAnimSequence)
	{
		if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
			{
				AnimInst->PlaySlotAnimationAsDynamicMontage(
					ParryAnimSequence,
					FName(TEXT("DefaultSlot")),
					0.08f, 0.12f, ParryPlayRate
				);
			}
		}
	}

	// 弹反有效窗口与架势收招均为限时，避免 Parrying 状态永久锁死
	if (UWorld* World = GetWorld())
	{
		TWeakObjectPtr<UCWCombatComponent> WeakSelf(this);
		World->GetTimerManager().ClearTimer(ParryWindowTimerHandle);
		World->GetTimerManager().SetTimer(ParryWindowTimerHandle, [WeakSelf]()
		{
			if (UCWCombatComponent* Self = WeakSelf.Get())
			{
				Self->bIsParryWindowOpen = false;
			}
		}, FMath::Max(0.05f, ParryWindowDuration), false);

		World->GetTimerManager().ClearTimer(ParryRecoveryTimerHandle);
		World->GetTimerManager().SetTimer(ParryRecoveryTimerHandle, this, &UCWCombatComponent::RecoverFromParry, FMath::Max(ParryWindowDuration, ParryRecoveryTime), false);
	}
	return true;
}

bool UCWCombatComponent::RequestRiposte(AActor* Target)
{
	if (!Target || CurrentCombatState != ECWCombatActionState::Idle)
	{
		return false;
	}

	// 目标必须处于破防状态，且位于近身处决距离内
	UCWCombatComponent* TargetCombat = Target->FindComponentByClass<UCWCombatComponent>();
	if (!TargetCombat || TargetCombat->CurrentCombatState != ECWCombatActionState::PoiseBroken)
	{
		return false;
	}

	AActor* OwnerActor = GetOwner();
	if (OwnerActor && FVector::Dist2D(OwnerActor->GetActorLocation(), Target->GetActorLocation()) > 350.0f)
	{
		return false;
	}

	if (!ConsumeStamina(RiposteAttack.StaminaCost))
	{
		return false;
	}
	SetCombatState(ECWCombatActionState::Executing);
	TargetCombat->SetCombatState(ECWCombatActionState::Executing);
	RiposteTarget = Target;

	// 处决直接结算：假命中没有 Actor 句柄，不能复用扫掠判定
	CommitDamage(Target, OwnerActor, RiposteAttack.BaseDamage, RiposteAttack.PoiseDamage);
	LastHitVictimActor = Target;
	TriggerHitStop(0.14f, 0.04f);
	UCWCombatTraceSolver::TriggerRiposteImpactFeedback(this, Target, RiposteAttack.BaseDamage);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RiposteRecoveryTimerHandle);
		World->GetTimerManager().SetTimer(RiposteRecoveryTimerHandle, this, &UCWCombatComponent::RecoverFromRiposte, RiposteRecoveryTime, false);
	}

	return true;
}

void UCWCombatComponent::OpenComboWindow()
{
	bIsComboWindowOpen = true;
	UCWCombatTraceSolver::ConsumeBufferedCombatAction(this);
}

void UCWCombatComponent::CloseComboWindow()
{
	bIsComboWindowOpen = false;
}

void UCWCombatComponent::EndCurrentCombatAction()
{
	bIsHyperArmorActive = false;
	UCWCombatTraceSolver::FinishActiveAttackMontage(this);
	SetCombatState(ECWCombatActionState::Idle);
	CloseComboWindow();

	// 本次攻击结束：清空蒙太奇进度追踪，避免进度判定读取到已停止播放的旧蒙太奇
	ActiveAttackMontage = nullptr;
	ActiveSectionStartTime = 0.0f;
	ActiveSectionLength = 0.0f;

	UCWCombatTraceSolver::ConsumeBufferedCombatAction(this);
}


// 战斗判定与动画姿态薄转发

bool UCWCombatComponent::ExecuteAttack(const FCWAttackData& AttackData)
{
	const bool bStarted = UCWCombatTraceSolver::ExecuteAttack(this, AttackData);
	if (bStarted && GetOwner())
	{
		const FVector Origin = GetOwner()->GetActorLocation();
		const FVector Forward = GetOwner()->GetActorForwardVector();
		OnCombatFeedbackCue.Broadcast(FName(TEXT("Combat.Feedback.Swing")), Origin, Forward);
		if (CurrentWeapon && !CurrentWeapon->SwingSFX.IsNull())
		{
			UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(GetOwner());
			if (USoundBase* SwingSfx = Streaming ? Streaming->GetOrRequestAsync(CurrentWeapon->SwingSFX, FName(TEXT("CombatPresentation"))) : CurrentWeapon->SwingSFX.Get())
			{
				UGameplayStatics::PlaySoundAtLocation(GetWorld(), SwingSfx, Origin);
			}
		}
	}
	return bStarted;
}

void UCWCombatComponent::ProcessPrecisionHit(const FHitResult& SweepHit, const FVector& SwingDirection, float Damage, float PoiseDamage)
{
	UCWCombatTraceSolver::ProcessPrecisionHit(this, SweepHit, SwingDirection, Damage, PoiseDamage);
}

void UCWCombatComponent::TriggerHitStop(float Duration, float TimeDilation)
{
	UCWCombatTraceSolver::TriggerHitStop(this, Duration, TimeDilation);
}

void UCWCombatComponent::RestoreTimeDilation()
{
	UCWCombatTraceSolver::RestoreTimeDilation(this);
}

void UCWCombatComponent::TriggerDeflection(const FVector& ImpactPoint, const FVector& ImpactNormal)
{
	UCWCombatTraceSolver::TriggerDeflection(this, ImpactPoint, ImpactNormal);
}

void UCWCombatComponent::RecoverFromParry()
{
	UCWCombatTraceSolver::RecoverFromParry(this);
}

void UCWCombatComponent::RecoverFromStagger()
{
	UCWCombatTraceSolver::RecoverFromStagger(this);
}

void UCWCombatComponent::RecoverFromRiposte()
{
	UCWCombatTraceSolver::RecoverFromRiposte(this);
}

void UCWCombatComponent::RecoverFromActiveDamage()
{
	UCWCombatTraceSolver::RecoverFromActiveDamage(this);
}

bool UCWCombatComponent::HasWeaponTraceNotify(const UAnimSequenceBase* AnimAsset) const
{
	return UCWCombatTraceSolver::HasWeaponTraceNotify(this, AnimAsset);
}

void UCWCombatComponent::ExecuteFallbackHitWindow()
{
	UCWCombatTraceSolver::ExecuteFallbackHitWindow(this);
}

void UCWCombatComponent::PerformNativeWeaponSweep(float Damage, float PoiseDamage)
{
	UCWCombatTraceSolver::PerformNativeWeaponSweep(this, Damage, PoiseDamage);
}

void UCWCombatComponent::StopBlockMontage()
{
	UCWCombatTraceSolver::StopBlockMontage(this);
}

void UCWCombatComponent::StopParryMontage()
{
	UCWCombatTraceSolver::StopParryMontage(this);
}

void UCWCombatComponent::CommitDamage(AActor* Victim, AActor* Attacker, float Damage, float PoiseDamage)
{
	UCWCombatTraceSolver::CommitDamage(this, Victim, Attacker, Damage, PoiseDamage);
}

void UCWCombatComponent::RefreshCombatStance(float Duration)
{
	UCWCombatAnimationLibrary::RefreshCombatStance(this, Duration);
	EnsureCombatTickEnabled();
}

void UCWCombatComponent::ExitCombatStance()
{
	UCWCombatAnimationLibrary::ExitCombatStance(this);
}

void UCWCombatComponent::UpdateWeaponIdleAnimation(float DeltaTime)
{
	UCWCombatAnimationLibrary::UpdateWeaponIdleAnimation(this, DeltaTime);
}

void UCWCombatComponent::ApplyAnimSetDefaults(const UCWCharacterAnimSetDataAsset* AnimSet)
{
	if (!AnimSet)
	{
		return;
	}

	UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(GetOwner());
	if (Streaming)
	{
		Streaming->PreloadCharacterAnimSetAsync(AnimSet, FName(TEXT("CoreAnimSet")));
	}
	auto ResolveSoft = [Streaming](const auto& SoftPtr, const TCHAR* Tag)
	{
		if (auto* Loaded = SoftPtr.Get())
		{
			return Loaded;
		}
		return Streaming ? Streaming->ResolveWithTrackedFallback(SoftPtr, Tag) : UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(SoftPtr, Tag);
	};

	// 只填充"当前为空"的槽位：蓝图为单个角色显式指派的动作优先于动作集默认值
	if (!DodgeAnimSequence)
	{
		DodgeAnimSequence = ResolveSoft(AnimSet->DodgeAnim, TEXT("Combat.DodgeAnim"));
	}
	if (!BlockAnimSequence)
	{
		BlockAnimSequence = ResolveSoft(AnimSet->BlockAnim, TEXT("Combat.BlockAnim"));
		if (BlockAnimSequence)
		{
			BlockPoseTime = AnimSet->BlockPoseTime;
		}
	}
	if (!HitReactAnimSequence)
	{
		HitReactAnimSequence = ResolveSoft(AnimSet->HitReactLight, TEXT("Combat.HitReactLight"));
	}
	if (!HeavyHitReactAnimSequence)
	{
		HeavyHitReactAnimSequence = ResolveSoft(AnimSet->HitReactHeavy, TEXT("Combat.HitReactHeavy"));
	}

	UAnimMontage* ComboMontage = ResolveSoft(AnimSet->ComboMontage, TEXT("Combat.ComboMontage"));
	UAnimMontage* ChargedMontage = ResolveSoft(AnimSet->ChargedMontage, TEXT("Combat.ChargedMontage"));

	// 招式表在构造函数里已建好骨架（数值与段名），此处只补蒙太奇指针
	for (FCWAttackData& Attack : LightAttackCombo)
	{
		if (!Attack.Montage)
		{
			Attack.Montage = ComboMontage;
		}
	}
	if (!HeavyAttack.Montage)
	{
		HeavyAttack.Montage = ChargedMontage;
	}

	UE_LOG(LogCW, Verbose, TEXT("[CombatComponent] 动作集已应用：闪避=%s 格挡=%s 连招蒙太奇=%s 重击蒙太奇=%s"),
		DodgeAnimSequence ? *DodgeAnimSequence->GetName() : TEXT("NONE"),
		BlockAnimSequence ? *BlockAnimSequence->GetName() : TEXT("NONE"),
		ComboMontage ? *ComboMontage->GetName() : TEXT("NONE"),
		ChargedMontage ? *ChargedMontage->GetName() : TEXT("NONE"));
}

void UCWCombatComponent::EnsureCombatTickEnabled()
{
	if (!IsComponentTickEnabled()) { SetComponentTickEnabled(true); }
}

void UCWCombatComponent::SaveBaselineMovesetIfNeeded()
{
	if (bHasSavedBaselineMoveset) { return; }
	bHasSavedBaselineMoveset = true;
	BaselineLightAttackCombo = LightAttackCombo;
	BaselineHeavyAttack = HeavyAttack;
	BaselineDodgeAttack = DodgeAttack;
	BaselineRiposteAttack = RiposteAttack;
	BaselineBlockAnimSequence = BlockAnimSequence;
	BaselineParryAnimSequence = ParryAnimSequence;
}

void UCWCombatComponent::RestoreBaselineMoveset()
{
	if (!bHasSavedBaselineMoveset) { return; }
	LightAttackCombo = BaselineLightAttackCombo;
	HeavyAttack = BaselineHeavyAttack;
	DodgeAttack = BaselineDodgeAttack;
	RiposteAttack = BaselineRiposteAttack;
	BlockAnimSequence = BaselineBlockAnimSequence;
	ParryAnimSequence = BaselineParryAnimSequence;
}
