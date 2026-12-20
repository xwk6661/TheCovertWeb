// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Scene/CWVisualProbeSubsystem.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWBenchmarkRunner.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Combat/CWTargetingComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWTagMatcher.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWTextAssembler.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"
#include "Core/CWSaveManager.h"
#include "Core/CWHUD.h"
#include "Inventory/CWItemActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMeshActor.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Core/CWLog.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"


void UCWVisualProbeSubsystem::RunCombatVisualProbe(ACWGameModeBase* GM)
{
#if UE_BUILD_SHIPPING
	return;
#else
	if (!GM) { return; }

	UWorld* World = GM->GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!World || !PlayerChar)
	{
		UE_LOG(LogCW, Error, TEXT("[CombatProbe] 无法启动视觉探针：玩家角色缺失"));
		return;
	}

	// 1. 传送到假人正前方 220cm 并正对假人，确保飞踢姿态完整入画
	ACWNPCCharacter* Dummy = nullptr;
	for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
	{
		Dummy = *It;
		break;
	}
	if (Dummy)
	{
		const FVector DummyLoc = Dummy->GetActorLocation();
		FVector Dir = (DummyLoc - PlayerChar->GetActorLocation()).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector::ForwardVector;
		}
		const FVector Target = DummyLoc - Dir * 220.0f;
		PlayerChar->SetActorLocation(
			FVector(Target.X, Target.Y, PlayerChar->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		PlayerChar->SetActorRotation(FRotator(0.0f, Dir.Rotation().Yaw, 0.0f));
	}

	UE_LOG(LogCW, Warning, TEXT("[CombatProbe] 探针起点位置=%s 速度=%s"),
		*PlayerChar->GetActorLocation().ToCompactString(), *PlayerChar->GetVelocity().ToCompactString());

	// 侧视机位：把控制旋转偏转 90°，让镜头从侧面观察第三段飞踢，便于核验"腿是否真的踢出"
	if (PC)
	{
		PC->SetControlRotation(FRotator(-10.0f, PlayerChar->GetActorRotation().Yaw + 90.0f, 0.0f));
	}

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<ACWGameModeBase> WeakThis(GM);

	auto Snapshot = [WeakChar, WeakThis](const FString& Label)
	{
		if (!WeakChar.IsValid() || !WeakThis.IsValid())
		{
			return;
		}
		ACWCharacter* Char = WeakChar.Get();
		UCWCombatComponent* Combat = Char->GetCombatComponent();
		UE_LOG(LogCW, Warning, TEXT("[CombatProbe] %s | 位置=%s | 速度=%s | 状态=%d | 蒙太奇进度=%.2f"),
			*Label,
			*Char->GetActorLocation().ToCompactString(),
			*Char->GetVelocity().ToCompactString(),
			Combat ? (int32)Combat->CurrentCombatState : -1,
			Combat ? Combat->GetActiveAttackProgress() : -1.0f);
		FScreenshotRequest::RequestScreenshot(Label, false, false);
	};

	auto DoAttack = [WeakChar](const TCHAR* Tag)
	{
		if (!WeakChar.IsValid())
		{
			return;
		}
		UCWCombatComponent* Combat = WeakChar->GetCombatComponent();
		const bool bOk = Combat ? Combat->RequestLightAttack() : false;
		UE_LOG(LogCW, Warning, TEXT("[CombatProbe] %s 请求=轻击 结果=%s"), Tag, bOk ? TEXT("已出招") : TEXT("被拒绝"));
	};

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	// 2. 自动三段连招时间轴（每段点击间隔 0.55s，模拟正常玩家节奏）
	ScheduleAt(0.30f, [Snapshot]() { Snapshot(TEXT("Probe_00_Idle")); });
	ScheduleAt(0.50f, [DoAttack]() { DoAttack(TEXT("[1段]")); });
	ScheduleAt(0.80f, [Snapshot]() { Snapshot(TEXT("Probe_01_Light1_Mid")); });
	ScheduleAt(1.05f, [DoAttack]() { DoAttack(TEXT("[2段]")); });
	ScheduleAt(1.35f, [Snapshot]() { Snapshot(TEXT("Probe_02_Light2_Mid")); });
	ScheduleAt(1.60f, [DoAttack]() { DoAttack(TEXT("[3段]")); });
	ScheduleAt(1.85f, [Snapshot]() { Snapshot(TEXT("Probe_03_Kick_A")); });
	ScheduleAt(2.15f, [Snapshot]() { Snapshot(TEXT("Probe_04_Kick_B")); });
	ScheduleAt(2.45f, [Snapshot]() { Snapshot(TEXT("Probe_05_Kick_C")); });
	ScheduleAt(2.90f, [Snapshot]() { Snapshot(TEXT("Probe_06_After")); });

	// 3. 输入链路去重验证：注入一次真实鼠标左键事件，日志中应当只出现一行 "[Input] OnLeftClick 派发"
	ScheduleAt(3.40f, [WeakThis]()
	{
		if (!WeakThis.IsValid())
		{
			return;
		}
		UWorld* W = WeakThis->GetWorld();
		APlayerController* ProbePC = W ? W->GetFirstPlayerController() : nullptr;
		if (ProbePC)
		{
			UE_LOG(LogCW, Warning, TEXT("[CombatProbe] >>> 注入单次鼠标左键按下事件，请核对下方 OnLeftClick 派发次数（应为 1）"));
			ProbePC->InputKey(FInputKeyParams(EKeys::LeftMouseButton, IE_Pressed, 1.0, false));
			ProbePC->InputKey(FInputKeyParams(EKeys::LeftMouseButton, IE_Released, 0.0, false));
		}
	});
#endif // !UE_BUILD_SHIPPING
}


