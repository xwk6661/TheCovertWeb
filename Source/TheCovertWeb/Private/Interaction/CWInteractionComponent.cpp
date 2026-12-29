// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Inventory/CWItemActor.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Core/CWHUD.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "CollisionQueryParams.h"

UCWInteractionComponent::UCWInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = 0.066f; // ~15Hz 焦点扫描，避免每帧 3 次复杂射线检测

	TraceDistance = 400.0f;          // 4米射线探测
	MagneticSnapRadius = 50.0f;      // 50厘米软吸附半径
	MagneticSnapMaxAngle = 15.0f;    // 15度视锥夹角
	PlayerContainerID = FName(TEXT("Player_Inventory"));
	GroundContainerID = FName(TEXT("Ground"));

	FocusedItem = nullptr;
	FocusedNPC = nullptr;
}

void UCWInteractionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 每一帧更新准星所聚焦的最佳物理道具或 NPC 目标
	UpdateFocusedTargets();
}

void UCWInteractionComponent::UpdateFocusedTargets()
{
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const ACWCharacter* OwnerChar = Cast<ACWCharacter>(OwnerPawn);
	if (!OwnerPawn || (OwnerChar && OwnerChar->IsDead()))
	{
		FocusedItem = nullptr;
		FocusedNPC = nullptr;
		FocusedInteractable = nullptr;
		return;
	}

	FVector ViewLoc = OwnerPawn->GetActorLocation() + FVector(0.f, 0.f, 60.f);
	FRotator ViewRot = OwnerPawn->GetControlRotation();

	if (APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController()))
	{
		PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	}

	const FVector ViewDir = ViewRot.Vector();
	const FVector PawnLoc = OwnerPawn->GetActorLocation();

	// 分别搜索视线内的最佳道具、最佳 NPC 与场景交互实体
	ACWItemActor* BestItem = FindBestInteractable(ViewLoc, ViewDir, PawnLoc, true);
	ACWNPCCharacter* BestNPC = FindBestNPC(ViewLoc, ViewDir, PawnLoc, true);
	ACWInteractableActor* BestInteractable = FindBestInteractableActor(ViewLoc, ViewDir, PawnLoc, true);

	// 统一仲裁：优先聚焦与玩家距离最近的目标
	float MinDist = MAX_FLT;
	int32 ChosenType = 0; // 1 = Item, 2 = NPC, 3 = Interactable

	if (BestItem)
	{
		const float ItemDist = FVector::Dist(PawnLoc, BestItem->GetActorLocation());
		if (ItemDist < MinDist)
		{
			MinDist = ItemDist;
			ChosenType = 1;
		}
	}
	if (BestNPC)
	{
		const float NPCDist = FVector::Dist(PawnLoc, BestNPC->GetActorLocation());
		if (NPCDist < MinDist)
		{
			MinDist = NPCDist;
			ChosenType = 2;
		}
	}
	if (BestInteractable)
	{
		const float InterDist = FVector::Dist(PawnLoc, BestInteractable->GetActorLocation());
		if (InterDist < MinDist)
		{
			MinDist = InterDist;
			ChosenType = 3;
		}
	}

	FocusedItem = (ChosenType == 1) ? BestItem : nullptr;
	FocusedNPC = (ChosenType == 2) ? BestNPC : nullptr;
	FocusedInteractable = (ChosenType == 3) ? BestInteractable : nullptr;
}

