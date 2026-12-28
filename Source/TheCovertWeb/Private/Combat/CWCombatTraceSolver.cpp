// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Combat/CWCombatTraceSolver.h"
#include "Combat/CWCombatComponent.h"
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
#include "DrawDebugHelpers.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"


// 战斗命中判定、骨骼扫掠、顿帧弹反与伤害提交

#include "Core/CWProjectSettings.h"
#include "Core/CWProfiling.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/CWHUD.h"
#include "Particles/ParticleSystem.h"
#include "Sound/SoundBase.h"
#include "Engine/PointLight.h"
#include "Components/PointLightComponent.h"

namespace
{
	void SpawnImpactFlashLight(UWorld* World, const FVector& Location, const FLinearColor& Color, float Lumens, float Radius, float Duration)
	{
		if (!World || FParse::Param(FCommandLine::Get(), TEXT("aiwbench")))
		{
			return;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (APointLight* FlashLight = World->SpawnActor<APointLight>(Location + FVector(0.f, 0.f, 14.f), FRotator::ZeroRotator, Params))
		{
			if (UPointLightComponent* Comp = FlashLight->PointLightComponent)
			{
				Comp->SetMobility(EComponentMobility::Movable);
				Comp->SetCastShadows(false);
				Comp->SetIntensityUnits(ELightUnits::Lumens);
				Comp->SetIntensity(Lumens);
				Comp->SetAttenuationRadius(Radius);
				Comp->SetLightColor(Color);
			}
			FlashLight->SetLifeSpan(FMath::Max(0.05f, Duration));
		}
	}

	void ApplyGroundedHorizontalVelocity(ACharacter* Char, const FVector& Dir2D, float Speed)
	{
		if (!Char || Speed <= 0.0f)
		{
			return;
		}
		const FVector FlatDir = Dir2D.GetSafeNormal2D();
		if (FlatDir.IsNearlyZero())
		{
			return;
		}
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			MoveComp->Velocity.X = FlatDir.X * Speed;
			MoveComp->Velocity.Y = FlatDir.Y * Speed;
			if (MoveComp->IsMovingOnGround() && MoveComp->Velocity.Z > 0.0f)
			{
				MoveComp->Velocity.Z = 0.0f;
			}
		}
	}

	ACWHUD* GetPlayerHUDForActor(AActor* Actor)
	{
		APawn* Pawn = Cast<APawn>(Actor);
		APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		return PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	}

	void ApplyCombatCameraFeedback(AActor* Actor, float ShakeScale, float FOVDelta, float BlendSpeed = 9.0f)
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(Actor))
		{
			if (!FMath::IsNearlyZero(FOVDelta))
			{
				PlayerChar->TriggerCameraImpact(FOVDelta, BlendSpeed);
			}
			if (ShakeScale > 0.0f)
			{
				if (APlayerController* PC = Cast<APlayerController>(PlayerChar->GetController()))
				{
					if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
					{
						if (UClass* ShakeClass = Cfg->HitCameraShakeClass.Get())
						{
							PC->ClientStartCameraShake(ShakeClass, ShakeScale);
						}
					}
				}
			}
		}
	}
}

