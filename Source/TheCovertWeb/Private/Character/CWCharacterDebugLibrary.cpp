// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWCharacterDebugLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Inventory/CWItemActor.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#if !UE_BUILD_SHIPPING
#include "Core/CWLivePlaytestSubsystem.h"
#endif
#include "Core/CWLog.h"
#include "Core/CWProjectSettings.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"

void UCWCharacterDebugLibrary::DropTestItem(ACWCharacter* Character)
{
	if (!Character || Character->bIsDead)
	{
		return;
	}

	UWorld* World = Character->GetWorld();
	if (!World)
	{
		return;
	}

	const FVector SpawnLoc = Character->GetActorLocation() + (Character->GetActorForwardVector() * 90.0f) + FVector(0.f, 0.f, 30.0f);
	const FVector LaunchVel = (Character->GetActorForwardVector() * 350.0f) + FVector(0.f, 0.f, 180.0f);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACWItemActor* DroppedItem = World->SpawnActor<ACWItemActor>(ACWItemActor::StaticClass(), SpawnLoc, FRotator::ZeroRotator, SpawnParams);
	if (DroppedItem)
	{
		DroppedItem->ItemUniqueId = FName(TEXT("Item_Woodcutter_Axe"));
		DroppedItem->DisplayName = FText::FromString(TEXT("木工伐木斧"));
		DroppedItem->OriginalOwnerID = FName(TEXT("Town"));
		DroppedItem->bIsStolen = false;
		DroppedItem->DropFrom(SpawnLoc, LaunchVel);

		UE_LOG(LogCW, Log, TEXT("[Player] Dropped physics item %s with velocity %s"),
			*DroppedItem->ItemUniqueId.ToString(), *LaunchVel.ToString());
	}
}

void UCWCharacterDebugLibrary::TickFallbackMovement(ACWCharacter* Character)
{
	if (!Character || Character->bIsDead)
	{
		return;
	}
	// 0.05 独立视口移动输入兜底自愈：若处于独立游戏视口 (-game) 或 Legacy 轴映射被过滤，
	// 直接通过 PlayerController 查询物理按键（W/A/S/D）补发移动，确保 100% 具备最高鲁棒性
	AController* CharController = Character->GetController();
	if (!Character->IsInputBlockedForUI() && CharController && CharController->IsPlayerController())
	{
		bool bBlockedByCombat = false;
		if (Character->CombatComponent)
		{
			const ECWCombatActionState State = Character->CombatComponent->CurrentCombatState;
			bBlockedByCombat = (State == ECWCombatActionState::Windup ||
								State == ECWCombatActionState::ActiveDamage ||
								State == ECWCombatActionState::Executing ||
								State == ECWCombatActionState::Recovery ||
								State == ECWCombatActionState::Parrying ||
								State == ECWCombatActionState::Staggered ||
								State == ECWCombatActionState::PoiseBroken);
		}

		if (!bBlockedByCombat)
		{
			APlayerController* PC = Cast<APlayerController>(CharController);
			if (PC && Character->GetPendingMovementInputVector().IsNearlyZero())
			{
				float ForwardVal = 0.0f;
				if (PC->IsInputKeyDown(EKeys::W)) ForwardVal += 1.0f;
				if (PC->IsInputKeyDown(EKeys::S)) ForwardVal -= 1.0f;

				float RightVal = 0.0f;
				if (PC->IsInputKeyDown(EKeys::D)) RightVal += 1.0f;
				if (PC->IsInputKeyDown(EKeys::A)) RightVal -= 1.0f;

				if (!FMath::IsNearlyZero(ForwardVal) || !FMath::IsNearlyZero(RightVal))
				{
					const FRotator Rotation = CharController->GetControlRotation();
					const FRotator YawRotation(0, Rotation.Yaw, 0);

					if (!FMath::IsNearlyZero(ForwardVal))
					{
						const FVector DirX = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
						Character->AddMovementInput(DirX, ForwardVal);
					}
					if (!FMath::IsNearlyZero(RightVal))
					{
						const FVector DirY = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
						Character->AddMovementInput(DirY, RightVal);
					}
				}
			}
		}
	}
}

