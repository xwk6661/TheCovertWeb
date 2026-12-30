// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWAICombatTactics.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AI/CWNPCAIDataAsset.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "EngineUtils.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Kismet/GameplayStatics.h"


// NPC 类魂战术战斗驱动、状态触发器、Beat 0 沉思遮掩与 Two-Beat 抵达结算

#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"

void UCWAICombatTactics::ExecuteCombatPackage(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead()) return;

	// 1. 目标有效性核验（不强行将已失效的 NPC-vs-NPC 战斗切回攻击玩家）
	if (!AI->ThreatActor.IsValid() && NPC->CombatTarget.IsValid())
	{
		AI->ThreatActor = NPC->CombatTarget;
	}

	if (!AI->ThreatActor.IsValid())
	{
		// 目标已失效或阵亡，清除前摇提示并退出战斗恢复常态
		NPC->SetBodyTelegraphTint(FLinearColor::White, false);
		AI->SetAlertLevel(ECWAlertLevel::Normal);
		NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
		NPC->CombatTarget = nullptr;
		AI->EvaluateActivePackage();
		return;
	}

	// 检查目标生命状态（若为已阵亡玩家或NPC，停手脱战）
	if (ACWCharacter* TargetChar = Cast<ACWCharacter>(AI->ThreatActor.Get()))
	{
		if (TargetChar->IsDead())
		{
			NPC->SetBodyTelegraphTint(FLinearColor::White, false);
			AI->AttackWindupTimer = 0.0f;
			AI->PlannedAttackType = ECWAttackType::None;
			AI->ThreatActor = nullptr;
			AI->SetAlertLevel(ECWAlertLevel::Normal);
			NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
			NPC->CombatTarget = nullptr;
			AI->EvaluateActivePackage();
			return;
		}
	}
	else if (ACWNPCCharacter* TargetNPC = Cast<ACWNPCCharacter>(AI->ThreatActor.Get()))
	{
		if (TargetNPC->IsDead())
		{
			AI->ThreatActor = nullptr;
			AI->SetAlertLevel(ECWAlertLevel::Normal);
			NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
			NPC->CombatTarget = nullptr;
			AI->EvaluateActivePackage();
			return;
		}
	}

	// 濒死/胆怯判定：生命值低于临界阈值触发求饶投降 (Yield)
	if (AI->ShouldYieldFromThreat(AI->ThreatActor.Get()))
	{
		NPC->SetBodyTelegraphTint(FLinearColor::White, false);
		AI->TriggerYield(AI->ThreatActor.Get());
		return;
	}

	const FVector PawnLoc = NPC->GetActorLocation();
	const FVector TargetLoc = AI->ThreatActor->GetActorLocation();
	const float Dist2D = FVector::Dist2D(PawnLoc, TargetLoc);
	const FVector ToTarget = (TargetLoc - PawnLoc).GetSafeNormal2D();

	// 脱战牵引半径（Leash）：防止 NPC 跨全图无限追杀引发异派系误杀与任务链破坏
	const float AnchorDist2D = NPC->InitialSpawnLocation.IsNearlyZero() ? 0.0f : FVector::Dist2D(PawnLoc, NPC->InitialSpawnLocation);
	if (Cast<ACWCharacter>(AI->ThreatActor.Get()) && AnchorDist2D > 1600.0f && Dist2D > 900.0f)
	{
		NPC->SetBodyTelegraphTint(FLinearColor::White, false);
		AI->AttackWindupTimer = 0.0f;
		AI->PlannedAttackType = ECWAttackType::None;
		AI->ThreatActor = nullptr;
		AI->SetAlertLevel(ECWAlertLevel::Normal);
		NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
		NPC->CombatTarget = nullptr;
		AI->EvaluateActivePackage();
		return;
	}

	// 始终平滑面向攻击目标 (保证视角绝对不偏转锁死)
	if (!ToTarget.IsNearlyZero())
	{
		FRotator TargetRot = ToTarget.Rotation();
		NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), TargetRot, DeltaTime, 12.0f));
	}

	// 推进类魂战术通用冷却与计时器
	AI->CombatActionCooldown = FMath::Max(0.0f, AI->CombatActionCooldown - DeltaTime);
	AI->DefenseReactionCooldown = FMath::Max(0.0f, AI->DefenseReactionCooldown - DeltaTime);

	// 动态切换环绕方向（每隔 2.0~4.0 秒动态变向）
	AI->StrafeDirectionTimer -= DeltaTime;
	if (AI->StrafeDirectionTimer <= 0.0f)
	{
		AI->StrafeDirection = (FMath::RandRange(0, 1) == 0) ? -1 : 1;
		AI->StrafeDirectionTimer = FMath::RandRange(2.0f, 4.0f);
	}

	// 举盾维持时长递减
	if (AI->BlockHoldTimer > 0.0f)
	{
		AI->BlockHoldTimer -= DeltaTime;
		if (AI->BlockHoldTimer <= 0.0f)
		{
			NPC->RequestCombatBlock(false);
		}
	}

	UCWCombatComponent* NPCCombat = NPC->GetCombatComponent();
	const bool bHasSoulsCombat = (NPCCombat && NPCCombat->GetCurrentWeapon() && (NPC->bUseSkeletalAnimation || (NPC->GetMesh() && NPC->GetMesh()->GetSkeletalMeshAsset())));

	// =========================================================================
	// 分支 A: 具有骨骼动画与武器资产的类魂高阶战斗 AI (Soulslike Tactical AI)
	// =========================================================================
	if (bHasSoulsCombat)
	{
		const ECWCombatActionState CombatState = NPCCombat->CurrentCombatState;

		// 1. 受创硬直 / 架势崩溃 / 弹刀后仰：完全丧失行动能力，立即打断并清空前摇蓄势
		if (CombatState == ECWCombatActionState::Staggered ||
			CombatState == ECWCombatActionState::PoiseBroken ||
			CombatState == ECWCombatActionState::Deflected)
		{
			AI->AttackWindupTimer = 0.0f;
			AI->PlannedAttackType = ECWAttackType::None;
			NPC->SetBodyTelegraphTint(FLinearColor::White, false);
			if (AI->BlockHoldTimer > 0.0f)
			{
				AI->BlockHoldTimer = 0.0f;
				NPC->RequestCombatBlock(false);
			}
			AI->SetActionState(ECWAIActionState::Idle);
			return;
		}

		// 2. 出招蓄势起手阶段 (Telegraphed Windup / Attack Tell)
		// 怪物出招前停步蓄势 0.38~0.60s，并同步驱动全身警示闪光，给予玩家直观的视觉预判窗口
		if (AI->AttackWindupTimer > 0.0f)
		{
			AI->AttackWindupTimer -= DeltaTime;
			AI->SetActionState(ECWAIActionState::Attacking);

			// 若蓄势期间被打断或死亡，则直接终止
			if (CombatState != ECWCombatActionState::Idle && CombatState != ECWCombatActionState::Recovery)
			{
				AI->AttackWindupTimer = 0.0f;
				AI->PlannedAttackType = ECWAttackType::None;
				NPC->SetBodyTelegraphTint(FLinearColor::White, false);
				return;
			}

			// 警示高亮：重击/战技为琥珀炽金脉冲，轻击为锐利橙红脉冲（越临近挥出越饱和）
			const bool bHeavyTell = (AI->PlannedAttackType == ECWAttackType::Heavy1 || AI->PlannedAttackType == ECWAttackType::WeaponArt);
			const float MaxTell = bHeavyTell ? 0.55f : 0.42f;
			const float Ramp = 1.0f - FMath::Clamp(AI->AttackWindupTimer / MaxTell, 0.0f, 1.0f);
			const float Pulse = 0.78f + 0.22f * FMath::Sin(Ramp * PI * 4.0f);
			const FLinearColor TellColor = bHeavyTell
				? FLinearColor(1.0f, 0.56f * Pulse, 0.05f)
				: FLinearColor(1.0f, 0.18f * Pulse, 0.06f);
			NPC->SetBodyTelegraphTint(TellColor, true);

			// 倒计时结束，清除前摇光晕并正手释放攻击！
			if (AI->AttackWindupTimer <= 0.0f)
			{
				NPC->SetBodyTelegraphTint(FLinearColor::White, false);
				if (AI->PlannedAttackType == ECWAttackType::Heavy1)
				{
					NPC->RequestCombatHeavyAttack();
				}
				else if (AI->PlannedAttackType == ECWAttackType::WeaponArt)
				{
					NPC->RequestCombatWeaponArt();
				}
				else
				{
					NPC->RequestCombatLightAttack();
				}
				AI->PlannedAttackType = ECWAttackType::None;
			}
			return;
		}
		else
		{
			NPC->SetBodyTelegraphTint(FLinearColor::White, false);
		}

		// 3. 战术翻滚无敌帧中：保持翻滚动作推进
		if (CombatState == ECWCombatActionState::Dodge)
		{
			AI->SetActionState(ECWAIActionState::Moving);
			return;
		}

		// 4. 挥砍动作进行中 (Windup / ActiveDamage)：保持瞄准并检测连招步进
		if (CombatState == ECWCombatActionState::Windup || CombatState == ECWCombatActionState::ActiveDamage)
		{
			AI->SetActionState(ECWAIActionState::Attacking);

			// 连招平滑步进：必须在招式后半段（Progress >= ComboCancelRatio 0.70f）后才允许衔接下一击
			const float Progress = NPCCombat->GetActiveAttackProgress();
			if (Progress >= NPCCombat->ComboCancelRatio && AI->CurrentComboStep < AI->PlannedComboHits && Dist2D <= 260.0f)
			{
				if (Progress < 0.95f)
				{
					NPC->RequestCombatLightAttack();
					AI->CurrentComboStep++;
				}
			}
			return;
		}

		// 5. 招式收尾阶段 (Recovery)：触发战术拉扯调息，向玩家暴露 1.2~1.8s 的后摇大破绽！
		if (CombatState == ECWCombatActionState::Recovery)
		{
			if (!AI->bIsCombatRetreating && AI->CombatRetreatTimer <= 0.0f)
			{
				AI->bIsCombatRetreating = true;
				AI->CombatRetreatTimer = FMath::RandRange(1.2f, 1.8f);
				AI->CurrentComboStep = 0;
				// 调息时放下盾牌，身位大开
				if (AI->BlockHoldTimer > 0.0f)
				{
					AI->BlockHoldTimer = 0.0f;
					NPC->RequestCombatBlock(false);
				}
			}
		}

		// 6. 招式收尾后的战术调息 (Combat Recovery Whiff Punish Window)
		// 黑魂经典核心机制：敌人出招后摇露大破绽，在原地喘息（极慢微调 30cm/s），绝不疾退逃跑！
		// 确保玩家能够轻松突进并惩罚后摇（Whiff Punish）。
		if (AI->bIsCombatRetreating)
		{
			AI->CombatRetreatTimer -= DeltaTime;
			AI->SetActionState(ECWAIActionState::Moving);

			FVector TangentDir = FVector::CrossProduct(ToTarget, FVector::UpVector) * (float)AI->StrafeDirection;
			FVector RecoveryDriftDir = (-ToTarget * 0.3f + TangentDir * 0.7f).GetSafeNormal2D();
			AI->DriveMovementAlongDirection(RecoveryDriftDir, 0.2f);

			if (AI->CombatRetreatTimer <= 0.0f || Dist2D >= 300.0f)
			{
				AI->bIsCombatRetreating = false;
				AI->CombatRetreatTimer = 0.0f;
			}
			return;
		}

		const UCWContentRegistrySubsystem* CombatReg = UCWContentRegistrySubsystem::Get(NPC->GetWorld());
		const FCWSceneNPCSpec* SelfSpec = CombatReg ? CombatReg->FindNPCSpec(NPC->NPCID) : nullptr;
		const bool bIsTrainedCombatant =
			(SelfSpec && SelfSpec->AllowedVerbs.Contains(FName(TEXT("EngageHostile")))) ||
			NPC->RoleTags.Contains(FName(TEXT("Role.Authority"))) ||
			NPC->RoleTags.Contains(FName(TEXT("Role.Guard")));

		// 7. 即时防御反制机制 (仅限受训战斗/守卫/帮派头目，文职平民不再施展类魂举盾与弹刀反杀)
		ACWCharacter* PlayerChar = Cast<ACWCharacter>(AI->ThreatActor.Get());
		UCWCombatComponent* PlayerCombat = PlayerChar ? PlayerChar->GetCombatComponent() : nullptr;
		if (bIsTrainedCombatant && PlayerCombat && Dist2D <= 280.0f && AI->DefenseReactionCooldown <= 0.0f && !AI->bIsCombatRetreating)
		{
			const bool bPlayerAttacking = (PlayerCombat->CurrentCombatState == ECWCombatActionState::Windup ||
										   PlayerCombat->CurrentCombatState == ECWCombatActionState::ActiveDamage);
			if (bPlayerAttacking && CombatState == ECWCombatActionState::Idle && AI->AttackWindupTimer <= 0.0f)
			{
				const int32 DefenseRoll = FMath::RandRange(0, 100);
				FVector TangentDir = FVector::CrossProduct(ToTarget, FVector::UpVector) * (float)AI->StrafeDirection;

				if (DefenseRoll < 60)
				{
					// 60% 举盾防御 (Block)：硬派类魂沉稳站桩架盾，承受玩家劈砍打铁，让玩家通过削韧破防
					NPC->RequestCombatBlock(true);
					AI->BlockHoldTimer = FMath::RandRange(1.0f, 1.5f);
					AI->DefenseReactionCooldown = FMath::RandRange(2.0f, 3.2f);
				}
				else if (DefenseRoll < 90)
				{
					// 30% 反应迟缓/硬抗 (Hesitate/Take Hit)：直接承受伤害与受创硬直，让玩家的攻击能够实打实命中！
					AI->DefenseReactionCooldown = FMath::RandRange(1.8f, 2.6f);
				}
				else if (DefenseRoll < 95)
				{
					// 5% 罕见招架弹反 (Parry)
					NPC->RequestCombatParry();
					AI->DefenseReactionCooldown = FMath::RandRange(4.0f, 6.0f);
					return;
				}
				else
				{
					// 5% 罕见战术翻滚 (Dodge Roll with I-Frames)
					FVector DodgeDir = (-ToTarget * 0.5f + TangentDir * 0.85f).GetSafeNormal2D();
					NPC->RequestCombatDodge(DodgeDir);
					AI->DefenseReactionCooldown = FMath::RandRange(4.0f, 6.0f);
					return;
				}
			}
		}

		// 8. 空间与距离管理：对峙戒备步态 (Tactical Standoff & Circling) + 多敌错峰与分散站位
		int32 ActiveCoAttackers = 0;
		FVector AllySeparation = FVector::ZeroVector;
		if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(NPC->GetWorld()))
		{
			TArray<ACWNPCCharacter*> NearbyNPCs;
			Spatial->QueryNPCsInRadius(TargetLoc, 500.0f, NearbyNPCs, true);
			for (ACWNPCCharacter* Other : NearbyNPCs)
			{
				if (!Other || Other == NPC || Other->IsDead())
				{
					continue;
				}
				ACWAIController* OtherAI = Other->GetCWAIController();
				if (!OtherAI || OtherAI->GetAlertLevel() != ECWAlertLevel::Hostile || OtherAI->GetThreatActor() != AI->ThreatActor.Get())
				{
					continue;
				}
				const UCWCombatComponent* OtherCombat = Other->GetCombatComponent();
				if (OtherAI->AttackWindupTimer > 0.0f ||
					(OtherCombat && (OtherCombat->CurrentCombatState == ECWCombatActionState::Windup ||
					OtherCombat->CurrentCombatState == ECWCombatActionState::ActiveDamage)))
				{
					++ActiveCoAttackers;
				}
				const FVector FromOther = PawnLoc - Other->GetActorLocation();
				const float OtherDist2D = FromOther.Size2D();
				if (OtherDist2D < 145.0f && OtherDist2D > 1.0f)
				{
					AllySeparation += FromOther.GetSafeNormal2D() * ((145.0f - OtherDist2D) / 145.0f);
				}
			}
		}

		FVector TangentDir = FVector::CrossProduct(ToTarget, FVector::UpVector) * (float)AI->StrafeDirection;
		const float OptimalMeleeDist = (ActiveCoAttackers >= 1) ? 235.0f : 155.0f; // 已有同伴出招时在外围游走，避免叠罗汉围殴
		const float BaseDuelSpeed = 115.0f; // 紧凑有张力的决斗绕步速度（原 60cm/s 过慢易显得拖沓）
		const float DuelMoveSpeed = (NPC && NPC->SpecialStats) ? NPC->SpecialStats->CalculateDerivedMovementSpeed(BaseDuelSpeed, false) : BaseDuelSpeed;

		// 巡游中周期性主动架盾警戒（仅限受训战斗人员）
		if (bIsTrainedCombatant)
		{
			AI->GuardStanceTimer -= DeltaTime;
			if (AI->GuardStanceTimer <= 0.0f && CombatState == ECWCombatActionState::Idle && !AI->bIsCombatRetreating)
			{
				const bool bShouldGuard = (FMath::RandRange(0, 100) < 60);
				NPC->RequestCombatBlock(bShouldGuard);
				AI->BlockHoldTimer = bShouldGuard ? FMath::RandRange(1.8f, 3.0f) : 0.0f;
				AI->GuardStanceTimer = FMath::RandRange(2.5f, 4.0f);
			}
		}

		if (Dist2D > 320.0f)
		{
			// 远距离：平缓踱步逼近
			AI->SetActionState(ECWAIActionState::Moving);
			AI->DriveMovementTowards(TargetLoc, OptimalMeleeDist, 1.0f, true);
		}
		else if (Dist2D > 130.0f)
		{
			// 中近距离 (130~320cm)：对峙环绕步态 (Circling) —— 保持切向绕步并轻微避让同伴
			AI->SetActionState(ECWAIActionState::Moving);

			FVector StrafeDir = TangentDir;
			if (Dist2D > OptimalMeleeDist + 45.0f)
			{
				StrafeDir = (TangentDir * 0.70f + ToTarget * 0.45f + AllySeparation * 0.65f).GetSafeNormal2D();
			}
			else if (ActiveCoAttackers >= 1 && Dist2D < 190.0f)
			{
				StrafeDir = (TangentDir * 0.72f - ToTarget * 0.35f + AllySeparation * 0.75f).GetSafeNormal2D();
			}
			else
			{
				StrafeDir = (TangentDir + AllySeparation * 0.65f).GetSafeNormal2D();
			}

			AI->DriveMovementAlongDirection(StrafeDir, 0.75f);
		}
		else
		{
			// 极近距离 (<130cm)：纯侧向微调身位并避让同伴，坚决不堆叠重叠
			AI->SetActionState(ECWAIActionState::Moving);
			FVector CloseDir = (TangentDir + AllySeparation * 0.85f).GetSafeNormal2D();
			if (CloseDir.IsNearlyZero())
			{
				CloseDir = TangentDir;
			}
			AI->DriveMovementAlongDirection(CloseDir, 0.45f);
		}

		// 9. 战术进攻决策：开启前摇蓄势 (Telegraphed Attack Windup)，多敌同时围攻时错峰出手
		if (AI->CombatActionCooldown <= 0.0f && Dist2D <= 250.0f && CombatState == ECWCombatActionState::Idle && AI->AttackWindupTimer <= 0.0f && !AI->bIsCombatRetreating)
		{
			if (ActiveCoAttackers >= 1)
			{
				AI->CombatActionCooldown = FMath::RandRange(0.65f, 1.15f);
				return;
			}
			// 放下防御姿态，开始抬手蓄势
			if (AI->BlockHoldTimer > 0.0f)
			{
				AI->BlockHoldTimer = 0.0f;
				NPC->RequestCombatBlock(false);
			}

			AI->SetActionState(ECWAIActionState::Attacking);
			const int32 AttackRoll = FMath::RandRange(0, 100);

			if (AttackRoll < 65)
			{
				// 65% 单发试探或两段连击（65% 单发试探，35% 两连招）
				AI->PlannedAttackType = ECWAttackType::Light1;
				AI->PlannedComboHits = (FMath::RandRange(0, 100) < 65) ? 1 : 2;
				AI->CurrentComboStep = 1;
				AI->AttackWindupTimer = FMath::RandRange(0.38f, 0.46f); // 清晰抬手预警
				AI->CombatActionCooldown = FMath::RandRange(1.5f, 2.2f);
			}
			else if (AttackRoll < 90)
			{
				// 25% 蓄力霸体重斩 (Heavy Attack: 动作长、带霸体、高伤害高削韧)
				AI->PlannedAttackType = ECWAttackType::Heavy1;
				AI->PlannedComboHits = 1;
				AI->CurrentComboStep = 1;
				AI->AttackWindupTimer = FMath::RandRange(0.48f, 0.60f); // 炽金大抬手预警
				AI->CombatActionCooldown = FMath::RandRange(2.1f, 2.9f);
			}
			else
			{
				// 10% 专属武器战技 (Weapon Art: 升龙飞踢)
				AI->PlannedAttackType = ECWAttackType::WeaponArt;
				AI->PlannedComboHits = 1;
				AI->CurrentComboStep = 1;
				AI->AttackWindupTimer = 0.42f;
				AI->CombatActionCooldown = FMath::RandRange(2.6f, 3.4f);
			}

			// 进攻前摇台词挑衅
			if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 40)
			{
				int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
				AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
			}
		}

		return;
	}

	// =========================================================================
	// 分支 B: 白盒 / 无武器 / 基础 NPC 回退逻辑 (保持原有逻辑与向后兼容)
	if (NPC->IsAttacking())
	{
		AI->SetActionState(ECWAIActionState::Attacking);
		return;
	}

	int32 FallbackCoAttackers = 0;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(NPC->GetWorld()))
	{
		TArray<ACWNPCCharacter*> NearbyNPCs;
		Spatial->QueryNPCsInRadius(TargetLoc, 450.0f, NearbyNPCs, true);
		for (ACWNPCCharacter* Other : NearbyNPCs)
		{
			if (!Other || Other == NPC || Other->IsDead())
			{
				continue;
			}
			if (Other->CombatTarget.Get() == AI->ThreatActor.Get() && Other->IsAttacking())
			{
				++FallbackCoAttackers;
			}
		}
	}

	const ECWCombatMode Mode = AI->CurrentPackage.CombatMode;
	float EngagementDist = AI->CurrentPackage.CombatEngagementDistance;
	if (EngagementDist <= 0.0f)
	{
		switch (Mode)
		{
		case ECWCombatMode::Ranged:
			EngagementDist = 650.0f;
			break;
		case ECWCombatMode::Magic:
			EngagementDist = 550.0f;
			break;
		case ECWCombatMode::Defensive:
			EngagementDist = 180.0f;
			break;
		case ECWCombatMode::Melee:
		default:
			EngagementDist = 140.0f;
			break;
		}
	}

	// 远程/法术模式下拉开身位 (Kite Backwards)
	if ((Mode == ECWCombatMode::Ranged || Mode == ECWCombatMode::Magic) && Dist2D < 200.0f)
	{
		AI->SetActionState(ECWAIActionState::Moving);
		AI->DriveMovementAlongDirection(-ToTarget, 0.75f);
	}
	else if (Dist2D > EngagementDist)
	{
		// 处于攻击范围外：平滑跑步追击
		AI->SetActionState(ECWAIActionState::Moving);
		AI->DriveMovementTowards(TargetLoc, EngagementDist, 1.0f, true);
	}
	else
	{
		// 已进入攻击范围：触发战术攻击
		AI->SetActionState(ECWAIActionState::Attacking);
		NPC->MeleeAttackCooldown -= DeltaTime;

		if (NPC->MeleeAttackCooldown <= 0.0f)
		{
			if (FallbackCoAttackers >= 1)
			{
				NPC->MeleeAttackCooldown = FMath::RandRange(0.55f, 1.0f);
				return;
			}
			NPC->TriggerMeleeAttack(AI->ThreatActor.Get());
			const float Cooldown = AI->CurrentPackage.AttackCooldownDuration > 0.0f ?
				AI->CurrentPackage.AttackCooldownDuration : (Mode == ECWCombatMode::Defensive ? 2.2f : 1.35f);
			NPC->MeleeAttackCooldown = Cooldown;

			if (AI->CurrentPackage.IdleBarks.Num() > 0 && FMath::RandRange(0, 100) < 35)
			{
				int32 BarkIdx = FMath::RandRange(0, AI->CurrentPackage.IdleBarks.Num() - 1);
				AI->EmitBark(AI->CurrentPackage.IdleBarks[BarkIdx]);
			}
		}
	}
}