bool UCWCombatTraceSolver::ExecuteAttack(UCWCombatComponent* Combat, const FCWAttackData& AttackData)
{
	if (!Combat) { return false; }
	// 刷新战斗戒备姿态
	Combat->RefreshCombatStance(5.0f);

	// 精力不足直接拒绝出招，杜绝“零消耗挥空”与数值失效
	if (!Combat->ConsumeStamina(AttackData.StaminaCost))
	{
		return false;
	}

	// 双手重型武器框架强化：双手持握具有高削韧加成与重击/战技天然霸体
	FCWAttackData EffectiveAttack = AttackData;
	if (Combat->CurrentWeapon && Combat->CurrentWeapon->IsTwoHanded())
	{
		EffectiveAttack.PoiseDamage *= Combat->CurrentWeapon->TwoHandedPoiseDamageMultiplier;
		if (EffectiveAttack.AttackType == ECWAttackType::HeavyCharged ||
			EffectiveAttack.AttackType == ECWAttackType::Heavy1 ||
			EffectiveAttack.AttackType == ECWAttackType::WeaponArt)
		{
			EffectiveAttack.bHasHyperArmor = true;
		}
	}

	Combat->bIsHyperArmorActive = EffectiveAttack.bHasHyperArmor;
	Combat->SetCombatState(ECWCombatActionState::Windup);
	Combat->PendingAttackData = EffectiveAttack;
	Combat->bIsComboWindowOpen = false;

	UE_LOG(LogCW, Log, TEXT("[Combat] 出招 [%s] 动画=%s 精力=%.1f 当前武器=%s (双手模式=%s 削韧=%.1f)"),
		*EffectiveAttack.AttackName.ToString(),
		EffectiveAttack.Montage ? *EffectiveAttack.Montage->GetName() : TEXT("NONE"),
		Combat->CurrentStamina,
		Combat->CurrentWeapon ? *Combat->CurrentWeapon->GetName() : TEXT("NONE"),
		(Combat->CurrentWeapon && Combat->CurrentWeapon->IsTwoHanded()) ? TEXT("TRUE") : TEXT("FALSE"),
		EffectiveAttack.PoiseDamage);

	if (UWorld* World = Combat->GetWorld())
	{
		World->GetTimerManager().ClearTimer(Combat->CombatActionEndTimerHandle);
		World->GetTimerManager().ClearTimer(Combat->ComboWindowTimerHandle);
		World->GetTimerManager().ClearTimer(Combat->FallbackHitTimerHandle);
		World->GetTimerManager().ClearTimer(Combat->FallbackRecoveryTimerHandle);
	}

	float MontageLength = 0.5f;
	bool bNeedsNativeFallback = true;

	// 有效攻速 = 招式数据自带倍率 × 全局手感倍率
	// 官方 Manny 徒手单段动作为 1.0s、终结技 1.67s，若按 1.0 倍播放，三段连招长达 3.6s，手感必然拖沓
	const float AttackRate = FMath::Clamp(AttackData.AttackSpeedMultiplier * FMath::Max(Combat->GlobalAttackSpeedScale, 0.1f), 0.1f, 4.0f);

	// 重置换算：记录本次攻击所用的蒙太奇与分段，供连招取消窗口 (Combat->ComboCancelRatio) 判定
	Combat->ActiveAttackMontage = AttackData.Montage;
	Combat->ActiveAttackSectionName = AttackData.MontageSectionName;
	Combat->ActiveSectionStartTime = 0.0f;
	Combat->ActiveSectionLength = 0.0f;

	if (ACharacter* Char = Cast<ACharacter>(Combat->GetOwner()))
	{
		// 1. 刹住角色位移惯性，杜绝攻击出招时在地面溜冰漂移
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			MoveComp->Velocity = FVector::ZeroVector;
		}

		// 2. 若有锁定目标，出招瞬间对齐目标；否则对玩家出招执行柔和前向吸附（380cm / 65° 锥角）
		bool bAlignedToTarget = false;
		if (UCWTargetingComponent* TargetComp = Char->FindComponentByClass<UCWTargetingComponent>())
		{
			if (TargetComp->IsLockedOn())
			{
				if (AActor* LockedTarget = TargetComp->GetLockedTarget())
				{
					FVector ToTarget = (LockedTarget->GetActorLocation() - Char->GetActorLocation()).GetSafeNormal2D();
					if (!ToTarget.IsNearlyZero())
					{
						Char->SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
						bAlignedToTarget = true;
					}
				}
			}
		}
		if (!bAlignedToTarget && Char->IsPlayerControlled())
		{
			if (UWorld* World = Char->GetWorld())
			{
				const FVector CharLoc = Char->GetActorLocation();
				const FVector Fwd = Char->GetActorForwardVector().GetSafeNormal2D();
				constexpr float MaxMagnetDistSq = 380.0f * 380.0f;
				constexpr float MinCosCone = 0.4226f; // cos(65°)
				float BestScore = -1.0f;
				FVector BestDir = FVector::ZeroVector;
				for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
				{
					ACWNPCCharacter* Candidate = *It;
					if (!Candidate || Candidate->IsDead())
					{
						continue;
					}
					const FVector Delta = Candidate->GetActorLocation() - CharLoc;
					const float DistSq = Delta.SizeSquared2D();
					if (DistSq > MaxMagnetDistSq || DistSq < 1.0f)
					{
						continue;
					}
					const FVector Dir = Delta.GetSafeNormal2D();
					const float Dot = FVector::DotProduct(Fwd, Dir);
					if (Dot < MinCosCone)
					{
						continue;
					}
					const float Score = Dot * 2.0f - (FMath::Sqrt(DistSq) / 380.0f);
					if (Score > BestScore)
					{
						BestScore = Score;
						BestDir = Dir;
					}
				}
				if (!BestDir.IsNearlyZero())
				{
					Char->SetActorRotation(FRotator(0.f, BestDir.Rotation().Yaw, 0.f));
				}
			}
		}

		UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr;

		// 出招时平滑打断旧的武器待战动作，避免待战动画干扰出招姿态
		if (Combat->ActiveIdleMontage && AnimInst && AnimInst->Montage_IsPlaying(Combat->ActiveIdleMontage))
		{
			AnimInst->Montage_Stop(0.15f, Combat->ActiveIdleMontage);
			Combat->ActiveIdleMontage = nullptr;
		}

		if (AttackData.Montage)
		{
			bNeedsNativeFallback = !Combat->HasWeaponTraceNotify(AttackData.Montage);

			// 精确获取当前分段的时长与起始时间（若指定了 SectionName），杜绝以整段蒙太奇总长计算定时器
			float SectionLength = AttackData.Montage->GetPlayLength();
			float SectionStart = 0.0f;
			if (!AttackData.MontageSectionName.IsNone())
			{
				const int32 SecIdx = AttackData.Montage->GetSectionIndex(AttackData.MontageSectionName);
				if (SecIdx != INDEX_NONE)
				{
					float SectionEnd = 0.0f;
					AttackData.Montage->GetSectionStartAndEndTime(SecIdx, SectionStart, SectionEnd);
					SectionLength = AttackData.Montage->GetSectionLength(SecIdx);
				}
			}
			Combat->ActiveSectionStartTime = SectionStart;
			Combat->ActiveSectionLength = SectionLength;

			bool bJumped = false;
			if (AnimInst && AnimInst->Montage_IsPlaying(AttackData.Montage) && !AttackData.MontageSectionName.IsNone())
			{
				AnimInst->Montage_JumpToSection(AttackData.MontageSectionName, AttackData.Montage);
				AnimInst->Montage_SetNextSection(AttackData.MontageSectionName, NAME_None, AttackData.Montage);
				AnimInst->Montage_SetPlayRate(AttackData.Montage, AttackRate);
				bJumped = true;
			}

			if (!bJumped)
			{
				const float PlayedDuration = Char->PlayAnimMontage(AttackData.Montage, AttackRate, AttackData.MontageSectionName);
				if (PlayedDuration > 0.0f && AnimInst && !AttackData.MontageSectionName.IsNone())
				{
					AnimInst->Montage_SetNextSection(AttackData.MontageSectionName, NAME_None, AttackData.Montage);
				}
			}

			MontageLength = SectionLength;
		}
		else if (AttackData.AnimSequence)
		{
			bNeedsNativeFallback = !Combat->HasWeaponTraceNotify(AttackData.AnimSequence);

			if (AnimInst)
			{
				// 攻击连携平滑融合：0.18s 既能快速衔接，又能避免姿态硬切造成的视觉跳变
				UAnimMontage* DynMontage = AnimInst->PlaySlotAnimationAsDynamicMontage(
					AttackData.AnimSequence,
					FName(TEXT("DefaultSlot")),
					0.18f, 0.20f,
					AttackRate
				);
				if (DynMontage)
				{
					MontageLength = DynMontage->GetPlayLength();
					Combat->ActiveAttackMontage = DynMontage;
					Combat->ActiveSectionStartTime = 0.0f;
					Combat->ActiveSectionLength = MontageLength;
				}
			}
		}
	}

	if (MontageLength <= 0.0f)
	{
		MontageLength = 0.55f;
	}

	// 招式缺少任何动画资产时给出显式告警：避免"状态机照常走完、角色却毫无动作"的静默失效
	if (!AttackData.Montage && !AttackData.AnimSequence)
	{
		UE_LOG(LogCW, Error,
			TEXT("[Combat] 招式 [%s] 未配置蒙太奇/动画序列，本次出招没有任何动作表现！请检查 CombatComponent 的默认武器 (Combat->DefaultWeapon) 或角色蓝图 AvailableWeapons。"),
			*AttackData.AttackName.ToString());
	}

	const float RawDuration = MontageLength / AttackRate;

	// 判断当前招式是否为连招终结技（同时通过 IsAttackKickType 兜底 DA 将第 3 段标为 Light1 的情况）
	const bool bIsKickAttack = Combat->IsAttackKickType(EffectiveAttack);
	const bool bIsFinisher = (AttackData.AttackType == ECWAttackType::Light3 ||
	                          AttackData.AttackType == ECWAttackType::Heavy1 ||
	                          AttackData.AttackType == ECWAttackType::WeaponArt ||
	                          bIsKickAttack);

	// MM_Attack_03 在 t=0.40~0.50s 达到最高踢腿峰值，但在 t=0.65~1.33s 内自带 216cm 的大跨步前冲根运动。
	// 当踢击分段过长（>=1.20s）时，在腿部完全伸展并开始回落处（0.62s）平滑混出，消除踢完后的大跨步滑移。
	const bool bTrimKickFollowThrough = bIsKickAttack && MontageLength >= 1.20f;
	const float ActualDuration = bTrimKickFollowThrough ? FMath::Min(RawDuration, 0.62f / AttackRate) : RawDuration;
	if (bTrimKickFollowThrough)
	{
		Combat->ActiveSectionLength = FMath::Min(Combat->ActiveSectionLength, 0.62f);
	}

	UE_LOG(LogCW, Log, TEXT("[Combat] 招式时序 [%s] RawLen=%.2fs Effective=%.2fs Rate=%.2f Kick=%d Trim=%d NativeFallback=%d"),
		*EffectiveAttack.AttackName.ToString(), MontageLength, ActualDuration, AttackRate,
		bIsKickAttack ? 1 : 0, bTrimKickFollowThrough ? 1 : 0, bNeedsNativeFallback ? 1 : 0);

	if (UWorld* World = Combat->GetWorld())
	{
		// 连招窗口：普通段落在后摇阶段开启；终结技/踢腿必须等完整踢完再开放衔接，防止按快了截断腿法
		const float WindowRatio = bTrimKickFollowThrough ? 0.96f : (bIsFinisher ? 0.88f : FMath::Clamp(Combat->ComboCancelRatio, 0.65f, 0.85f));
		World->GetTimerManager().SetTimer(Combat->ComboWindowTimerHandle, Combat, &UCWCombatComponent::OpenComboWindow, ActualDuration * WindowRatio, false);

		World->GetTimerManager().SetTimer(Combat->CombatActionEndTimerHandle, Combat, &UCWCombatComponent::EndCurrentCombatAction, ActualDuration, false);

		if (bNeedsNativeFallback)
		{
			// 踢腿峰值位于 ~0.38~0.45s（而非旧 DA 里的 0.35*1.67=0.58s 下落阶段），对齐真实出脚顶点
			const float HitDelay = bTrimKickFollowThrough
				? (0.38f / AttackRate)
				: (ActualDuration * FMath::Clamp(AttackData.HitWindowStartRatio, 0.05f, 0.95f));
			World->GetTimerManager().SetTimer(Combat->FallbackHitTimerHandle, Combat, &UCWCombatComponent::ExecuteFallbackHitWindow, HitDelay, false);
		}

		// 终结飞踢腾空补偿：仅在关闭蒙太奇根运动时由代码补一次垂直起跳，避免与根运动叠加导致角色离地飞起
		const ACWCharacter* CWChar = Cast<ACWCharacter>(Combat->GetOwner());
		const bool bUsesRootMotion = CWChar && CWChar->bAllowMontageRootMotion;
		if (!bUsesRootMotion && bIsKickAttack && Combat->FinisherHopVelocity > 0.0f)
		{
			World->GetTimerManager().ClearTimer(Combat->FinisherHopTimerHandle);
			const float HopVelocity = Combat->FinisherHopVelocity;
			TWeakObjectPtr<UCWCombatComponent> WeakCombat(Combat);
			World->GetTimerManager().SetTimer(Combat->FinisherHopTimerHandle, [WeakCombat, HopVelocity]()
			{
				if (UCWCombatComponent* ValidCombat = WeakCombat.Get())
				{
					if (ACharacter* OwnerChar = Cast<ACharacter>(ValidCombat->GetOwner()))
					{
						OwnerChar->LaunchCharacter(FVector(0.f, 0.f, HopVelocity), false, true);
					}
				}
			}, ActualDuration * 0.22f, false);
		}

		// 若动画本身已开启根运动（MM_Attack_01/02/03 均自带 90~216cm 前移），跳过叠加的 AttackLungeSpeed，避免双重前冲
		const bool bAnimHasRootMotion = bUsesRootMotion && (
			(AttackData.Montage && AttackData.Montage->HasRootMotion()) ||
			(AttackData.AnimSequence && AttackData.AnimSequence->HasRootMotion()));
		if (Combat->AttackLungeSpeed > 0.0f && !bAnimHasRootMotion)
		{
			if (ACharacter* OwnerChar = Cast<ACharacter>(Combat->GetOwner()))
			{
				ApplyGroundedHorizontalVelocity(OwnerChar, OwnerChar->GetActorForwardVector(), Combat->AttackLungeSpeed);
			}
		}
	}

	return true;
}

