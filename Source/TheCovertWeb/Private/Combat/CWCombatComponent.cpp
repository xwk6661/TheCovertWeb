// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Combat/CWCombatComponent.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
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
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Core/CWLog.h"
#include "Core/CWProfiling.h"
#include "DrawDebugHelpers.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"


bool UCWCombatComponent::bGlobalCombatDebugEnabled = false;

void UCWCombatComponent::ToggleGlobalCombatDebug()
{
	bGlobalCombatDebugEnabled = !bGlobalCombatDebugEnabled;
}

bool UCWCombatComponent::IsGlobalCombatDebugEnabled()
{
	return bGlobalCombatDebugEnabled;
}

namespace
{
	/** @brief 战斗动作状态的可读名称，用于出招被拒时的诊断日志 */
	const TCHAR* CombatStateToText(ECWCombatActionState State)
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

UCWCombatComponent::UCWCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	MaxStamina = 100.0f;
	CurrentStamina = 100.0f;
	StaminaRegenRate = 35.0f;
	StaminaRegenDelay = 1.0f;
	DodgeStaminaCost = 22.0f;
	ParryStaminaCost = 15.0f;

	MaxPoise = 100.0f;
	CurrentPoise = 100.0f;
	PoiseRegenRate = 22.0f;
	PoiseRegenDelay = 3.5f;
	PoiseBrokenDuration = 3.2f;

	CurrentCombatState = ECWCombatActionState::Idle;
	CurrentComboIndex = 0;
	bIsComboWindowOpen = false;
	bIsParryWindowOpen = false;
	bIsIFrameActive = false;
	bIsHyperArmorActive = false;

	ComboCancelRatio = 0.70f;
	GlobalAttackSpeedScale = 1.0f;
	StaggerRecoveryTime = 0.50f;
	AttackLungeSpeed = 220.0f;

	// 默认填充三段开箱即用的类魂轻击连招与重击参数。
	// 蒙太奇指针留空，由 ApplyAnimSetDefaults（BeginPlay 读取 CharacterAnimSet）统一补齐。
	if (LightAttackCombo.Num() == 0)
	{
		FCWAttackData Light1;
		Light1.AttackName = TEXT("Light_Slash_1");
		Light1.AttackType = ECWAttackType::Light1;
		Light1.StaminaCost = 16.0f;
		Light1.BaseDamage = 22.0f;
		Light1.PoiseDamage = 30.0f;
		Light1.MontageSectionName = FName(TEXT("Melee01"));
		LightAttackCombo.Add(Light1);

		FCWAttackData Light2;
		Light2.AttackName = TEXT("Light_Slash_2");
		Light2.AttackType = ECWAttackType::Light2;
		Light2.StaminaCost = 18.0f;
		Light2.BaseDamage = 26.0f;
		Light2.PoiseDamage = 35.0f;
		Light2.MontageSectionName = FName(TEXT("Melee02"));
		LightAttackCombo.Add(Light2);

		FCWAttackData Light3;
		Light3.AttackName = TEXT("Light_Slash_3_Finisher");
		Light3.AttackType = ECWAttackType::Light3;
		Light3.StaminaCost = 25.0f;
		Light3.BaseDamage = 38.0f;
		Light3.PoiseDamage = 55.0f;
		Light3.MontageSectionName = FName(TEXT("Melee03"));
		LightAttackCombo.Add(Light3);
	}

	HeavyAttack.AttackName = TEXT("Heavy_Overhead");
	HeavyAttack.AttackType = ECWAttackType::Heavy1;
	HeavyAttack.StaminaCost = 35.0f;
	HeavyAttack.BaseDamage = 52.0f;
	HeavyAttack.PoiseDamage = 80.0f;
	HeavyAttack.bHasHyperArmor = true;

	RiposteAttack.AttackName = TEXT("Critical_Riposte");
	RiposteAttack.AttackType = ECWAttackType::Riposte;
	RiposteAttack.StaminaCost = 10.0f;
	RiposteAttack.BaseDamage = 110.0f;
	RiposteAttack.PoiseDamage = 100.0f;
}

void UCWCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	if (DefaultWeapon)
	{
		EquipWeapon(DefaultWeapon);
	}
}

void UCWCombatComponent::CancelAllActionsAndTimers()
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TM = World->GetTimerManager();
		TM.ClearTimer(HitStopTimerHandle);
		TM.ClearTimer(CombatActionEndTimerHandle);
		TM.ClearTimer(ComboWindowTimerHandle);
		TM.ClearTimer(DodgeTimerHandle);
		TM.ClearTimer(IFrameTimerHandle);
		TM.ClearTimer(ParryWindowTimerHandle);
		TM.ClearTimer(ParryRecoveryTimerHandle);
		TM.ClearTimer(StaggerRecoveryTimerHandle);
		TM.ClearTimer(RiposteRecoveryTimerHandle);
		TM.ClearTimer(FallbackHitTimerHandle);
		TM.ClearTimer(FallbackRecoveryTimerHandle);
		TM.ClearTimer(FinisherHopTimerHandle);
		TM.ClearTimer(DeflectRecoveryTimerHandle);
	}
	bIsIFrameActive = false;
	bIsParryWindowOpen = false;
	bIsComboWindowOpen = false;
	ActiveAttackMontage = nullptr;
	UCWCombatTraceSolver::RestoreTimeDilation(this);
	SetCombatState(ECWCombatActionState::Idle);
}

void UCWCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelAllActionsAndTimers();
	Super::EndPlay(EndPlayReason);
}

void UCWCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	CW_PROFILE_SCOPE(CW_CombatComponent_Tick);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_CombatTick);
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f) { return; }

	bool bNeedsTick = false;
	if (StaminaDelayTimer > 0.0f) { StaminaDelayTimer -= DeltaTime; bNeedsTick = true; }
	else if (CurrentStamina < MaxStamina && CurrentCombatState != ECWCombatActionState::Blocking)
	{
		CurrentStamina = FMath::Clamp(CurrentStamina + StaminaRegenRate * DeltaTime, 0.0f, MaxStamina);
		bNeedsTick = (CurrentStamina < MaxStamina);
		if (CurrentStamina >= MaxStamina || FMath::Abs(CurrentStamina - LastBroadcastStamina) >= 0.5f)
		{
			LastBroadcastStamina = CurrentStamina;
			OnStaminaChanged.Broadcast(CurrentStamina, MaxStamina);
		}
	}
	else if (CurrentStamina < MaxStamina) { bNeedsTick = true; }

	if (CurrentCombatState == ECWCombatActionState::PoiseBroken)
	{
		bNeedsTick = true;
		PoiseBrokenTimer -= DeltaTime;
		if (PoiseBrokenTimer <= 0.0f) { ResetPoise(); SetCombatState(ECWCombatActionState::Idle); }
	}
	else if (PoiseDelayTimer > 0.0f) { PoiseDelayTimer -= DeltaTime; bNeedsTick = true; }
	else if (CurrentPoise < MaxPoise)
	{
		CurrentPoise = FMath::Clamp(CurrentPoise + PoiseRegenRate * DeltaTime, 0.0f, MaxPoise);
		bNeedsTick = (CurrentPoise < MaxPoise);
		if (CurrentPoise >= MaxPoise || FMath::Abs(CurrentPoise - LastBroadcastPoise) >= 0.5f)
		{
			LastBroadcastPoise = CurrentPoise;
			OnPoiseChanged.Broadcast(CurrentPoise, MaxPoise);
		}
	}

	if (BufferTimer > 0.0f)
	{
		bNeedsTick = true;
		BufferTimer -= DeltaTime;
		if (BufferTimer <= 0.0f) { BufferedAttack = ECWAttackType::None; }
	}
	if (CurrentComboIndex > 0 && CurrentCombatState == ECWCombatActionState::Idle)
	{
		bNeedsTick = true;
		ComboResetTimer += DeltaTime;
		if (ComboResetTimer >= MaxComboResetDelay) { CurrentComboIndex = 0; ComboResetTimer = 0.0f; }
	}
	if (IsCombatDebugVisualsEnabled()) { bNeedsTick = true; DrawCombatDebugVisuals(); }
	if (bIsInCombatStance && CombatStanceTimer > 0.0f)
	{
		bNeedsTick = true;
		CombatStanceTimer -= DeltaTime;
		if (CombatStanceTimer <= 0.0f) { bIsInCombatStance = false; CombatStanceTimer = 0.0f; }
	}
	if (bIsInCombatStance || ActiveIdleMontage || (CurrentWeapon && CurrentWeapon->IdleAnimSequence != nullptr))
	{
		UpdateWeaponIdleAnimation(DeltaTime);
		if (bIsInCombatStance || ActiveIdleMontage) { bNeedsTick = true; }
	}
	if (!bNeedsTick && CurrentCombatState == ECWCombatActionState::Idle) { SetComponentTickEnabled(false); }
}

