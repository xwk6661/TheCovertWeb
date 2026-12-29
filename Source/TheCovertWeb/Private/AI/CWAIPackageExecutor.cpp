// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWAIPackageExecutor.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCStrategyService.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AI/CWNPCAIDataAsset.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "EngineUtils.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Interaction/CWSmartObjectRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Kismet/GameplayStatics.h"


// NPC 常态行为包执行（巡逻/漫步/哨戒/侦察/逃跑/对话/屈服）与空间感知反馈


void UCWAIPackageExecutor::ExecuteCurrentPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	if (AI->LastPackageExecutedFrame == GFrameCounter)
	{
		return;
	}
	AI->LastPackageExecutedFrame = GFrameCounter;

	using FPackageHandlerFn = void(*)(ACWAIController*, float);
	static const TMap<ECWAIPackageType, FPackageHandlerFn> HandlerRegistry = {
		{ ECWAIPackageType::Patrol,          &UCWAIPackageExecutor::ExecutePatrolPackage },
		{ ECWAIPackageType::Wander,          &UCWAIPackageExecutor::ExecuteWanderPackage },
		{ ECWAIPackageType::Sentry,          &UCWAIPackageExecutor::ExecuteSentryPackage },
		{ ECWAIPackageType::Investigate,     &UCWAIPackageExecutor::ExecuteInvestigatePackage },
		{ ECWAIPackageType::Combat,          [](ACWAIController* C, float Dt) { C->ExecuteCombatPackage(Dt); } },
		{ ECWAIPackageType::Flee,            &UCWAIPackageExecutor::ExecuteFleePackage },
		{ ECWAIPackageType::Dialogue,        &UCWAIPackageExecutor::ExecuteDialoguePackage },
		{ ECWAIPackageType::Yield,           &UCWAIPackageExecutor::ExecuteYieldPackage },
		{ ECWAIPackageType::WorkStation,     &UCWAIPackageExecutor::ExecuteWorkStationPackage },
		{ ECWAIPackageType::ReportEvent,     &UCWAIPackageExecutor::ExecuteReportEventPackage },
		{ ECWAIPackageType::TerritoryEscort, &UCWAIPackageExecutor::ExecuteTerritoryEscortPackage },
		{ ECWAIPackageType::GuardZone,       &UCWAIPackageExecutor::ExecuteGuardZonePackage }
	};

	if (const FPackageHandlerFn* Handler = HandlerRegistry.Find(AI->CurrentPackage.PackageType))
	{
		(*Handler)(AI, DeltaTime);
	}
}

void UCWAIPackageExecutor::ExecutePatrolPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	if (AI->bIsDwelling)
	{
		AI->SetActionState(ECWAIActionState::Dwelling);
		AI->CurrentDwellTimer += DeltaTime;
		if (AI->CurrentDwellTimer >= AI->CurrentDwellDuration)
		{
			AI->bIsDwelling = false;
			AI->CurrentDwellTimer = 0.0f;
			AI->AdvancePatrolWaypoint();
		}
		return;
	}

	const FVector PawnLoc = NPC->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, AI->CurrentDestination);

	if (Dist2D <= AI->CurrentPackage.AcceptanceRadius)
	{
		AI->bIsDwelling = true;
		AI->CurrentDwellTimer = 0.0f;
		AI->CurrentDwellDuration = AI->CurrentPackage.GetRandomDwellTime();

		if (!AI->bIsContemplating && !AI->bTwoBeatActive && AI->AlertLevel == ECWAlertLevel::Normal)
		{
			const FName PatrolGesture = !AI->CurrentPackage.WorkGestureOverride.IsNone()
				? AI->CurrentPackage.WorkGestureOverride
				: FName(FMath::RandBool() ? TEXT("Looking_Around") : TEXT("Thinking"));
			NPC->PlayGesture(PatrolGesture, 0.90f, true);
		}

		if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 60)
		{
			int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
			AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
		}
	}
	else
	{
		AI->SetActionState(ECWAIActionState::Moving);
		FVector MoveDir = (AI->CurrentDestination - PawnLoc).GetSafeNormal2D();
		if (!MoveDir.IsNearlyZero())
		{
			FRotator TargetRot = MoveDir.Rotation();
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 8.0f));
			AI->DriveMovementTowards(AI->CurrentDestination, AI->CurrentPackage.AcceptanceRadius, 1.0f, true);
		}
	}
}