ACWItemActor* UCWInteractionComponent::FindBestInteractable(
	const FVector& ViewLocation,
	const FVector& ViewDirection,
	const FVector& PawnLocation,
	bool bCheckOcclusion)
{
	UWorld* World = GetWorld();
	if (!World && GetOwner()) { World = GetOwner()->GetWorld(); }
	if (!World && GetOuter()) { World = GetOuter()->GetWorld(); }
	if (!World) { return nullptr; }

	const FVector NormDir = ViewDirection.GetSafeNormal();
	const float CamToPawnDist = FVector::Dist(ViewLocation, PawnLocation);
	const float TotalRayLength = CamToPawnDist + TraceDistance;
	const FVector TraceEnd = ViewLocation + (NormDir * TotalRayLength);

	// 1. 视口正中直接射线检测 (Direct Viewport Ray Trace)
	FHitResult DirectHit;
	FCollisionQueryParams DirectParams(SCENE_QUERY_STAT(InteractionDirectTrace), true);
	DirectParams.bTraceComplex = true;
	if (GetOwner())
	{
		DirectParams.AddIgnoredActor(GetOwner());
	}

	bool bHit = World->LineTraceSingleByChannel(
		DirectHit,
		ViewLocation,
		TraceEnd,
		ECC_Visibility,
		DirectParams);

	if (bHit && DirectHit.GetActor())
	{
		if (ACWItemActor* DirectItem = Cast<ACWItemActor>(DirectHit.GetActor()))
		{
			const float DistFromPawn = FVector::Dist(PawnLocation, DirectItem->GetActorLocation());
			if (DistFromPawn <= TraceDistance)
			{
				return DirectItem; // 准星正中直接击中，直接返回
			}
		}
	}

	// 2. 软性磁性吸附锥体判定 (50cm 半径 / 15° 视线锥角)
	ACWItemActor* BestCandidate = nullptr;
	float BestScore = MAX_FLT;
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(MagneticSnapMaxAngle));

	// 走 UCWSpatialRegistrySubsystem::ItemGrid 2D 网格邻域裁剪（彻底消除全图 TActorIterator）
	TArray<ACWItemActor*> NearbyItems;
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		Spatial->QueryItemsInRadius(PawnLocation, TraceDistance, NearbyItems);
	}
	for (ACWItemActor* Candidate : NearbyItems)
	{
		if (!Candidate || Candidate->IsHidden() || Candidate == GetOwner())
		{
			continue;
		}

		const FVector ItemLoc = Candidate->GetActorLocation();
		const float DistFromPawn = FVector::Dist(PawnLocation, ItemLoc);
		if (DistFromPawn > TraceDistance || DistFromPawn <= KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// 视线夹角判定
		const FVector DirFromCamera = (ItemLoc - ViewLocation).GetSafeNormal();
		const float Dot = FVector::DotProduct(NormDir, DirFromCamera);
		if (Dot < CosHalfAngle)
		{
			continue;
		}

		// 射线垂直投影距离判定
		const FVector CrossVec = FVector::CrossProduct(NormDir, ItemLoc - ViewLocation);
		const float PerpendicularDist = CrossVec.Size();
		if (PerpendicularDist > MagneticSnapRadius)
		{
			continue;
		}

		// 3. 静态掩体遮挡检测 (防止隔墙吸附)
		if (bCheckOcclusion)
		{
			FHitResult WallHit;
			FCollisionQueryParams OccParams(SCENE_QUERY_STAT(InteractionOcclusionTrace), true);
			if (GetOwner()) { OccParams.AddIgnoredActor(GetOwner()); }
			OccParams.AddIgnoredActor(Candidate);

			const FVector PawnChestLoc = PawnLocation + FVector(0.f, 0.f, 40.0f);
			bool bOccluded = World->LineTraceSingleByChannel(
				WallHit,
				PawnChestLoc,
				ItemLoc,
				ECC_Visibility,
				OccParams);

			if (bOccluded && WallHit.bBlockingHit && WallHit.GetActor() != Candidate)
			{
				continue; // 被石墙或箱子完全阻挡
			}
		}

		// 计算最佳加权得分 (垂直距离越近越优先)
		float Score = PerpendicularDist + (DistFromPawn * 0.05f);
		if (Score < BestScore)
		{
			BestScore = Score;
			BestCandidate = Candidate;
		}
	}

	return BestCandidate;
}

