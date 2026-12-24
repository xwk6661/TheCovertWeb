// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWNPCPerceptionComponent.h"
#include "AI/CWAIController.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"


namespace CWNPCPerceptionDetail
{
	/**
	 * @brief [P2-5] 结构化守卫/权威判定：派系标签 + 内容包权威角色表，取代 RoleName.Contains("Guard")
	 */
	static bool IsGuardLikeNPC(const ACWNPCCharacter* NPC)
	{
		if (!NPC || !NPC->SpecialStats)
		{
			return false;
		}
		static const FGameplayTag GuardFaction = FGameplayTag::RequestGameplayTag(FName(TEXT("Faction.Guard")), false);
		if (NPC->SpecialStats->FactionTag.IsValid() && NPC->SpecialStats->FactionTag == GuardFaction)
		{
			return true;
		}
		const FName RoleTag = NPC->SpecialStats->RoleName;
		if (RoleTag == FName(TEXT("Faction.Guard")))
		{
			return true;
		}
		if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(NPC))
		{
			return Registry->IsAuthorityRole(RoleTag);
		}
		return false;
	}
}

UCWNPCPerceptionComponent::UCWNPCPerceptionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

const ACWNPCCharacter* UCWNPCPerceptionComponent::GetOwnerNPC() const
{
	return Cast<ACWNPCCharacter>(GetOwner());
}

ACWNPCCharacter* UCWNPCPerceptionComponent::GetOwnerNPCMutable() const
{
	return Cast<ACWNPCCharacter>(GetOwner());
}

bool UCWNPCPerceptionComponent::CanSeeLocation(const FVector& TargetLocation, float MaxSightDistance, float FieldOfViewDegrees, const AActor* ExtraIgnoreActor) const
{
	const ACWNPCCharacter* NPC = GetOwnerNPC();
	if (!NPC)
	{
		return false;
	}

	if (NPC->bIsDead)
	{
		return false;
	}

	UWorld* World = NPC->GetWorld();
	if (!World)
	{
		return false;
	}

	const FVector EyeLoc = NPC->GetActorLocation() + FVector(0.f, 0.f, 65.f);
	const float Dist = FVector::Dist(EyeLoc, TargetLocation);
	if (Dist > MaxSightDistance)
	{
		return false;
	}

	// 1. 近距离听觉半径免检定机制 (Proximity Hearing Exception):
	// 在 350cm (~3.5m) 范围内，正常站立行走的脚步声与交锋动静直接通过声音察知（无需朝向角判定），
	// 只要没有完全隔绝声波的实体厚墙（ECC_WorldStatic 单线检测）。
	// 但若目标处于潜行模式 (Stealth Mode)，脚步完全静音，只有贴身碰触 (<= 75cm) 才会暴露！
	float EffectiveHearingRadius = 350.0f;
	if (const ACWCharacter* Player = Cast<ACWCharacter>(ExtraIgnoreActor))
	{
		if (Player->IsInStealthMode())
		{
			EffectiveHearingRadius = 75.0f;
		}
	}

	if (Dist <= EffectiveHearingRadius)
	{
		FHitResult SoundHit;
		FCollisionQueryParams SoundParams(TEXT("NPCSoundTrace"), false, NPC);
		if (ExtraIgnoreActor)
		{
			SoundParams.AddIgnoredActor(ExtraIgnoreActor);
		}
		if (!World->LineTraceSingleByChannel(SoundHit, EyeLoc, TargetLocation, ECC_WorldStatic, SoundParams))
		{
			return true;
		}
		return false;
	}

	// 2. 135° 视锥范围点积判定 (Vision Cone Check):
	const FVector Forward = NPC->GetActorForwardVector();
	const FVector ToTarget = (TargetLocation - EyeLoc).GetSafeNormal();
	const float Dot = FVector::DotProduct(Forward, ToTarget);
	const float HalfFovCos = FMath::Cos(FMath::DegreesToRadians(FieldOfViewDegrees * 0.5f));

	if (Dot < HalfFovCos)
	{
		// 目标超出视锥角边界
		return false;
	}

	// 3. 视线阻挡射线投射 (Line-of-sight Raycast against WorldStatic geometry)
	FHitResult VisionHit;
	FCollisionQueryParams VisionParams(TEXT("NPCVisionTrace"), false, NPC);
	if (ExtraIgnoreActor)
	{
		VisionParams.AddIgnoredActor(ExtraIgnoreActor);
	}
	if (World->LineTraceSingleByChannel(VisionHit, EyeLoc, TargetLocation, ECC_WorldStatic, VisionParams))
	{
		// 视线遭到实体墙体或路障掩体遮挡
		return false;
	}

	return true;
}