void UCWAIPackageExecutor::ExecuteWanderPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	if (AI->bIsDwelling)
	{
		AI->SetActionState(ECWAIActionState::Dwelling);
		AI->CurrentDwellTimer += DeltaTime;
		if (AI->CurrentDwellTimer >= AI->CurrentDwellDuration)
		{
			AI->bIsDwelling = false;
			AI->CurrentDwellTimer = 0.0f;
			AI->PickNextWanderDestination();
		}
		return;
	}

	const FVector PawnLoc = NPC->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, AI->CurrentDestination);

	if (Dist2D <= AI->CurrentPackage.AcceptanceRadius)
	{
		AI->bIsDwelling = true;
		AI->CurrentDwellTimer = 0.0f;
		AI->CurrentDwellDuration = AI->CurrentPackage.GetRandomDwellTime();

		if (!AI->bIsContemplating && !AI->bTwoBeatActive && AI->AlertLevel == ECWAlertLevel::Normal && FMath::RandRange(0, 100) < 65)
		{
			const FName WanderGesture = !AI->CurrentPackage.WorkGestureOverride.IsNone()
				? AI->CurrentPackage.WorkGestureOverride
				: FName(FMath::RandBool() ? TEXT("Looking_Around") : TEXT("Thinking"));
			NPC->PlayGesture(WanderGesture, 0.88f, true);
		}

		if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 65)
		{
			int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
			AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
		}
	}
	else
	{
		AI->SetActionState(ECWAIActionState::Moving);
		FVector MoveDir = (AI->CurrentDestination - PawnLoc).GetSafeNormal2D();
		if (!MoveDir.IsNearlyZero())
		{
			FRotator TargetRot = MoveDir.Rotation();
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 8.0f));
			AI->DriveMovementTowards(AI->CurrentDestination, AI->CurrentPackage.AcceptanceRadius, 1.0f, true);
		}
	}
}

void UCWAIPackageExecutor::ExecuteSentryPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	AI->SetActionState(ECWAIActionState::Idle);
	const FVector PawnLoc = NPC->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, AI->CurrentDestination);

	if (Dist2D > AI->CurrentPackage.AcceptanceRadius && !AI->CurrentDestination.IsNearlyZero())
	{
		// 偏离岗哨位置时平缓归位
		FVector MoveDir = (AI->CurrentDestination - PawnLoc).GetSafeNormal2D();
		FRotator TargetRot = MoveDir.Rotation();
		NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 6.0f));
		AI->DriveMovementTowards(AI->CurrentDestination, AI->CurrentPackage.AcceptanceRadius, 0.6f, true);
	}
	else
	{
		// 站桩岗哨微调视口，周期性观察四周
		AI->bIsDwelling = true;
		AI->CurrentDwellTimer += DeltaTime;
		if (AI->CurrentDwellTimer >= 5.0f)
		{
			AI->CurrentDwellTimer = 0.0f;
			if (!AI->bIsContemplating && !AI->bTwoBeatActive && AI->AlertLevel == ECWAlertLevel::Normal && FMath::RandRange(0, 100) < 35)
			{
				if (NPC->RoleTags.Contains(FName(TEXT("Role.Clergy"))))
				{
					NPC->PlayGesture(FName(FMath::RandBool() ? TEXT("Bow") : TEXT("Talking")), 0.78f);
				}
				else if (NPC->RoleTags.Contains(FName(TEXT("Role.Merchant"))))
				{
					NPC->PlayGesture(FName(FMath::RandBool() ? TEXT("Head_Nod_Yes") : TEXT("Talking")), 0.85f);
				}
				else if (NPC->RoleTags.Contains(FName(TEXT("Role.Outlaw"))))
				{
					NPC->PlayGesture(FName(FMath::RandBool() ? TEXT("Looking_Around") : TEXT("Dismissing_Gesture")), 0.85f);
				}
				else if (NPC->RoleTags.Contains(FName(TEXT("Role.Authority"))))
				{
					NPC->PlayGesture(FName(FMath::RandBool() ? TEXT("Looking_Around") : TEXT("Pointing_Gesture")), 0.86f);
				}
				else if (NPC->RoleTags.Contains(FName(TEXT("Role.Healer"))))
				{
					NPC->PlayGesture(FName(FMath::RandBool() ? TEXT("Thinking") : TEXT("Tender_Placement")), 0.84f);
				}
				else if (NPC->RoleTags.Contains(FName(TEXT("Role.Official"))))
				{
					NPC->PlayGesture(FName(FMath::RandBool() ? TEXT("Thinking") : TEXT("Head_Nod_Yes")), 0.84f);
				}
				else
				{
					NPC->PlayGesture(FName(TEXT("Looking_Around")), 0.82f);
				}
			}
			if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 40)
			{
				int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
				AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
			}
		}
	}
}