void UCWCharacterDebugLibrary::TickZoneEntryMilestones(ACWCharacter* Character)
{
	if (!Character || Character->bIsDead)
	{
		return;
	}
	UWorld* MyWorld = Character->GetWorld();
	if (!MyWorld)
	{
		return;
	}
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(Character);
	if (!Registry || !Registry->HasLoadedContentPack())
	{
		return;
	}

	const FVector Loc = Character->GetActorLocation();
	ACWGameModeBase* GM = MyWorld->GetAuthGameMode<ACWGameModeBase>();
	for (const FCWContentZoneSpec& Zone : Registry->GetAllZones())
	{
		if (Zone.EnterFactID.IsNone() && Zone.EnterEventTag.IsNone())
		{
			continue;
		}
		if (Character->EnteredZoneMilestones.Contains(Zone.ZoneID))
		{
			continue;
		}
		if (FMath::Abs(Loc.X - Zone.Center.X) <= Zone.Extent.X &&
			FMath::Abs(Loc.Y - Zone.Center.Y) <= Zone.Extent.Y &&
			FMath::Abs(Loc.Z - Zone.Center.Z) <= Zone.Extent.Z)
		{
			Character->EnteredZoneMilestones.Add(Zone.ZoneID);
			if (GM && GM->WorldSimulation)
			{
				if (!Zone.EnterFactID.IsNone())
				{
					FCWSemanticEntry MilestoneFact;
					MilestoneFact.EntryID = Zone.EnterFactID;
					MilestoneFact.PayloadType = ECWPayloadType::WorldFact;
					MilestoneFact.DisplayName = FText::FromString(Zone.EnterFactText.IsEmpty() ? Zone.DisplayName : Zone.EnterFactText);
					GM->WorldSimulation->AddGlobalFact(MilestoneFact);
				}
				if (!Zone.EnterEventTag.IsNone())
				{
					GM->WorldSimulation->EmitEvent(FGameplayTag::RequestGameplayTag(Zone.EnterEventTag, false), FName(TEXT("Player")), Zone.ZoneID);
				}
			}
		}
	}
}