bool UCWNPCPerceptionComponent::CanSeeActor(const AActor* TargetActor, float MaxSightDistance, float FieldOfViewDegrees) const
{
	const ACWNPCCharacter* NPC = GetOwnerNPC();
	if (!NPC)
	{
		return false;
	}

	if (!TargetActor || NPC->bIsDead)
	{
		return false;
	}

	float EffectiveSightDistance = MaxSightDistance;
	float ChestZOffset = 50.f;
	float HeadZOffset = 85.f;

	// 若目标为处于潜行状态的玩家：
	if (const ACWCharacter* Player = Cast<ACWCharacter>(TargetActor))
	{
		if (Player->IsInStealthMode())
		{
			// 1. 蹲伏姿态高度压缩：胸口与头部采样高度降低
			ChestZOffset = 30.f;
			HeadZOffset = 55.f;

			// 2. 玩家潜行技能对 NPC 视距的抑制效应：最高可削减 45% 视距
			int32 SneakSkill = Player->SpecialStats ? Player->SpecialStats->GetSneak() : 30;
			float Reduction = FMath::Clamp(static_cast<float>(SneakSkill) / 250.0f, 0.0f, 0.45f);
			EffectiveSightDistance = MaxSightDistance * (1.0f - Reduction);
		}
	}

	// 针对目标胸部发射视线光线
	const FVector TargetChest = TargetActor->GetActorLocation() + FVector(0.f, 0.f, ChestZOffset);
	if (NPC->CanSeeLocation(TargetChest, EffectiveSightDistance, FieldOfViewDegrees, TargetActor))
	{
		return true;
	}

	// 针对目标头部发射辅助视线光线（防止矮墙掩体露头漏判）
	const FVector TargetHead = TargetActor->GetActorLocation() + FVector(0.f, 0.f, HeadZOffset);
	if (NPC->CanSeeLocation(TargetHead, EffectiveSightDistance, FieldOfViewDegrees, TargetActor))
	{
		return true;
	}

	return false;
}

void UCWNPCPerceptionComponent::NotifyNearbyAlliesOfAttack(AActor* Attacker)
{
	ACWNPCCharacter* NPC = GetOwnerNPCMutable();
	if (!NPC)
	{
		return;
	}

	if (!Attacker || !NPC->GetWorld())
	{
		return;
	}
	if (const ACWCharacter* AttackerChar = Cast<ACWCharacter>(Attacker))
	{
		if (AttackerChar->IsDead())
		{
			return;
		}
	}
	else if (const ACWNPCCharacter* AttackerNPC = Cast<ACWNPCCharacter>(Attacker))
	{
		if (AttackerNPC->IsDead())
		{
			return;
		}
	}

	const bool bIsGuard = CWNPCPerceptionDetail::IsGuardLikeNPC(NPC);

	// 平民 NPC 不具备守卫警备连带协同攻击职能
	if (!bIsGuard)
	{
		return;
	}

	const FGameplayTag MyFaction = NPC->SpecialStats ? NPC->SpecialStats->FactionTag : FGameplayTag();

	// 空间分区邻域查询同阵营守卫（替代全图 TActorIterator）
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(NPC->GetWorld()))
	{
		TArray<ACWNPCCharacter*> NearbyNPCs;
		Spatial->QueryNPCsInRadius(NPC->GetActorLocation(), NPC->PerceptionSightDistance + 300.0f, NearbyNPCs, true);
		for (ACWNPCCharacter* Ally : NearbyNPCs)
		{
			if (!Ally || Ally == NPC || Ally->IsDead())
			{
				continue;
			}

		if (!CWNPCPerceptionDetail::IsGuardLikeNPC(Ally))
		{
			continue;
		}

		// 仅同阵营守卫互相支援，避免无关势力被卷入混战
		if (MyFaction.IsValid() && Ally->SpecialStats && Ally->SpecialStats->FactionTag.IsValid() &&
			Ally->SpecialStats->FactionTag != MyFaction)
		{
			continue;
		}

		// 若盟友已在与此目标交战，不重复调度
		ACWAIController* AllyAI = Ally->GetCWAIController();
		if ((AllyAI && AllyAI->GetAlertLevel() == ECWAlertLevel::Hostile && AllyAI->GetThreatActor() == Attacker) ||
			(Ally->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee && Ally->CombatTarget.Get() == Attacker))
		{
			continue;
		}

		// 盟友需满足空间感知条件：能看见受害者(我) 或 能看见行凶者
		const bool bCanSeeVictim = Ally->CanSeeActor(NPC, Ally->PerceptionSightDistance, 135.0f);
		const bool bCanSeeAttacker = Ally->CanSeeActor(Attacker, Ally->PerceptionSightDistance, 135.0f);

		if (bCanSeeVictim || bCanSeeAttacker)
		{
			// 通过 AIController 统一进入敌对状态，保持 AlertLevel / ThreatActor / CombatTarget / 行为包一致
			if (AllyAI)
			{
				AllyAI->TriggerHostileCombat(Attacker);
			}
			else
			{
				Ally->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Combat_Melee);
				Ally->CombatTarget = Attacker;
			}
			if (Ally->SpecialStats)
			{
				Ally->SpecialStats->Traits.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Emotion.Rage"), false));
			}

			// 盟友警备闪烁反馈
			Ally->DamageFlashTimer = 0.35f;

			UE_LOG(LogCW, Warning, TEXT("[守卫协同警戒] %s 目击了 %s 遭受攻击！加入战斗予以支援！"),
				*Ally->NPCID.ToString(), *NPC->NPCID.ToString());

			// 向单写者因果世界模拟器上报事件
			if (ACWGameModeBase* GM = NPC->GetWorld()->GetAuthGameMode<ACWGameModeBase>())
			{
				if (GM->WorldSimulation)
				{
					FString Payload = FString::Printf(TEXT("{\"Defender\":\"%s\",\"Ally\":\"%s\",\"Attacker\":\"%s\"}"),
						*NPC->NPCID.ToString(), *Ally->NPCID.ToString(), *Attacker->GetName());
					GM->WorldSimulation->EmitEvent(
						FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.AllyAssisted"), false),
						Ally->NPCID,
						FName(*Attacker->GetName()),
						Payload
					);
				}
			}

			// 在玩家屏幕显示守卫增援警告横幅
			if (APlayerController* PC = NPC->GetWorld()->GetFirstPlayerController())
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					HUD->ShowNotification(
						FString::Printf(TEXT("%s 加入战斗支援 %s"),
							*Ally->DisplayName.ToString(), *NPC->DisplayName.ToString()),
						FLinearColor(1.0f, 0.35f, 0.2f),
						2.2f
					);
				}
			}
		}
		}
	}
}