void UCWAIPackageExecutor::ExecuteInvestigatePackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	const FVector PawnLoc = NPC->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, AI->CurrentDestination);

	if (Dist2D > AI->CurrentPackage.AcceptanceRadius)
	{
		// 前往可疑声源
		AI->SetActionState(ECWAIActionState::Moving);
		FVector MoveDir = (AI->CurrentDestination - PawnLoc).GetSafeNormal2D();
		if (!MoveDir.IsNearlyZero())
		{
			FRotator TargetRot = MoveDir.Rotation();
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 8.0f));
			AI->DriveMovementTowards(AI->CurrentDestination, AI->CurrentPackage.AcceptanceRadius, 1.0f, true);
		}
	}
	else
	{
		// 到达声源点：驻留并左右四顾勘验
		AI->SetActionState(ECWAIActionState::Investigating);
		AI->InvestigationTimer -= DeltaTime;
		AI->InvestigationScanTimer += DeltaTime;

		// 平缓扫视
		FRotator YawOffset(0.f, FMath::Sin(AI->InvestigationScanTimer * 2.2f) * 40.0f * DeltaTime * 2.0f, 0.f);
		NPC->AddActorLocalRotation(YawOffset);

		if (AI->InvestigationTimer <= 0.0f)
		{
			// 勘验完毕未发现异常，解除警觉，回归平静常态
			AI->EmitBark(FText::FromString(TEXT("看来是我多心了……什么都没有。")));
			AI->SetAlertLevel(ECWAlertLevel::Normal);
			AI->SuspiciousInvestigationLocation = FVector::ZeroVector;
			AI->EvaluateActivePackage();
		}
	}
}


void UCWAIPackageExecutor::ExecuteFleePackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	AI->SetActionState(ECWAIActionState::Fleeing);
	AI->FleeTimer += DeltaTime;
	AI->FleeRepathCooldown -= DeltaTime;

	const FVector PawnLoc = NPC->GetActorLocation();

	if (AI->ThreatActor.IsValid())
	{
		const float DistToThreat = FVector::Dist2D(PawnLoc, AI->ThreatActor->GetActorLocation());
		const float SafeDist = AI->CurrentPackage.FleeSafeDistance > 0.0f ? AI->CurrentPackage.FleeSafeDistance : 850.0f;

		// 判定脱战成功条件：距离危险源超过安全距离且持续奔逃 4 秒以上
		if (DistToThreat >= SafeDist && AI->FleeTimer >= 4.0f)
		{
			AI->EmitBark(FText::FromString(TEXT("呼……终于甩掉了！吓死我了……")));
			AI->SetAlertLevel(ECWAlertLevel::Normal);
			AI->ThreatActor.Reset();
			NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
			NPC->CombatTarget = nullptr;
			AI->EvaluateActivePackage();
			return;
		}

		// 周期性重新计算背离危险源的逃跑目标 (防频闪抖动)
		if (AI->FleeRepathCooldown <= 0.0f)
		{
			FVector AwayDir = (PawnLoc - AI->ThreatActor->GetActorLocation()).GetSafeNormal2D();
			if (AwayDir.IsNearlyZero())
			{
				AwayDir = -NPC->GetActorForwardVector();
			}
			AI->CurrentDestination = PawnLoc + AwayDir * 900.0f;
			AI->FleeRepathCooldown = 1.2f;
		}
	}

	// 向远离危险方向狂奔
	FVector MoveDir = (AI->CurrentDestination - PawnLoc).GetSafeNormal2D();
	if (!MoveDir.IsNearlyZero())
	{
		// 严密面向行进逃跑方向，绝对不再与玩家朝向对抗
		FRotator TargetRot = MoveDir.Rotation();
		NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 10.0f));
		AI->DriveMovementTowards(AI->CurrentDestination, AI->CurrentPackage.AcceptanceRadius, 1.0f, true);
	}
}

void UCWAIPackageExecutor::ExecuteDialoguePackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	AI->SetActionState(ECWAIActionState::Interacting);
	AI->StopMovement();
	if (NPC->GetCharacterMovement())
	{
		NPC->GetCharacterMovement()->StopMovementImmediately();
	}

	// 原地驻留，视口平滑面向对话交互对象
	if (AI->CurrentDialoguePartner.IsValid())
	{
		FVector ToPlayer = (AI->CurrentDialoguePartner->GetActorLocation() - NPC->GetActorLocation()).GetSafeNormal2D();
		if (!ToPlayer.IsNearlyZero())
		{
			FRotator TargetRot = ToPlayer.Rotation();
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 8.0f));
		}
	}
}

void UCWAIPackageExecutor::ExecuteYieldPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	AI->SetActionState(ECWAIActionState::Yielding);
	// 妥协求饶或侧向退避
	FVector YieldTarget = NPC->InitialSpawnLocation + FVector(0.f, 220.f, 0.f);
	const FVector PawnLoc = NPC->GetActorLocation();

	if (FVector::Dist2D(PawnLoc, YieldTarget) > 20.0f)
	{
		FVector Dir = (YieldTarget - PawnLoc).GetSafeNormal2D();
		FRotator TargetRot = Dir.Rotation();
		NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 8.0f));
		AI->DriveMovementTowards(YieldTarget, 20.0f, 0.5f, true);
	}
}