void UCWVisualProbeSubsystem::RunSandboxVisualProbe(ACWGameModeBase* GM)
{
#if UE_BUILD_SHIPPING
	return;
#else
	if (!GM) { return; }

	UWorld* World = GM->GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!World || !PlayerChar || !PC)
	{
		UE_LOG(LogCW, Error, TEXT("[SandboxProbe] 无法启动沙盒视觉探针：玩家或世界缺失"));
		return;
	}

	UE_LOG(LogCW, Warning, TEXT("[SandboxProbe] ================================================================"));
	UE_LOG(LogCW, Warning, TEXT("   STARTING SANDBOX VISUAL & INTERACTION MULTI-ANGLE PROBE"));
	UE_LOG(LogCW, Warning, TEXT("================================================================"));

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<APlayerController> WeakPC(PC);
	TWeakObjectPtr<ACWGameModeBase> WeakThis(GM);

	auto Snapshot = [](const FString& Label)
	{
		UE_LOG(LogCW, Warning, TEXT("[SandboxProbe] >>> 抓取视口渲染截图: %s"), *Label);
		FScreenshotRequest::RequestScreenshot(Label, false, false);
	};

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	// 0.8s: 场景全景初始视角 (从出生点眺望北门主街、哨卡与远景)
	ScheduleAt(0.8f, [WeakChar, WeakPC, Snapshot]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid()) return;
		WeakPC->SetControlRotation(FRotator(-4.0f, 90.0f, 0.0f));
		Snapshot(TEXT("Sandbox_01_SpawnOverview"));
	});

	// 2.0s: 传送至北门哨卡前方，正面聚焦【北门戒严告示牌】与要塞大门 (激活菱形角标与准星)
	ScheduleAt(2.0f, [WeakChar, WeakPC]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid()) return;
		WeakChar->SetActorLocation(FVector(190.0f, -2270.0f, 98.0f), false, nullptr, ETeleportType::TeleportPhysics);
		WeakPC->SetControlRotation(FRotator(-6.0f, 70.0f, 0.0f));
	});

	// 2.3s: 抓取告示牌与要塞大门截图 (避开传送瞬态动态模糊)
	ScheduleAt(2.3f, [Snapshot]()
	{
		Snapshot(TEXT("Sandbox_02_NoticeBoard_And_Gate"));
	});

	// 3.2s: 与北门守卫格雷格触发交互 -> 激活 0.35s 过肩特写运镜
	ScheduleAt(3.2f, [WeakChar, WeakPC, WeakThis]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) return;
		WeakChar->SetActorLocation(FVector(160.0f, -2040.0f, 98.0f), false, nullptr, ETeleportType::TeleportPhysics);
		WeakPC->SetControlRotation(FRotator(0.0f, 90.0f, 0.0f));

		for (TActorIterator<ACWNPCCharacter> It(WeakThis->GetWorld()); It; ++It)
		{
			if (It->RoleTags.Contains(FName(TEXT("Role.Authority"))) ||
				(It->SpecialStats && It->SpecialStats->RoleName == FName(TEXT("Faction.Guard"))))
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
				{
					HUD->OpenDialogue(*It);
				}
				break;
			}
		}
	});

	// 3.8s: 抓取过肩特写对话机位截图
	ScheduleAt(3.8f, [Snapshot]()
	{
		Snapshot(TEXT("Sandbox_03_Dialogue_OverTheShoulder"));
	});

	// 4.6s: 关闭对话机位，传送至东部暗巷
	ScheduleAt(4.6f, [WeakChar, WeakPC, WeakThis]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) return;
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseDialogue();
		}
		WeakChar->SetActorLocation(FVector(780.0f, -2560.0f, 98.0f), false, nullptr, ETeleportType::TeleportPhysics);
		WeakPC->SetControlRotation(FRotator(-8.0f, 40.0f, 0.0f));
	});

	// 4.95s: 抓取暗巷宝箱截图
	ScheduleAt(4.95f, [Snapshot]()
	{
		Snapshot(TEXT("Sandbox_04_AlleyChest"));
	});

	// 5.8s: 打开行囊面板 [I]
	ScheduleAt(5.8f, [WeakPC, WeakThis, Snapshot]()
	{
		if (!WeakPC.IsValid() || !WeakThis.IsValid()) return;
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->OpenInventory();
		}
		Snapshot(TEXT("Sandbox_05_Inventory_Widget"));
	});

	// 6.8s: 派发 Act.Gate.Open 广播，展示大门旋转开启因果响应
	ScheduleAt(6.8f, [WeakChar, WeakPC, WeakThis]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) return;
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseInventory();
		}
		WeakChar->SetActorLocation(FVector(0.0f, -2050.0f, 98.0f), false, nullptr, ETeleportType::TeleportPhysics);
		WeakPC->SetControlRotation(FRotator(4.0f, 90.0f, 0.0f));

		if (WeakThis->WorldSimulation)
		{
			FCWWorldEvent GateEvt;
			GateEvt.EventTag = FGameplayTag::RequestGameplayTag(TEXT("Act.Gate.Open"), false);
			GateEvt.InstigatorID = FName(TEXT("System"));
			WeakThis->WorldSimulation->OnWorldEventEmitted.Broadcast(GateEvt);
		}

		for (TActorIterator<ACWInteractableActor> It(WeakThis->GetWorld()); It; ++It)
		{
			if (It->InteractableType == ECWInteractableType::Gate)
			{
				It->TriggerOpenGate();
				break;
			}
		}
	});

	// 8.2s: 抓取大门开启状态截图 (双扇铁皮大门向外旋转展开)
	ScheduleAt(8.2f, [Snapshot]()
	{
		Snapshot(TEXT("Sandbox_06_Gate_Opened"));
	});

	// 8.7s: 传送至开阔主干道，机位侧后方聚焦玩家，触发进入潜行半蹲模式
	ScheduleAt(8.7f, [WeakChar, WeakPC, WeakThis]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) return;
		FVector TargetLoc = FVector(0.0f, -1450.0f, 98.0f);
		FHitResult GroundHit;
		FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(ProbeCrouchTeleport), true);
		if (WeakThis->GetWorld()->LineTraceSingleByChannel(GroundHit, TargetLoc + FVector(0.f, 0.f, 300.f), TargetLoc - FVector(0.f, 0.f, 800.f), ECC_WorldStatic, GroundParams))
		{
			TargetLoc.Z = GroundHit.ImpactPoint.Z + 96.0f;
		}
		WeakChar->SetActorLocation(TargetLoc, false, nullptr, ETeleportType::TeleportPhysics);
		WeakPC->SetControlRotation(FRotator(-8.0f, 70.0f, 0.0f));
		WeakChar->SetStealthMode(true);
	});

	// 9.4s: 抓取玩家半蹲静止待机截图 (MM_Standing_To_Crouch 播毕，进入 MM_Crouch_Idle)
	ScheduleAt(9.4f, [WeakChar, Snapshot]()
	{
		if (WeakChar.IsValid())
		{
			USkeletalMeshComponent* Mesh = WeakChar->GetMesh();
			FVector FootL = Mesh ? Mesh->GetSocketLocation(FName(TEXT("foot_l"))) : FVector::ZeroVector;
			FVector FootR = Mesh ? Mesh->GetSocketLocation(FName(TEXT("foot_r"))) : FVector::ZeroVector;
			FVector BallL = Mesh ? Mesh->GetSocketLocation(FName(TEXT("ball_l"))) : FVector::ZeroVector;
			FVector BallR = Mesh ? Mesh->GetSocketLocation(FName(TEXT("ball_r"))) : FVector::ZeroVector;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ProbeFootCheck), true);
			Params.AddIgnoredActor(WeakChar.Get());
			float FloorZ = 0.f;
			if (WeakChar->GetWorld()->LineTraceSingleByChannel(Hit, WeakChar->GetActorLocation() + FVector(0,0,50), WeakChar->GetActorLocation() - FVector(0,0,200), ECC_WorldStatic, Params))
			{
				FloorZ = Hit.ImpactPoint.Z;
			}
			UE_LOG(LogCW, Warning, TEXT("[FootProbe][CrouchIdle] ActorZ=%.2f | MeshRelZ=%.2f, MeshWorldZ=%.2f | BallL=%.2f BallR=%.2f (DeltaL=%.2f DeltaR=%.2f) | FootL=%.2f FootR=%.2f | FloorZ=%.2f"),
				WeakChar->GetActorLocation().Z, Mesh ? Mesh->GetRelativeLocation().Z : 0.f, Mesh ? Mesh->GetComponentLocation().Z : 0.f,
				BallL.Z, BallR.Z, BallL.Z - FloorZ, BallR.Z - FloorZ, FootL.Z, FootR.Z, FloorZ);
		}
		Snapshot(TEXT("Sandbox_07_Player_Crouch_Idle"));
	});

	// 9.7s: 模拟按住 W 键潜行前进 (触发真实的 CWCharacter::Tick W 键每帧输入与 CharacterMovement 加速，驱动 BS_Crouch_Locomotion)
	ScheduleAt(9.7f, [WeakPC]()
	{
		if (WeakPC.IsValid())
		{
			WeakPC->InputKey(FInputKeyParams(EKeys::W, IE_Pressed, 1.0, false));
		}
	});

	// 10.35s: 抓取玩家潜行移动行走截图 + 记录骨盆相对胶囊体水平偏移、实时速度与加速度
	ScheduleAt(10.35f, [WeakChar, Snapshot]()
	{
		if (WeakChar.IsValid() && WeakChar->GetMesh())
		{
			USkeletalMeshComponent* Mesh = WeakChar->GetMesh();
			FVector Pelvis = Mesh->GetSocketLocation(FName(TEXT("pelvis")));
			FVector ActorLoc = WeakChar->GetActorLocation();
			FVector BallL = Mesh->GetSocketLocation(FName(TEXT("ball_l")));
			FVector BallR = Mesh->GetSocketLocation(FName(TEXT("ball_r")));
			float PelvisHorizDist = FVector::Dist2D(Pelvis, ActorLoc);
			float Vel2D = WeakChar->GetVelocity().Size2D();
			float Accel2D = WeakChar->GetCharacterMovement() ? WeakChar->GetCharacterMovement()->GetCurrentAcceleration().Size2D() : 0.0f;
			UE_LOG(LogCW, Warning, TEXT("[FootProbe][CrouchWalk] Vel2D=%.1f Accel2D=%.1f | PelvisHorizOffset=%.2fcm | BallLZ=%.2f BallRZ=%.2f"),
				Vel2D, Accel2D, PelvisHorizDist, BallL.Z, BallR.Z);
		}
		Snapshot(TEXT("Sandbox_08_Player_Crouch_Walking"));
	});

	// 10.6s: 松开 W 键并停止潜行推移
	ScheduleAt(10.6f, [WeakChar, WeakPC]()
	{
		if (WeakPC.IsValid())
		{
			WeakPC->InputKey(FInputKeyParams(EKeys::W, IE_Released, 0.0, false));
		}
		if (WeakChar.IsValid() && WeakChar->GetCharacterMovement())
		{
			WeakChar->GetCharacterMovement()->StopMovementImmediately();
		}
	});

	// 10.8s: 恢复站立行走模式 (触发 MM_Crouch_To_Stand 起立过渡，锁定 WASD 0.52s)
	ScheduleAt(10.8f, [WeakChar]()
	{
		if (WeakChar.IsValid())
		{
			WeakChar->SetStealthMode(false);
		}
	});

	// 11.55s: 抓取玩家起立完成站立待机截图 (起立过渡已于 ~11.32s 完全播毕，回归自然呼吸 MM_Idle)
	ScheduleAt(11.55f, [WeakChar, Snapshot]()
	{
		if (WeakChar.IsValid())
		{
			USkeletalMeshComponent* Mesh = WeakChar->GetMesh();
			FVector FootL = Mesh ? Mesh->GetSocketLocation(FName(TEXT("foot_l"))) : FVector::ZeroVector;
			FVector FootR = Mesh ? Mesh->GetSocketLocation(FName(TEXT("foot_r"))) : FVector::ZeroVector;
			FVector BallL = Mesh ? Mesh->GetSocketLocation(FName(TEXT("ball_l"))) : FVector::ZeroVector;
			FVector BallR = Mesh ? Mesh->GetSocketLocation(FName(TEXT("ball_r"))) : FVector::ZeroVector;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ProbeFootCheckStand), true);
			Params.AddIgnoredActor(WeakChar.Get());
			float FloorZ = 0.f;
			if (WeakChar->GetWorld()->LineTraceSingleByChannel(Hit, WeakChar->GetActorLocation() + FVector(0,0,50), WeakChar->GetActorLocation() - FVector(0,0,200), ECC_WorldStatic, Params))
			{
				FloorZ = Hit.ImpactPoint.Z;
			}
			UE_LOG(LogCW, Warning, TEXT("[FootProbe][Stand] ActorZ=%.2f | MeshRelZ=%.2f, MeshWorldZ=%.2f | BallL=%.2f BallR=%.2f (DeltaL=%.2f DeltaR=%.2f) | FootL=%.2f FootR=%.2f | FloorZ=%.2f"),
				WeakChar->GetActorLocation().Z, Mesh ? Mesh->GetRelativeLocation().Z : 0.f, Mesh ? Mesh->GetComponentLocation().Z : 0.f,
				BallL.Z, BallR.Z, BallL.Z - FloorZ, BallR.Z - FloorZ, FootL.Z, FootR.Z, FloorZ);
		}
		Snapshot(TEXT("Sandbox_09_Player_Stand_Up"));
	});

	// 12.0s: 结束探针
	ScheduleAt(12.0f, []()
	{
		UE_LOG(LogCW, Warning, TEXT("[SandboxProbe] === 探针流程全部完成，全量 9 张关键机位截图已生成于 Saved/Screenshots/ ==="));
		if (FParse::Param(FCommandLine::Get(), TEXT("cwsandboxprobeexit")))
		{
			FGenericPlatformMisc::RequestExit(false);
		}
	});