void UCWCombatTraceSolver::ProcessPrecisionHit(UCWCombatComponent* Combat, const FHitResult& SweepHit, const FVector& SwingDirection, float Damage, float PoiseDamage)
{
	if (!Combat) { return; }
	AActor* Victim = SweepHit.GetActor();
	AActor* Attacker = Combat->GetOwner();
	if (!Victim || !Attacker || Victim == Attacker)
	{
		return;
	}

	FCWPrecisionHitResult Result;
	Result.HitLocation = SweepHit.ImpactPoint;
	Result.HitNormal = SweepHit.ImpactNormal;
	Result.HitDirection = SwingDirection;
	Result.Attacker = Attacker;
	Result.VictimActor = Victim;
	Result.HitComponent = SweepHit.GetComponent();
	Result.HitBoneName = SweepHit.BoneName;
	Result.DamageDealt = Damage;
	Result.PoiseDamageDealt = PoiseDamage;

	// 检查目标受创防御状态
	UCWCombatComponent* VictimCombat = Victim->FindComponentByClass<UCWCombatComponent>();
	if (VictimCombat)
	{
		// 1. 无敌帧闪避判定
		if (VictimCombat->bIsIFrameActive)
		{
			return; // 规避一切伤害
		}

		// 2. 精准弹反判定 (必须正面相对、目标在弹反窗口内，且招式允许弹反)
		if (Combat->PendingAttackData.bCanBeParried && (VictimCombat->bIsParryWindowOpen || VictimCombat->CurrentCombatState == ECWCombatActionState::Parrying))
		{
			FVector ToAttacker = (Attacker->GetActorLocation() - Victim->GetActorLocation()).GetSafeNormal2D();
			float FacingDot = FVector::DotProduct(Victim->GetActorForwardVector(), ToAttacker);
			if (FacingDot > 0.35f) // 面向攻击者
			{
				Result.bParried = true;
				// 攻击者被弹反：破防并弹刀
				Combat->ApplyPoiseDamage(80.0f, Victim);
				if (Combat->CurrentCombatState != ECWCombatActionState::PoiseBroken)
				{
					Combat->TriggerDeflection(SweepHit.ImpactPoint, SweepHit.ImpactNormal);
				}

				// 弹反成功后防守方立即收招，避免长时间停留在 Parrying 姿态
				VictimCombat->RecoverFromParry();

				if (ICWCombatEntityInterface* VictimEntity = Cast<ICWCombatEntityInterface>(Victim))
				{
					VictimEntity->OnParrySuccess(Attacker);
				}
				if (ACWCharacter* AttackerPlayer = Cast<ACWCharacter>(Attacker))
				{
					AttackerPlayer->TriggerBodyVisualFlash(FLinearColor(0.20f, 0.65f, 1.0f), 0.22f);
				}
				else if (ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker))
				{
					AttackerNPC->SetBodyTelegraphTint(FLinearColor::White, false);
					AttackerNPC->TriggerBodyVisualFlash(FLinearColor(0.20f, 0.65f, 1.0f), 0.22f);
				}
				SpawnImpactFlashLight(Combat->GetWorld(), SweepHit.ImpactPoint, FLinearColor(1.0f, 0.80f, 0.16f), 260.0f, 145.0f, 0.14f);
				ApplyCombatCameraFeedback(Victim, 1.55f, -4.8f, 10.0f);
				ApplyCombatCameraFeedback(Attacker, 1.15f, 3.2f, 8.5f);
				if (ACWHUD* VictimHUD = GetPlayerHUDForActor(Victim))
				{
					VictimHUD->ShowHitMarker();
					VictimHUD->RecordCombatTarget(Attacker);
					VictimHUD->AddCombatCallout(TEXT("弹反!"), FLinearColor(1.0f, 0.88f, 0.18f), SweepHit.ImpactPoint + FVector(0.f, 0.f, 18.f), true);
				}
				if (ACWHUD* AttackerHUD = GetPlayerHUDForActor(Attacker))
				{
					AttackerHUD->RecordCombatTarget(Victim);
					AttackerHUD->AddCombatCallout(TEXT("被弹反!"), FLinearColor(1.0f, 0.42f, 0.18f), SweepHit.ImpactPoint + FVector(0.f, 0.f, 18.f), true);
				}
				Combat->LastHitVictimActor = Victim;
				const float ParryDuration = Combat->CurrentWeapon ? Combat->CurrentWeapon->ParryHitStopDuration : 0.09f;
				Combat->TriggerHitStop(ParryDuration, 0.05f);
				Combat->OnCombatFeedbackCue.Broadcast(FName(TEXT("Combat.Feedback.Parry")), SweepHit.ImpactPoint, SweepHit.ImpactNormal);
				if (UWorld* CueWorld = Combat->GetWorld())
				{
					const UCWWeaponDataAsset* ParryWep = VictimCombat->CurrentWeapon ? VictimCombat->CurrentWeapon.Get() : Combat->CurrentWeapon.Get();
					if (ParryWep)
					{
						UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(CueWorld);
						if (USoundBase* ParrySfx = Streaming ? Streaming->GetOrRequestAsync(ParryWep->ParrySFX, FName(TEXT("CombatPresentation"))) : ParryWep->ParrySFX.Get())
						{
							UGameplayStatics::PlaySoundAtLocation(CueWorld, ParrySfx, SweepHit.ImpactPoint);
						}
						if (UParticleSystem* ParryFx = Streaming ? Streaming->GetOrRequestAsync(ParryWep->ParrySparkVFX, FName(TEXT("CombatPresentation"))) : ParryWep->ParrySparkVFX.Get())
						{
							UGameplayStatics::SpawnEmitterAtLocation(CueWorld, ParryFx, SweepHit.ImpactPoint, SweepHit.ImpactNormal.Rotation());
						}
					}
				}
				Combat->OnPrecisionHitLanded.Broadcast(Result);
				return;
			}
		}

		// 3. 举盾防御判定
		if (VictimCombat->CurrentCombatState == ECWCombatActionState::Blocking)
		{
			FVector ToAttacker = (Attacker->GetActorLocation() - Victim->GetActorLocation()).GetSafeNormal2D();
			float FacingDot = FVector::DotProduct(Victim->GetActorForwardVector(), ToAttacker);
			if (FacingDot > 0.45f)
			{
				Result.bBlocked = true;
				// 防御成功：消耗精力与少量韧性，受害者承担极低削减伤害
				float DamageReduction = VictimCombat->CurrentWeapon ? VictimCombat->CurrentWeapon->BlockDamageReduction : 0.85f;
				float StaminaMult = VictimCombat->CurrentWeapon ? VictimCombat->CurrentWeapon->BlockStaminaCostMultiplier : 0.75f;

				const float BlockStaminaCost = Damage * StaminaMult;
				if (!VictimCombat->ConsumeStamina(BlockStaminaCost))
				{
					// 防御精力耗尽：破防崩架势并承受全额伤害（Poise 设为 0，防止 CommitDamage 重复施加削韧）
					VictimCombat->ApplyPoiseDamage(FMath::Max(100.0f, VictimCombat->MaxPoise), Attacker);
					Result.bPoiseBroken = true;
					Combat->CommitDamage(Victim, Attacker, Damage, 0.0f);
				}
				else
				{
					Result.DamageDealt = Damage * (1.0f - DamageReduction);
					// 减免后的残余伤害必须真实结算，而非免伤
					Combat->CommitDamage(Victim, Attacker, Result.DamageDealt, PoiseDamage * 0.2f);

					// 黑魂经典反制：普通轻击砍到坚实盾牌上，触发攻击方弹刀反震！
					if (!Combat->bIsHyperArmorActive && Combat->PendingAttackData.AttackType != ECWAttackType::Heavy1 && Combat->PendingAttackData.AttackType != ECWAttackType::HeavyCharged)
					{
						Combat->TriggerDeflection(SweepHit.ImpactPoint, SweepHit.ImpactNormal);
					}
				}

				if (Result.bPoiseBroken)
				{
					SpawnImpactFlashLight(Combat->GetWorld(), SweepHit.ImpactPoint, FLinearColor(1.0f, 0.62f, 0.10f), 240.0f, 140.0f, 0.15f);
					ApplyCombatCameraFeedback(Attacker, 1.25f, -3.4f, 9.0f);
					ApplyCombatCameraFeedback(Victim, 1.20f, 3.6f, 7.5f);
				}
				else
				{
					if (ACWNPCCharacter* VictimNPC = Cast<ACWNPCCharacter>(Victim))
					{
						VictimNPC->TriggerBodyVisualFlash(FLinearColor(0.22f, 0.62f, 1.0f), 0.14f);
					}
					else if (ACWCharacter* VictimPlayer = Cast<ACWCharacter>(Victim))
					{
						VictimPlayer->TriggerBodyVisualFlash(FLinearColor(0.22f, 0.62f, 1.0f), 0.14f);
					}
					SpawnImpactFlashLight(Combat->GetWorld(), SweepHit.ImpactPoint, FLinearColor(0.30f, 0.72f, 1.0f), 120.0f, 115.0f, 0.10f);
					ApplyCombatCameraFeedback(Attacker, 0.50f, -1.1f, 11.0f);
					ApplyCombatCameraFeedback(Victim, 0.45f, 1.2f, 11.0f);
				}
				if (ACWHUD* AttackerHUD = GetPlayerHUDForActor(Attacker))
				{
					AttackerHUD->ShowHitMarker();
					AttackerHUD->RecordCombatTarget(Victim);
					if (Result.bPoiseBroken)
					{
						AttackerHUD->AddCombatCallout(TEXT("破防!"), FLinearColor(1.0f, 0.82f, 0.16f), SweepHit.ImpactPoint + FVector(0.f, 0.f, 18.f), true);
					}
					else
					{
						const int32 BlockedDmg = FMath::RoundToInt(Result.DamageDealt);
						AttackerHUD->AddCombatCallout(
							BlockedDmg > 0 ? FString::Printf(TEXT("格挡 -%d"), BlockedDmg) : TEXT("格挡"),
							FLinearColor(0.65f, 0.88f, 1.0f),
							SweepHit.ImpactPoint + FVector(0.f, 0.f, 12.f),
							false);
					}
				}
				if (ACWHUD* VictimHUD = GetPlayerHUDForActor(Victim))
				{
					VictimHUD->RecordCombatTarget(Attacker);
					if (Result.bPoiseBroken)
					{
						VictimHUD->AddCombatCallout(TEXT("破防!"), FLinearColor(1.0f, 0.30f, 0.18f), SweepHit.ImpactPoint + FVector(0.f, 0.f, 18.f), true);
					}
				}

				Combat->LastHitVictimActor = Victim;
				const float BlockDuration = Combat->CurrentWeapon ? Combat->CurrentWeapon->ParryHitStopDuration : 0.08f;
				Combat->TriggerHitStop(BlockDuration, 0.08f);
				Combat->OnCombatFeedbackCue.Broadcast(FName(TEXT("Combat.Feedback.Block")), SweepHit.ImpactPoint, SweepHit.ImpactNormal);
				if (UWorld* CueWorld = Combat->GetWorld())
				{
					if (const UCWWeaponDataAsset* Wep = Combat->CurrentWeapon.Get())
					{
						UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(CueWorld);
						if (USoundBase* BlockSfx = Streaming ? Streaming->GetOrRequestAsync(Wep->BlockSFX, FName(TEXT("CombatPresentation"))) : Wep->BlockSFX.Get())
						{
							UGameplayStatics::PlaySoundAtLocation(CueWorld, BlockSfx, SweepHit.ImpactPoint);
						}
						if (UParticleSystem* SparkFx = Streaming ? Streaming->GetOrRequestAsync(Wep->ParrySparkVFX, FName(TEXT("CombatPresentation"))) : Wep->ParrySparkVFX.Get())
						{
							UGameplayStatics::SpawnEmitterAtLocation(CueWorld, SparkFx, SweepHit.ImpactPoint, SweepHit.ImpactNormal.Rotation());
						}
					}
				}
				Combat->OnPrecisionHitLanded.Broadcast(Result);
				return;
			}
		}
	}

	// 4. 命中结算：单写者生命账本 + NPC 实体生命/AI 反馈
	Combat->CommitDamage(Victim, Attacker, Result.DamageDealt, PoiseDamage);

	Combat->LastHitVictimActor = Victim;

	// 5. 局部真实卡肉顿帧反馈（优先读取武器数据资产配置）
	const float HitStopDur = Combat->CurrentWeapon ? Combat->CurrentWeapon->HitStopDuration : 0.06f;
	const float HitStopDil = Combat->CurrentWeapon ? Combat->CurrentWeapon->HitStopTimeDilation : 0.05f;
	Combat->TriggerHitStop(HitStopDur, HitStopDil);

	// 5.5 数据驱动命中音效与火花粒子反馈（零硬编码资产路径，支持异步流式缓存命中）
	Combat->OnCombatFeedbackCue.Broadcast(FName(TEXT("Combat.Feedback.Hit")), SweepHit.ImpactPoint, SweepHit.ImpactNormal);
	if (UWorld* CueWorld = Combat->GetWorld())
	{
		if (const UCWWeaponDataAsset* Wep = Combat->CurrentWeapon.Get())
		{
			UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(CueWorld);
			if (USoundBase* HitSfx = Streaming ? Streaming->GetOrRequestAsync(Wep->HitSFX, FName(TEXT("CombatPresentation"))) : Wep->HitSFX.Get())
			{
				UGameplayStatics::PlaySoundAtLocation(CueWorld, HitSfx, SweepHit.ImpactPoint);
			}
			if (UParticleSystem* HitFx = Streaming ? Streaming->GetOrRequestAsync(Wep->HitSparkVFX, FName(TEXT("CombatPresentation"))) : Wep->HitSparkVFX.Get())
			{
				UGameplayStatics::SpawnEmitterAtLocation(CueWorld, HitFx, SweepHit.ImpactPoint, SweepHit.ImpactNormal.Rotation());
			}
		}
	}

	// 6. 分级打击反馈：瞬态冲击光源 + 缩放震屏 + 视野抽动 + 敌方血条锁定追踪
	const bool bHeavyImpact = (Result.DamageDealt >= 35.0f ||
		Combat->PendingAttackData.AttackType == ECWAttackType::Light3 ||
		Combat->PendingAttackData.AttackType == ECWAttackType::Heavy1 ||
		Combat->PendingAttackData.AttackType == ECWAttackType::HeavyCharged ||
		Combat->PendingAttackData.AttackType == ECWAttackType::WeaponArt);
	SpawnImpactFlashLight(
		Combat->GetWorld(),
		SweepHit.ImpactPoint,
		bHeavyImpact ? FLinearColor(1.0f, 0.56f, 0.10f) : FLinearColor(1.0f, 0.24f, 0.14f),
		bHeavyImpact ? 220.0f : 150.0f,
		bHeavyImpact ? 140.0f : 115.0f,
		bHeavyImpact ? 0.13f : 0.10f);
	ApplyCombatCameraFeedback(Attacker, bHeavyImpact ? 1.20f : 0.55f, bHeavyImpact ? -3.4f : -1.6f, bHeavyImpact ? 8.5f : 11.0f);
	ApplyCombatCameraFeedback(Victim, bHeavyImpact ? 1.05f : 0.72f, bHeavyImpact ? 3.2f : 2.1f, 8.5f);
	if (ACWHUD* AttackerHUD = GetPlayerHUDForActor(Attacker))
	{
		AttackerHUD->RecordCombatTarget(Victim);
	}
	if (ACWHUD* VictimHUD = GetPlayerHUDForActor(Victim))
	{
		VictimHUD->RecordCombatTarget(Attacker);
	}

	// 7. 战斗判定可视化命中反馈 (红色标记球与受创数字)
	if (Combat->IsCombatDebugVisualsEnabled() && !FParse::Param(FCommandLine::Get(), TEXT("aiwbench")))
	{
		if (UWorld* World = Combat->GetWorld())
		{
			DrawDebugSphere(World, SweepHit.ImpactPoint, 10.0f, 12, FColor::Red, false, 2.0f, 0, 2.0f);
			DrawDebugLine(World, SweepHit.ImpactPoint, SweepHit.ImpactPoint + SwingDirection * 35.0f, FColor::Red, false, 2.0f, 0, 2.5f);
			DrawDebugString(World, SweepHit.ImpactPoint + FVector(0.f, 0.f, 25.0f),
				FString::Printf(TEXT("★ 命中！伤害: %.0f | 削韧: %.0f"), Damage, PoiseDamage),
				nullptr, FColor::Red, 2.0f, true, 1.0f);
		}
	}

	// 7. 受击物理微击退：纯水平贴地推力，禁止正 Z 速度与双重击退叠加导致离地飘起
	if (Victim)
	{
		FVector KnockbackDir = SwingDirection.GetSafeNormal2D();
		if (KnockbackDir.IsNearlyZero())
		{
			KnockbackDir = (Victim->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
		}
		if (ACharacter* VictimChar = Cast<ACharacter>(Victim))
		{
			ApplyGroundedHorizontalVelocity(VictimChar, KnockbackDir, 220.0f);
		}
	}

	if (ICWCombatEntityInterface* AttackerEntity = Cast<ICWCombatEntityInterface>(Attacker))
	{
		AttackerEntity->OnAttackHitLanded(Result);
	}

	Combat->OnPrecisionHitLanded.Broadcast(Result);
}

