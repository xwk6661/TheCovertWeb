// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWNPCCombatLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCAIDataAsset.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Materials/MaterialInstanceDynamic.h"

void UCWNPCCombatLibrary::ReceiveDamage(ACWNPCCharacter* NPC, float DamageAmount, AActor* Attacker, float PoiseDamageOverride)
{
	if (!NPC)
	{
		return;
	}

	if (NPC->bIsDead || NPC->IsInvulnerable() || DamageAmount <= 0.0f)
	{
		return;
	}

	if (NPC->CombatComponent)
	{
		// 招式数据可显式提供削韧值；未提供时沿用旧口径（伤害 × 1.2）
		NPC->CombatComponent->ApplyPoiseDamage(PoiseDamageOverride >= 0.0f ? PoiseDamageOverride : DamageAmount * 1.2f, Attacker);
	}

	FName AttackerID = Attacker ? Attacker->GetFName() : NAME_None;
	if (Cast<ACWCharacter>(Attacker))
	{
		AttackerID = FName(TEXT("Player"));
	}
	else if (ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker))
	{
		AttackerID = AttackerNPC->NPCID;
	}

	bool bKilledInSim = false;
	if (UWorld* World = NPC->GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation && GM->WorldState)
			{
				if (!GM->WorldState->HasEntityHealth(NPC->NPCID))
				{
					const float InitHP = NPC->SpecialStats ? NPC->SpecialStats->CurrentHealth : 100.0f;
					GM->WorldSimulation->SyncEntityHealth(NPC->NPCID, InitHP);
				}
				if (GM->WorldSimulation->ApplyDamage(
					AttackerID,
					NPC->NPCID,
					DamageAmount,
					FGameplayTag::RequestGameplayTag(FName(TEXT("DamageType.Physical.Melee")), false),
					bKilledInSim))
				{
					if (NPC->SpecialStats)
					{
						NPC->SpecialStats->CurrentHealth = GM->WorldState->GetEntityHealth(NPC->NPCID, 0.0f);
						NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
					}
				}
			}
			else if (NPC->SpecialStats)
			{
				NPC->SpecialStats->TakeDamage(DamageAmount);
				NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
			}
		}
		else if (NPC->SpecialStats)
		{
			NPC->SpecialStats->TakeDamage(DamageAmount);
			NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
		}
	}
	else if (NPC->SpecialStats)
	{
		NPC->SpecialStats->TakeDamage(DamageAmount);
		NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
	}

	// 骨骼与白盒网格受创高亮闪（重击炽橙，轻击绯红）
	const bool bHeavyHit = DamageAmount >= 35.0f;
	NPC->TriggerBodyVisualFlash(
		bHeavyHit ? FLinearColor(1.0f, 0.42f, 0.05f) : FLinearColor(1.0f, 0.12f, 0.10f),
		bHeavyHit ? 0.22f : 0.16f);

	// 骨骼动画受击反馈：非攻击中播放短促受击硬直
	if (NPC->bUseSkeletalAnimation && !NPC->bIsNPCAttacking && NPC->GetMesh() && NPC->GetMesh()->GetAnimInstance() && NPC->HitReactAnimSequence)
	{
		NPC->GetMesh()->GetAnimInstance()->PlaySlotAnimationAsDynamicMontage(
			NPC->HitReactAnimSequence,
			FName(TEXT("DefaultSlot")),
			0.04f, 0.08f, 1.0f
		);
	}

	// 仅在外部直接调用 ReceiveDamage（未走 ProcessPrecisionHit）时施加轻微水平后仰，避免双重推力
	if (PoiseDamageOverride < 0.0f && Attacker)
	{
		FVector BlowDir = (NPC->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
		if (!BlowDir.IsNearlyZero())
		{
			NPC->AddActorWorldOffset(BlowDir * 14.f, true);
		}
	}

	// 触发守卫协同警戒警报
	NPC->NotifyNearbyAlliesOfAttack(Attacker);

	if (NPC->SpecialStats && NPC->SpecialStats->IsDead())
	{
		if (Attacker)
		{
			NPC->CombatTarget = Attacker;
		}
		NPC->Die();
		return;
	}

	// 若处于对话中，遭到攻击立刻中断对话
	if (UWorld* World = NPC->GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				if (HUD->CurrentDialogueNPC == NPC)
				{
					HUD->CloseDialogue();
				}
			}
		}
	}

	// 木桩受击傀儡模式：不触发逃跑或主动反击，仅原地吸收伤害与展示受击硬直
	if (NPC->bIsTrainingDummy)
	{
		return;
	}

	// 决断受击反馈：优先由通用 AI 控制器根据阵营与特质决策 (勇敢者迎战 vs 胆怯者逃跑)
	if (ACWAIController* CWAI = NPC->GetCWAIController())
	{
		if (CWAI->ShouldFleeFromThreat(Attacker))
		{
			CWAI->TriggerFlee(Attacker);
		}
		else
		{
			NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Combat_Melee);
			NPC->CombatTarget = Attacker;
			CWAI->TriggerHostileCombat(Attacker);
		}
	}
	else
	{
		// 无 AI 控制器挂载时的裸奔回退
		NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Combat_Melee);
		NPC->CombatTarget = Attacker;
	}

	if (NPC->SpecialStats)
	{
		NPC->SpecialStats->Traits.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Emotion.Rage"), false));
	}

	UE_LOG(LogCW, Warning, TEXT("[NPC Combat] %s 受到受击反馈！目标: %s (剩余 HP: %.1f)"),
		*NPC->NPCID.ToString(), Attacker ? *Attacker->GetName() : TEXT("None"), NPC->SpecialStats ? NPC->SpecialStats->CurrentHealth : 0.f);
}