void UCWCharacterDebugLibrary::TickWhiteboxMeleeSweep(ACWCharacter* Character, float DeltaTime)
{
	if (!Character || Character->bIsDead)
	{
		return;
	}
	// 2. 近战挥砍轨迹程序化插值 (白盒圆柱动力学表现)
	if (Character->bIsAttacking)
	{
		Character->AttackTimer += DeltaTime;
		float Alpha = FMath::Clamp(Character->AttackTimer / Character->AttackDuration, 0.0f, 1.0f);

		// 关键帧姿态：静止、蓄力抬刀、最大砍击峰值
		const FVector RestLoc(20.f, 32.f, -10.f);
		const FRotator RestRot(35.f, 15.f, -10.f);

		const FVector WindupLoc(15.f, 45.f, 45.f);
		const FRotator WindupRot(70.f, 40.f, -30.f);

		const FVector SlashPeakLoc(95.f, -35.f, 10.f);
		const FRotator SlashPeakRot(-40.f, -65.f, 75.f);

		FVector CurrentLoc;
		FRotator CurrentRot;
		FVector CurrentScale = FVector(0.12f, 0.12f, 0.95f);

		if (Alpha < 0.25f)
		{
			// [0.0 - 0.25] 蓄力扬起阶段
			float SubAlpha = Alpha / 0.25f;
			CurrentLoc = FMath::Lerp(RestLoc, WindupLoc, SubAlpha);
			CurrentRot = FMath::Lerp(RestRot, WindupRot, SubAlpha);
		}
		else if (Alpha < 0.65f)
		{
			// [0.25 - 0.65] 极速劈砍阶段与动量拉伸
			float SubAlpha = (Alpha - 0.25f) / 0.40f;
			CurrentLoc = FMath::Lerp(WindupLoc, SlashPeakLoc, SubAlpha);
			CurrentRot = FMath::Lerp(WindupRot, SlashPeakRot, SubAlpha);
			CurrentScale = FVector(0.16f, 0.16f, 1.25f); // 动力学动量拉伸

			// 在挥击判定活跃区间 (Alpha >= 0.30) 执行多点物理骨骼切削扫掠 (Precision Blade Sweep)
			if (!Character->bHitAppliedThisSwing && Alpha >= 0.30f)
			{
				Character->bHitAppliedThisSwing = true;

				UWorld* World = Character->GetWorld();
				if (World && Character->MeleeWeaponMesh)
				{
					const FVector BladeBase = Character->MeleeWeaponMesh->GetComponentLocation();
					const FVector BladeTip = BladeBase + (Character->MeleeWeaponMesh->GetForwardVector() * 85.0f);
					const FVector BladeMid = (BladeBase + BladeTip) * 0.5f;

					FCollisionShape SphereShape = FCollisionShape::MakeSphere(22.0f);
					TArray<FHitResult> Hits;
					FCollisionQueryParams TraceParams(TEXT("MeleePrecisionBladeSweep"), false, Character);

					// 沿刀刃中轴进行物理扫掠
					if (World->SweepMultiByChannel(Hits, BladeBase, BladeTip, FQuat::Identity, ECC_Pawn, SphereShape, TraceParams))
					{
						for (const FHitResult& Hit : Hits)
						{
							if (ACWNPCCharacter* TargetNPC = Cast<ACWNPCCharacter>(Hit.GetActor()))
							{
								if (!TargetNPC->IsDead())
								{
									// 依据力量与幸运派生伤害与暴击
									float BaseDMG = Character->SpecialStats ? Character->SpecialStats->GetMeleeDamage() : 25.0f;
									bool bCrit = Character->SpecialStats && (FMath::FRandRange(0.f, 100.f) < Character->SpecialStats->GetCriticalChance());
									float FinalDMG = bCrit ? (BaseDMG * 1.75f) : BaseDMG;
									float PoiseDMG = 35.0f;

									if (Character->CombatComponent)
									{
										Character->CombatComponent->ProcessPrecisionHit(Hit, Character->GetActorForwardVector(), FinalDMG, PoiseDMG);
									}
									else
									{
										TargetNPC->ReceiveDamage(FinalDMG, Character);
										const FVector KnockDir = (TargetNPC->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
										if (UCharacterMovementComponent* NPCMove = TargetNPC->GetCharacterMovement())
										{
											NPCMove->Velocity.X = KnockDir.X * 220.0f;
											NPCMove->Velocity.Y = KnockDir.Y * 220.0f;
										}
										if (APlayerController* PC = Cast<APlayerController>(Character->GetController()))
										{
											if (ACWHUD* AIHUD = Cast<ACWHUD>(PC->GetHUD()))
											{
												AIHUD->ShowHitMarker();
												AIHUD->AddFloatingDamage(FinalDMG, bCrit, Hit.ImpactPoint);
											}
										}
									}

									UE_LOG(LogCW, Log, TEXT("[Combat] Precision blade sweep hit %s for %.1f damage at %s (Crit=%s)"),
										*TargetNPC->NPCID.ToString(), FinalDMG, *Hit.ImpactPoint.ToString(), bCrit ? TEXT("True") : TEXT("False"));
									break;
								}
							}
						}
					}
				}
			}
		}
		else
		{
			// [0.65 - 1.0] 收刀复位阶段
			float SubAlpha = (Alpha - 0.65f) / 0.35f;
			CurrentLoc = FMath::Lerp(SlashPeakLoc, RestLoc, SubAlpha);
			CurrentRot = FMath::Lerp(SlashPeakRot, RestRot, SubAlpha);
		}

		if (Character->MeleeWeaponMesh)
		{
			Character->MeleeWeaponMesh->SetRelativeLocation(CurrentLoc);
			Character->MeleeWeaponMesh->SetRelativeRotation(CurrentRot);
			Character->MeleeWeaponMesh->SetRelativeScale3D(CurrentScale);
		}

		// 挥砍周期结束复位
		if (Alpha >= 1.0f)
		{
			Character->bIsAttacking = false;
			Character->bHitAppliedThisSwing = false;
			if (Character->MeleeWeaponMesh)
			{
				Character->MeleeWeaponMesh->SetRelativeLocation(RestLoc);
				Character->MeleeWeaponMesh->SetRelativeRotation(RestRot);
				Character->MeleeWeaponMesh->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.95f));
			}
		}
	}
}