void UCWCombatTraceSolver::TriggerHitStop(UCWCombatComponent* Combat, float Duration, float TimeDilation)
{
	if (!Combat || !FMath::IsFinite(Duration) || Duration <= 0.0f || !FMath::IsFinite(TimeDilation)) { return; }
	CW_PROFILE_SCOPE(CW_Combat_TriggerHitStop);
	const float SafeDilation = FMath::Clamp(TimeDilation, 0.01f, 1.0f);
	// 局部真实卡肉顿帧：仅对攻击者与受击目标施加 CustomTimeDilation；
	// 使用 ActiveHitStopActors + 目标引用计数防止多攻击者同时命中同一目标时提前恢复。
	auto ApplyActorHitStop = [Combat, SafeDilation](AActor* TargetActor)
	{
		if (!TargetActor)
		{
			return;
		}
		TargetActor->CustomTimeDilation = SafeDilation;
		if (!Combat->ActiveHitStopActors.Contains(TargetActor))
		{
			Combat->ActiveHitStopActors.Add(TargetActor);
			if (UCWCombatComponent* TargetCombat = TargetActor->FindComponentByClass<UCWCombatComponent>())
			{
				TargetCombat->HitStopRefCount++;
			}
		}
	};

	ApplyActorHitStop(Combat->GetOwner());
	if (Combat->LastHitVictimActor.IsValid())
	{
		ApplyActorHitStop(Combat->LastHitVictimActor.Get());
	}

	if (UWorld* World = Combat->GetWorld())
	{
		World->GetTimerManager().ClearTimer(Combat->HitStopTimerHandle);
		// 使用不受 Actor CustomTimeDilation 干扰的世界真实秒级计时
		World->GetTimerManager().SetTimer(Combat->HitStopTimerHandle, Combat, &UCWCombatComponent::RestoreTimeDilation, Duration, false);
	}
}