void UCWCombatComponent::DrawCombatDebugVisuals()
{
	if (!IsCombatDebugVisualsEnabled())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World || !GEngine || FParse::Param(FCommandLine::Get(), TEXT("aiwbench")))
	{
		return;
	}

	AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return;
	}

	ACharacter* OwnerChar = Cast<ACharacter>(OwnerActor);
	// 只对玩家控制的主视角角色执行常驻骨骼与附近敌人碰撞箱可视化（避免全图 NPC 刷屏）
	if (!OwnerChar || !OwnerChar->IsPlayerControlled())
	{
		return;
	}

	USkeletalMeshComponent* OwnerMesh = OwnerChar->GetMesh();
	if (OwnerMesh)
	{
		// 1. 玩家武器节点可视化 (动态侦测当前出拳/出脚骨骼及真实肢体朝向)
		const bool bIsKick = IsAttackKickType(PendingAttackData);
		const FVector Fwd = OwnerActor->GetActorForwardVector();
		const FVector PelvisLoc = OwnerMesh->DoesSocketExist(FName(TEXT("pelvis")))
			? OwnerMesh->GetSocketLocation(FName(TEXT("pelvis")))
			: OwnerActor->GetActorLocation();

		FName TargetSocket = NAME_None;
		FName ParentLimbSocket = NAME_None;
		FString NodeLabel;

		// 招式若指定了专属插槽列表则优先展示
		if (PendingAttackData.CustomTraceSockets.Num() > 0 && OwnerMesh->DoesSocketExist(PendingAttackData.CustomTraceSockets[0]))
		{
			TargetSocket = PendingAttackData.CustomTraceSockets[0];
			NodeLabel = FString::Printf(TEXT("【攻击节点: %s (自定义)】"), *TargetSocket.ToString());
		}
		else if (bIsKick)
		{
			const float FootRDist = FVector::DotProduct(OwnerMesh->GetSocketLocation(FName(TEXT("foot_r"))) - PelvisLoc, Fwd);
			const float FootLDist = OwnerMesh->DoesSocketExist(FName(TEXT("foot_l")))
				? FVector::DotProduct(OwnerMesh->GetSocketLocation(FName(TEXT("foot_l"))) - PelvisLoc, Fwd)
				: -9999.0f;
			if (FootLDist > FootRDist + 15.0f)
			{
				TargetSocket = FName(TEXT("foot_l"));
				ParentLimbSocket = FName(TEXT("calf_l"));
				NodeLabel = TEXT("【攻击节点: 左脚】");
			}
			else
			{
				TargetSocket = FName(TEXT("foot_r"));
				ParentLimbSocket = FName(TEXT("calf_r"));
				NodeLabel = TEXT("【攻击节点: 右脚】");
			}
		}
		else
		{
			FName HandRName = OwnerMesh->DoesSocketExist(FName(TEXT("hand_r_socket"))) ? FName(TEXT("hand_r_socket")) : FName(TEXT("hand_r"));
			const float HandRDist = FVector::DotProduct(OwnerMesh->GetSocketLocation(HandRName) - PelvisLoc, Fwd);
			const float HandLDist = OwnerMesh->DoesSocketExist(FName(TEXT("hand_l")))
				? FVector::DotProduct(OwnerMesh->GetSocketLocation(FName(TEXT("hand_l"))) - PelvisLoc, Fwd)
				: -9999.0f;
			if (HandLDist > HandRDist + 15.0f)
			{
				TargetSocket = FName(TEXT("hand_l"));
				ParentLimbSocket = FName(TEXT("lowerarm_l"));
				NodeLabel = TEXT("【攻击节点: 左拳】");
			}
			else
			{
				TargetSocket = HandRName;
				ParentLimbSocket = FName(TEXT("lowerarm_r"));
				NodeLabel = TEXT("【攻击节点: 右拳】");
			}
		}

		if (OwnerMesh->DoesSocketExist(TargetSocket))
		{
			const FVector SocketLoc = OwnerMesh->GetSocketLocation(TargetSocket);
			DrawDebugSphere(World, SocketLoc, 7.0f, 10, FColor::Cyan, false, -1.0f, 0, 1.2f);

			FRotator LimbRot = OwnerActor->GetActorRotation();
			if (ParentLimbSocket != NAME_None && OwnerMesh->DoesSocketExist(ParentLimbSocket))
			{
				const FVector LimbDir = (SocketLoc - OwnerMesh->GetSocketLocation(ParentLimbSocket)).GetSafeNormal();
				if (!LimbDir.IsNearlyZero())
				{
					LimbRot = LimbDir.Rotation();
				}
			}
			DrawDebugCoordinateSystem(World, SocketLoc, LimbRot, 14.0f, false, -1.0f, 0, 1.2f);
			DrawDebugString(World, SocketLoc + FVector(0.f, 0.f, 12.0f), NodeLabel, nullptr, FColor::Cyan, 0.0f, true, 0.8f);
		}
	}

	// 2. 附近敌人（<= 2500cm / 25m）的受击碰撞箱与躯干判定范围可视化
	const FVector PlayerLoc = OwnerActor->GetActorLocation();
	// 注：本处 TActorIterator 仅服务于调试探针/调试可视化，按迁移策略豁免（非运行时业务路径）。
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* OtherChar = *It;
		if (!OtherChar || OtherChar == OwnerChar)
		{
			continue;
		}

		const float DistToPlayer = FVector::Dist(PlayerLoc, OtherChar->GetActorLocation());
		if (DistToPlayer > 2500.0f)
		{
			continue;
		}

		// A. 胶囊体碰撞箱（黄绿线框）
		if (UCapsuleComponent* Capsule = OtherChar->GetCapsuleComponent())
		{
			const FVector CapLoc = Capsule->GetComponentLocation();
			const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			const float Radius = Capsule->GetScaledCapsuleRadius();
			DrawDebugCapsule(World, CapLoc, HalfHeight, Radius, Capsule->GetComponentQuat(), FColor(255, 220, 50, 200), false, -1.0f, 0, 1.2f);
		}

		// B. 核心受创判定球 (spine_03 75cm / 终结技 110cm 门禁，橙红线框)
		USkeletalMeshComponent* OtherMesh = OtherChar->GetMesh();
		const FVector CoreLoc = (OtherMesh && OtherMesh->DoesSocketExist(FName(TEXT("spine_03"))))
			? OtherMesh->GetSocketLocation(FName(TEXT("spine_03")))
			: OtherChar->GetActorLocation();

		DrawDebugSphere(World, CoreLoc, 75.0f, 14, FColor(255, 120, 30, 160), false, -1.0f, 0, 1.0f);
		DrawDebugSphere(World, CoreLoc, 6.0f, 8, FColor::Red, false, -1.0f, 0, 1.5f);

		const FString InfoStr = FString::Printf(TEXT("【受击实体: %s】(%.1fm)\n[黄] 物理胶囊体 | [橙] 躯干有效判定(75cm)"), *OtherChar->GetName(), DistToPlayer * 0.01f);
		DrawDebugString(World, CoreLoc + FVector(0.f, 0.f, 85.0f), InfoStr, nullptr, FColor(255, 230, 80), 0.0f, true, 0.85f);
	}
}