void UCWAICombatTactics::TriggerSuspiciousInvestigation(ACWAIController* AI, const FVector& SuspiciousLocation, const FText& OptionalBark)
{
	if (!AI) { return; }
	if (AI->AlertLevel == ECWAlertLevel::Hostile)
	{
		return;
	}

	AI->SetAlertLevel(ECWAlertLevel::Suspicious);
	AI->SuspiciousInvestigationLocation = SuspiciousLocation;

	if (!OptionalBark.IsEmpty())
	{
		AI->EmitBark(OptionalBark);
	}

	AI->EvaluateActivePackage();
}

void UCWAICombatTactics::TriggerHostileCombat(ACWAIController* AI, AActor* InAttacker)
{
	if (!AI || !InAttacker) { return; }

	// 目标已阵亡时忽略敌对触发
	if (const ACWCharacter* AttackerChar = Cast<ACWCharacter>(InAttacker))
	{
		if (AttackerChar->IsDead())
		{
			return;
		}
	}
	else if (const ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(InAttacker))
	{
		if (AttackerNPC->IsDead())
		{
			return;
		}
	}

	if (AI->ShouldFleeFromThreat(InAttacker))
	{
		AI->TriggerFlee(InAttacker);
		return;
	}

	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	// 已经对同一目标处于近战敌对状态时直接返回，防止每次受击都重复自增认知纪元、刷台词与反复抢占行为包
	if (AI->AlertLevel == ECWAlertLevel::Hostile &&
		AI->ThreatActor.Get() == InAttacker &&
		(!NPC || (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee && NPC->CombatTarget.Get() == InAttacker)))
	{
		return;
	}

	AI->ThreatActor = InAttacker;
	AI->SetAlertLevel(ECWAlertLevel::Hostile);
	AI->OnCombatTargetChanged.Broadcast(InAttacker);

	if (NPC)
	{
		if (UCWNPCCognitiveComponent* CogComp = NPC->GetCognitiveComponent())
		{
			CogComp->IncrementEpoch(TEXT("TriggerHostileCombat"));
		}
		if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
		{
			Planner->SuspendForInterrupt(TEXT("CombatInterrupt"));
		}
		NPC->CombatTarget = InAttacker;
		NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Combat_Melee);
	}

	if (AI->AIDataAsset)
	{
		AI->EmitBark(AI->AIDataAsset->GetRandomCombatBark());
	}

	AI->EvaluateActivePackage();
}