void UCWCharacterDebugLibrary::ApplyCharacterDamage(ACWCharacter* Character, float DamageAmount, AActor* Attacker, float PoiseDamageOverride)
{
	if (!Character || Character->bIsDead)
	{
		return;
	}

	// 模态界面安全保护：对话/交易/读文书期间豁免伤害；背包/搜刮/日志/地图期间受击自动收起界面并提示，杜绝盲打致死
	if (APlayerController* PC = Cast<APlayerController>(Character->GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			if (HUD->IsDialogueOpen() || HUD->IsTradeOpen() || HUD->IsReadingDocumentOpen() || HUD->IsPauseMenuOpen())
			{
				return;
			}
			if (HUD->IsAnyModalOpen())
			{
				HUD->CloseAllModalStates();
				HUD->ShowNotification(TEXT("【遭遇袭击】已自动关闭界面！"), FLinearColor(1.0f, 0.35f, 0.25f), 2.5f);
			}
		}
	}

	// 1. 无敌帧闪避免疫 (I-Frames) 与无效伤害早退
	if (Character->IsInvulnerable())
	{
		UE_LOG(LogCW, Log, TEXT("[Player] Damage avoided via I-Frame!"));
		return;
	}
	if (DamageAmount <= 0.0f)
	{
		return;
	}

	// 2. 先行完成削韧与防御减免裁决，再向单写者提交真实有效伤害
	if (PoiseDamageOverride >= 0.0f)
	{
		if (Character->CombatComponent)
		{
			Character->CombatComponent->ApplyPoiseDamage(PoiseDamageOverride, Attacker);
		}
	}
	else if (Character->CombatComponent)
	{
		// 回退路径：外部直接调用 Character->ReceiveDamage（如测试套件或原生近战）
		if (Character->CombatComponent->bIsParryWindowOpen)
		{
			bool bFacingAttacker = true;
			if (Attacker)
			{
				const FVector ToAttacker = (Attacker->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
				bFacingAttacker = FVector::DotProduct(Character->GetActorForwardVector(), ToAttacker) > 0.35f;
			}
			if (bFacingAttacker)
			{
				Character->CombatComponent->RecoverFromParry();
				Character->OnParrySuccess(Attacker);
				Character->CombatComponent->TriggerHitStop(0.09f, 0.05f);
				if (ICWCombatEntityInterface* Entity = Cast<ICWCombatEntityInterface>(Attacker))
				{
					Entity->OnDeflected(Character->GetActorLocation(), Character->GetActorForwardVector());
					if (UCWCombatComponent* AtkCombat = Attacker->FindComponentByClass<UCWCombatComponent>())
					{
						AtkCombat->ApplyPoiseDamage(FMath::Max(100.0f, AtkCombat->MaxPoise), Character);
					}
				}
				return;
			}
		}

		if (Character->CombatComponent->CurrentCombatState == ECWCombatActionState::Blocking)
		{
			const float StaminaCost = DamageAmount * 0.75f;
			if (Character->CombatComponent->ConsumeStamina(StaminaCost))
			{
				DamageAmount *= 0.15f; // 85% 伤害减免
				Character->CombatComponent->TriggerHitStop(0.06f, 0.08f);
			}
			else
			{
				// 防御精力打崩：架势破防！
				Character->CombatComponent->ApplyPoiseDamage(FMath::Max(100.0f, Character->CombatComponent->MaxPoise), Attacker);
				Character->OnPoiseBreak(Attacker);
			}
		}
		else
		{
			Character->CombatComponent->ApplyPoiseDamage(DamageAmount * 1.2f, Attacker);
		}
	}

	// 3. 单写者权威生命扣减与本地表现层镜像同步
	const FName PlayerID(TEXT("Player"));
	FName AttackerID = Attacker ? Attacker->GetFName() : NAME_None;
	if (ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker))
	{
		AttackerID = AttackerNPC->NPCID;
	}

	bool bKilledInSim = false;
	if (UWorld* World = Character->GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation && GM->WorldState)
			{
				if (!GM->WorldState->HasEntityHealth(PlayerID))
				{
					const float InitHP = Character->SpecialStats ? Character->SpecialStats->CurrentHealth : 200.0f;
					GM->WorldSimulation->SyncEntityHealth(PlayerID, InitHP);
				}
				if (GM->WorldSimulation->ApplyDamage(
					AttackerID,
					PlayerID,
					DamageAmount,
					FGameplayTag::RequestGameplayTag(FName(TEXT("DamageType.Physical.Melee")), false),
					bKilledInSim))
				{
					if (Character->SpecialStats)
					{
						Character->SpecialStats->CurrentHealth = GM->WorldState->GetEntityHealth(PlayerID, 0.0f);
						Character->SpecialStats->OnSpecialStatsChanged.Broadcast();
					}
				}
			}
			else if (Character->SpecialStats)
			{
				Character->SpecialStats->TakeDamage(DamageAmount);
				Character->SpecialStats->OnSpecialStatsChanged.Broadcast();
			}
		}
		else if (Character->SpecialStats)
		{
			Character->SpecialStats->TakeDamage(DamageAmount);
			Character->SpecialStats->OnSpecialStatsChanged.Broadcast();
		}
	}
	else if (Character->SpecialStats)
	{
		Character->SpecialStats->TakeDamage(DamageAmount);
		Character->SpecialStats->OnSpecialStatsChanged.Broadcast();
	}

	// 骨骼与白盒网格受击闪红 + 镜头视野抽动与震屏
	Character->TriggerBodyVisualFlash(FLinearColor(1.0f, 0.14f, 0.12f), 0.20f);
	Character->TriggerCameraImpact(2.6f, 8.5f);
	if (APlayerController* ShakePC = Cast<APlayerController>(Character->GetController()))
	{
		if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
		{
			if (UClass* ShakeClass = Cfg->HitCameraShakeClass.Get())
			{
				ShakePC->ClientStartCameraShake(ShakeClass, 0.90f);
			}
		}
	}

	// 仅在绕过 ProcessPrecisionHit 直接调用 ReceiveDamage 时施加纯水平微击退，避免双重击退与离地浮空
	if (PoiseDamageOverride < 0.0f && Attacker)
	{
		FVector KnockDir = (Character->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
		if (!KnockDir.IsNearlyZero())
		{
			if (UCharacterMovementComponent* MoveComp = Character->GetCharacterMovement())
			{
				MoveComp->Velocity.X = KnockDir.X * 180.0f;
				MoveComp->Velocity.Y = KnockDir.Y * 180.0f;
				if (MoveComp->IsMovingOnGround() && MoveComp->Velocity.Z > 0.0f)
				{
					MoveComp->Velocity.Z = 0.0f;
				}
			}
		}
	}

	// HUD 伤害飘字与目标追踪（减少顶部横幅遮挡罗盘）
	if (APlayerController* PC = Cast<APlayerController>(Character->GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			HUD->RecordCombatTarget(Attacker);
			HUD->AddCombatCallout(
				FString::Printf(TEXT("-%d"), FMath::RoundToInt(DamageAmount)),
				FLinearColor(1.0f, 0.30f, 0.28f),
				Character->GetActorLocation() + FVector(0.f, 0.f, 65.f),
				DamageAmount >= 30.0f);
		}
	}

	// 玩家阵亡逻辑
	if (Character->SpecialStats && Character->SpecialStats->IsDead())
	{
		Character->HandleDeath();
	}
}