bool UCWNPCCombatLibrary::TriggerMeleeAttack(ACWNPCCharacter* NPC, AActor* TargetActor)
{
	if (!NPC)
	{
		return false;
	}

	if (NPC->bIsDead || NPC->IsAttacking())
	{
		return false;
	}

	NPC->CombatTarget = TargetActor;

	// 若已装配类魂战斗组件与武器资产，优先使用现代类魂连招系统（与玩家同款）
	if (NPC->CombatComponent && NPC->CombatComponent->GetCurrentWeapon() && NPC->bUseSkeletalAnimation)
	{
		return NPC->CombatComponent->RequestLightAttack();
	}

	NPC->bIsNPCAttacking = true;
	NPC->NPCAttackTimer = 0.0f;
	NPC->bDamageDeliveredThisSwing = false;

	// 骨骼动画模式：播放攻击蒙太奇指定段，并按段长安排伤害判定时刻
	if (NPC->bUseSkeletalAnimation && NPC->AttackMontage && NPC->GetMesh() && NPC->GetMesh()->GetAnimInstance())
	{
		UAnimInstance* AnimInst = NPC->GetMesh()->GetAnimInstance();
		const int32 SectionIndex = NPC->AttackMontage->GetSectionIndex(NPC->AttackSectionName);
		const float SectionLength = (SectionIndex != INDEX_NONE) ? NPC->AttackMontage->GetSectionLength(SectionIndex) : 0.0f;

		NPC->PlayAnimMontage(NPC->AttackMontage, 1.0f, NPC->AttackSectionName);
		AnimInst->Montage_SetNextSection(NPC->AttackSectionName, NAME_None, NPC->AttackMontage);

		NPC->NPCAttackDuration = (SectionLength > 0.05f) ? SectionLength : 0.6f;
		NPC->NPCAttackDamageTime = NPC->NPCAttackDuration * 0.45f;
	}
	else
	{
		NPC->NPCAttackDuration = 0.42f;
		NPC->NPCAttackDamageTime = 0.19f;
	}

	return true;
}