void UCWAIPackageExecutor::ExecuteWorkStationPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	UWorld* World = AI->GetWorld();
	if (!NPC || NPC->IsDead() || !World)
	{
		return;
	}

	UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>();
	if (!AI->ActiveSmartObjectReservation.IsValid() && Registry)
	{
		const FVector SearchOrigin = AI->CurrentPackage.AnchorLocation.IsNearlyZero()
			? NPC->GetActorLocation()
			: AI->CurrentPackage.AnchorLocation;
		FCWSmartObjectReservation NewRes;
		if (Registry->TryAcquireBestSlot(
			NPC->NPCID,
			SearchOrigin,
			AI->CurrentPackage.SmartObjectSearchRadius,
			AI->CurrentPackage.SmartObjectSlotQuery,
			AI->CurrentPackage.DesiredSlotActionTag,
			NewRes,
			22.0f))
		{
			AI->ActiveSmartObjectReservation = NewRes;
			FVector SlotLoc;
			FRotator SlotRot;
			if (Registry->GetReservationWorldTransform(NewRes, SlotLoc, SlotRot))
			{
				AI->CurrentDestination = SlotLoc;
				AI->DesiredStationRotation = SlotRot;
				AI->bHasDesiredStationRotation = true;
			}
		}
	}

	const FVector PawnLoc = NPC->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, AI->CurrentDestination);
	const float EffectiveAccept = FMath::Max(55.0f, AI->CurrentPackage.AcceptanceRadius);

	if (Dist2D > EffectiveAccept)
	{
		AI->SetActionState(ECWAIActionState::Moving);
		const FVector MoveDir = (AI->CurrentDestination - PawnLoc).GetSafeNormal2D();
		if (!MoveDir.IsNearlyZero())
		{
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), MoveDir.Rotation(), DeltaTime, 7.0f));
			AI->DriveMovementTowards(AI->CurrentDestination, EffectiveAccept, 0.75f, true);
		}
		return;
	}

	// 抵达工位：停止移动并平滑对齐交互面朝向
	AI->StopMovement();
	AI->SetActionState(ECWAIActionState::Dwelling);
	if (AI->bHasDesiredStationRotation)
	{
		NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), AI->DesiredStationRotation, DeltaTime, 6.0f));
	}

	if (Registry && AI->ActiveSmartObjectReservation.IsValid())
	{
		Registry->RenewReservation(AI->ActiveSmartObjectReservation, 22.0f);
	}

	const FName DesiredGesture = !AI->CurrentPackage.WorkGestureOverride.IsNone()
		? AI->CurrentPackage.WorkGestureOverride
		: (AI->ActiveSmartObjectReservation.IsValid() ? AI->ActiveSmartObjectReservation.GestureName : FName(TEXT("Working_On_Device")));
	const bool bUseUpper = AI->ActiveSmartObjectReservation.IsValid() ? AI->ActiveSmartObjectReservation.bUseUpperBodySlot : false;

	if (!AI->bIsDwelling)
	{
		AI->bIsDwelling = true;
		AI->CurrentDwellTimer = 0.0f;
		AI->CurrentDwellDuration = AI->CurrentPackage.GetRandomDwellTime();
		AI->WorkGestureRepeatTimer = 0.0f;
		NPC->PlayGesture(DesiredGesture, 0.95f, bUseUpper);
	}
	else
	{
		AI->CurrentDwellTimer += DeltaTime;
		AI->WorkGestureRepeatTimer += DeltaTime;
		if (AI->CurrentPackage.bLoopWorkGesture && AI->WorkGestureRepeatTimer >= 4.2f)
		{
			AI->WorkGestureRepeatTimer = 0.0f;
			NPC->PlayGesture(DesiredGesture, 0.95f, bUseUpper);
			if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 30)
			{
				const int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
				AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
			}
		}

		if (AI->CurrentDwellTimer >= AI->CurrentDwellDuration)
		{
			AI->CurrentDwellTimer = 0.0f;
			if (AI->CurrentPackage.bAutoCompleteAfterDwell)
			{
				AI->bIsDwelling = false;
				AI->ReleaseActiveSmartObjectSlot();
			}
			else if (Registry && AI->ActiveSmartObjectReservation.IsValid())
			{
				Registry->RenewReservation(AI->ActiveSmartObjectReservation, 22.0f);
			}
		}
	}
}