#endif // !UE_BUILD_SHIPPING
}



void UCWVisualProbeSubsystem::RunScenarioVisualProbe(ACWGameModeBase* GM, const FString& ProbeTag)
{
#if UE_BUILD_SHIPPING
	return;
#else
	if (!GM) { return; }

	UWorld* World = GM->GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!World || !PC || !PlayerChar) { return; }

	if (GEngine) { GEngine->Exec(World, TEXT("DisableAllScreenMessages")); }

	if (ProbeTag.Equals(TEXT("BlackRiverTrade"), ESearchCase::IgnoreCase))
	{
		RunBlackRiverVisualProbe(GM);
		return;
	}

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<APlayerController> WeakPC(PC);
	TWeakObjectPtr<ACWGameModeBase> WeakThis(GM);
	const FString SafeTag = ProbeTag.IsEmpty() ? TEXT("Scenario") : ProbeTag;

	auto Snapshot = [SafeTag](const FString& Suffix)
	{
		const FString Label = FString::Printf(TEXT("%s_%s"), *SafeTag, *Suffix);
		UE_LOG(LogCW, Warning, TEXT("[ScenarioProbe] >>> Capture: %s"), *Label);
		FScreenshotRequest::RequestScreenshot(Label, false, false);
	};

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	ACameraActor* AerialCam = World->SpawnActor<ACameraActor>(FVector(600.0f, 0.0f, 1950.0f), FRotator(-84.0f, 0.0f, 0.0f));
	TWeakObjectPtr<ACameraActor> WeakCam(AerialCam);

	ScheduleAt(0.8f, [WeakChar, WeakPC]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid()) return;
		WeakPC->SetViewTarget(WeakChar.Get());
		WeakPC->SetControlRotation(FRotator(-6.0f, 0.0f, 0.0f));
	});
	ScheduleAt(1.35f, [Snapshot]() { Snapshot(TEXT("01_PlayerView")); });

	ScheduleAt(1.6f, [WeakPC, WeakCam]()
	{
		if (!WeakPC.IsValid() || !WeakCam.IsValid()) return;
		WeakCam->SetActorLocationAndRotation(FVector(600.0f, 0.0f, 2000.0f), FRotator(-86.0f, 0.0f, 0.0f));
		WeakPC->SetViewTarget(WeakCam.Get());
	});
	ScheduleAt(2.15f, [Snapshot]() { Snapshot(TEXT("02_TopDown_Overview")); });

	ScheduleAt(2.4f, [WeakPC, WeakCam]()
	{
		if (!WeakPC.IsValid() || !WeakCam.IsValid()) return;
		WeakCam->SetActorLocationAndRotation(FVector(70.0f, -940.0f, 760.0f), FRotator(-28.0f, 44.0f, 0.0f));
		WeakPC->SetViewTarget(WeakCam.Get());
	});
	ScheduleAt(2.95f, [Snapshot]() { Snapshot(TEXT("03_Lateral_Overview")); });

	ScheduleAt(3.4f, [WeakChar, WeakPC, WeakThis]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) return;
		WeakPC->SetViewTarget(WeakChar.Get());
		for (TActorIterator<ACWNPCCharacter> It(WeakThis->GetWorld()); It; ++It)
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
			{
				HUD->OpenDialogue(*It);
				break;
			}
		}
	});
	ScheduleAt(4.0f, [Snapshot]() { Snapshot(TEXT("04_Dialogue_UI")); });

	ScheduleAt(4.6f, [WeakPC, WeakThis]()
	{
		if (!WeakPC.IsValid() || !WeakThis.IsValid()) return;
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseDialogue();
			for (TActorIterator<ACWNPCCharacter> It(WeakThis->GetWorld()); It; ++It)
			{
				HUD->OpenPickpocketing(*It);
				HUD->SetPickpocketPlantMode(true);
				break;
			}
		}
	});
	ScheduleAt(5.2f, [Snapshot]() { Snapshot(TEXT("05_Pickpocket_UI")); });

	ScheduleAt(5.8f, [WeakCam]()
	{
		if (WeakCam.IsValid()) WeakCam->Destroy();
		UE_LOG(LogCW, Warning, TEXT("[ScenarioProbe] 所有多机位校准截图抓取完毕。"));
	});
	ScheduleAt(6.6f, []()
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("cwsceneprobeexit")))
		{
			FGenericPlatformMisc::RequestExit(false);
		}
	});