void UCWCombatTraceSolver::RestoreTimeDilation(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	auto ReleaseActorHitStop = [](AActor* Act)
	{
		if (!Act)
		{
			return;
		}
		if (UCWCombatComponent* TargetCombat = Act->FindComponentByClass<UCWCombatComponent>())
		{
			TargetCombat->HitStopRefCount = FMath::Max(0, TargetCombat->HitStopRefCount - 1);
			if (TargetCombat->HitStopRefCount == 0)
			{
				Act->CustomTimeDilation = 1.0f;
			}
		}
		else
		{
			Act->CustomTimeDilation = 1.0f;
		}
	};

	for (const TWeakObjectPtr<AActor>& WeakActor : Combat->ActiveHitStopActors)
	{
		ReleaseActorHitStop(WeakActor.Get());
	}
	Combat->ActiveHitStopActors.Reset();
	Combat->LastHitVictimActor = nullptr;
	if (AActor* OwnerActor = Combat->GetOwner())
	{
		if (Combat->HitStopRefCount == 0)
		{
			OwnerActor->CustomTimeDilation = 1.0f;
		}
	}
}

void UCWCombatTraceSolver::TriggerDeflection(UCWCombatComponent* Combat, const FVector& ImpactPoint, const FVector& ImpactNormal)
{
	if (!Combat) { return; }
	// 立即打断被弹刀方的出招动作与判定
	if (ACharacter* Char = Cast<ACharacter>(Combat->GetOwner()))
	{
		if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
		{
			AnimInst->Montage_Stop(0.15f);
			if (Combat->HitReactAnimSequence)
			{
				AnimInst->PlaySlotAnimationAsDynamicMontage(Combat->HitReactAnimSequence, FName(TEXT("DefaultSlot")), 0.05f, 0.15f, 1.25f);
			}
		}
	}

	if (UWorld* World = Combat->GetWorld())
	{
		FTimerManager& TM = World->GetTimerManager();
		TM.ClearTimer(Combat->CombatActionEndTimerHandle);
		TM.ClearTimer(Combat->ComboWindowTimerHandle);
		TM.ClearTimer(Combat->FallbackHitTimerHandle);
		TM.ClearTimer(Combat->FallbackRecoveryTimerHandle);
		TM.ClearTimer(Combat->FinisherHopTimerHandle);
	}

	Combat->ActiveAttackMontage = nullptr;
	Combat->bIsComboWindowOpen = false;
	Combat->bIsHyperArmorActive = false;

	Combat->SetCombatState(ECWCombatActionState::Deflected);

	AActor* OwnerActor = Combat->GetOwner();
	if (ICWCombatEntityInterface* CombatEntity = Cast<ICWCombatEntityInterface>(OwnerActor))
	{
		CombatEntity->OnDeflected(ImpactPoint, ImpactNormal);
	}

	// 弹刀后摇恢复
	if (UWorld* World = Combat->GetWorld())
	{
		World->GetTimerManager().ClearTimer(Combat->DeflectRecoveryTimerHandle);
		TWeakObjectPtr<UCWCombatComponent> WeakCombat(Combat);
		World->GetTimerManager().SetTimer(Combat->DeflectRecoveryTimerHandle, [WeakCombat]()
		{
			if (UCWCombatComponent* ValidCombat = WeakCombat.Get())
			{
				if (ValidCombat->CurrentCombatState == ECWCombatActionState::Deflected)
				{
					ValidCombat->SetCombatState(ECWCombatActionState::Idle);
				}
			}
		}, 0.55f, false);
	}
}