void UCWAIPackageExecutor::ExecuteReportEventPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	UWorld* World = AI->GetWorld();
	if (!NPC || NPC->IsDead() || !World)
	{
		return;
	}

	ACWNPCCharacter* TargetAuthority = nullptr;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		if (ACWNPCCharacter* Candidate = Spatial->FindNPCByID(AI->CurrentPackage.TargetEntityID, true))
		{
			if (Candidate != NPC)
			{
				TargetAuthority = Candidate;
			}
		}
	}

	const FVector TargetLoc = TargetAuthority ? TargetAuthority->GetActorLocation() : AI->CurrentDestination;
	const FVector PawnLoc = NPC->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, TargetLoc);

	if (!AI->bReportDelivered && Dist2D > 185.0f)
	{
		AI->SetActionState(ECWAIActionState::Moving);
		const FVector MoveDir = (TargetLoc - PawnLoc).GetSafeNormal2D();
		if (!MoveDir.IsNearlyZero())
		{
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), MoveDir.Rotation(), DeltaTime, 9.0f));
			AI->DriveMovementTowards(TargetLoc, 165.0f, 1.0f, true);
		}
		return;
	}

	AI->StopMovement();
	AI->SetActionState(ECWAIActionState::Interacting);

	if (TargetAuthority)
	{
		const FVector FaceDir = (TargetAuthority->GetActorLocation() - PawnLoc).GetSafeNormal2D();
		if (!FaceDir.IsNearlyZero())
		{
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), FaceDir.Rotation(), DeltaTime, 8.0f));
		}
	}

	if (!AI->bReportDelivered)
	{
		AI->bReportDelivered = true;
		AI->CurrentDwellTimer = 0.0f;
		NPC->PlayGesture(FName(TEXT("Talking")), 1.05f, true);
		AI->EmitBark(AI->CurrentPackage.ActivationBark.IsEmpty()
			? FText::FromString(TEXT("出事了！刚有人在附近鬼鬼祟祟行窃闯入，快过去查看！"))
			: AI->CurrentPackage.ActivationBark);

		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation && !AI->CurrentPackage.ReportBeliefKey.IsNone())
			{
				if (TargetAuthority)
				{
					GM->WorldSimulation->SetIsolatedNPCBelief(
						TargetAuthority->NPCID,
						AI->CurrentPackage.ReportBeliefKey,
						AI->CurrentPackage.ReportBeliefValue,
						0.85f,
						ECWBeliefSource::HeardFromNPC,
						NPC->NPCID);
				}
				else
				{
					GM->WorldSimulation->SetIsolatedNPCBelief(
						NPC->NPCID,
						AI->CurrentPackage.ReportBeliefKey,
						AI->CurrentPackage.ReportBeliefValue,
						0.85f,
						ECWBeliefSource::DirectWitness,
						NPC->NPCID);
				}
			}
		}

		if (TargetAuthority)
		{
			if (UCWNPCStrategyService* StrategySvc = World->GetSubsystem<UCWNPCStrategyService>())
			{
				StrategySvc->RequestReplanForNPC(
					TargetAuthority,
					0.85f,
					FString::Printf(TEXT("HeardReportFrom:%s"), *NPC->NPCID.ToString()),
					false);
			}
			if (ACWAIController* AuthAI = TargetAuthority->GetCWAIController())
			{
				const FVector CrimeSpot = AI->CurrentPackage.AnchorLocation.IsNearlyZero()
					? PawnLoc
					: AI->CurrentPackage.AnchorLocation;
				AuthAI->TriggerSuspiciousInvestigation(CrimeSpot, FText::FromString(TEXT("竟有此事？！带我去那片区域看看！")));
			}
		}
		return;
	}

	AI->CurrentDwellTimer += DeltaTime;
	if (AI->CurrentDwellTimer >= 2.2f)
	{
		const FName CompletedName = AI->CurrentPackage.PackageName;
		AI->NotifyPackageFinished(CompletedName, ECWPackageCompletionStatus::Succeeded);
	}
}