void UCWAICombatTactics::TriggerFlee(ACWAIController* AI, AActor* InThreatActor)
{
	if (!AI) { return; }
	AI->ThreatActor = InThreatActor;
	AI->SetAlertLevel(ECWAlertLevel::Hostile);
	AI->FleeTimer = 0.0f;
	AI->FleeRepathCooldown = 1.0f;

	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (NPC)
	{
		if (UCWNPCCognitiveComponent* CogComp = NPC->GetCognitiveComponent())
		{
			CogComp->IncrementEpoch(TEXT("EnterFlee"));
		}
		if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
		{
			Planner->SuspendForInterrupt(TEXT("Flee"));
		}
		// 逃跑时放下武器，切入非战斗姿态
		NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Sentry_Idle);
		NPC->CombatTarget = nullptr;

		// 立即朝反方向设定逃脱目标
		FVector AwayDir = -NPC->GetActorForwardVector();
		if (InThreatActor)
		{
			AwayDir = (NPC->GetActorLocation() - InThreatActor->GetActorLocation()).GetSafeNormal2D();
			if (AwayDir.IsNearlyZero())
			{
				AwayDir = -NPC->GetActorForwardVector();
			}
		}
		AI->CurrentDestination = NPC->GetActorLocation() + AwayDir * 900.0f;
	}

	if (AI->AIDataAsset)
	{
		AI->EmitBark(AI->AIDataAsset->GetRandomFleeBark());
	}

	AI->EvaluateActivePackage();
}