void UCWNPCCombatLibrary::Die(ACWNPCCharacter* NPC)
{
	if (!NPC)
	{
		return;
	}

	NPC->bIsDead = true;
	NPC->bIsCombatActive = false;
	NPC->bIsNPCAttacking = false;
	NPC->NPCAttackTimer = 0.0f;
	NPC->CurrentBehaviorPackage = ECWNPCBehaviorPackage::Dead_Ragdoll;
	NPC->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	// 阵亡时立即清除受击红闪、前摇警示着色、停止攻击蒙太奇并恢复局部时间缩放，防止死后冻结在红闪或继续结算判定
	NPC->DamageFlashTimer = 0.0f;
	NPC->bHasBodyFlashActive = false;
	NPC->SetBodyTelegraphTint(FLinearColor::White, false);
	NPC->RestoreBodyBaseMaterials();
	if (NPC->CombatComponent)
	{
		NPC->CombatComponent->EndPlay(EEndPlayReason::Destroyed);
		NPC->CombatComponent->SetCombatState(ECWCombatActionState::Idle);
	}
	if (USkeletalMeshComponent* SkelMesh = NPC->GetMesh())
	{
		if (UAnimInstance* AnimInst = SkelMesh->GetAnimInstance())
		{
			AnimInst->Montage_Stop(0.08f);
		}
	}

	// 骨骼动画模式：单节点播放非循环阵亡序列（停留于末帧倒地姿，避免蒙太奇播完切回站立待机）；无序列时直接放倒骨骼网格
	if (NPC->bUseSkeletalAnimation)
	{
		if (USkeletalMeshComponent* SkelMesh = NPC->GetMesh())
		{
			if (NPC->DeathAnimSequence)
			{
				SkelMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				SkelMesh->PlayAnimation(NPC->DeathAnimSequence, /*bLooping=*/false);
			}
			else
			{
				SkelMesh->Stop();
				SkelMesh->bPauseAnims = true;
				SkelMesh->SetRelativeLocation(FVector(0.f, 0.f, -88.f));
				SkelMesh->SetRelativeRotation(FRotator(0.f, -90.f, -90.f));
			}
		}
		if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
			MoveComp->DisableMovement();
		}
	}

	// 表现层：倒卧于地并褪色成沉寂灰黑
	if (NPC->AvatarMesh)
	{
		NPC->AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, -75.f));
		NPC->AvatarMesh->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(NPC->AvatarMesh->GetMaterial(0));
		if (DynMat)
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.25f, 0.25f, 0.25f));
		}
	}

	if (NPC->MeleeWeaponMesh)
	{
		NPC->MeleeWeaponMesh->SetRelativeLocation(FVector(25.f, 30.f, -85.f));
		NPC->MeleeWeaponMesh->SetRelativeRotation(FRotator(0.f, 35.f, 90.f));
	}

	// 在单真理源 WorldState 中初始化老滚式尸体掉落容器 (Corpse Container)
	if (NPC->SpecialStats)
	{
		NPC->SpecialStats->CurrentHealth = 0.0f;
		NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
	}

	if (UWorld* World = NPC->GetWorld())
	{
		if (UCWNPCCognitiveComponent* CogComp = NPC->GetCognitiveComponent())
		{
			CogComp->IncrementEpoch(TEXT("NPC Died"));
		}
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation)
			{
				GM->WorldSimulation->SyncEntityHealth(NPC->NPCID, 0.0f);
			}
			if (GM->WorldSimulation)
			{
				FName KillerID = NAME_None;
				if (AActor* KillerActor = NPC->CombatTarget.Get())
				{
					if (const ACWNPCCharacter* KillerNPC = Cast<ACWNPCCharacter>(KillerActor))
					{
						KillerID = KillerNPC->NPCID;
					}
					else if (Cast<ACWCharacter>(KillerActor))
					{
						KillerID = FName(TEXT("Player"));
					}
				}
				GM->WorldSimulation->MarkEntityDead(NPC->NPCID, KillerID);
			}
			if (GM->WorldState && GM->WorldSimulation)
			{
				FName CorpseContainerID = FName(*FString::Printf(TEXT("Corpse_%s"), *NPC->NPCID.ToString()));
				if (!GM->WorldState->HasContainer(CorpseContainerID))
				{
					FName PocketID = NPC->GetPocketContainerID();

					// 若活体随身口袋存在剩余物品，直接无损继承转移至尸体战利品容器中（避免物品凭空克隆）
					if (const FCWItemStackContainer* PocketContainer = GM->WorldState->FindContainer(PocketID))
					{
						const int32 StackCount = PocketContainer->Stacks.Num();
						GM->WorldSimulation->TransferAllContainerItems(PocketID, CorpseContainerID, true);
						UE_LOG(LogCW, Log, TEXT("[NPC Combat] 尸体搜刮容器从随身口袋继承 %d 堆叠战利品"), StackCount);
					}
					else
					{
						TArray<FCWItemStack> FallbackStacks;
						// 保底初始化基础战利品
						// 1. 守卫铁剑
						FCWItemStack SwordStack;
						SwordStack.ItemID = FName(TEXT("Item_IronSword"));
						SwordStack.Count = 1;
						SwordStack.UnitWeight = 4.5f;
						SwordStack.UnitValue = 45;
						SwordStack.bIsStolen = false;
						SwordStack.OriginalOwnerID = NPC->NPCID;
						FallbackStacks.Add(SwordStack);

						// 2. 北门哨卡通行钥匙
						FCWItemStack KeyStack;
						KeyStack.ItemID = FName(TEXT("Item_GateKey"));
						KeyStack.Count = 1;
						KeyStack.UnitWeight = 0.2f;
						KeyStack.UnitValue = 100;
						KeyStack.bIsStolen = false;
						KeyStack.OriginalOwnerID = NPC->NPCID;
						FallbackStacks.Add(KeyStack);

						// 3. 金币
						FCWItemStack GoldStack;
						GoldStack.ItemID = FName(TEXT("Item_GoldCoin"));
						GoldStack.Count = 35;
						GoldStack.UnitWeight = 0.1f;
						GoldStack.UnitValue = 35;
						GoldStack.bIsStolen = false;
						GoldStack.OriginalOwnerID = NPC->NPCID;
						FallbackStacks.Add(GoldStack);

						// 4. 守卫野战干粮
						FCWItemStack RationStack;
						RationStack.ItemID = FName(TEXT("Item_Ration"));
						RationStack.Count = 2;
						RationStack.UnitWeight = 0.8f;
						RationStack.UnitValue = 10;
						RationStack.bIsStolen = false;
						RationStack.OriginalOwnerID = NPC->NPCID;
						FallbackStacks.Add(RationStack);

						GM->WorldSimulation->SetContainerStacks(CorpseContainerID, FallbackStacks);
					}

					UE_LOG(LogCW, Log, TEXT("[NPC Combat] 成功初始化尸体搜刮容器 %s"), *CorpseContainerID.ToString());
				}
			}
		}
	}

	// 物理阵亡事件与先置击杀事实同步至单写者世界事实库
	if (UWorld* World = NPC->GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation)
			{
				UCWPreemptiveFactTracker::CaptureEliminationFact(GM->WorldSimulation, NPC->NPCID, NPC->DisplayName);
			}
		}
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
			{
				if (PlayerChar->SpecialStats)
				{
					PlayerChar->SpecialStats->OnSpecialStatsChanged.Broadcast();
				}
			}
		}
	}

	UE_LOG(LogCW, Warning, TEXT("[NPC Combat] NPC %s 已阵亡！"), *NPC->NPCID.ToString());
}

