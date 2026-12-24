// Copyright TheCovertWeb Project. All Rights Reserved.
// Split from CWNPCCharacter.cpp: dialogue camera, behavior packages, gestures & action presentation.

#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Character/CWActionPresentationDataAsset.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Character/CWGestureLibraryDataAsset.h"
#include "Character/CWNPCVisualProfileDataAsset.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Character/CWNPCCombatLibrary.h"
#include "AI/CWTerritoryEscalationComponent.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "Camera/CameraComponent.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "EngineUtils.h"
#include "Character/CWCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dialogue/CWDialogueSession.h"
#include "DrawDebugHelpers.h"
#include "Core/CWLog.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"


void ACWNPCCharacter::SetupDialogueCameraForPlayer(APawn* PlayerPawn)
{
	if (!PlayerPawn)
	{
		return;
	}

	// 立即停止 NPC 位移与寻路，防止对话期间漂移
	if (GetCharacterMovement())
	{
		GetCharacterMovement()->StopMovementImmediately();
	}
	if (AController* C = GetController())
	{
		C->StopMovement();
	}

	const FVector NPCLoc = GetActorLocation();
	const FVector PlayerLoc = PlayerPawn->GetActorLocation();
	FVector ToPlayer = (PlayerLoc - NPCLoc).GetSafeNormal2D();
	if (ToPlayer.IsNearlyZero())
	{
		ToPlayer = GetActorForwardVector().GetSafeNormal2D();
	}

	// NPC 严格转向玩家正面
	FRotator LookRot = ToPlayer.Rotation();
	SetActorRotation(LookRot);

	// 计算玩家朝向向量与玩家右侧向量
	const FVector PlayerForward = -ToPlayer;
	const FVector PlayerRight = FVector::CrossProduct(FVector::UpVector, PlayerForward).GetSafeNormal();

	// 直接瞄准 NPC 实际头部骨骼位置，兼容站立、俯身工作、下蹲等多种动作姿态；
	// 加合理高度区间保护，避免骨骼尚未刷新到最新姿态时镜头掉到腰部以下。
	FVector HeadLoc = NPCLoc + FVector(0.0f, 0.0f, 62.0f);
	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		if (SkelMesh->GetSkeletalMeshAsset())
		{
			FVector RawHead = HeadLoc;
			bool bGotBone = false;
			if (SkelMesh->DoesSocketExist(FName(TEXT("head"))))
			{
				RawHead = SkelMesh->GetSocketLocation(FName(TEXT("head")));
				bGotBone = true;
			}
			else if (SkelMesh->DoesSocketExist(FName(TEXT("neck_01"))))
			{
				RawHead = SkelMesh->GetSocketLocation(FName(TEXT("neck_01"))) + FVector(0.0f, 0.0f, 12.0f);
				bGotBone = true;
			}
			if (bGotBone && RawHead.Z >= NPCLoc.Z + 22.0f && RawHead.Z <= NPCLoc.Z + 90.0f)
			{
				HeadLoc = RawHead;
			}
		}
	}

	// 镜头保持在玩家身前且略高于视线，焦点放在下巴到颈肩处，让头部和肩膀完整落在底部对白栏上方
	const float Dist2D = FVector::Dist2D(NPCLoc, PlayerLoc);
	const float MaxBeforePlayer = FMath::Max(105.0f, Dist2D - 35.0f);
	const float CamDist = FMath::Min(175.0f, (Dist2D > 210.0f) ? 175.0f : MaxBeforePlayer);
	const float SideOffset = (Dist2D < 140.0f) ? 38.0f : 26.0f;
	const FVector FocalPoint = HeadLoc + FVector(0.0f, 0.0f, -8.0f);
	FVector CamWorldLoc = FVector(HeadLoc.X, HeadLoc.Y, HeadLoc.Z + 6.0f) + (ToPlayer * CamDist) + (PlayerRight * SideOffset);

	// 墙体与药架遮挡拉近保护，防止机位贴墙或穿过木架拍到砖面
	if (UWorld* World = GetWorld())
	{
		FHitResult CamHit;
		FCollisionQueryParams TraceParams(TEXT("DialogueCamTrace"), false);
		TraceParams.AddIgnoredActor(this);
		TraceParams.AddIgnoredActor(PlayerPawn);
		if (World->LineTraceSingleByChannel(CamHit, FocalPoint, CamWorldLoc, ECC_Visibility, TraceParams) && CamHit.bBlockingHit)
		{
			const FVector SafeDir = (FocalPoint - CamWorldLoc).GetSafeNormal();
			CamWorldLoc = CamHit.ImpactPoint + SafeDir * 16.0f;
		}
	}

	const FRotator CamWorldRot = (FocalPoint - CamWorldLoc).Rotation();

	if (DialogueCameraComponent)
	{
		DialogueCameraComponent->SetActive(true);
		DialogueCameraComponent->bUsePawnControlRotation = false;
		DialogueCameraComponent->SetUsingAbsoluteLocation(true);
		DialogueCameraComponent->SetUsingAbsoluteRotation(true);
		DialogueCameraComponent->SetWorldLocationAndRotation(CamWorldLoc, CamWorldRot);
		DialogueCameraComponent->FieldOfView = 55.0f;
	}

	if (APlayerController* PC = Cast<APlayerController>(PlayerPawn->GetController()))
	{
		PC->SetControlRotation(CamWorldRot);
	}

	UE_LOG(LogCW, Warning, TEXT("[SetupDialogueCam] NPC=%s CamLoc=%s CamRot=%s Focal=%s"),
		*NPCID.ToString(), *CamWorldLoc.ToString(), *CamWorldRot.ToString(), *FocalPoint.ToString());
}