void UCWAICombatTactics::TriggerYield(ACWAIController* AI, AActor* InThreatActor)
{
	if (!AI) { return; }
	AI->ThreatActor = InThreatActor;
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (NPC)
	{
		NPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Yield_OpenGate);
		NPC->CombatTarget = nullptr;
		NPC->bHasYielded = true;
	}

	AI->EmitBark(FText::FromString(TEXT("我投降！别打了，有话好好说！")));
	AI->EvaluateActivePackage();
}

void UCWAICombatTactics::NotifyDialogueStarted(ACWAIController* AI, AActor* DialoguePartner)
{
	if (!AI) { return; }
	AI->CurrentDialoguePartner = DialoguePartner;
	AI->bIsDwelling = false;
	AI->StopMovement();
	if (ACWNPCCharacter* NPC = AI->GetControlledNPC())
	{
		if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
		{
			Planner->SuspendForInterrupt(TEXT("DialogueInterrupt"));
		}
		if (NPC->GetCharacterMovement())
		{
			NPC->GetCharacterMovement()->StopMovementImmediately();
		}
	}
	AI->EvaluateActivePackage();
}

void UCWAICombatTactics::NotifyDialogueEnded(ACWAIController* AI)
{
	if (!AI) { return; }
	AI->CurrentDialoguePartner.Reset();
	if (ACWNPCCharacter* NPC = AI->GetControlledNPC())
	{
		if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
		{
			Planner->TryResumeOrReplanAfterInterrupt();
		}
	}
	AI->EvaluateActivePackage();
}