bool ACWCharacter::IsDead() const
{
	return bIsDead || (SpecialStats && SpecialStats->IsDead());
}

void ACWCharacter::HandleDeath()
{
	if (bIsDead)
	{
		return;
	}
	bIsDead = true;
	bIsAttacking = false;
	bIsStealthMode = false;
	UnCrouch();
	AttackTimer = 0.0f;
	bHitAppliedThisSwing = false;

	UE_LOG(LogCW, Warning, TEXT("[Player] Player died from combat damage!"));

	CustomTimeDilation = 1.0f;
	if (!FMath::IsNearlyEqual(CurrentTimeDilation, 1.0f))
	{
		CurrentTimeDilation = 1.0f;
		if (UWorld* World = GetWorld())
		{
			UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
		}
	}

	if (TargetingComponent)
	{
		TargetingComponent->BreakLock();
	}

	if (CombatComponent)
	{
		CombatComponent->CancelAllActionsAndTimers();
		CombatComponent->SetComponentTickEnabled(false);
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
	}

	if (UCapsuleComponent* Cap = GetCapsuleComponent())
	{
		Cap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}

	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (SkelMesh && SkelMesh->GetSkeletalMeshAsset())
	{
		SkelMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		if (UAnimInstance* AnimInst = SkelMesh->GetAnimInstance())
		{
			AnimInst->Montage_Stop(0.05f);
		}
		if (DeathAnimSequence)
		{
			// 单节点播放死亡动作并停在倒地末帧，防止播完自动站回待机姿势
			SkelMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			SkelMesh->PlayAnimation(DeathAnimSequence, false);
		}
		else if (AvatarMesh)
		{
			AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, -75.f));
			AvatarMesh->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		}
	}
	else if (AvatarMesh)
	{
		AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, -75.f));
		AvatarMesh->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	}

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			if (HUD->IsAnyModalOpen())
			{
				HUD->CloseAllModalStates();
			}
			HUD->ShowNotification(TEXT("生命值已耗尽 — 即将打开阵亡恢复菜单（[F9] 快速读档）"), FLinearColor(1.0f, 0.20f, 0.18f), 8.0f);
		}
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathScreenTimerHandle);
		TWeakObjectPtr<ACWCharacter> WeakSelf(this);
		World->GetTimerManager().SetTimer(
			DeathScreenTimerHandle,
			[WeakSelf]()
			{
				ACWCharacter* Self = WeakSelf.Get();
				if (!Self || !Self->IsDead())
				{
					return;
				}
#if !UE_BUILD_SHIPPING
				if (UWorld* W = Self->GetWorld())
				{
					if (const UCWLivePlaytestSubsystem* Bridge = W->GetSubsystem<UCWLivePlaytestSubsystem>();
						Bridge && Bridge->IsBridgeActive())
					{
						return;
					}
				}
#endif
				if (APlayerController* PC = Cast<APlayerController>(Self->GetController()))
				{
					if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
					{
						HUD->OpenDeathMenu();
					}
				}
			},
			1.2f,
			false);
	}
}