// =============================================================================
// 状态自动恢复与原生判定回退
// =============================================================================

void UCWCombatTraceSolver::RecoverFromParry(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	Combat->bIsParryWindowOpen = false;
	if (Combat->CurrentCombatState == ECWCombatActionState::Parrying)
	{
		Combat->SetCombatState(ECWCombatActionState::Idle);
	}
	Combat->StopParryMontage();
}

void UCWCombatTraceSolver::RecoverFromStagger(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	if (Combat->CurrentCombatState == ECWCombatActionState::Staggered)
	{
		Combat->SetCombatState(ECWCombatActionState::Idle);
	}
}

void UCWCombatTraceSolver::RecoverFromRiposte(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	if (Combat->CurrentCombatState == ECWCombatActionState::Executing)
	{
		Combat->SetCombatState(ECWCombatActionState::Idle);
	}

	if (AActor* Target = Combat->RiposteTarget.Get())
	{
		if (UCWCombatComponent* TargetCombat = Target->FindComponentByClass<UCWCombatComponent>())
		{
			if (TargetCombat->CurrentCombatState == ECWCombatActionState::Executing)
			{
				TargetCombat->SetCombatState(ECWCombatActionState::Idle);
			}
		}
	}
	Combat->RiposteTarget = nullptr;
}

void UCWCombatTraceSolver::RecoverFromActiveDamage(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	if (Combat->CurrentCombatState == ECWCombatActionState::ActiveDamage)
	{
		Combat->SetCombatState(ECWCombatActionState::Recovery);
	}
}

bool UCWCombatTraceSolver::HasWeaponTraceNotify(const UCWCombatComponent* Combat, const UAnimSequenceBase* AnimAsset)
{
	if (!Combat) { return false; }
	if (!AnimAsset)
	{
		return false;
	}

	for (const FAnimNotifyEvent& Notify : AnimAsset->Notifies)
	{
		if (Notify.NotifyStateClass && Notify.NotifyStateClass->GetClass()->GetName().Contains(TEXT("WeaponTrace")))
		{
			return true;
		}
	}
	return false;
}

void UCWCombatTraceSolver::ExecuteFallbackHitWindow(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	if (Combat->CurrentCombatState != ECWCombatActionState::Windup)
	{
		return;
	}

	Combat->SetCombatState(ECWCombatActionState::ActiveDamage);
	Combat->PerformNativeWeaponSweep(Combat->PendingAttackData.BaseDamage, Combat->PendingAttackData.PoiseDamage);

	if (UWorld* World = Combat->GetWorld())
	{
		World->GetTimerManager().ClearTimer(Combat->FallbackRecoveryTimerHandle);
		const float ActiveDuration = FMath::Clamp(Combat->PendingAttackData.HitWindowDuration, 0.04f, 0.40f);
		World->GetTimerManager().SetTimer(Combat->FallbackRecoveryTimerHandle, Combat, &UCWCombatComponent::RecoverFromActiveDamage, ActiveDuration, false);
	}
}