void ACWNPCCharacter::DispatchBehaviorPackage(ECWNPCBehaviorPackage NewPackage)
{
	CurrentBehaviorPackage = NewPackage;

	switch (NewPackage)
	{
	case ECWNPCBehaviorPackage::Combat_Melee:
	{
		bIsCombatActive = true;
		if (MeleeWeaponMesh)
		{
			// 前举武器进入战备迎击姿态
			MeleeWeaponMesh->SetRelativeRotation(FRotator(75.f, 20.f, 0.f));
			MeleeWeaponMesh->SetRelativeLocation(FVector(30.f, 25.f, 20.f));
		}
		if (AvatarMesh)
		{
			UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0));
			if (DynMat)
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.85f, 0.15f, 0.15f));
			}
		}
		UE_LOG(LogCW, Warning, TEXT("[NPC ActionPackage] %s 进入 Combat_Melee 迎击战斗状态！"), *NPCID.ToString());
		break;
	}
	case ECWNPCBehaviorPackage::Yield_OpenGate:
	{
		bHasYielded = true;
		bIsCombatActive = false;
		if (MeleeWeaponMesh)
		{
			// 放下兵刃垂于身侧
			MeleeWeaponMesh->SetRelativeRotation(FRotator(0.f, 0.f, 0.f));
			MeleeWeaponMesh->SetRelativeLocation(FVector(20.f, 32.f, -10.f));
		}
		if (AvatarMesh)
		{
			UMaterialInstanceDynamic* DynMat = Cast<UMaterialInstanceDynamic>(AvatarMesh->GetMaterial(0));
			if (DynMat)
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.65f, 0.35f));
			}
		}

		// 收起/打开场景阻挡路障（统一经 UCWInteractionFlowDispatcher 停用碰撞）
		if (UWorld* World = GetWorld())
		{
			UCWInteractionFlowDispatcher::RetractSceneBarriers(World);

			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					HUD->ShowNotification(
						UCWContentRegistrySubsystem::ResolveMetadataString(
							this, FName(TEXT("Notify.GateReleased")),
							TEXT("The gate has been opened.")),
						FLinearColor(0.2f, 0.9f, 0.4f));
				}
			}

			// 关卡联动：若一名守卫妥协放行，600 单位内的同盟关卡哨兵一同解除警备（空间网格裁剪）
			if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
			{
				TArray<ACWNPCCharacter*> NearbyNPCs;
				Spatial->QueryNPCsInRadius(GetActorLocation(), 600.0f, NearbyNPCs, true);
				for (ACWNPCCharacter* OtherGuard : NearbyNPCs)
				{
					if (OtherGuard && OtherGuard != this &&
						UCWContentRegistrySubsystem::IsAuthorityNPC(OtherGuard) &&
						OtherGuard->CurrentBehaviorPackage != ECWNPCBehaviorPackage::Yield_OpenGate)
					{
						OtherGuard->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Yield_OpenGate);
					}
				}
			}
		}
		UE_LOG(LogCW, Display, TEXT("[NPC ActionPackage] %s 状态机转换为 Yield_OpenGate！"), *NPCID.ToString());
		break;
	}
	case ECWNPCBehaviorPackage::Sentry_Idle:
	{
		bIsCombatActive = false;
		if (MeleeWeaponMesh)
		{
			// 回到待命状态：放下兵刃垂于身侧
			MeleeWeaponMesh->SetRelativeRotation(FRotator(0.f, 0.f, 0.f));
			MeleeWeaponMesh->SetRelativeLocation(FVector(20.f, 32.f, -10.f));
		}
		break;
	}
	default:
		break;
	}

	// 行为包切换后同步刷新移动速度约束
	UpdateMovementConstraints();
}