#endif // !UE_BUILD_SHIPPING
}


void UCWVisualProbeSubsystem::RunBlackRiverVisualProbe(ACWGameModeBase* GM)
{
#if UE_BUILD_SHIPPING
	return;
#else
	if (!GM) { return; }

	UWorld* World = GM->GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!World || !PC || !PlayerChar) { return; }

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<APlayerController> WeakPC(PC);
	TWeakObjectPtr<ACWGameModeBase> WeakThis(GM);

	auto Snapshot = [](const FString& Suffix, bool bShowUI = false)
	{
		const FString Label = FString::Printf(TEXT("BlackRiver_%s"), *Suffix);
		UE_LOG(LogCW, Warning, TEXT("[BlackRiverProbe] >>> Capture: %s (UI=%d)"), *Label, bShowUI ? 1 : 0);
		FScreenshotRequest::RequestScreenshot(Label, bShowUI, false);
	};

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	auto AimCamera = [WeakPC](ACameraActor* Cam, const FVector& Loc, const FRotator& Rot,
		float FieldOfView = 72.0f)
	{
		if (!WeakPC.IsValid() || !Cam) { return; }
		Cam->SetActorLocationAndRotation(Loc, Rot);
		if (UCameraComponent* CameraComponent = Cam->GetCameraComponent())
		{
			CameraComponent->SetProjectionMode(ECameraProjectionMode::Perspective);
			CameraComponent->SetFieldOfView(FieldOfView);
		}
		WeakPC->SetViewTarget(Cam);
	};

	ACameraActor* Camera = World->SpawnActor<ACameraActor>(FVector(0.0f, 100.0f, 2600.0f), FRotator(-89.0f, 0.0f, 0.0f));
	TWeakObjectPtr<ACameraActor> WeakCam(Camera);
	if (Camera && Camera->GetCameraComponent())
	{
		Camera->GetCameraComponent()->SetFieldOfView(72.0f);
	}

	ScheduleAt(0.8f, [WeakChar, WeakPC]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid()) { return; }
		WeakPC->SetViewTarget(WeakChar.Get());
		WeakPC->SetControlRotation(FRotator(-6.0f, 80.0f, 0.0f));
	});
	ScheduleAt(1.35f, [Snapshot]() { Snapshot(TEXT("01_PlayerStart")); });

	ScheduleAt(1.6f, [WeakCam, AimCamera]()
	{
		AimCamera(WeakCam.Get(), FVector(0.0f, 80.0f, 6000.0f), FRotator(-89.0f, 0.0f, 0.0f), 68.0f);
		if (ACameraActor* Cam = WeakCam.Get())
		{
			if (UCameraComponent* CameraComponent = Cam->GetCameraComponent())
			{
				CameraComponent->SetProjectionMode(ECameraProjectionMode::Orthographic);
				CameraComponent->SetOrthoWidth(15000.0f);
			}
		}
	});
	ScheduleAt(2.15f, [Snapshot]() { Snapshot(TEXT("02_TopDown_Overview")); });

	ScheduleAt(2.4f, [WeakCam, AimCamera]()
	{
		AimCamera(WeakCam.Get(), FVector(2300.0f, 3850.0f, 880.0f), FRotator(-14.0f, -160.0f, 0.0f), 72.0f);
	});
	ScheduleAt(2.95f, [Snapshot]() { Snapshot(TEXT("03_LordCheckpoint")); });

	ScheduleAt(3.2f, [WeakCam, AimCamera]()
	{
		AimCamera(WeakCam.Get(), FVector(2100.0f, -850.0f, 740.0f), FRotator(-10.0f, 90.0f, 0.0f), 72.0f);
	});
	ScheduleAt(3.75f, [Snapshot]() { Snapshot(TEXT("04_CaravanCamp")); });

	ScheduleAt(4.0f, [WeakCam, AimCamera]()
	{
		AimCamera(WeakCam.Get(), FVector(-2100.0f, 1300.0f, 430.0f), FRotator(-14.0f, -90.0f, 0.0f), 72.0f);
	});
	ScheduleAt(4.55f, [Snapshot]() { Snapshot(TEXT("05_HerbalistShed")); });

	ScheduleAt(4.8f, [WeakCam, AimCamera]()
	{
		AimCamera(WeakCam.Get(), FVector(0.0f, -1300.0f, 1000.0f), FRotator(-24.0f, -75.0f, 0.0f), 74.0f);
	});
	ScheduleAt(5.35f, [Snapshot]() { Snapshot(TEXT("06_RiverDock")); });

	ScheduleAt(5.6f, [WeakCam, AimCamera]()
	{
		AimCamera(WeakCam.Get(), FVector(0.0f, -1480.0f, 720.0f), FRotator(-13.0f, 90.0f, 0.0f), 72.0f);
	});
	ScheduleAt(6.15f, [Snapshot]() { Snapshot(TEXT("07_MarketApproach")); });

	ScheduleAt(6.4f, [WeakChar, WeakPC, WeakThis]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) { return; }
		WeakPC->SetViewTarget(WeakChar.Get());
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			for (TActorIterator<ACWNPCCharacter> It(WeakThis->GetWorld()); It; ++It)
			{
				if (It->NPCID == FName(TEXT("NPC_InnkeeperToma")))
				{
					HUD->OpenDialogue(*It);
					break;
				}
			}
		}
	});
	// Complete the typewriter shortly after open so the probe records the full reply and choice cards.
	ScheduleAt(6.62f, [WeakPC]()
	{
		if (!WeakPC.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->SkipDialogueTypewriter();
		}
	});
	ScheduleAt(7.25f, [Snapshot]() { Snapshot(TEXT("08_Dialogue_UI"), true); });

	// 09~11：2D 素材接入后的三块高频窗口（行囊 / 角色档案 / 暂停菜单），
	// 用于逐屏核对九宫格边框、槽位与按钮皮肤是否变形或缺边。
	ScheduleAt(7.55f, [WeakPC]()
	{
		if (!WeakPC.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseDialogue();
			HUD->OpenInventory();
		}
	});
	ScheduleAt(7.95f, [Snapshot]() { Snapshot(TEXT("09_Inventory_UI"), true); });

	ScheduleAt(8.25f, [WeakPC]()
	{
		if (!WeakPC.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseInventory();
			HUD->OpenCharacterSheet();
		}
	});
	ScheduleAt(8.75f, [Snapshot]() { Snapshot(TEXT("10_CharacterSheet_UI"), true); });

	ScheduleAt(8.95f, [WeakPC]()
	{
		if (!WeakPC.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseCharacterSheet();
			HUD->OpenQuestLog();
		}
	});
	ScheduleAt(9.35f, [Snapshot]() { Snapshot(TEXT("11_QuestLog_UI"), true); });

	ScheduleAt(9.55f, [WeakPC]()
	{
		if (!WeakPC.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseQuestLog();
			HUD->OpenMap();
		}
	});
	ScheduleAt(9.95f, [Snapshot]() { Snapshot(TEXT("12_Map_UI"), true); });

	ScheduleAt(10.15f, [WeakPC]()
	{
		if (!WeakPC.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->CloseMap();
			HUD->OpenPauseMenu();
		}
	});
	ScheduleAt(10.65f, [Snapshot]() { Snapshot(TEXT("13_PauseMenu_UI"), true); });

	ScheduleAt(11.3f, [WeakCam, WeakWorld = TWeakObjectPtr<UWorld>(World)]()
	{
		if (WeakCam.IsValid()) { WeakCam->Destroy(); }
		if (UWorld* LiveWorld = WeakWorld.Get())
		{
			static const TCHAR* ExpectedNPCs[] = {
				TEXT("NPC_CaptainVance"), TEXT("NPC_MerchantOrin"), TEXT("NPC_HerbalistSera"),
				TEXT("NPC_SmugglerRolf"), TEXT("NPC_DockBossMaren"), TEXT("NPC_GuardBram"),
				TEXT("NPC_ClerkHale"), TEXT("NPC_CaravanPorter"), TEXT("NPC_CaravanGuard"),
				TEXT("NPC_ApprenticeLina"), TEXT("NPC_DockLookout"), TEXT("NPC_InnkeeperToma")
			};
			TSet<FName> FoundNPCs;
			int32 FallenNPCs = 0;
			for (TActorIterator<ACWNPCCharacter> It(LiveWorld); It; ++It)
			{
				FoundNPCs.Add((*It)->NPCID);
				if ((*It)->GetActorLocation().Z < -500.0f) { ++FallenNPCs; }
			}
			int32 MissingNPCs = 0;
			for (const TCHAR* Name : ExpectedNPCs)
			{
				if (!FoundNPCs.Contains(FName(Name))) { ++MissingNPCs; }
			}
			const bool bProbePass = (MissingNPCs == 0 && FallenNPCs == 0);
			const FString SavedDir = FPaths::ProjectSavedDir() / TEXT("TheCovertWeb");
			IFileManager::Get().MakeDirectory(*SavedDir, true);
			const FString ProbeJson = FString::Printf(
				TEXT("{\n  \"Probe\": \"BlackRiverTrade\",\n  \"Status\": \"%s\",\n  \"FoundNPCs\": %d,\n  \"MissingNPCs\": %d,\n  \"FallenNPCs\": %d\n}\n"),
				bProbePass ? TEXT("PASS") : TEXT("FAIL"),
				FoundNPCs.Num(),
				MissingNPCs,
				FallenNPCs);
			FFileHelper::SaveStringToFile(ProbeJson, *(SavedDir / TEXT("Probe_BlackRiver_Summary.json")));
			UE_LOG(LogCW, Warning, TEXT("[BlackRiverProbe] 场景检查 %s (FoundNPCs=%d, Missing=%d, Fallen=%d)"),
				bProbePass ? TEXT("PASS") : TEXT("FAIL"), FoundNPCs.Num(), MissingNPCs, FallenNPCs);
		}
		UE_LOG(LogCW, Warning, TEXT("[BlackRiverProbe] 13 机位校准截图抓取完毕 (Saved/Screenshots/WindowsEditor/BlackRiver_*.png)。"));
		if (FParse::Param(FCommandLine::Get(), TEXT("cwsceneprobeexit")))
		{
			FGenericPlatformMisc::RequestExit(false);
		}
	});