ACWNPCCharacter* UCWInteractionComponent::FindBestNPC(
	const FVector& ViewLocation,
	const FVector& ViewDirection,
	const FVector& PawnLocation,
	bool bCheckOcclusion)
{
	UWorld* World = GetWorld();
	if (!World && GetOwner()) { World = GetOwner()->GetWorld(); }
	if (!World && GetOuter()) { World = GetOuter()->GetWorld(); }
	if (!World) { return nullptr; }

	const FVector NormDir = ViewDirection.GetSafeNormal();
	const float CamToPawnDist = FVector::Dist(ViewLocation, PawnLocation);
	const float TotalRayLength = CamToPawnDist + TraceDistance;
	const FVector TraceEnd = ViewLocation + (NormDir * TotalRayLength);

	// 1. 正向射线直接击中
	FHitResult DirectHit;
	FCollisionQueryParams DirectParams(SCENE_QUERY_STAT(NPCInteractionDirectTrace), true);
	DirectParams.bTraceComplex = true;
	if (GetOwner())
	{
		DirectParams.AddIgnoredActor(GetOwner());
	}

	bool bHit = World->LineTraceSingleByChannel(
		DirectHit,
		ViewLocation,
		TraceEnd,
		ECC_Visibility,
		DirectParams);

	if (bHit && DirectHit.GetActor())
	{
		if (ACWNPCCharacter* DirectNPC = Cast<ACWNPCCharacter>(DirectHit.GetActor()))
		{
			const float DistFromPawn = FVector::Dist(PawnLocation, DirectNPC->GetActorLocation());
			if (DistFromPawn <= TraceDistance)
			{
				return DirectNPC;
			}
		}
	}

	// 2. 软锥体辅助判定 (角度 20°)
	ACWNPCCharacter* BestNPC = nullptr;
	float BestDist = MAX_FLT;
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(FMath::Max(MagneticSnapMaxAngle, 20.0f)));

	// [P1-4] 玩家输入节流路径：改走空间网格邻域查询（半径 = TraceDistance）
	TArray<ACWNPCCharacter*> NearbyNPCs;
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		Spatial->QueryNPCsInRadius(PawnLocation, TraceDistance, NearbyNPCs, /*bAliveOnly*/ false);
	}

	for (ACWNPCCharacter* Candidate : NearbyNPCs)
	{
		if (!Candidate || Candidate == GetOwner())
		{
			continue;
		}

		const FVector NPCLoc = Candidate->GetActorLocation();
		const float DistFromPawn = FVector::Dist(PawnLocation, NPCLoc);
		if (DistFromPawn > TraceDistance)
		{
			continue;
		}

		const FVector DirFromCamera = (NPCLoc - ViewLocation).GetSafeNormal();
		const float Dot = FVector::DotProduct(NormDir, DirFromCamera);
		if (Dot < CosHalfAngle)
		{
			continue;
		}

		if (DistFromPawn < BestDist)
		{
			BestDist = DistFromPawn;
			BestNPC = Candidate;
		}
	}

	return BestNPC;
}

ACWInteractableActor* UCWInteractionComponent::FindBestInteractableActor(
	const FVector& ViewLocation,
	const FVector& ViewDirection,
	const FVector& PawnLocation,
	bool bCheckOcclusion)
{
	UWorld* World = GetWorld();
	if (!World && GetOwner()) { World = GetOwner()->GetWorld(); }
	if (!World && GetOuter()) { World = GetOuter()->GetWorld(); }
	if (!World) { return nullptr; }

	const FVector NormDir = ViewDirection.GetSafeNormal();
	const float CamToPawnDist = FVector::Dist(ViewLocation, PawnLocation);
	const float TotalRayLength = CamToPawnDist + TraceDistance;
	const FVector TraceEnd = ViewLocation + (NormDir * TotalRayLength);

	// 1. 正向射线直接击中 (Direct Trace)
	FHitResult DirectHit;
	FCollisionQueryParams DirectParams(SCENE_QUERY_STAT(InteractableDirectTrace), true);
	DirectParams.bTraceComplex = true;
	if (GetOwner())
	{
		DirectParams.AddIgnoredActor(GetOwner());
	}

	bool bHit = World->LineTraceSingleByChannel(
		DirectHit,
		ViewLocation,
		TraceEnd,
		ECC_Visibility,
		DirectParams);

	if (bHit && DirectHit.GetActor())
	{
		if (ACWInteractableActor* DirectInteractable = Cast<ACWInteractableActor>(DirectHit.GetActor()))
		{
			const float DistFromPawn = FVector::Dist(PawnLocation, DirectInteractable->GetActorLocation());
			if (DistFromPawn <= TraceDistance)
			{
				return DirectInteractable;
			}
		}
	}

	// 2. 磁性软锥体辅助判定 (角度 25°)
	ACWInteractableActor* BestCandidate = nullptr;
	float BestDist = MAX_FLT;
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(FMath::Max(MagneticSnapMaxAngle, 25.0f)));

	// [P1-4] 玩家输入节流路径：改走空间网格邻域交互物查询（半径 = TraceDistance）
	TArray<ACWInteractableActor*> NearbyProps;
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		Spatial->QueryInteractablesInRadius(PawnLocation, TraceDistance, NearbyProps);
	}

	for (ACWInteractableActor* Candidate : NearbyProps)
	{
		if (!Candidate || Candidate == GetOwner() || !Candidate->bIsActive)
		{
			continue;
		}

		const FVector CandidateLoc = Candidate->GetActorLocation();
		const float DistFromPawn = FVector::Dist(PawnLocation, CandidateLoc);
		if (DistFromPawn > TraceDistance)
		{
			continue;
		}

		const FVector DirFromCamera = (CandidateLoc - ViewLocation).GetSafeNormal();
		const float Dot = FVector::DotProduct(NormDir, DirFromCamera);
		if (Dot < CosHalfAngle)
		{
			continue;
		}

		if (DistFromPawn < BestDist)
		{
			BestDist = DistFromPawn;
			BestCandidate = Candidate;
		}
	}

	return BestCandidate;
}