ACWAIController* ACWNPCCharacter::GetCWAIController() const
{
	return Cast<ACWAIController>(GetController());
}


void ACWNPCCharacter::UpdateLocomotionAnimInstance()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp)
	{
		return;
	}

	TSubclassOf<UAnimInstance> TargetClass = UnarmedAnimBPClass;
	if (!TargetClass)
	{
		// 动画蓝图类由 CharacterAnimSet 注入；缺失时保持当前蓝图不动（不再硬编码 LoadClass）
		return;
	}

	if (TargetClass && TargetClass != CurrentAppliedAnimBPClass)
	{
		MeshComp->SetAnimInstanceClass(TargetClass);
		CurrentAppliedAnimBPClass = TargetClass;
		UE_LOG(LogCW, Log, TEXT("[NPCCombat] NPC [%s] 移动动画蓝图已切换: %s"),
			*GetName(), *TargetClass->GetName());
	}
}

bool ACWNPCCharacter::PlayGesture(FName GestureName, float PlayRate, bool bUpperBodyOnly)
{
	if (!GetMesh() || !GetMesh()->GetAnimInstance() || bIsDead)
	{
		return false;
	}

	// 手势资产由 L2 数据层提供（DA_GestureLibrary -> DT_Gestures），
	// 覆盖原 14 路 `NameStr.Contains(...)` 硬编码路径；关键词顺序由数据行 Priority 复刻。
	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	const UCWGestureLibraryDataAsset* Library = Settings ? Settings->ResolveGestureLibrary() : nullptr;
	const FString NameStr = GestureName.ToString().ToLower();
	const FCWGestureRow* Row = Library ? Library->FindForLegacyName(NameStr) : nullptr;
	if (!Row)
	{
		static bool bWarnedMissingGestureLibrary = false;
		if (!bWarnedMissingGestureLibrary)
		{
			bWarnedMissingGestureLibrary = true;
			UE_LOG(LogCW, Warning,
				TEXT("[NPC Gesture] 未配置 GestureLibrary（Project Settings -> Game -> TheCovertWeb），手势播放将全部失败。"));
		}
		return false;
	}

	UAnimSequence* AnimSeq = Row->Anim.Get();
	if (!AnimSeq)
	{
		if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this))
		{
			AnimSeq = Streaming->GetOrRequestAsync(Row->Anim, FName(TEXT("NPCGestures")));
		}
	}
	if (!AnimSeq)
	{
		return false;
	}

	const FName TargetSlot = (bUpperBodyOnly && !Row->bFullBodyByDefault)
		? FName(TEXT("UpperBody"))
		: FName(TEXT("DefaultSlot"));
	GetMesh()->GetAnimInstance()->PlaySlotAnimationAsDynamicMontage(
		AnimSeq, TargetSlot, 0.15f, 0.20f, PlayRate);
	UE_LOG(LogCW, Log, TEXT("[NPC Gesture] %s 播放动作 %s (Slot=%s, Rate=%.2f)"),
		*NPCID.ToString(), *AnimSeq->GetName(), *TargetSlot.ToString(), PlayRate);
	return true;
}

bool ACWNPCCharacter::ResolveActionPresentation(FName PresentationTag, FCWActionPresentationRow& OutRow) const
{
	if (PresentationTag.IsNone() || bIsDead)
	{
		return false;
	}

	TArray<FName> TraitsOrArchetypes = RoleTags;
	if (SpecialStats)
	{
		TArray<FGameplayTag> TraitTags;
		SpecialStats->Traits.GetGameplayTagArray(TraitTags);
		for (const FGameplayTag& Tag : TraitTags)
		{
			TraitsOrArchetypes.AddUnique(FName(*Tag.ToString()));
		}
	}

	return UCWActionPresentationDataAsset::ResolvePresentation(PresentationTag, TraitsOrArchetypes, OutRow);
}

bool ACWNPCCharacter::PlayActionPresentation(FName PresentationTag)
{
	return PlayActionPresentationToward(PresentationTag, nullptr);
}