void ACWCharacter::ReviveFromLoad()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathScreenTimerHandle);
	}
	USkeletalMeshComponent* SkelMesh = GetMesh();
	const bool bNeedsAnimRestore = bIsDead || (SkelMesh && SkelMesh->GetAnimationMode() != EAnimationMode::AnimationBlueprint);

	bIsDead = false;
	bIsAttacking = false;
	AttackTimer = 0.0f;
	bHitAppliedThisSwing = false;
	DamageFlashTimer = 0.0f;
	bHasBodyFlashActive = false;
	CustomTimeDilation = 1.0f;

	if (UCapsuleComponent* Cap = GetCapsuleComponent())
	{
		Cap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}

	if (SkelMesh)
	{
		SkelMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		if (bNeedsAnimRestore)
		{
			SkelMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			CurrentAppliedAnimBPClass = nullptr;
			UpdateLocomotionAnimInstance();
			bRootMotionModeApplied = false;
		}
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (MoveComp->MovementMode == MOVE_None)
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
	}

	if (CombatComponent)
	{
		CombatComponent->CancelAllActionsAndTimers();
		CombatComponent->SetComponentTickEnabled(true);
		CombatComponent->ResetPoise();
	}
}

void UCWCharacterDebugLibrary::TogglePerceptionDebug(ACWCharacter* Character)
{
	if (!Character)
	{
		return;
	}

	static double LastPerceptionToggleTime = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastPerceptionToggleTime < 0.10)
	{
		return;
	}
	LastPerceptionToggleTime = Now;

	ACWNPCCharacter::ToggleGlobalPerceptionVisualizer();
	const bool bEnabled = ACWNPCCharacter::IsGlobalPerceptionVisualizerEnabled();
	UE_LOG(LogCW, Warning, TEXT("[Input] Character->OnTogglePerceptionDebug [N] 触发! 当前NPC感知可视化=%s"), bEnabled ? TEXT("开启") : TEXT("关闭"));

	if (APlayerController* PC = Cast<APlayerController>(Character->GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			if (bEnabled)
			{
				HUD->ShowNotification(
					TEXT("【调试可视化】NPC 视野与感知范围已开启 (按 N 关闭 | 青色=135°视锥/黄色=3.5m听觉圈)"),
					FLinearColor(0.2f, 0.9f, 1.0f),
					4.0f
				);
			}
			else
			{
				HUD->ShowNotification(
					TEXT("【调试可视化】NPC 视野与感知范围已关闭 (按 N 开启)"),
					FLinearColor(0.7f, 0.7f, 0.7f),
					2.5f
				);
			}
		}
	}
}