void UCWCombatComponent::SetCombatState(ECWCombatActionState NewState)
{
	if (CurrentCombatState == NewState)
	{
		return;
	}

	const ECWCombatActionState OldState = CurrentCombatState;
	CurrentCombatState = NewState;

	bIsParryWindowOpen = (NewState == ECWCombatActionState::Parrying);
	bIsIFrameActive = (NewState == ECWCombatActionState::Dodge);
	if (NewState == ECWCombatActionState::Idle)
	{
		bIsHyperArmorActive = false;
	}
	EnsureCombatTickEnabled();

	// 格挡状态进入与退出：自适应切换为战术缓行步态 (180 cm/s)，避免防御滑步与原速狂奔
	if (NewState == ECWCombatActionState::Blocking)
	{
		if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				MoveComp->MaxWalkSpeed = 180.0f;
			}
		}
	}
	else if (OldState == ECWCombatActionState::Blocking && NewState != ECWCombatActionState::Blocking)
	{
		StopBlockMontage();
		if (ACWCharacter* CWChar = Cast<ACWCharacter>(GetOwner()))
		{
			CWChar->UpdateMovementConstraints();
		}
		else if (ACWNPCCharacter* CWNPC = Cast<ACWNPCCharacter>(GetOwner()))
		{
			CWNPC->UpdateMovementConstraints();
		}
		else if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				MoveComp->MaxWalkSpeed = 600.0f;
			}
		}
	}
	if (OldState == ECWCombatActionState::Parrying && NewState != ECWCombatActionState::Parrying)
	{
		bIsParryWindowOpen = false;
		StopParryMontage();
	}

	// 离开待命状态（如起手攻击、翻滚、受创、格挡）时立即打断待战姿态蒙太奇
	if (NewState != ECWCombatActionState::Idle && ActiveIdleMontage)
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

	OnCombatStateChanged.Broadcast(OldState, NewState);
}