void UCWNPCPerceptionComponent::DrawPerceptionDebug(float DeltaTime)
{
	ACWNPCCharacter* NPC = GetOwnerNPCMutable();
	if (!NPC)
	{
		return;
	}

	if (!NPC->bGlobalPerceptionVisualizerEnabled && !NPC->bShowPerceptionVisualizer)
	{
		return;
	}

	UWorld* World = NPC->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 自动化基准测试与纯空跑模式跳过绘制，维持 0 开销
	if (FParse::Param(FCommandLine::Get(), TEXT("aiwbench")) || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
	{
		return;
	}

	if (NPC->bIsDead)
	{
		return;
	}

	const FVector ActorLoc = NPC->GetActorLocation();
	const float HalfHeight = NPC->GetCapsuleComponent() ? NPC->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.0f;
	const FVector GroundOrigin = ActorLoc - FVector(0.f, 0.f, HalfHeight - 3.0f);
	const FVector EyeLoc = ActorLoc + FVector(0.f, 0.f, 65.0f);
	const FVector Forward = NPC->GetActorForwardVector();

	const float SightDistance = NPC->PerceptionSightDistance;
	const float FOVDegrees = 135.0f;
	const float HalfFOVDeg = FOVDegrees * 0.5f; // 67.5 度
	const float HearingRadius = NPC->PerceptionHearingRadius;

	// 1. 确定感知扇区主色调
	FColor VisionColor = FColor(0, 215, 230, 200); // 默认巡逻青色
	if (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee)
	{
		VisionColor = FColor(255, 45, 45, 240); // 战斗交锋红色
	}
	else if (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Yield_OpenGate)
	{
		VisionColor = FColor(45, 220, 85, 200); // 妥协放行绿色
	}

	// 检查玩家是否处于视野内，若察知则将巡逻青色动态提升为戒备金黄色
	APlayerController* PC = World->GetFirstPlayerController();
	AActor* PlayerPawn = PC ? PC->GetPawn() : nullptr;
	bool bPlayerInSight = false;
	bool bPlayerInHearing = false;
	bool bPlayerBlocked = false;
	float DistToPlayer = 0.0f;

	if (PlayerPawn && PlayerPawn != NPC)
	{
		const FVector PlayerChest = PlayerPawn->GetActorLocation() + FVector(0.f, 0.f, 50.0f);
		DistToPlayer = FVector::Dist(EyeLoc, PlayerChest);

		if (DistToPlayer <= SightDistance)
		{
			const FVector ToPlayer = (PlayerChest - EyeLoc).GetSafeNormal();
			const float Dot = FVector::DotProduct(Forward, ToPlayer);
			const float HalfFovCos = FMath::Cos(FMath::DegreesToRadians(HalfFOVDeg));
			const bool bInFOV = (Dot >= HalfFovCos);
			bPlayerInHearing = (DistToPlayer <= HearingRadius);

			if (bInFOV || bPlayerInHearing)
			{
				FHitResult Hit;
				FCollisionQueryParams TraceParams(TEXT("PerceptionVisTrace"), false, NPC);
				TraceParams.AddIgnoredActor(PlayerPawn);
				const bool bHitStatic = World->LineTraceSingleByChannel(Hit, EyeLoc, PlayerChest, ECC_WorldStatic, TraceParams);

				if (!bHitStatic)
				{
					bPlayerInSight = true;
				}
				else
				{
					bPlayerBlocked = true;
				}

				// 绘制视线追踪动态射线
				if (bPlayerInSight)
				{
					const FColor RayColor = bInFOV ? FColor(30, 255, 75, 255) : FColor(255, 215, 30, 255);
					DrawDebugLine(World, EyeLoc, PlayerChest, RayColor, false, -1.0f, 0, 2.5f);
					DrawDebugSphere(World, PlayerChest, 10.0f, 8, RayColor, false, -1.0f, 0, 1.5f);

					const FVector Mid = (EyeLoc + PlayerChest) * 0.5f + FVector(0.f, 0.f, 25.0f);
					const FString Label = bInFOV ?
						FString::Printf(TEXT("【目标可见! 距:%.0fcm】"), DistToPlayer) :
						FString::Printf(TEXT("【听觉察知! 距:%.0fcm】"), DistToPlayer);
					DrawDebugString(World, Mid, Label, nullptr, RayColor, 0.0f, true, 0.95f);
				}
				else if (bPlayerBlocked)
				{
					// 视线遭到实体路障阻挡
					DrawDebugLine(World, EyeLoc, Hit.ImpactPoint, FColor(255, 45, 45, 240), false, -1.0f, 0, 2.0f);
					DrawDebugSphere(World, Hit.ImpactPoint, 9.0f, 8, FColor(255, 45, 45, 240), false, -1.0f, 0, 1.5f);
					DrawDebugLine(World, Hit.ImpactPoint, PlayerChest, FColor(140, 40, 40, 120), false, -1.0f, 0, 1.0f);

					DrawDebugString(World, Hit.ImpactPoint + FVector(0.f, 0.f, 20.0f),
						TEXT("【视线受阻: 障碍物遮挡】"), nullptr, FColor(255, 60, 60), 0.0f, true, 0.9f);
				}
			}
		}
	}

	if (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Sentry_Idle && bPlayerInSight)
	{
		VisionColor = FColor(255, 185, 30, 230); // 戒备金黄色
	}

	// 2. 在地面绘制 135° 视锥扇区
	const FVector LeftDir = FRotator(0.f, -HalfFOVDeg, 0.f).RotateVector(Forward);
	const FVector RightDir = FRotator(0.f, HalfFOVDeg, 0.f).RotateVector(Forward);
	const FVector LeftGround = GroundOrigin + LeftDir * SightDistance;
	const FVector RightGround = GroundOrigin + RightDir * SightDistance;
	const FVector CenterGround = GroundOrigin + Forward * SightDistance;

	// 扇区边界射线
	DrawDebugLine(World, GroundOrigin, LeftGround, VisionColor, false, -1.0f, 0, 2.2f);
	DrawDebugLine(World, GroundOrigin, RightGround, VisionColor, false, -1.0f, 0, 2.2f);
	DrawDebugLine(World, GroundOrigin, CenterGround, FColor(VisionColor.R, VisionColor.G, VisionColor.B, 110), false, -1.0f, 0, 1.0f);

	// 扇形圆弧 (16 段细分)
	const int32 ArcSegments = 16;
	FVector PrevArcPt = LeftGround;
	for (int32 i = 1; i <= ArcSegments; ++i)
	{
		const float Alpha = (float)i / (float)ArcSegments;
		const float AngleDeg = -HalfFOVDeg + (Alpha * FOVDegrees);
		const FVector Dir = FRotator(0.f, AngleDeg, 0.f).RotateVector(Forward);
		const FVector NextArcPt = GroundOrigin + Dir * SightDistance;
		DrawDebugLine(World, PrevArcPt, NextArcPt, VisionColor, false, -1.0f, 0, 2.0f);
		PrevArcPt = NextArcPt;
	}

	// 3. 绘制 360° 听觉察知圈 (350cm ~ 3.5m)
	const FColor HearingColor = FColor(255, 205, 45, 220); // 琥珀黄
	const int32 CircleSegments = 24;
	FVector PrevCirclePt = GroundOrigin + FVector(HearingRadius, 0.f, 0.f);
	for (int32 i = 1; i <= CircleSegments; ++i)
	{
		const float Rad = (float)i / (float)CircleSegments * 2.0f * PI;
		const FVector NextCirclePt = GroundOrigin + FVector(FMath::Cos(Rad) * HearingRadius, FMath::Sin(Rad) * HearingRadius, 0.f);
		DrawDebugLine(World, PrevCirclePt, NextCirclePt, HearingColor, false, -1.0f, 0, 1.8f);
		PrevCirclePt = NextCirclePt;
	}

	// 4. 守卫联防互保视线连线（空间网格邻域查询）
	if (CWNPCPerceptionDetail::IsGuardLikeNPC(NPC))
	{
		if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
		{
			TArray<ACWNPCCharacter*> NearbyAllies;
			Spatial->QueryNPCsInRadius(NPC->GetActorLocation(), NPC->PerceptionSightDistance + 300.0f, NearbyAllies, true);
			for (ACWNPCCharacter* Ally : NearbyAllies)
			{
				if (!Ally || Ally == NPC || Ally->bIsDead)
				{
					continue;
				}

			if (CWNPCPerceptionDetail::IsGuardLikeNPC(Ally) && NPC < Ally) // 每对守卫仅绘制一次
			{
				const FVector AllyEye = Ally->GetActorLocation() + FVector(0.f, 0.f, 65.0f);
				const bool bCanSee = NPC->CanSeeActor(Ally) || Ally->CanSeeActor(NPC);
				if (bCanSee)
				{
					DrawDebugLine(World, EyeLoc, AllyEye, FColor(75, 195, 255, 190), false, -1.0f, 0, 1.6f);
					const FVector AllyMid = (EyeLoc + AllyEye) * 0.5f + FVector(0.f, 0.f, 15.0f);
					DrawDebugString(World, AllyMid, TEXT("【守卫联防视线互保】"), nullptr, FColor(75, 195, 255), 0.0f, true, 0.85f);
				}
			}
		}
	}
	}

	// 5. 头顶 3D 状态看板 (Billboard)
	const FVector OverheadLoc = ActorLoc + FVector(0.f, 0.f, HalfHeight + 35.0f);

	FString PkgStr = TEXT("哨卡站岗 (Sentry)");
	if (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee)
	{
		PkgStr = TEXT("近战交锋 (Combat)");
	}
	else if (NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Yield_OpenGate)
	{
		PkgStr = TEXT("妥协放行 (Yield)");
	}

	const FString TraitStr = (NPC->SpecialStats && NPC->SpecialStats->Traits.Num() > 0) ?
		NPC->SpecialStats->Traits.ToStringSimple() : TEXT("无");

	const float CurHP = NPC->SpecialStats ? NPC->SpecialStats->CurrentHealth : 100.0f;
	const float MaxHP = NPC->SpecialStats ? NPC->SpecialStats->GetMaxHealth() : 100.0f;

	FString PlayerStatusStr = TEXT("在视锥范围外");
	if (bPlayerInSight)
	{
		PlayerStatusStr = FString::Printf(TEXT("目标可见 (距离: %.0fcm)"), DistToPlayer);
	}
	else if (bPlayerBlocked)
	{
		PlayerStatusStr = FString::Printf(TEXT("视线被掩体阻挡 (距离: %.0fcm)"), DistToPlayer);
	}
	else if (bPlayerInHearing)
	{
		PlayerStatusStr = FString::Printf(TEXT("听觉范围内 (距离: %.0fcm)"), DistToPlayer);
	}

	const FString DebugHeader = FString::Printf(
		TEXT("【%s】%s\n状态: %s | 生命: %.0f/%.0f\n感知: 视锥 135° (%.1fm) | 听觉 %.1fm\n玩家探测: %s\n特质: %s"),
		*NPC->NPCID.ToString(),
		*NPC->DisplayName.ToString(),
		*PkgStr,
		CurHP, MaxHP,
		SightDistance / 100.0f,
		HearingRadius / 100.0f,
		*PlayerStatusStr,
		*TraitStr
	);

	DrawDebugString(World, OverheadLoc, DebugHeader, nullptr, VisionColor, 0.0f, true, 0.95f);
}