void UCWCharacterDebugLibrary::ToggleCombatDebug(ACWCharacter* Character)
{
	if (!Character)
	{
		return;
	}

	static double LastCombatDebugToggleTime = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastCombatDebugToggleTime < 0.10)
	{
		return;
	}
	LastCombatDebugToggleTime = Now;

	UCWCombatComponent::ToggleGlobalCombatDebug();
	const bool bEnabled = UCWCombatComponent::IsGlobalCombatDebugEnabled();
	if (Character->CombatComponent)
	{
		Character->CombatComponent->bShowCombatDebug = bEnabled;
		if (bEnabled)
		{
			Character->CombatComponent->EnsureCombatTickEnabled();
		}
	}
	UE_LOG(LogCW, Warning, TEXT("[Input] Character->OnToggleCombatDebug [B] 触发! 当前战斗碰撞箱可视化=%s"), bEnabled ? TEXT("开启") : TEXT("关闭"));

	if (APlayerController* PC = Cast<APlayerController>(Character->GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			if (bEnabled)
			{
				HUD->ShowNotification(
					TEXT("【调试可视化】战斗碰撞盒已开启 (按 B 关闭 | 青色=拳脚节点与立体扫掠框/黄色=敌人胶囊体/橙色=75cm躯干有效判定)"),
					FLinearColor(0.2f, 1.0f, 0.4f),
					4.0f
				);
			}
			else
			{
				HUD->ShowNotification(
					TEXT("【调试可视化】战斗碰撞盒已关闭 (按 B 开启)"),
					FLinearColor(0.7f, 0.7f, 0.7f),
					2.5f
				);
			}
		}
	}
}

void UCWCharacterDebugLibrary::ToggleSlomo(ACWCharacter* Character)
{
	if (!Character)
	{
		return;
	}

	static double LastSlomoToggleTime = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastSlomoToggleTime < 0.10)
	{
		return;
	}
	LastSlomoToggleTime = Now;

	UWorld* World = Character->GetWorld();
	if (!World)
	{
		return;
	}

	// 循环切换全局时间流速：1.0 (正常) -> 0.20 (5倍慢放) -> 0.05 (20倍超慢放，逐帧观察出拳轨迹与扫掠盒) -> 1.0
	if (Character->CurrentTimeDilation >= 0.95f)
	{
		Character->CurrentTimeDilation = 0.20f;
	}
	else if (Character->CurrentTimeDilation >= 0.15f)
	{
		Character->CurrentTimeDilation = 0.05f;
	}
	else
	{
		Character->CurrentTimeDilation = 1.0f;
	}

	UGameplayStatics::SetGlobalTimeDilation(World, Character->CurrentTimeDilation);
	UE_LOG(LogCW, Warning, TEXT("[Input] Character->OnToggleSlomo [G] 触发! 当前时间流速=%.2f"), Character->CurrentTimeDilation);

	if (APlayerController* PC = Cast<APlayerController>(Character->GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			FString Msg;
			FLinearColor Color;
			if (FMath::IsNearlyEqual(Character->CurrentTimeDilation, 1.0f))
			{
				Msg = TEXT("【时间流速】正常速度 (1.0x) | 按 G 切换慢放");
				Color = FLinearColor(0.85f, 0.85f, 0.85f);
			}
			else if (Character->CurrentTimeDilation > 0.10f)
			{
				Msg = TEXT("【时间流速】慢放模式 (0.2x 速度) | 按 G 切换超慢放 / 恢复正常");
				Color = FLinearColor(0.3f, 0.9f, 1.0f);
			}
			else
			{
				Msg = TEXT("【时间流速】极度慢放 (0.05x 逐帧观察) | 出招扫掠与碰撞箱纤毫毕现 | 按 G 恢复正常");
				Color = FLinearColor(1.0f, 0.85f, 0.2f);
			}
			HUD->ShowNotification(Msg, Color, 3.5f);
		}
	}
}