void UCWNPCCombatLibrary::InitializePocketContainer(ACWNPCCharacter* NPC)
{
	if (!NPC)
	{
		return;
	}

	UWorld* World = NPC->GetWorld();
	if (!World)
	{
		return;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldState || !GM->WorldSimulation)
	{
		return;
	}

	FName PocketID = NPC->GetPocketContainerID();
	if (GM->WorldState->HasContainer(PocketID))
	{
		return; // 已经存在，保留现有进度
	}

	FCWItemStackContainer PocketContainer;
	bool bPopulatedFromRegistry = false;
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(NPC))
	{
		if (const FCWSceneNPCSpec* Spec = Registry->FindNPCSpec(NPC->NPCID))
		{
			for (const FCWSceneItemSpec& Item : Spec->PocketItems)
			{
				FCWItemStack Stack(Item.ItemID, Item.Count, Item.bStolen, NPC->NPCID, Item.UnitWeight, Item.UnitValue);
				Stack.bCanPlant = Item.bCanPlant;
				PocketContainer.Stacks.Add(Stack);
			}
			bPopulatedFromRegistry = PocketContainer.Stacks.Num() > 0;
		}
	}

	if (!bPopulatedFromRegistry)
	{
		// 通用保底口袋（无内容包定义时使用）
		PocketContainer.Stacks.Add(FCWItemStack(FName(TEXT("Item_GoldCoin")), 20, false, NPC->NPCID, 0.05f, 20));
		PocketContainer.Stacks.Add(FCWItemStack(FName(TEXT("Item_Ration")), 1, false, NPC->NPCID, 0.8f, 10));
	}

	GM->WorldSimulation->SetContainerStacks(PocketID, PocketContainer.Stacks);

	// 计算随身口袋道具对 NPC 的负重累积并同步移动约束 (RPG 统一框架)
	if (NPC->SpecialStats)
	{
		NPC->SpecialStats->RecalculateCarryWeight(PocketContainer.Stacks);
		NPC->UpdateMovementConstraints();
	}

	UE_LOG(LogCW, Log, TEXT("[Pickpocket] 成功初始化 %s 的随身口袋容器 %s (包含 %d 堆叠道具, 初始负重: %.2f kg)"),
		*NPC->NPCID.ToString(), *PocketID.ToString(), PocketContainer.Stacks.Num(),
		NPC->SpecialStats ? NPC->SpecialStats->CurrentCarryWeight : 0.0f);
}