void UCWAIPackageExecutor::ExecuteTerritoryEscortPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	UWorld* World = AI->GetWorld();
	if (!NPC || NPC->IsDead() || !World)
	{
		return;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;
	if (!PlayerPawn)
	{
		return;
	}

	const FVector Anchor = AI->CurrentPackage.AnchorLocation.IsNearlyZero()
		? NPC->InitialSpawnLocation
		: AI->CurrentPackage.AnchorLocation;
	const float LeashRadius = AI->CurrentPackage.WanderRadius > 100.0f ? AI->CurrentPackage.WanderRadius : 900.0f;
	const FVector PlayerLoc = PlayerPawn->GetActorLocation();
	const FVector PawnLoc = NPC->GetActorLocation();

	// 沿着从领地核心指向入侵者的方向抵近拦阻，同时严格约束在警戒牵引半径内
	FVector InterceptPoint = PlayerLoc;
	const float AnchorToPlayer = FVector::Dist2D(Anchor, PlayerLoc);
	if (AnchorToPlayer > LeashRadius)
	{
		const FVector ClampedDir = (PlayerLoc - Anchor).GetSafeNormal2D();
		InterceptPoint = Anchor + ClampedDir * LeashRadius;
	}

	const float DistToPlayer = FVector::Dist2D(PawnLoc, PlayerLoc);
	const float DesiredStandOff = FMath::Max(140.0f, AI->CurrentPackage.AcceptanceRadius);

	if (DistToPlayer > DesiredStandOff && FVector::Dist2D(PawnLoc, InterceptPoint) > 90.0f)
	{
		AI->SetActionState(ECWAIActionState::Moving);
		const FVector MoveDir = (InterceptPoint - PawnLoc).GetSafeNormal2D();
		if (!MoveDir.IsNearlyZero())
		{
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), MoveDir.Rotation(), DeltaTime, 8.0f));
			AI->DriveMovementTowards(InterceptPoint, DesiredStandOff, 0.85f, true);
		}
	}
	else
	{
		AI->StopMovement();
		AI->SetActionState(ECWAIActionState::Dwelling);
		const FVector FaceDir = (PlayerLoc - PawnLoc).GetSafeNormal2D();
		if (!FaceDir.IsNearlyZero())
		{
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), FaceDir.Rotation(), DeltaTime, 9.0f));
		}
	}

	AI->EscortGestureCooldownTimer -= DeltaTime;
	if (AI->EscortGestureCooldownTimer <= 0.0f)
	{
		AI->EscortGestureCooldownTimer = 2.6f;
		const FName WarningAnim = !AI->CurrentPackage.WorkGestureOverride.IsNone()
			? AI->CurrentPackage.WorkGestureOverride
			: FName(TEXT("Dismissing_Gesture"));
		NPC->PlayGesture(WarningAnim, 1.05f, true);
	}
}

void UCWAIPackageExecutor::TickPerceptionFeedback(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	if (AI->LastPerceptionTickFrame == GFrameCounter)
	{
		return;
	}
	AI->LastPerceptionTickFrame = GFrameCounter;
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		return;
	}

	UWorld* World = AI->GetWorld();
	if (!World)
	{
		return;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	ACWCharacter* Player = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!Player)
	{
		return;
	}

	const FVector PawnLoc = NPC->GetActorLocation();
	const FVector PlayerLoc = Player->GetActorLocation();
	const float DistToPlayer = FVector::Dist2D(PawnLoc, PlayerLoc);

	if (AI->GreetingCooldownTimer > 0.0f)
	{
		AI->GreetingCooldownTimer -= DeltaTime;
	}

	// ----------------------------------------------------
	// 1. 常态玩家接近注视 (Look-At Tracking) - 玩家阵亡时立刻跳过一切感知反馈
	// ----------------------------------------------------
	if (Player->IsDead())
	{
		return;
	}
	const float LookAtRadius = AI->AIDataAsset ? AI->AIDataAsset->PlayerLookAtRadius : 450.0f;
	if (AI->AlertLevel == ECWAlertLevel::Normal && AI->CurrentActionState != ECWAIActionState::Attacking &&
		AI->CurrentActionState != ECWAIActionState::Fleeing && DistToPlayer <= LookAtRadius)
	{
		FVector Forward = NPC->GetActorForwardVector();
		FVector ToPlayer = (PlayerLoc - PawnLoc).GetSafeNormal2D();
		float Dot = FVector::DotProduct(Forward, ToPlayer);

		if (Dot > 0.45f)
		{
			FRotator DesiredRot = ToPlayer.Rotation();
			NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), DesiredRot, DeltaTime, 3.5f));
		}
	}

	// ----------------------------------------------------
	// 2. 主动寒暄问候 (Greeting)
	// ----------------------------------------------------
	const float GreetingRadius = AI->AIDataAsset ? AI->AIDataAsset->GreetingRadius : 250.0f;
	if (AI->AlertLevel == ECWAlertLevel::Normal && DistToPlayer <= GreetingRadius && AI->GreetingCooldownTimer <= 0.0f)
	{
		FVector Forward = NPC->GetActorForwardVector();
		FVector ToPlayer = (PlayerLoc - PawnLoc).GetSafeNormal2D();
		if (FVector::DotProduct(Forward, ToPlayer) > 0.4f)
		{
			AI->GreetingCooldownTimer = AI->AIDataAsset ? AI->AIDataAsset->GreetingCooldown : 15.0f;
			FText GreetBark = AI->AIDataAsset ? AI->AIDataAsset->GetRandomGreetingBark() : FText::FromString(TEXT("你好，旅人。"));
			AI->EmitBark(GreetBark);
		}
	}

	// ----------------------------------------------------
	// 3. 听觉潜行与声响起疑感知 (Hearing & Suspicious Sound)
	//    仅权威守卫/巡兵在玩家冲刺或极近潜行贴身时起疑；模态交互中与普通步行/商贩不误触发
	// ----------------------------------------------------
	if (AI->AlertLevel == ECWAlertLevel::Normal && UCWContentRegistrySubsystem::IsAuthorityNPC(NPC))
	{
		bool bModalOpen = false;
		if (PC)
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				bModalOpen = HUD->IsAnyModalOpen();
			}
		}
		if (!bModalOpen && !NPC->RoleTags.Contains(FName(TEXT("Role.Official"))))
		{
			const float NormalHearingRadius = AI->AIDataAsset ? AI->AIDataAsset->HearingRadius : 350.0f;
			const float StealthHearingRadius = AI->AIDataAsset ? AI->AIDataAsset->StealthHearingRadius : 75.0f;

			bool bSoundHeard = false;
			if (Player->IsInStealthMode())
			{
				if (DistToPlayer <= StealthHearingRadius && Player->GetVelocity().SizeSquared2D() > FMath::Square(35.0f))
				{
					bSoundHeard = true;
				}
			}
			else if (DistToPlayer <= NormalHearingRadius && Player->GetVelocity().SizeSquared2D() > FMath::Square(520.0f))
			{
				bSoundHeard = true;
			}

			if (bSoundHeard)
			{
				AI->TriggerSuspiciousInvestigation(PlayerLoc);
			}
		}
	}
}