#endif // !UE_BUILD_SHIPPING
}


void UCWVisualProbeSubsystem::RunMinimalVisualProbe(ACWGameModeBase* GM)
{
#if UE_BUILD_SHIPPING
	return;
#else
	if (!GM) { return; }

	UWorld* World = GM->GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!World || !PC || !PlayerChar)
	{
		UE_LOG(LogCW, Warning, TEXT("[MinimalProbe] 玩家尚未就绪，跳过探针。"));
		return;
	}

	if (GEngine)
	{
		GEngine->Exec(World, TEXT("DisableAllScreenMessages"));
	}

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<APlayerController> WeakPC(PC);

	auto Snapshot = [](const FString& Label)
	{
		UE_LOG(LogCW, Warning, TEXT("[MinimalProbe] >>> Capture: %s"), *Label);
		FScreenshotRequest::RequestScreenshot(Label, false, false);
	};

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	auto StandInFrontOf = [WeakChar, WeakPC](const FVector& TargetLocation, float Distance, float HeightOffset)
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid())
		{
			return;
		}
		const FVector From = TargetLocation + FVector(0.0f, -Distance, HeightOffset);
		WeakChar->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
		const FRotator LookAt = (TargetLocation - From).Rotation();
		WeakPC->SetControlRotation(FRotator(0.0f, LookAt.Yaw, 0.0f));
	};

	// 01：出生点默认视角（验证数据装配的地面与两名 NPC 是否按坐标落位）
	ScheduleAt(0.9f, [Snapshot]() { Snapshot(TEXT("Minimal_01_Spawn")); });

	// 02：走到上锁工具箱前（验证道具与交互提示由 JSON 驱动生成）
	ScheduleAt(2.4f, [World, Snapshot, StandInFrontOf]()
	{
		for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
		{
			if ((*It)->InteractableID == FName(TEXT("Chest_Min_Locked")))
			{
				StandInFrontOf((*It)->GetActorLocation(), 230.0f, 100.0f);
				break;
			}
		}
		Snapshot(TEXT("Minimal_02_LockedChest"));
	});

	// 03：面向授权 NPC（验证动作白名单与对话脚本均由数据注入）
	ScheduleAt(4.0f, [World, Snapshot, StandInFrontOf]()
	{
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if ((*It)->NPCID == FName(TEXT("NPC_Min_Steward")))
			{
				StandInFrontOf((*It)->GetActorLocation(), 240.0f, 0.0f);
				break;
			}
		}
		Snapshot(TEXT("Minimal_03_Steward"));
	});

	ScheduleAt(5.4f, []()
	{
		UE_LOG(LogCW, Warning, TEXT("[MinimalProbe] 三机位截图抓取完毕。"));
		if (FParse::Param(FCommandLine::Get(), TEXT("cwminimalprobeexit")))
		{
			FPlatformMisc::RequestExit(false);
		}
	});
#endif // !UE_BUILD_SHIPPING
}