bool UCWCombatComponent::CanPerformAttack() const
{
	if (CurrentCombatState == ECWCombatActionState::Idle ||
		CurrentCombatState == ECWCombatActionState::Recovery ||
		bIsComboWindowOpen)
	{
		return CurrentStamina >= 10.0f;
	}
	return false;
}

bool UCWCombatComponent::CanPerformDodge() const
{
	if (CurrentCombatState == ECWCombatActionState::Idle ||
		CurrentCombatState == ECWCombatActionState::Recovery ||
		CurrentCombatState == ECWCombatActionState::Windup ||
		CurrentCombatState == ECWCombatActionState::Blocking)
	{
		return CurrentStamina >= DodgeStaminaCost;
	}
	return false;
}

bool UCWCombatComponent::CanBlock() const
{
	return CurrentCombatState == ECWCombatActionState::Idle || CurrentCombatState == ECWCombatActionState::Recovery;
}

bool UCWCombatComponent::CanParry() const
{
	return (CurrentCombatState == ECWCombatActionState::Idle || CurrentCombatState == ECWCombatActionState::Blocking) &&
		CurrentStamina >= ParryStaminaCost;
}

bool UCWCombatComponent::IsAttackMontagePlaying() const
{
	if (!ActiveAttackMontage.IsValid())
	{
		return false;
	}

	const ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
	UAnimInstance* AnimInst = (OwnerChar && OwnerChar->GetMesh()) ? OwnerChar->GetMesh()->GetAnimInstance() : nullptr;
	return AnimInst && AnimInst->Montage_IsPlaying(ActiveAttackMontage.Get());
}