void UCWAICombatTactics::SetAlertLevel(ACWAIController* AI, ECWAlertLevel NewLevel)
{
	if (!AI) { return; }
	if (AI->AlertLevel == NewLevel)
	{
		return;
	}

	AI->PreviousAlertLevel = AI->AlertLevel;
	AI->AlertLevel = NewLevel;

	AI->OnAlertLevelChanged.Broadcast(AI->PreviousAlertLevel, AI->AlertLevel);

	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	UE_LOG(LogCW, Warning, TEXT("[AIAlert] %s 警觉层级变更: %d -> %d"),
		NPC ? *NPC->NPCID.ToString() : TEXT("NPC"),
		static_cast<int32>(AI->PreviousAlertLevel), static_cast<int32>(AI->AlertLevel));
}

void UCWAICombatTactics::StartContemplation(ACWAIController* AI, float DurationSeconds)
{
	if (!AI) { return; }
	AI->bIsContemplating = true;
	AI->ContemplationRemaining = FMath::Clamp(DurationSeconds, 0.2f, 3.0f);
	AI->StopMovement();
	if (ACWNPCCharacter* NPC = AI->GetControlledNPC())
	{
		if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
		{
			Planner->SuspendForInterrupt(TEXT("DialogueInterrupt"));
		}
		if (NPC->GetCharacterMovement())
		{
			NPC->GetCharacterMovement()->StopMovementImmediately();
		}
		// Beat 0 沉吟同步播放放缓的思考手势，避免 NPC 站在原地呆立
		NPC->PlayGesture(FName(TEXT("Talking")), 0.72f);
	}
}