bool UCWInteractionComponent::TryInteract()
{
	if (const ACWCharacter* OwnerChar = Cast<ACWCharacter>(GetOwner()); OwnerChar && OwnerChar->IsDead())
	{
		return false;
	}
	if (FocusedInteractable)
	{
		return InteractWithInteractable(FocusedInteractable);
	}
	if (FocusedItem)
	{
		return InteractWithItem(FocusedItem);
	}
	if (FocusedNPC)
	{
		return InteractWithNPC(FocusedNPC);
	}
	return false;
}

bool UCWInteractionComponent::InteractWithInteractable(ACWInteractableActor* InteractableActor)
{
	if (!InteractableActor)
	{
		return false;
	}

	ACWCharacter* Interactor = Cast<ACWCharacter>(GetOwner());
	if (!Interactor || Interactor->IsDead())
	{
		return false;
	}

	const float MaxDist = InteractableActor->GetMaxInteractDistanceCm();
	if (FVector::Dist2D(Interactor->GetActorLocation(), InteractableActor->GetActorLocation()) > MaxDist)
	{
		UE_LOG(LogCW, Log, TEXT("[Interaction] 拒绝远距离交互 %s (%.0fcm > %.0fcm)"),
			*InteractableActor->InteractableID.ToString(),
			FVector::Dist2D(Interactor->GetActorLocation(), InteractableActor->GetActorLocation()),
			MaxDist);
		return false;
	}

	return InteractableActor->OnInteract(Interactor);
}

bool UCWInteractionComponent::InteractWithItem(ACWItemActor* ItemActor)
{
	if (!ItemActor)
	{
		return false;
	}
	if (const ACWCharacter* OwnerChar = Cast<ACWCharacter>(GetOwner()); OwnerChar && OwnerChar->IsDead())
	{
		return false;
	}

	UCWWorldSimulation* Sim = ResolveWorldSimulation();
	if (Sim)
	{
		// 严密空间视线目击判定：遍历所有存活 NPC，仅当其实际具有无遮挡视线看到玩家时才判定为目击
		bool bWitness = false;
		if (UWorld* World = GetWorld())
		{
			// [P1-4] 目击判定改走空间网格邻域（视野上限 850cm，取 1200cm 保守包围盒）
			const FVector WitnessOrigin = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
			TArray<ACWNPCCharacter*> NearbyWitnesses;
			if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
			{
				Spatial->QueryNPCsInRadius(WitnessOrigin, 1200.0f, NearbyWitnesses, /*bAliveOnly*/ true);
			}
			for (ACWNPCCharacter* NPC : NearbyWitnesses)
			{
				if (NPC && GetOwner() && NPC->CanSeeActor(GetOwner()))
				{
					bWitness = true;
					break;
				}
			}
		}

		// 经由单写者将物品从地面转移至玩家行囊
		bool bTransferred = Sim->MoveItem(
			GroundContainerID,
			PlayerContainerID,
			ItemActor->ItemUniqueId,
			ItemActor->Count,
			bWitness,
			FName(TEXT("Player")));

		if (!bTransferred)
		{
			UE_LOG(LogCW, Warning, TEXT("[Interaction] 单写者拒绝转移物品: %s"), *ItemActor->ItemUniqueId.ToString());
		}

		// 屏幕 HUD 反馈通知
		if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
		{
			if (APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController()))
			{
				if (ACWHUD* AIHUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					if (ItemActor->bIsStolen || ItemActor->OriginalOwnerID != FName(TEXT("Player")))
					{
						if (bWitness)
						{
							AIHUD->ShowNotification(
								TEXT("【盗窃目击！】守卫发现了你的窃取行径，通缉悬赏 +50！"),
								FLinearColor(1.0f, 0.2f, 0.2f), 3.5f);
						}
						else
						{
							AIHUD->ShowNotification(
								FString::Printf(TEXT("【潜行暗取】你在无人察觉下悄悄顺走了【%s】！"), *ItemActor->DisplayName.ToString()),
								FLinearColor(0.2f, 0.9f, 0.5f), 3.0f);
						}
					}
				}
			}
		}

		// 重新统计玩家行囊负重并更新移动速度/跳跃约束；若拾取他人物品同步记录先置盗窃事实
		if (ACWCharacter* Char = Cast<ACWCharacter>(GetOwner()))
		{
			if (Char->SpecialStats)
			{
				if (bTransferred && (ItemActor->bIsStolen || ItemActor->OriginalOwnerID != FName(TEXT("Player"))))
				{
					UCWPreemptiveFactTracker::CaptureTheftFact(Sim, ItemActor->ItemUniqueId, ItemActor->OriginalOwnerID);
				}
				if (Sim->AuthoritativeState)
				{
					if (const FCWItemStackContainer* Inv = Sim->AuthoritativeState->FindContainer(PlayerContainerID))
					{
						Char->SpecialStats->RecalculateCarryWeight(Inv->Stacks);
					}
				}
				Char->UpdateMovementConstraints();
				Char->SpecialStats->OnSpecialStatsChanged.Broadcast();
			}
		}
	}

	UE_LOG(LogCW, Log, TEXT("[Interaction] 拾取物品: %s (数量: %d, 红标赃物: %d)."),
		*ItemActor->ItemUniqueId.ToString(), ItemActor->Count, ItemActor->bIsStolen ? 1 : 0);

	if (FocusedItem == ItemActor)
	{
		FocusedItem = nullptr;
	}

	// 销毁场景中的物理掉落物 Actor
	ItemActor->SetActorHiddenInGame(true);
	ItemActor->SetActorEnableCollision(false);
	ItemActor->Destroy();

	return true;
}