bool UCWCombatComponent::IsAttackKickType(const FCWAttackData& AttackData) const
{
	// 1. 招式数据中显式勾选了踢击/腿法标记 (可在编辑器中直接勾选)
	if (AttackData.bIsKickAttack)
	{
		return true;
	}

	// 2. 招式类型为轻击第3段 (三连击默认终结飞踢)
	if (AttackData.AttackType == ECWAttackType::Light3)
	{
		return true;
	}

	// 3. 蒙太奇分段指派为第3段踢击分段 (如 Attack_03 或 Melee03)
	const FString SectionStr = AttackData.MontageSectionName.ToString();
	if (SectionStr.Equals(TEXT("Attack_03"), ESearchCase::IgnoreCase) ||
		SectionStr.Equals(TEXT("Melee03"), ESearchCase::IgnoreCase))
	{
		return true;
	}

	// 4. 招式名称含有踢腿语义 (如 Art_SpinUpper、FlyingKick、SpinKick、Leg 等)
	const FString AttackNameStr = AttackData.AttackName.ToString();
	if (AttackNameStr.Contains(TEXT("Kick"), ESearchCase::IgnoreCase) ||
		AttackNameStr.Contains(TEXT("Spin"), ESearchCase::IgnoreCase) ||
		AttackNameStr.Contains(TEXT("Leg"), ESearchCase::IgnoreCase))
	{
		return true;
	}

	// 5. 正在播放的蒙太奇当前激活分段含有踢击语义
	if (ActiveAttackMontage.IsValid())
	{
		const ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
		UAnimInstance* AnimInst = (OwnerChar && OwnerChar->GetMesh()) ? OwnerChar->GetMesh()->GetAnimInstance() : nullptr;
		if (AnimInst)
		{
			const FName CurrentSection = AnimInst->Montage_GetCurrentSection(ActiveAttackMontage.Get());
			const FString CurrentSectionStr = CurrentSection.ToString();
			if (CurrentSectionStr.Equals(TEXT("Attack_03"), ESearchCase::IgnoreCase) ||
				CurrentSectionStr.Equals(TEXT("Melee03"), ESearchCase::IgnoreCase) ||
				CurrentSectionStr.Contains(TEXT("Kick"), ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
	}

	return false;
}

float UCWCombatComponent::GetActiveAttackProgress() const
{
	if (!IsAttackMontagePlaying())
	{
		return 1.0f;
	}

	const ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
	UAnimInstance* AnimInst = (OwnerChar && OwnerChar->GetMesh()) ? OwnerChar->GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInst || ActiveSectionLength <= KINDA_SMALL_NUMBER)
	{
		return 1.0f;
	}

	// 蒙太奇播放位置为"整段蒙太奇时间轴"上的坐标，需减去分段起始偏移换算为"本段内进度"
	const float LocalPos = AnimInst->Montage_GetPosition(ActiveAttackMontage.Get()) - ActiveSectionStartTime;
	return FMath::Clamp(LocalPos / ActiveSectionLength, 0.0f, 1.0f);
}

bool UCWCombatComponent::ConsumeStamina(float Amount)
{
	if (!FMath::IsFinite(Amount))
	{
		return false;
	}
	if (Amount <= 0.0f)
	{
		return true;
	}
	if (CurrentStamina < Amount)
	{
		return false;
	}

	CurrentStamina = FMath::Clamp(CurrentStamina - Amount, 0.0f, MaxStamina);
	StaminaDelayTimer = StaminaRegenDelay;
	LastBroadcastStamina = CurrentStamina;
	EnsureCombatTickEnabled();
	OnStaminaChanged.Broadcast(CurrentStamina, MaxStamina);
	return true;
}

void UCWCombatComponent::ApplyPoiseDamage(float PoiseDamage, AActor* Attacker)
{
	if (!FMath::IsFinite(PoiseDamage) || PoiseDamage <= 0.0f ||
		CurrentCombatState == ECWCombatActionState::Executing ||
		CurrentCombatState == ECWCombatActionState::PoiseBroken ||
		bIsIFrameActive)
	{
		return;
	}

	float EffectivePoiseDamage = PoiseDamage;
	// 双手重型武器霸体减免：出招期间削韧损伤减免 30%
	if (CurrentWeapon && CurrentWeapon->IsTwoHanded())
	{
		if (CurrentCombatState == ECWCombatActionState::Windup ||
			CurrentCombatState == ECWCombatActionState::ActiveDamage ||
			CurrentCombatState == ECWCombatActionState::Executing)
		{
			EffectivePoiseDamage *= CurrentWeapon->TwoHandedPoiseDefenseMultiplier;
		}
	}

	CurrentPoise = FMath::Clamp(CurrentPoise - EffectivePoiseDamage, 0.0f, MaxPoise);
	PoiseDelayTimer = PoiseRegenDelay;
	LastBroadcastPoise = CurrentPoise;
	EnsureCombatTickEnabled();
	OnPoiseChanged.Broadcast(CurrentPoise, MaxPoise);

	auto ClearInterruptedTimers = [this]()
	{
		if (UWorld* World = GetWorld())
		{
			FTimerManager& TM = World->GetTimerManager();
			TM.ClearTimer(StaggerRecoveryTimerHandle);
			TM.ClearTimer(CombatActionEndTimerHandle);
			TM.ClearTimer(ComboWindowTimerHandle);
			TM.ClearTimer(FallbackHitTimerHandle);
			TM.ClearTimer(FallbackRecoveryTimerHandle);
			TM.ClearTimer(FinisherHopTimerHandle);
			TM.ClearTimer(DodgeTimerHandle);
			TM.ClearTimer(IFrameTimerHandle);
			TM.ClearTimer(ParryWindowTimerHandle);
			TM.ClearTimer(ParryRecoveryTimerHandle);
		}
	};

	if (CurrentPoise <= 0.0f)
	{
		// 韧性打崩：架势破防！立即打断一切出招与判定，瘫痪倒地
		ClearInterruptedTimers();

		if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
			{
				AnimInst->Montage_Stop(0.12f);
				if (HeavyHitReactAnimSequence)
				{
					AnimInst->PlaySlotAnimationAsDynamicMontage(
						HeavyHitReactAnimSequence, FName(TEXT("DefaultSlot")), 0.05f, 0.20f, 0.85f);
				}
			}
		}

		SetCombatState(ECWCombatActionState::PoiseBroken);
		PoiseBrokenTimer = PoiseBrokenDuration;
		bIsHyperArmorActive = false;
		ActiveAttackMontage = nullptr;
		bIsComboWindowOpen = false;

		AActor* OwnerActor = GetOwner();
		if (ICWCombatEntityInterface* CombatEntity = Cast<ICWCombatEntityInterface>(OwnerActor))
		{
			CombatEntity->OnPoiseBreak(Attacker);
		}
	}
	else if (!bIsHyperArmorActive && CurrentCombatState != ECWCombatActionState::Blocking && CurrentCombatState != ECWCombatActionState::Deflected)
	{
		// 普通削韧受创硬直：立即打断非霸体出招并播放受击硬直，确立攻防先后手！
		ClearInterruptedTimers();

		if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
			{
				AnimInst->Montage_Stop(0.10f);
				if (HitReactAnimSequence)
				{
					AnimInst->PlaySlotAnimationAsDynamicMontage(
						HitReactAnimSequence, FName(TEXT("DefaultSlot")), 0.04f, 0.10f, 1.0f);
				}
			}
		}

		SetCombatState(ECWCombatActionState::Staggered);
		ActiveAttackMontage = nullptr;
		bIsComboWindowOpen = false;

		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(StaggerRecoveryTimerHandle, this, &UCWCombatComponent::RecoverFromStagger, StaggerRecoveryTime, false);
		}
	}
}

void UCWCombatComponent::ResetPoise()
{
	CurrentPoise = MaxPoise;
	PoiseDelayTimer = 0.0f;
	PoiseBrokenTimer = 0.0f;
	LastBroadcastPoise = CurrentPoise;
	OnPoiseChanged.Broadcast(CurrentPoise, MaxPoise);
}