void UCWNPCCombatLibrary::Revive(ACWNPCCharacter* NPC)
{
	if (!NPC)
	{
		return;
	}

	NPC->bIsDead = false;
	NPC->bIsCombatActive = false;
	NPC->bIsNPCAttacking = false;
	NPC->NPCAttackTimer = 0.0f;
	NPC->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);

	if (NPC->bUseSkeletalAnimation)
	{
		if (USkeletalMeshComponent* SkelMesh = NPC->GetMesh())
		{
			SkelMesh->bPauseAnims = false;
			SkelMesh->SetRelativeLocation(FVector(0.f, 0.f, -96.f));
			SkelMesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
			SkelMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		}
		if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement())
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
	}

	if (NPC->AvatarMesh)
	{
		NPC->AvatarMesh->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
		NPC->AvatarMesh->SetRelativeRotation(FRotator(0.f, 0.f, 0.f));
		UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(NPC->AvatarMesh->GetMaterial(0));
		if (DynMat)
		{
			DynMat->SetVectorParameterValue(TEXT("Color"), NPC->AvatarBaseColor);
		}
	}

	if (NPC->MeleeWeaponMesh)
	{
		NPC->MeleeWeaponMesh->SetRelativeLocation(FVector(20.f, 25.f, -10.f));
		NPC->MeleeWeaponMesh->SetRelativeRotation(FRotator(35.f, 15.f, -10.f));
	}

	if (NPC->SpecialStats)
	{
		NPC->SpecialStats->CurrentHealth = NPC->SpecialStats->GetMaxHealth();
		NPC->SpecialStats->OnSpecialStatsChanged.Broadcast();
	}

	if (UWorld* World = NPC->GetWorld())
	{
		if (UCWNPCCognitiveComponent* CogComp = NPC->GetCognitiveComponent())
		{
			CogComp->IncrementEpoch(TEXT("NPC Revived"));
		}
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			const float RevivedHP = NPC->SpecialStats ? NPC->SpecialStats->CurrentHealth : 100.0f;
			if (GM->WorldSimulation)
			{
				GM->WorldSimulation->SyncEntityHealth(NPC->NPCID, RevivedHP);
			}
		}
	}

	NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
	UE_LOG(LogCW, Display, TEXT("[NPC] %s 已复活并恢复哨卡站岗状态！"), *NPC->NPCID.ToString());
}

void UCWNPCCombatLibrary::EquipWeapon(ACWNPCCharacter* NPC, UCWWeaponDataAsset* WeaponData)
{
	if (!NPC)
	{
		return;
	}

	if (!WeaponData)
	{
		return;
	}

	if (NPC->CombatComponent)
	{
		NPC->CombatComponent->EquipWeapon(WeaponData);
	}
	else
	{
		NPC->HandleWeaponEquipped(WeaponData);
	}
}

void UCWNPCCombatLibrary::HandleWeaponEquipped(ACWNPCCharacter* NPC, UCWWeaponDataAsset* WeaponData)
{
	if (!NPC)
	{
		return;
	}

	if (!WeaponData) return;

	// 动作系统极简：物理武器网格体全部解耦移除，NPC 保持纯净 Manny 空手人体
	if (NPC->EquippedWeaponMesh)
	{
		NPC->EquippedWeaponMesh->SetStaticMesh(nullptr);
		NPC->EquippedWeaponMesh->SetVisibility(false);
		NPC->EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (NPC->MeleeWeaponMesh)
	{
		NPC->MeleeWeaponMesh->SetVisibility(false);
		NPC->MeleeWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	NPC->UpdateLocomotionAnimInstance();
}