void UCWAICombatTactics::StopContemplation(ACWAIController* AI)
{
	if (!AI) { return; }
	AI->bIsContemplating = false;
	AI->ContemplationRemaining = 0.0f;
}

void UCWAICombatTactics::StartTwoBeatAction(
	ACWAIController* AI,
	ECWTwoBeatActionType InVerb,
	FName InTargetID,
	const FVector& InDestination,
	float InHoldDurationSeconds,
	FName InPresentationTag,
	float InPreferredDistance,
	bool bInFaceTarget)
{
	if (!AI) { return; }
	AI->bIsContemplating = false;
	AI->ContemplationRemaining = 0.0f;
	AI->bTwoBeatActive = true;
	AI->bTwoBeatArrived = false;
	AI->TwoBeatVerb = InVerb;
	AI->TwoBeatTargetID = InTargetID;
	AI->TwoBeatDestination = InDestination;
	AI->TwoBeatHoldRemaining = InHoldDurationSeconds;
	AI->TwoBeatElapsed = 0.0f;
	AI->TwoBeatPresentationTag = InPresentationTag;
	AI->TwoBeatPreferredDistance = InPreferredDistance;
	AI->bTwoBeatFaceTarget = bInFaceTarget;

	// Beat-1 结束交涉锁，让 NPC 真正迈步前往现场
	AI->CurrentDialoguePartner.Reset();
	AI->bIsDwelling = false;
	AI->ReleaseActiveSmartObjectSlot();
	AI->EvaluateActivePackage();
	AI->SetActionState(ECWAIActionState::Moving);

	if (ACWNPCCharacter* NPC = AI->GetControlledNPC())
	{
		if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement())
		{
			MoveComp->MaxWalkSpeed = FMath::Max(MoveComp->MaxWalkSpeed, 260.0f);
		}
	}

	UE_LOG(LogCW, Log, TEXT("[TwoBeat] 启动 Beat-1 物理行动: Verb=%d Target=%s Dest=%s"),
		static_cast<int32>(AI->TwoBeatVerb), *AI->TwoBeatTargetID.ToString(), *AI->TwoBeatDestination.ToString());
}