bool UCWInteractionComponent::IsBehindActor(const AActor* TargetActor) const
{
	if (!TargetActor || !GetOwner())
	{
		return false;
	}

	const FVector TargetForward = TargetActor->GetActorForwardVector().GetSafeNormal2D();
	const FVector ToPlayer = (GetOwner()->GetActorLocation() - TargetActor->GetActorLocation()).GetSafeNormal2D();

	// 点积 < 0.2f 判定玩家处于目标侧面或正后方盲区 (视线夹角 > 78 度)
	const float Dot = FVector::DotProduct(TargetForward, ToPlayer);
	return Dot < 0.2f;
}

bool UCWInteractionComponent::InteractWithNPC(ACWNPCCharacter* NPCActor)
{
	if (!NPCActor)
	{
		return false;
	}

	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const ACWCharacter* OwnerChar = Cast<ACWCharacter>(OwnerPawn);
	if (!OwnerPawn || (OwnerChar && OwnerChar->IsDead()))
	{
		return false;
	}

	if (APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController()))
	{
		if (ACWHUD* AIHUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			// 1. 若 NPC 已阵亡，呼出老滚式遗体搜刮面板
			if (NPCActor->IsDead())
			{
				AIHUD->OpenLooting(NPCActor);
				UE_LOG(LogCW, Log, TEXT("[Interaction] 开启遗体搜刮面板: %s"), *NPCActor->DisplayName.ToString());
				return true;
			}

			// 2. 若玩家处于潜行模式，且处于 NPC 背身盲区或未被直视，呼出顺手牵羊活体扒窃面板
			ACWCharacter* PlayerChar = Cast<ACWCharacter>(OwnerPawn);
			const bool bInStealth = PlayerChar && PlayerChar->IsInStealthMode();
			const bool bIsBehind = IsBehindActor(NPCActor);
			const bool bCanNPCSeePlayer = NPCActor->CanSeeActor(OwnerPawn);

			if (bInStealth && (bIsBehind || !bCanNPCSeePlayer))
			{
				AIHUD->OpenPickpocketing(NPCActor);
				UE_LOG(LogCW, Log, TEXT("[Interaction] 潜行盲区触发顺手牵羊: %s (背身: %d, 可视: %d)"),
					*NPCActor->DisplayName.ToString(), bIsBehind ? 1 : 0, bCanNPCSeePlayer ? 1 : 0);
				return true;
			}

			// 3. 正常正面交互：开启类 SUDS 声明式对白会话
			AIHUD->OpenDialogue(NPCActor);
			UE_LOG(LogCW, Log, TEXT("[Interaction] 开启对白交互会话: %s"), *NPCActor->DisplayName.ToString());
			return true;
		}
	}

	return false;
}

UCWWorldSimulation* UCWInteractionComponent::ResolveWorldSimulation() const
{
	if (UWorld* World = GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			return GM->WorldSimulation;
		}
	}
	return nullptr;
}