void UCWCombatTraceSolver::PerformNativeWeaponSweep(UCWCombatComponent* Combat, float Damage, float PoiseDamage)
{
	CW_PROFILE_SCOPE(CW_Combat_NativeWeaponSweep);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_CombatWeaponTrace);
	if (!Combat) { return; }
	AActor* OwnerActor = Combat->GetOwner();
	UWorld* World = Combat->GetWorld();
	if (!OwnerActor || !World)
	{
		return;
	}

	// 获取武器网格体与判定插槽（与 AnimNotifyState 使用同一契约）
	USceneComponent* WeaponComp = nullptr;
	TArray<FName> ActiveSockets;
	if (ICWCombatEntityInterface* Entity = Cast<ICWCombatEntityInterface>(OwnerActor))
	{
		WeaponComp = Entity->GetWeaponMeshComponent();
		ActiveSockets = Entity->GetWeaponTraceSockets();
	}
	if (!WeaponComp)
	{
		WeaponComp = OwnerActor->GetRootComponent();
	}
	if (!WeaponComp)
	{
		return;
	}

	ACharacter* OwnerChar = Cast<ACharacter>(OwnerActor);
	USkeletalMeshComponent* OwnerMesh = OwnerChar ? OwnerChar->GetMesh() : nullptr;

	// 招式专属自定义插槽优先覆盖 (供编辑器与数据资产自由指定特定骨骼或刀刃插槽)
	if (Combat->PendingAttackData.CustomTraceSockets.Num() > 0)
	{
		ActiveSockets = Combat->PendingAttackData.CustomTraceSockets;
	}

	// 拳刃判定：沿手部朝向向前采样真实拳风扫掠；飞踢则采样脚掌骨
	TArray<FVector> Points;
	for (const FName& SocketName : ActiveSockets)
	{
		if (WeaponComp && WeaponComp->DoesSocketExist(SocketName))
		{
			Points.Add(WeaponComp->GetSocketLocation(SocketName));
		}
		else if (OwnerMesh && OwnerMesh->DoesSocketExist(SocketName))
		{
			Points.Add(OwnerMesh->GetSocketLocation(SocketName));
		}
	}

	// 若配置了武器网格体（例如单手直剑/战斧白盒圆柱替代模型或实体武器 Mesh），沿武器刀刃插槽或主轴分布切削采样点
	FVector StrikeDirection = OwnerActor->GetActorForwardVector();

	FName BladeBaseName = FName(TEXT("Blade_Base"));
	FName BladeTipName = FName(TEXT("Blade_Tip"));
	if (Combat->CurrentWeapon)
	{
		if (!Combat->CurrentWeapon->BladeBaseSocketName.IsNone()) BladeBaseName = Combat->CurrentWeapon->BladeBaseSocketName;
		if (!Combat->CurrentWeapon->BladeTipSocketName.IsNone()) BladeTipName = Combat->CurrentWeapon->BladeTipSocketName;
	}

	if (WeaponComp && WeaponComp != OwnerMesh && WeaponComp->DoesSocketExist(BladeBaseName) && WeaponComp->DoesSocketExist(BladeTipName))
	{
		const FVector PBase = WeaponComp->GetSocketLocation(BladeBaseName);
		const FVector PTip  = WeaponComp->GetSocketLocation(BladeTipName);
		Points.Empty();
		// 沿真实刀刃插槽精准均匀采样 5 个紧密物理判定球，实现完全匹配 3D 几何体的毫米级切削
		for (int32 i = 0; i < 5; ++i)
		{
			const float Alpha = (float)i / 4.0f;
			Points.Add(FMath::Lerp(PBase, PTip, Alpha));
		}
		StrikeDirection = (PTip - PBase).GetSafeNormal();
	}
	else if (Points.Num() < 2 && WeaponComp && WeaponComp != OwnerMesh)
	{
		if (UStaticMeshComponent* StaticMeshComp = Cast<UStaticMeshComponent>(WeaponComp))
		{
			if (StaticMeshComp->GetStaticMesh())
			{
				const FTransform& WTransform = StaticMeshComp->GetComponentTransform();
				// 沿武器主轴从手部握柄到刃尖分布 5 个紧密采样点，构建密实刀刃扫掠包络面
				const FVector PBase = WTransform.TransformPosition(FVector(0.f, 0.f, -45.f));
				const FVector PMid1 = WTransform.TransformPosition(FVector(0.f, 0.f, -15.f));
				const FVector PMid2 = WTransform.TransformPosition(FVector(0.f, 0.f, 20.f));
				const FVector PTip  = WTransform.TransformPosition(FVector(0.f, 0.f, 50.f));
				const FVector PExt  = WTransform.TransformPosition(FVector(0.f, 0.f, 75.f)); // 锋刃延伸判定
				Points = { PBase, PMid1, PMid2, PTip, PExt };
				StrikeDirection = (PTip - PBase).GetSafeNormal();
			}
		}
	}

	// 徒手 / 未配置武器网格体时的兜底：以骨骼网格体真实发力锚点（右拳/左拳 hand_r/l、右脚/左脚 foot_r/l）向真实出招角度采样。
	const bool bIsKick = Combat->IsAttackKickType(Combat->PendingAttackData);

	if (Points.Num() < 2 && OwnerMesh)
	{
		const FVector Forward = OwnerActor->GetActorForwardVector();
		const FVector PelvisLoc = OwnerMesh->DoesSocketExist(FName(TEXT("pelvis")))
			? OwnerMesh->GetSocketLocation(FName(TEXT("pelvis")))
			: OwnerActor->GetActorLocation();

		if (bIsKick)
		{
			FName FootSocket = FName(TEXT("foot_r"));
			FName KneeSocket = FName(TEXT("calf_r"));
			FName BallSocket = FName(TEXT("ball_r"));

			// 动态检测左右脚伸展度（如为左腿起踢则自适应选用左腿骨骼）
			if (OwnerMesh->DoesSocketExist(FName(TEXT("foot_l"))))
			{
				const float DotR = FVector::DotProduct(OwnerMesh->GetSocketLocation(FName(TEXT("foot_r"))) - PelvisLoc, Forward);
				const float DotL = FVector::DotProduct(OwnerMesh->GetSocketLocation(FName(TEXT("foot_l"))) - PelvisLoc, Forward);
				if (DotL > DotR + 15.0f)
				{
					FootSocket = FName(TEXT("foot_l"));
					KneeSocket = FName(TEXT("calf_l"));
					BallSocket = FName(TEXT("ball_l"));
				}
			}

			if (OwnerMesh->DoesSocketExist(FootSocket))
			{
				const FVector FootLoc = OwnerMesh->GetSocketLocation(FootSocket);
				FVector LegDir = Forward;
				if (OwnerMesh->DoesSocketExist(KneeSocket))
				{
					const FVector KneeLoc = OwnerMesh->GetSocketLocation(KneeSocket);
					const FVector CalfDir = (FootLoc - KneeLoc).GetSafeNormal();
					if (!CalfDir.IsNearlyZero())
					{
						LegDir = CalfDir;
					}
				}

				if (OwnerMesh->DoesSocketExist(BallSocket))
				{
					const FVector BallLoc = OwnerMesh->GetSocketLocation(BallSocket);
					FVector ToeDir = (BallLoc - FootLoc).GetSafeNormal();
					if (ToeDir.IsNearlyZero())
					{
						ToeDir = LegDir;
					}
					// 沿真实踢击骨骼朝向：脚踝 -> 脚掌/脚背 -> 踢击杀伤延展面 (+32cm)
					Points = { FootLoc, BallLoc, BallLoc + ToeDir * 32.0f };
					StrikeDirection = ToeDir;
				}
				else
				{
					Points = { FootLoc, FootLoc + LegDir * 25.0f, FootLoc + LegDir * 55.0f };
					StrikeDirection = LegDir;
				}
			}
		}
		else
		{
			// 徒手拳击判定：检测左右手真实伸展度，并沿小臂->拳峰的真实出拳角度分布采样点
			FName HandSocket = FName(TEXT("hand_r"));
			FName ElbowSocket = FName(TEXT("lowerarm_r"));

			if (OwnerMesh->DoesSocketExist(FName(TEXT("hand_r_socket"))))
			{
				HandSocket = FName(TEXT("hand_r_socket"));
			}

			if (OwnerMesh->DoesSocketExist(FName(TEXT("hand_l"))))
			{
				const FVector HandRLoc = OwnerMesh->GetSocketLocation(HandSocket);
				const FVector HandLLoc = OwnerMesh->GetSocketLocation(FName(TEXT("hand_l")));
				const float DotR = FVector::DotProduct(HandRLoc - PelvisLoc, Forward);
				const float DotL = FVector::DotProduct(HandLLoc - PelvisLoc, Forward);
				if (DotL > DotR + 15.0f)
				{
					HandSocket = FName(TEXT("hand_l"));
					ElbowSocket = FName(TEXT("lowerarm_l"));
				}
			}

			if (OwnerMesh->DoesSocketExist(HandSocket))
			{
				const FVector FistLoc = OwnerMesh->GetSocketLocation(HandSocket);
				FVector PunchDir = Forward;
				if (OwnerMesh->DoesSocketExist(ElbowSocket))
				{
					const FVector ElbowLoc = OwnerMesh->GetSocketLocation(ElbowSocket);
					const FVector ForearmDir = (FistLoc - ElbowLoc).GetSafeNormal();
					if (!ForearmDir.IsNearlyZero())
					{
						PunchDir = ForearmDir;
					}
				}

				// 采样点严格依附于真实骨骼姿态的斜向/前伸出拳矢量：
				// 0: 手腕/掌心, 1: 拳峰外缘 (+24cm), 2: 拳击震波杀伤面 (+50cm)
				Points = { FistLoc, FistLoc + PunchDir * 24.0f, FistLoc + PunchDir * 50.0f };
				StrikeDirection = PunchDir;
			}
		}

		// 最后一层兜底：仍无有效骨骼锚点时，退用武器代理组件自身位置与朝向
		if (Points.Num() < 2)
		{
			const FVector Base = WeaponComp->GetComponentLocation();
			const FVector Fwd = WeaponComp->GetForwardVector();
			Points = { Base, Base + Fwd * 25.0f, Base + Fwd * 55.0f };
			StrikeDirection = Fwd;
		}
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CWNativeWeaponSweep), true, OwnerActor);
	QueryParams.AddIgnoredActor(OwnerActor);

	TSet<AActor*> HitActors;
	const FVector SwingDirection = StrikeDirection;

	auto TraceSegment = [&](const FVector& Start, const FVector& End)
	{
		TArray<FHitResult> Hits;
		World->SweepMultiByChannel(
			Hits,
			Start,
			End,
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeSphere(14.0f),
			QueryParams
		);

		for (const FHitResult& Hit : Hits)
		{
			AActor* Victim = Hit.GetActor();
			if (!Victim || Victim == OwnerActor || HitActors.Contains(Victim))
			{
				continue;
			}

			// 严禁把场景静态网格体/建筑当作受击目标（否则会触发 Mobility 警告、虚假命中与 Act.Combat.Death）
			ACharacter* VictimChar = Cast<ACharacter>(Victim);
			if (!VictimChar && !Cast<ICWCombatEntityInterface>(Victim))
			{
				continue;
			}

			// 精准物理判定校验：过滤胶囊体外缘的大范围空砍假命中，确保必须真正触达角色躯干骨骼 (<= 60cm)
			if (VictimChar)
			{
				USkeletalMeshComponent* VictimMesh = VictimChar->GetMesh();
				FVector CoreLoc = (VictimMesh && VictimMesh->DoesSocketExist(FName(TEXT("spine_03"))))
					? VictimMesh->GetSocketLocation(FName(TEXT("spine_03")))
					: VictimChar->GetActorLocation();
				const float MaxDist = Combat->IsAttackKickType(Combat->PendingAttackData) ? 110.0f : 75.0f;
				if (FVector::Dist2D(Hit.ImpactPoint, CoreLoc) > MaxDist)
				{
					continue;
				}
			}

			HitActors.Add(Victim);
			Combat->ProcessPrecisionHit(Hit, SwingDirection, Damage, PoiseDamage);
		}
	};

	// 相邻锚点之间的连线扫掠（若仅有一个采样点则退化为单点球扫掠），防止极薄刀锋在采样间隙穿透
	if (Points.Num() == 1)
	{
		TraceSegment(Points[0], Points[0]);
	}
	for (int32 i = 0; i < Points.Num() - 1; ++i)
	{
		TraceSegment(Points[i], Points[i + 1]);
	}

	// 3. 绘制判定扫掠轨迹与采样点（留存 1.5s 便于肉眼观察判定扇区与轨迹）
	const bool bDebugVisuals = Combat->IsCombatDebugVisualsEnabled() &&
		!FParse::Param(FCommandLine::Get(), TEXT("aiwbench"));
	if (bDebugVisuals)
	{
		for (const FVector& Pt : Points)
		{
			DrawDebugSphere(World, Pt, 7.0f, 10, FColor::Cyan, false, 1.5f, 0, 1.5f);
		}
		for (int32 i = 0; i < Points.Num() - 1; ++i)
		{
			DrawDebugLine(World, Points[i], Points[i + 1], FColor::Cyan, false, 1.5f, 0, 2.2f);

			// 绘制相邻采样点之间的扫掠碰撞胶囊线框，立体呈现层叠扫掠包络
			const FVector Segment = Points[i + 1] - Points[i];
			const float SegLen = Segment.Size();
			if (SegLen > 1.0f)
			{
				const FVector Center = (Points[i] + Points[i + 1]) * 0.5f;
				const FQuat CapsuleRot = FRotationMatrix::MakeFromZ(Segment.GetSafeNormal()).ToQuat();
				DrawDebugCapsule(World, Center, SegLen * 0.5f + 7.0f, 7.0f, CapsuleRot, FColor(0, 240, 255, 140), false, 1.5f, 0, 0.9f);
			}
		}
	}
}