void UCWAICombatTactics::ForceCompleteTwoBeatArrival(ACWAIController* AI)
{
	if (!AI) { return; }
	if (!AI->bTwoBeatActive || AI->bTwoBeatArrived)
	{
		return;
	}

	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		AI->bTwoBeatActive = false;
		return;
	}

	AI->bTwoBeatArrived = true;
	AI->StopMovement();

	if (AI->bTwoBeatFaceTarget)
	{
		AActor* TargetActor = nullptr;
		if (AI->TwoBeatTargetID == FName(TEXT("Player")))
		{
			TargetActor = UGameplayStatics::GetPlayerPawn(AI->GetWorld(), 0);
		}
		else if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(AI->GetWorld()))
		{
			TargetActor = Spatial->FindNPCByID(AI->TwoBeatTargetID, true);
		}
		if (TargetActor)
		{
			const FVector ToTarget = TargetActor->GetActorLocation() - NPC->GetActorLocation();
			if (!ToTarget.IsNearlyZero())
			{
				FRotator Facing = NPC->GetActorRotation();
				Facing.Yaw = ToTarget.Rotation().Yaw;
				Facing.Pitch = 0.0f;
				Facing.Roll = 0.0f;
				NPC->SetActorRotation(Facing);
			}
		}
	}

	const ECWTwoBeatActionType SettledVerb = AI->TwoBeatVerb;
	const FName SettledTargetID = AI->TwoBeatTargetID;

	if (UWorld* World = AI->GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->InteractionDispatcher)
			{
				GM->InteractionDispatcher->SettleTwoBeatAction(NPC, SettledVerb, SettledTargetID);
			}
		}
	}

	// InspectTarget 与 EngageHostile 在抵达触发 Beat 2 后即完成两拍生命周期；
	// 仅在结算回调未同步启动新的两拍动作时才清理当前状态，防止重入覆盖新动作。
	const bool bStillSameAction = (AI->bTwoBeatActive && AI->TwoBeatVerb == SettledVerb && AI->TwoBeatTargetID == SettledTargetID);
	if (bStillSameAction &&
		SettledVerb != ECWTwoBeatActionType::DispatchMove &&
		SettledVerb != ECWTwoBeatActionType::EngageSocial)
	{
		AI->bTwoBeatActive = false;
		AI->TwoBeatVerb = ECWTwoBeatActionType::None;
		AI->TwoBeatTargetID = NAME_None;
		AI->TwoBeatPresentationTag = NAME_None;
	}
}