void UCWAIPackageExecutor::AdvancePatrolWaypoint(ACWAIController* AI)
{
	if (!AI) { return; }
	if (AI->CurrentPackage.PatrolWaypoints.Num() <= 1)
	{
		return;
	}

	switch (AI->CurrentPackage.PatrolMode)
	{
	case ECWPatrolMode::Loop:
	{
		AI->CurrentWaypointIndex = (AI->CurrentWaypointIndex + 1) % AI->CurrentPackage.PatrolWaypoints.Num();
		break;
	}
	case ECWPatrolMode::PingPong:
	{
		AI->CurrentWaypointIndex += AI->PatrolDirection;
		if (AI->CurrentWaypointIndex >= AI->CurrentPackage.PatrolWaypoints.Num() - 1)
		{
			AI->CurrentWaypointIndex = AI->CurrentPackage.PatrolWaypoints.Num() - 1;
			AI->PatrolDirection = -1;
		}
		else if (AI->CurrentWaypointIndex <= 0)
		{
			AI->CurrentWaypointIndex = 0;
			AI->PatrolDirection = 1;
		}
		break;
	}
	case ECWPatrolMode::Random:
	{
		int32 NextIdx = FMath::RandRange(0, AI->CurrentPackage.PatrolWaypoints.Num() - 1);
		if (NextIdx == AI->CurrentWaypointIndex && AI->CurrentPackage.PatrolWaypoints.Num() > 1)
		{
			NextIdx = (NextIdx + 1) % AI->CurrentPackage.PatrolWaypoints.Num();
		}
		AI->CurrentWaypointIndex = NextIdx;
		break;
	}
	default:
		break;
	}

	AI->CurrentDestination = AI->CurrentPackage.PatrolWaypoints[AI->CurrentWaypointIndex];
	UE_LOG(LogCW, Log, TEXT("[AIPatrol] 巡逻进阶至路点 [%d]: %s"), AI->CurrentWaypointIndex, *AI->CurrentDestination.ToString());
}