void UCWCombatTraceSolver::StopBlockMontage(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	if (ACharacter* Char = Cast<ACharacter>(Combat->GetOwner()))
	{
		if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
		{
			if (Combat->ActiveBlockMontage)
			{
				AnimInst->Montage_Stop(0.15f, Combat->ActiveBlockMontage);
				Combat->ActiveBlockMontage = nullptr;
			}
			if (Combat->BlockMontage)
			{
				AnimInst->Montage_Stop(0.15f, Combat->BlockMontage);
			}
			AnimInst->StopSlotAnimation(0.15f, FName(TEXT("DefaultSlot")));
		}
	}
}

void UCWCombatTraceSolver::StopParryMontage(UCWCombatComponent* Combat)
{
	if (!Combat) { return; }
	if (ACharacter* Char = Cast<ACharacter>(Combat->GetOwner()))
	{
		if (UAnimInstance* AnimInst = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr)
		{
			if (Combat->ParryMontage)
			{
				AnimInst->Montage_Stop(0.12f, Combat->ParryMontage);
			}
			else if (Combat->ParryAnimSequence)
			{
				AnimInst->StopSlotAnimation(0.12f, FName(TEXT("DefaultSlot")));
			}
		}
	}
}

void UCWCombatTraceSolver::CommitDamage(UCWCombatComponent* Combat, AActor* Victim, AActor* Attacker, float Damage, float PoiseDamage)
{
	if (!Combat) { return; }
	if (!Victim || Damage <= 0.0f)
	{
		return;
	}

	// 权威实体 ID 映射：玩家固定为 Player，NPC 使用稳定 NPCID（而非瞬态 ActorName）
	FName AttackerID = Attacker ? Attacker->GetFName() : NAME_None;
	if (Cast<ACWCharacter>(Attacker))
	{
		AttackerID = FName(TEXT("Player"));
	}
	else if (ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker))
	{
		AttackerID = AttackerNPC->NPCID;
	}

	FName VictimID = Victim->GetFName();
	if (ACWNPCCharacter* VictimNPC = Cast<ACWNPCCharacter>(Victim))
	{
		VictimID = VictimNPC->NPCID;
	}

	// 实体层受创与单写者权威收敛：
	// 对玩家与 NPC，由 ReceiveDamage 优先执行 I-Frame / 格挡 / 弹反减免判定后统一写入 WorldSimulation，
	// 防止未减伤前污染权威血量账本或发生双重扣血。
	if (ACWNPCCharacter* VictimNPC = Cast<ACWNPCCharacter>(Victim))
	{
		VictimNPC->ReceiveDamage(Damage, Attacker, PoiseDamage);
	}
	else if (ACWCharacter* VictimPlayer = Cast<ACWCharacter>(Victim))
	{
		VictimPlayer->ReceiveDamage(Damage, Attacker, PoiseDamage);
	}
	else if (Cast<ICWCombatEntityInterface>(Victim))
	{
		if (UWorld* World = Combat->GetWorld())
		{
			if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
			{
				if (GM->WorldSimulation)
				{
					bool bKilled = false;
					GM->WorldSimulation->ApplyDamage(
						AttackerID,
						VictimID,
						Damage,
						FGameplayTag::RequestGameplayTag(FName(TEXT("DamageType.Physical.Melee")), false),
						bKilled
					);
				}
			}
		}

		if (UCWCombatComponent* VictimCombat = Victim->FindComponentByClass<UCWCombatComponent>())
		{
			VictimCombat->ApplyPoiseDamage(PoiseDamage, Attacker);
		}
	}
}

void UCWCombatTraceSolver::TriggerRiposteImpactFeedback(UCWCombatComponent* Combat, AActor* Target, float DamageDealt)
{
	if (!Combat || !Target)
	{
		return;
	}
	AActor* Attacker = Combat->GetOwner();
	const FVector HitLoc = Target->GetActorLocation() + FVector(0.f, 0.f, 45.f);
	SpawnImpactFlashLight(Combat->GetWorld(), HitLoc, FLinearColor(1.0f, 0.78f, 0.14f), 320.0f, 155.0f, 0.16f);
	ApplyCombatCameraFeedback(Attacker, 1.95f, -5.8f, 7.0f);
	if (ACWNPCCharacter* VictimNPC = Cast<ACWNPCCharacter>(Target))
	{
		VictimNPC->TriggerBodyVisualFlash(FLinearColor(1.0f, 0.80f, 0.12f), 0.30f);
	}
	if (ACWHUD* AttackerHUD = GetPlayerHUDForActor(Attacker))
	{
		AttackerHUD->ShowHitMarker();
		AttackerHUD->RecordCombatTarget(Target);
		AttackerHUD->AddCombatCallout(
			FString::Printf(TEXT("处决 -%d!"), FMath::RoundToInt(DamageDealt)),
			FLinearColor(1.0f, 0.86f, 0.14f),
			HitLoc + FVector(0.f, 0.f, 24.f),
			true);
	}
}

void UCWCombatTraceSolver::ConsumeBufferedCombatAction(UCWCombatComponent* Combat)
{
	if (!Combat)
	{
		return;
	}
	if (Combat->bBufferedDodge)
	{
		const FVector Dir = Combat->BufferedDodgeDirection;
		Combat->bBufferedDodge = false;
		Combat->BufferedAttack = ECWAttackType::None;
		Combat->BufferTimer = 0.0f;
		Combat->RequestDodge(Dir);
		return;
	}
	if (Combat->bBufferedParry)
	{
		Combat->bBufferedParry = false;
		Combat->BufferedAttack = ECWAttackType::None;
		Combat->BufferTimer = 0.0f;
		Combat->RequestParry();
		return;
	}
	const ECWAttackType Buffered = Combat->BufferedAttack;
	if (Buffered == ECWAttackType::None)
	{
		return;
	}
	Combat->BufferedAttack = ECWAttackType::None;
	Combat->BufferTimer = 0.0f;
	if (Buffered == ECWAttackType::Light1)
	{
		Combat->RequestLightAttack();
	}
	else if (Buffered == ECWAttackType::Heavy1)
	{
		Combat->RequestHeavyAttack();
	}
	else if (Buffered == ECWAttackType::WeaponArt)
	{
		Combat->RequestWeaponArt();
	}
}

void UCWCombatTraceSolver::FinishActiveAttackMontage(UCWCombatComponent* Combat)
{
	if (!Combat)
	{
		return;
	}
	if (Combat->IsAttackKickType(Combat->PendingAttackData))
	{
		if (ACharacter* OwnerChar = Cast<ACharacter>(Combat->GetOwner()))
		{
			if (UAnimInstance* AnimInst = OwnerChar->GetMesh() ? OwnerChar->GetMesh()->GetAnimInstance() : nullptr)
			{
				if (UAnimMontage* PlayingMontage = Combat->ActiveAttackMontage.Get())
				{
					if (AnimInst->Montage_IsPlaying(PlayingMontage))
					{
						// 在踢腿收势处平滑混出回待机，截断 MM_Attack_03 尾部 216cm 的大跨步前冲
						AnimInst->Montage_Stop(0.24f, PlayingMontage);
					}
				}
			}
			if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
			{
				MoveComp->StopMovementImmediately();
			}
		}
	}
}