void UCWAICombatTactics::TickTwoBeatAction(ACWAIController* AI, float DeltaTime)
{
	if (!AI) { return; }
	ACWNPCCharacter* NPC = AI->GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		AI->bTwoBeatActive = false;
		return;
	}

	AI->TwoBeatElapsed += DeltaTime;

	// 若目标是动态 NPC，经由空间注册表 O(1) 实时追踪其最新位置
	if (AI->TwoBeatVerb == ECWTwoBeatActionType::InspectTarget ||
		AI->TwoBeatVerb == ECWTwoBeatActionType::EngageHostile ||
		AI->TwoBeatVerb == ECWTwoBeatActionType::EngageSocial)
	{
		AActor* TargetActor = nullptr;
		if (AI->TwoBeatTargetID == FName(TEXT("Player")))
		{
			TargetActor = UGameplayStatics::GetPlayerPawn(AI->GetWorld(), 0);
		}
		else if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(AI->GetWorld()))
		{
			TargetActor = Spatial->FindNPCByID(AI->TwoBeatTargetID, true);
		}
		if (TargetActor)
		{
			AI->TwoBeatDestination = TargetActor->GetActorLocation();
		}
	}

	if (!AI->bTwoBeatArrived)
	{
		const float Dist2D = FVector::Dist2D(NPC->GetActorLocation(), AI->TwoBeatDestination);
		const float ArrivalDistance = (AI->TwoBeatVerb == ECWTwoBeatActionType::EngageSocial &&
			AI->TwoBeatPreferredDistance > 0.0f) ? AI->TwoBeatPreferredDistance : 200.0f;
		if (Dist2D <= ArrivalDistance)
		{
			AI->ForceCompleteTwoBeatArrival();
			return;
		}

		// 若尚未停步，驱动走向目标现场
		if (AI->AlertLevel != ECWAlertLevel::Hostile)
		{
			if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement())
			{
				if (MoveComp->MaxWalkSpeed < 240.0f)
				{
					MoveComp->MaxWalkSpeed = 260.0f;
				}
			}
			AI->SetActionState(ECWAIActionState::Moving);

			// 跨区直觉门廊兜底：当 NavMesh 未覆盖或动态构建未就绪导致直线撞墙时，按修道院门洞拓扑自动绕行
			FVector SteerDest = AI->TwoBeatDestination;
			bool bHasValidNavPath = false;
			if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(AI->GetWorld()))
			{
				FNavLocation ProjectedLoc;
				if (NavSys->ProjectPointToNavigation(AI->TwoBeatDestination, ProjectedLoc, FVector(200.f, 200.f, 300.f)))
				{
					bHasValidNavPath = true;
				}
			}

			if (!bHasValidNavPath)
			{
				const FVector CurLoc = NPC->GetActorLocation();
				if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(AI))
				{
					FVector Waypoint = SteerDest;
					if (Registry->TryFindZoneArchwayWaypoint(AI->TwoBeatTargetID, CurLoc, Waypoint))
					{
						Waypoint.Z = CurLoc.Z;
						if (FVector::Dist2D(CurLoc, Waypoint) > 120.0f)
						{
							SteerDest = Waypoint;
						}
					}
				}
			}

			const FVector ToDest = (SteerDest - NPC->GetActorLocation()).GetSafeNormal2D();
			if (!ToDest.IsNearlyZero())
			{
				NPC->SetActorRotation(FMath::RInterpTo(NPC->GetActorRotation(), ToDest.Rotation(), DeltaTime, 8.0f));
			}
			const bool bHasPresentationStop =
				AI->TwoBeatVerb == ECWTwoBeatActionType::EngageSocial && AI->TwoBeatPreferredDistance > 0.0f;
			const float StopTolerance = bHasPresentationStop
				? FMath::Max(10.0f, AI->TwoBeatPreferredDistance - 35.0f)
				: (bHasValidNavPath ? 150.0f : 90.0f);
			AI->DriveMovementTowards(SteerDest, StopTolerance, 1.0f, bHasValidNavPath);
		}
		return;
	}

	// DispatchMove 抵达后在目标区域驻留（如地窖巡查 30s），结束后解除真相标志并走回原岗哨
	if (AI->TwoBeatVerb == ECWTwoBeatActionType::DispatchMove)
	{
		AI->TwoBeatHoldRemaining -= DeltaTime;
		if (AI->TwoBeatHoldRemaining <= 0.0f)
		{
			if (UWorld* World = AI->GetWorld())
			{
				ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
				const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
				if (GM && GM->WorldSimulation && Registry)
				{
					const FString ZoneStr = Registry->GetMetadataString(FName(TEXT("InspectCellarZoneID")));
					const FString TruthStr = Registry->GetMetadataString(FName(TEXT("InspectCellarTruthKey")));
					if (!ZoneStr.IsEmpty() && !TruthStr.IsEmpty() && AI->TwoBeatTargetID == FName(*ZoneStr))
					{
						GM->WorldSimulation->SetWorldTruth(FName(*TruthStr), TEXT("false"));
					}
				}
			}
			AI->bTwoBeatActive = false;
			AI->TwoBeatVerb = ECWTwoBeatActionType::None;
			AI->TwoBeatTargetID = NAME_None;
			AI->EmitBark(FText::FromString(
				UCWContentRegistrySubsystem::ResolveMetadataString(
					AI, FName(TEXT("Bark.TwoBeat.DispatchDone")),
					TEXT("(The matter has been noted.)"))));
			AI->EvaluateActivePackage();
		}
	}
	else if (AI->TwoBeatVerb == ECWTwoBeatActionType::EngageSocial)
	{
		AI->TwoBeatHoldRemaining -= DeltaTime;
		if (AI->TwoBeatHoldRemaining <= 0.0f)
		{
			AI->bTwoBeatActive = false;
			AI->TwoBeatVerb = ECWTwoBeatActionType::None;
			AI->TwoBeatTargetID = NAME_None;
			AI->TwoBeatPresentationTag = NAME_None;
			AI->TwoBeatPreferredDistance = 0.0f;
			AI->EvaluateActivePackage();
		}
	}
}