bool ACWNPCCharacter::PlayActionPresentationToward(FName PresentationTag, AActor* FaceTarget)
{
	if (PresentationTag.IsNone() || bIsDead || !GetMesh() || !GetMesh()->GetAnimInstance())
	{
		return false;
	}

	FCWActionPresentationRow Row;
	if (!ResolveActionPresentation(PresentationTag, Row))
	{
		return false;
	}

	if (Row.bFaceTarget && FaceTarget)
	{
		const FVector ToTarget = FaceTarget->GetActorLocation() - GetActorLocation();
		if (!ToTarget.IsNearlyZero())
		{
			FRotator Facing = GetActorRotation();
			Facing.Yaw = ToTarget.Rotation().Yaw;
			Facing.Pitch = 0.0f;
			Facing.Roll = 0.0f;
			SetActorRotation(Facing);
		}
	}

	UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance();
	UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this);
	UAnimMontage* Montage = Row.StagingMontage.Get();
	if (!Montage && Streaming && !Row.StagingMontage.IsNull())
	{
		Montage = Streaming->GetOrRequestAsync(Row.StagingMontage, FName(TEXT("NPCPresentation")));
	}
	if (Montage)
	{
		if (AnimInstance->Montage_Play(Montage, 1.0f) > 0.0f)
		{
			UE_LOG(LogCW, Log, TEXT("[NPC Presentation] %s 播放语义蒙太奇 %s (Tag=%s)"),
				*NPCID.ToString(), *Montage->GetName(), *PresentationTag.ToString());
			return true;
		}
	}

	UAnimSequence* Sequence = Row.FallbackSequence.Get();
	if (!Sequence && Streaming && !Row.FallbackSequence.IsNull())
	{
		Sequence = Streaming->GetOrRequestAsync(Row.FallbackSequence, FName(TEXT("NPCPresentation")));
	}
	if (Sequence)
	{
		const FName TargetSlot = Row.bUseUpperBodySlot ? FName(TEXT("UpperBody")) : FName(TEXT("DefaultSlot"));
		const float SequenceLength = Sequence->GetPlayLength();
		const float PlayRate = SequenceLength > KINDA_SMALL_NUMBER
			? FMath::Clamp(SequenceLength / FMath::Max(0.1f, Row.FallbackDuration), 0.1f, 4.0f)
			: 1.0f;
		if (AnimInstance->PlaySlotAnimationAsDynamicMontage(Sequence, TargetSlot, 0.15f, 0.20f, PlayRate, 1))
		{
			UE_LOG(LogCW, Log, TEXT("[NPC Presentation] %s 播放语义回退序列 %s (Tag=%s, Slot=%s, Rate=%.2f)"),
				*NPCID.ToString(), *Sequence->GetName(), *PresentationTag.ToString(), *TargetSlot.ToString(), PlayRate);
			return true;
		}
	}

	return false;
}

UAnimSequenceBase* ACWNPCCharacter::GetPeacefulIdleAnimation() const
{
	// [P2-5] 站姿选择同样走结构化判定（不再用 NPCID 含 "Guard" 的子串兜底）
	const bool bIsGuard = UCWContentRegistrySubsystem::IsAuthorityNPC(this) ||
		(SpecialStats && SpecialStats->FactionTag.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Faction.Guard"), false)));

	// 阵营为卫兵且处于站岗待命状态时，播放严谨挺拔的哨兵站姿（动作集 PeacefulIdleAnim）
	if (bIsGuard)
	{
		static TWeakObjectPtr<UAnimSequence> CachedGuardIdle;
		if (CachedGuardIdle.IsValid())
		{
			return CachedGuardIdle.Get();
		}
		if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
		{
			if (const UCWCharacterAnimSetDataAsset* AnimSet = Settings->ResolveCharacterAnimSet())
			{
				UAnimSequence* GuardIdle = AnimSet->PeacefulIdleAnim.Get();
				if (!GuardIdle)
				{
					if (UCWAssetStreamingSubsystem* IdleStream = UCWAssetStreamingSubsystem::Get(this))
					{
						GuardIdle = IdleStream->GetOrRequestAsync(AnimSet->PeacefulIdleAnim, FName(TEXT("CoreAnimSet")));
					}
				}
				if (GuardIdle)
				{
					CachedGuardIdle = GuardIdle;
					return GuardIdle;
				}
			}
		}
		return nullptr;
	}

	// 平民、商人、黑市掮客：返回 nullptr，使 DefaultSlot 留空，由 ABP_Unarmed (BS_Idle_Walk_Run) 原生驱动松弛呼吸的 MM_Idle
	return nullptr;
}