void UCWAIPackageExecutor::ExecuteGuardZonePackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	UWorld* World = AI->GetWorld();
	if (!NPC || NPC->IsDead() || !World) { return; }

	const FVector GuardSpot = AI->CurrentPackage.AnchorLocation.IsNearlyZero()
		? NPC->InitialSpawnLocation
		: AI->CurrentPackage.AnchorLocation;
	const FVector PawnLoc = NPC->GetActorLocation();
	const float AcceptRadius = FMath::Max(85.0f, AI->CurrentPackage.AcceptanceRadius);

	if (FVector::Dist2D(PawnLoc, GuardSpot) > AcceptRadius)
	{
		AI->SetActionState(ECWAIActionState::Moving);
		AI->DriveMovementTowards(GuardSpot, AcceptRadius, 1.0f, true);
		return;
	}

	AI->StopMovement();
	AI->SetActionState(ECWAIActionState::Dwelling);
	if (!AI->bReportDelivered)
	{
		AI->bReportDelivered = true;
		if (AI->CurrentPackage.bEscalateZoneAlert)
		{
			if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
			{
				if (GM->WorldSimulation && !AI->CurrentPackage.TargetZoneID.IsNone())
				{
					GM->WorldSimulation->SetZoneFlag(AI->CurrentPackage.TargetZoneID, FName(TEXT("GateAccess")), TEXT("Locked"));
					GM->WorldSimulation->SetZoneAlertState(AI->CurrentPackage.TargetZoneID, FName(TEXT("Zone.Guarded")));
				}
			}
			if (AI->AlertLevel == ECWAlertLevel::Normal)
			{
				AI->SetAlertLevel(ECWAlertLevel::Suspicious);
			}
		}
		const FName GuardGesture = !AI->CurrentPackage.WorkGestureOverride.IsNone()
			? AI->CurrentPackage.WorkGestureOverride
			: FName(TEXT("Looking_Around"));
		NPC->PlayGesture(GuardGesture, 0.95f, true);
	}

	if (AI->CurrentPackage.bAutoCompleteAfterDwell)
	{
		AI->CurrentDwellTimer += DeltaTime;
		if (AI->CurrentDwellTimer >= FMath::Max(0.5f, AI->CurrentPackage.DwellTimeMin))
		{
			const FName DoneName = AI->CurrentPackage.PackageName;
			AI->NotifyPackageFinished(DoneName, ECWPackageCompletionStatus::Succeeded);
		}
	}
	else
	{
		AI->CurrentDwellTimer += DeltaTime;
		if (AI->CurrentDwellTimer >= 6.0f)
		{
			AI->CurrentDwellTimer = 0.0f;
			if (!AI->bIsContemplating && !AI->bTwoBeatActive && FMath::RandRange(0, 100) < 45)
			{
				const FName GuardGesture = !AI->CurrentPackage.WorkGestureOverride.IsNone()
					? AI->CurrentPackage.WorkGestureOverride
					: FName(TEXT("Looking_Around"));
				NPC->PlayGesture(GuardGesture, 0.90f, true);
			}
			if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 45)
			{
				const int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
				AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
			}
		}
	}
}

void UCWAIPackageExecutor::PickNextWanderDestination(ACWAIController* AI)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC)
	{
		return;
	}

	FVector Center = AI->CurrentPackage.AnchorLocation.IsNearlyZero() ? NPC->InitialSpawnLocation : AI->CurrentPackage.AnchorLocation;
	if (Center.IsNearlyZero())
	{
		Center = NPC->GetActorLocation();
	}

	float RandomAngle = FMath::FRandRange(0.0f, 2.0f * PI);
	float RandomRadius = FMath::FRandRange(60.0f, FMath::Max(70.0f, AI->CurrentPackage.WanderRadius));

	FVector Offset(FMath::Cos(RandomAngle) * RandomRadius, FMath::Sin(RandomAngle) * RandomRadius, 0.0f);
	AI->CurrentDestination = Center + Offset;

	UE_LOG(LogCW, Log, TEXT("[AIWander] %s 漫步新锚点目标: %s (距中心: %.1fcm)"),
		*NPC->NPCID.ToString(), *AI->CurrentDestination.ToString(), RandomRadius);
}

void UCWAIPackageExecutor::EmitBark(ACWAIController* AI, const FText& BarkText)
{
	if (!AI) { return; }
	if (BarkText.IsEmpty())
	{
		return;
	}

	AI->LastEmittedBark = BarkText;
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	const FString NPCName = NPC ? NPC->DisplayName.ToString() : TEXT("NPC");

	if (UWorld* World = AI->GetWorld())
	{
		const float WorldTime = World->GetTimeSeconds();
		APlayerController* PC = World->GetFirstPlayerController();
		APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;
		const float DistToPlayer = (PlayerPawn && NPC) ? FVector::Dist(PlayerPawn->GetActorLocation(), NPC->GetActorLocation()) : 99999.0f;
		if (WorldTime > 1.5f && DistToPlayer <= 1400.0f)
		{
			UE_LOG(LogCW, Display, TEXT("[NPC 对白台词] 【%s】: \"%s\""), *NPCName, *BarkText.ToString());
		}
		else
		{
			UE_LOG(LogCW, Log, TEXT("[NPC 对白台词] 【%s】: \"%s\""), *NPCName, *BarkText.ToString());
		}

		if (PC)
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				// 在玩家可听可视范围内 (1400cm) 且非开局首帧瞬间 (t > 1.5s)，直接投射至 NPC 头顶气泡（不占用屏幕顶部通知栏）
				if (NPC && DistToPlayer <= 1400.0f && WorldTime > 1.5f)
				{
					FLinearColor BarkColor = FLinearColor(0.95f, 0.88f, 0.65f, 1.0f);
					if (AI->AlertLevel == ECWAlertLevel::Hostile)
					{
						BarkColor = FLinearColor(1.0f, 0.32f, 0.24f, 1.0f);
					}
					else if (AI->AlertLevel == ECWAlertLevel::Suspicious)
					{
						BarkColor = FLinearColor(1.0f, 0.82f, 0.22f, 1.0f);
					}

					HUD->ShowOverheadBark(
						NPC,
						NPCName,
						BarkText.ToString(),
						BarkColor,
						3.4f
					);
				}
			}
		}
	}
}

