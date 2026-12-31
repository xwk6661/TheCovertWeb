// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Scene/CWVisualProbeSubsystem.h"
#include "Simulation/CWContentRegistrySubsystem.h"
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
#include "TheCovertWebDevModule.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"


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
		UE_LOG(LogCWDev, Error, TEXT("[CombatProbe] 无法启动视觉探针：玩家角色缺失"));
		return;
	}

	// 1. 传送到对手正前方近身距离（150cm）并面向对手，便于实拍受击闪烁、前摇预警、敌方血条与连招飞踢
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
		const FVector Target = DummyLoc - Dir * 150.0f;
		PlayerChar->SetActorLocation(
			FVector(Target.X, Target.Y, PlayerChar->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		PlayerChar->SetActorRotation(FRotator(0.0f, Dir.Rotation().Yaw, 0.0f));
		Dummy->SetActorRotation(FRotator(0.0f, (-Dir).Rotation().Yaw, 0.0f));
	}

	UE_LOG(LogCWDev, Warning, TEXT("[CombatProbe] 探针起点位置=%s 速度=%s"),
		*PlayerChar->GetActorLocation().ToCompactString(), *PlayerChar->GetVelocity().ToCompactString());

	// 动作电影 3/4 侧面越肩机位：避开玩家背部遮挡，同时完整展示双方轮廓、前摇/受击闪色、敌方血条与飘字反馈
	if (PC)
	{
		PC->SetControlRotation(FRotator(-10.0f, PlayerChar->GetActorRotation().Yaw + 46.0f, 0.0f));
	}

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<ACWNPCCharacter> WeakDummy(Dummy);
	TWeakObjectPtr<APlayerController> WeakPC(PC);
	TWeakObjectPtr<ACWGameModeBase> WeakThis(GM);
	const bool bAutoExit = FParse::Param(FCommandLine::Get(), TEXT("cwcombatprobeexit"));
	const bool bKickProbe = FParse::Param(FCommandLine::Get(), TEXT("cwkickprobe"));

	if (bKickProbe)
	{
		if (Dummy)
		{
			Dummy->SetActorLocation(PlayerChar->GetActorLocation() + PlayerChar->GetActorRightVector() * 800.0f, false, nullptr, ETeleportType::TeleportPhysics);
			if (ACWAIController* AI = Dummy->GetCWAIController())
			{
				AI->StopMovement();
				AI->SetActorTickEnabled(false);
			}
		}
		if (PC)
		{
			PC->SetControlRotation(FRotator(-6.0f, PlayerChar->GetActorRotation().Yaw + 90.0f, 0.0f));
		}
		TSharedPtr<FVector> KickStartPos = MakeShared<FVector>(FVector::ZeroVector);
		auto KickSnap = [WeakChar, KickStartPos](const FString& Label)
		{
			if (!WeakChar.IsValid()) { return; }
			ACWCharacter* C = WeakChar.Get();
			UCWCombatComponent* Combat = C->GetCombatComponent();
			USkeletalMeshComponent* Mesh = C->GetMesh();
			const FVector Loc = C->GetActorLocation();
			const float FootRZ = (Mesh && Mesh->DoesSocketExist(TEXT("foot_r"))) ? (Mesh->GetSocketLocation(TEXT("foot_r")).Z - Loc.Z + 96.0f) : -1.0f;
			const float DeltaFwd = FVector::DotProduct(Loc - *KickStartPos, C->GetActorForwardVector());
			UE_LOG(LogCWDev, Warning, TEXT("[KickProbe] %s | FwdDelta=%.1fcm | FootRZ=%.1fcm | State=%d | Prog=%.2f | Z=%.2f"),
				*Label, DeltaFwd, FootRZ, Combat ? (int32)Combat->CurrentCombatState : -1,
				Combat ? Combat->GetActiveAttackProgress() : -1.0f, Loc.Z);
			FScreenshotRequest::RequestScreenshot(Label, false, false);
		};
		auto ScheduleKick = [World](float Delay, TFunction<void()> Fn)
		{
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
		};
		// 推进至第 3 段踢腿（CurrentComboIndex = 2）并记录起手前后的纯侧视帧
		ScheduleKick(0.40f, [WeakChar, KickStartPos]()
		{
			if (!WeakChar.IsValid()) { return; }
			if (UCWCombatComponent* C = WeakChar->GetCombatComponent())
			{
				C->CurrentComboIndex = 2;
				*KickStartPos = WeakChar->GetActorLocation();
				const bool bOk = C->RequestLightAttack();
				UE_LOG(LogCWDev, Warning, TEXT("[KickProbe] 触发第3段踢腿 Result=%d Start=%s"), bOk ? 1 : 0, *KickStartPos->ToCompactString());
			}
		});
		ScheduleKick(0.42f, [KickSnap]() { KickSnap(TEXT("Kick_00_Start")); });
		ScheduleKick(0.60f, [KickSnap]() { KickSnap(TEXT("Kick_01_Raise")); });
		ScheduleKick(0.78f, [KickSnap]() { KickSnap(TEXT("Kick_02_Peak")); });
		ScheduleKick(0.90f, [KickSnap]() { KickSnap(TEXT("Kick_03_Hold")); });
		ScheduleKick(1.04f, [KickSnap]() { KickSnap(TEXT("Kick_04_Drop")); });
		ScheduleKick(1.22f, [KickSnap]() { KickSnap(TEXT("Kick_05_Land")); });
		ScheduleKick(1.50f, [KickSnap, bAutoExit]()
		{
			KickSnap(TEXT("Kick_06_Idle"));
			if (bAutoExit) { FPlatformMisc::RequestExit(false); }
		});
		return;
	}

	auto Snapshot = [WeakChar, WeakDummy, WeakThis](const FString& Label)
	{
		if (!WeakChar.IsValid() || !WeakThis.IsValid())
		{
			return;
		}
		ACWCharacter* Char = WeakChar.Get();
		UCWCombatComponent* Combat = Char->GetCombatComponent();
		const float DummyHP = (WeakDummy.IsValid() && WeakDummy->SpecialStats) ? WeakDummy->SpecialStats->CurrentHealth : -1.0f;
		UE_LOG(LogCWDev, Warning, TEXT("[CombatProbe] %s | 位置=%s | 状态=%d | 蒙太奇进度=%.2f | 敌方HP=%.0f"),
			*Label,
			*Char->GetActorLocation().ToCompactString(),
			Combat ? (int32)Combat->CurrentCombatState : -1,
			Combat ? Combat->GetActiveAttackProgress() : -1.0f,
			DummyHP);
		FScreenshotRequest::RequestScreenshot(Label, true, false);
	};

	auto DoAttack = [WeakChar, WeakDummy](const TCHAR* Tag)
	{
		if (!WeakChar.IsValid())
		{
			return;
		}
		if (WeakDummy.IsValid())
		{
			const FVector ToDummy = (WeakDummy->GetActorLocation() - WeakChar->GetActorLocation()).GetSafeNormal2D();
			if (!ToDummy.IsNearlyZero())
			{
				WeakChar->SetActorRotation(FRotator(0.0f, ToDummy.Rotation().Yaw, 0.0f));
			}
		}
		UCWCombatComponent* Combat = WeakChar->GetCombatComponent();
		const bool bOk = Combat ? Combat->RequestLightAttack() : false;
		UE_LOG(LogCWDev, Warning, TEXT("[CombatProbe] %s 请求=轻击 结果=%s"), Tag, bOk ? TEXT("已出招") : TEXT("被拒绝"));
	};

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	// 2. 自动展示时间轴：待命 -> 敌方前摇预警 -> 1段命中红闪与飘字 -> 2段连击 -> 侧视飞踢终结技 -> 破防金光脉冲 -> 收尾
	ScheduleAt(0.35f, [Snapshot, WeakChar, WeakDummy, WeakPC]()
	{
		if (WeakChar.IsValid() && WeakDummy.IsValid())
		{
			if (WeakChar->TargetingComponent && !WeakChar->TargetingComponent->IsLockedOn())
			{
				WeakChar->TargetingComponent->ToggleLockOn();
			}
			if (WeakPC.IsValid())
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
				{
					HUD->RecordCombatTarget(WeakDummy.Get());
				}
			}
		}
		Snapshot(TEXT("Probe_00_Idle"));
	});

	ScheduleAt(0.65f, [WeakDummy]()
	{
		if (WeakDummy.IsValid())
		{
			WeakDummy->SetBodyTelegraphTint(FLinearColor(1.0f, 0.56f, 0.05f), true);
		}
	});
	ScheduleAt(0.75f, [Snapshot]() { Snapshot(TEXT("Probe_01_EnemyWindup")); });
	ScheduleAt(0.85f, [WeakDummy, DoAttack]()
	{
		if (WeakDummy.IsValid())
		{
			WeakDummy->SetBodyTelegraphTint(FLinearColor::White, false);
		}
		DoAttack(TEXT("[1段]"));
	});
	ScheduleAt(1.12f, [WeakChar, WeakDummy, WeakPC]()
	{
		if (WeakDummy.IsValid() && WeakChar.IsValid() && WeakPC.IsValid())
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
			{
				HUD->ShowHitMarker();
				HUD->RecordCombatTarget(WeakDummy.Get());
			}
			WeakDummy->TriggerBodyVisualFlash(FLinearColor(1.0f, 0.12f, 0.10f), 0.22f);
		}
	});
	ScheduleAt(1.16f, [Snapshot]() { Snapshot(TEXT("Probe_02_HitFlash_Combo1")); });
	ScheduleAt(1.42f, [DoAttack]() { DoAttack(TEXT("[2段]")); });
	ScheduleAt(1.72f, [Snapshot]() { Snapshot(TEXT("Probe_03_Combo2_Mid")); });
	ScheduleAt(1.98f, [DoAttack, WeakPC, WeakChar]()
	{
		if (WeakPC.IsValid() && WeakChar.IsValid())
		{
			WeakPC->SetControlRotation(FRotator(-10.0f, WeakChar->GetActorRotation().Yaw + 75.0f, 0.0f));
		}
		DoAttack(TEXT("[3段]"));
	});
	ScheduleAt(2.35f, [Snapshot]() { Snapshot(TEXT("Probe_04_Kick_Finisher")); });
	ScheduleAt(2.78f, [WeakDummy, WeakChar, WeakPC]()
	{
		if (WeakDummy.IsValid() && WeakChar.IsValid())
		{
			WeakDummy->OnPoiseBreak(WeakChar.Get());
			if (WeakPC.IsValid())
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
				{
					HUD->ShowHitMarker();
					HUD->AddCombatCallout(TEXT("破防!"), FLinearColor(1.0f, 0.85f, 0.16f), WeakDummy->GetActorLocation() + FVector(0.f, 0.f, 65.f), true);
				}
			}
		}
	});
	ScheduleAt(2.85f, [Snapshot]() { Snapshot(TEXT("Probe_05_ParryBreak_Flash")); });
	ScheduleAt(3.25f, [Snapshot]() { Snapshot(TEXT("Probe_06_After")); });

	// 3. 输入链路去重验证：注入一次真实鼠标左键事件，日志中应当只出现一行 "[Input] OnLeftClick 派发"
	ScheduleAt(3.60f, [WeakThis, bAutoExit]()
	{
		if (!WeakThis.IsValid())
		{
			return;
		}
		UWorld* W = WeakThis->GetWorld();
		APlayerController* ProbePC = W ? W->GetFirstPlayerController() : nullptr;
		if (ProbePC)
		{
			UE_LOG(LogCWDev, Warning, TEXT("[CombatProbe] >>> 注入单次鼠标左键按下事件，请核对下方 OnLeftClick 派发次数（应为 1）"));
			FInputKeyEventArgs PressArgs = FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.0f, 0);
			PressArgs.DeltaTime = 1.0f / 60.0f;
			ProbePC->InputKey(PressArgs);
			FInputKeyEventArgs ReleaseArgs = FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.0f, 0);
			ReleaseArgs.DeltaTime = 1.0f / 60.0f;
			ProbePC->InputKey(ReleaseArgs);
		}
		if (bAutoExit && W)
		{
			FTimerHandle ExitHandle;
			W->GetTimerManager().SetTimer(ExitHandle, [W]()
			{
				UE_LOG(LogCWDev, Warning, TEXT("[CombatProbe] -cwcombatprobeexit 生效，探针截图完成，正在退出。"));
				FPlatformMisc::RequestExit(false);
			}, 0.8f, false);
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
		UE_LOG(LogCWDev, Error, TEXT("[SandboxProbe] 无法启动沙盒视觉探针：玩家或世界缺失"));
		return;
	}

	UE_LOG(LogCWDev, Warning, TEXT("[SandboxProbe] ================================================================"));
	UE_LOG(LogCWDev, Warning, TEXT("   STARTING SANDBOX VISUAL & INTERACTION MULTI-ANGLE PROBE"));
	UE_LOG(LogCWDev, Warning, TEXT("================================================================"));

	TWeakObjectPtr<ACWCharacter> WeakChar(PlayerChar);
	TWeakObjectPtr<APlayerController> WeakPC(PC);
	TWeakObjectPtr<ACWGameModeBase> WeakThis(GM);

	auto Snapshot = [](const FString& Label)
	{
		UE_LOG(LogCWDev, Warning, TEXT("[SandboxProbe] >>> 抓取视口渲染截图: %s"), *Label);
		FScreenshotRequest::RequestScreenshot(Label, true, false);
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
			UE_LOG(LogCWDev, Warning, TEXT("[FootProbe][CrouchIdle] ActorZ=%.2f | MeshRelZ=%.2f, MeshWorldZ=%.2f | BallL=%.2f BallR=%.2f (DeltaL=%.2f DeltaR=%.2f) | FootL=%.2f FootR=%.2f | FloorZ=%.2f"),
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
			FInputKeyEventArgs WPressArgs = FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.0f, 0);
			WPressArgs.DeltaTime = 1.0f / 60.0f;
			WeakPC->InputKey(WPressArgs);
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
			UE_LOG(LogCWDev, Warning, TEXT("[FootProbe][CrouchWalk] Vel2D=%.1f Accel2D=%.1f | PelvisHorizOffset=%.2fcm | BallLZ=%.2f BallRZ=%.2f"),
				Vel2D, Accel2D, PelvisHorizDist, BallL.Z, BallR.Z);
		}
		Snapshot(TEXT("Sandbox_08_Player_Crouch_Walking"));
	});

	// 10.6s: 松开 W 键并停止潜行推移
	ScheduleAt(10.6f, [WeakChar, WeakPC]()
	{
		if (WeakPC.IsValid())
		{
			FInputKeyEventArgs WReleaseArgs = FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.0f, 0);
			WReleaseArgs.DeltaTime = 1.0f / 60.0f;
			WeakPC->InputKey(WReleaseArgs);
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
			UE_LOG(LogCWDev, Warning, TEXT("[FootProbe][Stand] ActorZ=%.2f | MeshRelZ=%.2f, MeshWorldZ=%.2f | BallL=%.2f BallR=%.2f (DeltaL=%.2f DeltaR=%.2f) | FootL=%.2f FootR=%.2f | FloorZ=%.2f"),
				WeakChar->GetActorLocation().Z, Mesh ? Mesh->GetRelativeLocation().Z : 0.f, Mesh ? Mesh->GetComponentLocation().Z : 0.f,
				BallL.Z, BallR.Z, BallL.Z - FloorZ, BallR.Z - FloorZ, FootL.Z, FootR.Z, FloorZ);
		}
		Snapshot(TEXT("Sandbox_09_Player_Stand_Up"));
	});

	// 12.0s: 结束探针
	ScheduleAt(12.0f, []()
	{
		UE_LOG(LogCWDev, Warning, TEXT("[SandboxProbe] === 探针流程全部完成，全量 9 张关键机位截图已生成于 Saved/Screenshots/ ==="));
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
		UE_LOG(LogCWDev, Warning, TEXT("[ScenarioProbe] >>> Capture: %s"), *Label);
		FScreenshotRequest::RequestScreenshot(Label, true, false);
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
		UE_LOG(LogCWDev, Warning, TEXT("[ScenarioProbe] 所有多机位校准截图抓取完毕。"));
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
		UE_LOG(LogCWDev, Warning, TEXT("[BlackRiverProbe] >>> Capture: %s (UI=%d)"), *Label, bShowUI ? 1 : 0);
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

	// 可选数据驱动多机位探针：-cwprobejson=<json_path> 时按 JSON 数组批量抓取自定义视角，不破坏默认 14 机位探针
	FString ProbeJsonPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("cwprobejson="), ProbeJsonPath) && !ProbeJsonPath.IsEmpty())
	{
		ProbeJsonPath.TrimQuotesInline();
		if (FPaths::IsRelative(ProbeJsonPath))
		{
			ProbeJsonPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / ProbeJsonPath);
		}
		FString RawJson;
		TArray<TSharedPtr<FJsonValue>> ShotValues;
		if (FFileHelper::LoadFileToString(RawJson, *ProbeJsonPath))
		{
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
			FJsonSerializer::Deserialize(Reader, ShotValues);
		}
		if (ShotValues.Num() > 0)
		{
			if (GEngine)
			{
				GEngine->Exec(World, TEXT("DisableAllScreenMessages"));
			}
			float CurrentTime = 0.8f;
			int32 ScheduledCount = 0;
			for (const TSharedPtr<FJsonValue>& Val : ShotValues)
			{
				const TSharedPtr<FJsonObject> Obj = Val.IsValid() ? Val->AsObject() : nullptr;
				if (!Obj.IsValid()) { continue; }
				FString ShotName;
				if (!Obj->TryGetStringField(TEXT("name"), ShotName) || ShotName.IsEmpty()) { continue; }
				const TArray<TSharedPtr<FJsonValue>>* LocArr = nullptr;
				if (!Obj->TryGetArrayField(TEXT("location"), LocArr) || !LocArr || LocArr->Num() < 3) { continue; }
				const FVector CamLoc(
					(*LocArr)[0]->AsNumber(),
					(*LocArr)[1]->AsNumber(),
					(*LocArr)[2]->AsNumber());
				FRotator CamRot = FRotator::ZeroRotator;
				const TArray<TSharedPtr<FJsonValue>>* LookArr = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* RotArr = nullptr;
				if (Obj->TryGetArrayField(TEXT("look_at"), LookArr) && LookArr && LookArr->Num() >= 3)
				{
					const FVector TargetLoc(
						(*LookArr)[0]->AsNumber(),
						(*LookArr)[1]->AsNumber(),
						(*LookArr)[2]->AsNumber());
					CamRot = (TargetLoc - CamLoc).Rotation();
				}
				else if (Obj->TryGetArrayField(TEXT("rotation"), RotArr) && RotArr && RotArr->Num() >= 3)
				{
					CamRot = FRotator((*RotArr)[0]->AsNumber(), (*RotArr)[1]->AsNumber(), (*RotArr)[2]->AsNumber());
				}
				double Fov = 74.0;
				Obj->TryGetNumberField(TEXT("fov"), Fov);
				double OrthoWidth = 0.0;
				Obj->TryGetNumberField(TEXT("ortho_width"), OrthoWidth);
				bool bShowUI = false;
				Obj->TryGetBoolField(TEXT("show_ui"), bShowUI);
				bool bHidePlayer = true;
				Obj->TryGetBoolField(TEXT("hide_player"), bHidePlayer);

				ScheduleAt(CurrentTime, [WeakCam, WeakChar, AimCamera, CamLoc, CamRot, Fov, OrthoWidth, bHidePlayer]()
				{
					if (WeakChar.IsValid())
					{
						WeakChar->SetActorHiddenInGame(bHidePlayer);
					}
					AimCamera(WeakCam.Get(), CamLoc, CamRot, static_cast<float>(Fov));
					if (OrthoWidth > 1.0 && WeakCam.IsValid() && WeakCam->GetCameraComponent())
					{
						WeakCam->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
						WeakCam->GetCameraComponent()->SetOrthoWidth(static_cast<float>(OrthoWidth));
					}
				});
				ScheduleAt(CurrentTime + 0.28f, [ShotName, bShowUI]()
				{
					UE_LOG(LogCWDev, Warning, TEXT("[CustomProbe] >>> Capture: %s"), *ShotName);
					FScreenshotRequest::RequestScreenshot(ShotName, bShowUI, false);
				});
				CurrentTime += 0.45f;
				++ScheduledCount;
			}
			ScheduleAt(CurrentTime + 0.6f, [WeakCam, WeakChar, ScheduledCount]()
			{
				if (WeakChar.IsValid()) { WeakChar->SetActorHiddenInGame(false); }
				if (WeakCam.IsValid()) { WeakCam->Destroy(); }
				UE_LOG(LogCWDev, Warning, TEXT("[CustomProbe] 已完成 %d 机位自定义探针抓取。"), ScheduledCount);
				if (FParse::Param(FCommandLine::Get(), TEXT("cwsceneprobeexit")))
				{
					FGenericPlatformMisc::RequestExit(false);
				}
			});
			return;
		}
		else
		{
			UE_LOG(LogCWDev, Error, TEXT("[CustomProbe] 无法解析探针配置文件: %s"), *ProbeJsonPath);
		}
	}

	ScheduleAt(0.8f, [WeakChar, WeakPC]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid()) { return; }
		WeakPC->SetViewTarget(WeakChar.Get());
		WeakPC->SetControlRotation(FRotator(-6.0f, 80.0f, 0.0f));
	});
	ScheduleAt(1.35f, [Snapshot]() { Snapshot(TEXT("01_PlayerStart"), true); });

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
					const FVector TomaLoc = It->GetActorLocation();
					FVector FrontDir = It->GetActorForwardVector().GetSafeNormal2D();
					if (FrontDir.IsNearlyZero()) { FrontDir = FVector::ForwardVector; }
					const FVector TalkSpot = TomaLoc + FrontDir * 175.0f;
					WeakChar->SetActorLocation(FVector(TalkSpot.X, TalkSpot.Y, TomaLoc.Z), false, nullptr, ETeleportType::TeleportPhysics);
					WeakChar->SetActorRotation((-FrontDir).Rotation());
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

	// 14: 黑河商路实时贴地战斗校验（关闭菜单 -> 切至守卫近身 -> 三段连招 + 采样 Z 与 MovementMode，验证无离地浮空）
	TSharedPtr<TWeakObjectPtr<ACWNPCCharacter>> ProbeGuard = MakeShared<TWeakObjectPtr<ACWNPCCharacter>>();
	ScheduleAt(10.90f, [WeakChar, WeakPC, WeakThis, ProbeGuard]()
	{
		if (!WeakChar.IsValid() || !WeakPC.IsValid() || !WeakThis.IsValid()) { return; }
		if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
		{
			HUD->ClosePauseMenu();
		}
		WeakPC->SetViewTarget(WeakChar.Get());
		for (TActorIterator<ACWNPCCharacter> It(WeakThis->GetWorld()); It; ++It)
		{
			if (!It->IsDead() && It->RoleTags.Contains(FName(TEXT("Role.Authority"))))
			{
				*ProbeGuard = *It;
				const FVector GuardLoc = It->GetActorLocation();
				FVector FrontDir = It->GetActorForwardVector().GetSafeNormal2D();
				if (FrontDir.IsNearlyZero()) { FrontDir = FVector::ForwardVector; }
				const FVector FightPos = GuardLoc + FrontDir * 135.0f;
				WeakChar->SetActorLocation(FVector(FightPos.X, FightPos.Y, GuardLoc.Z), false, nullptr, ETeleportType::TeleportPhysics);
				WeakChar->SetActorRotation((-FrontDir).Rotation());
				WeakPC->SetControlRotation(FRotator(-10.0f, (-FrontDir).Rotation().Yaw + 38.0f, 0.0f));
				if (ACWHUD* HUD = Cast<ACWHUD>(WeakPC->GetHUD()))
				{
					HUD->RecordCombatTarget(*It);
				}
				break;
			}
		}
	});
	ScheduleAt(11.15f, [WeakChar, ProbeGuard]()
	{
		if (!WeakChar.IsValid()) { return; }
		if (UCWCombatComponent* C = WeakChar->GetCombatComponent())
		{
			C->RequestLightAttack();
		}
		const float PZ = WeakChar->GetActorLocation().Z;
		const int32 PM = WeakChar->GetCharacterMovement() ? (int32)WeakChar->GetCharacterMovement()->MovementMode.GetValue() : -1;
		const float NZ = ProbeGuard->IsValid() ? ProbeGuard->Get()->GetActorLocation().Z : -1.0f;
		const int32 NM = (ProbeGuard->IsValid() && ProbeGuard->Get()->GetCharacterMovement()) ? (int32)ProbeGuard->Get()->GetCharacterMovement()->MovementMode.GetValue() : -1;
		UE_LOG(LogCWDev, Warning, TEXT("[BlackRiverProbe] GroundedCheck_L1Start PlayerZ=%.2f Mode=%d | GuardZ=%.2f Mode=%d"), PZ, PM, NZ, NM);
	});
	ScheduleAt(11.42f, [WeakChar, ProbeGuard, Snapshot]()
	{
		if (!WeakChar.IsValid()) { return; }
		const float PZ = WeakChar->GetActorLocation().Z;
		const int32 PM = WeakChar->GetCharacterMovement() ? (int32)WeakChar->GetCharacterMovement()->MovementMode.GetValue() : -1;
		const float NZ = ProbeGuard->IsValid() ? ProbeGuard->Get()->GetActorLocation().Z : -1.0f;
		const int32 NM = (ProbeGuard->IsValid() && ProbeGuard->Get()->GetCharacterMovement()) ? (int32)ProbeGuard->Get()->GetCharacterMovement()->MovementMode.GetValue() : -1;
		UE_LOG(LogCWDev, Warning, TEXT("[BlackRiverProbe] GroundedCheck_L1Hit PlayerZ=%.2f Mode=%d | GuardZ=%.2f Mode=%d"), PZ, PM, NZ, NM);
		Snapshot(TEXT("14_Combat_Grounded"), true);
	});
	ScheduleAt(11.65f, [WeakChar]()
	{
		if (WeakChar.IsValid())
		{
			if (UCWCombatComponent* C = WeakChar->GetCombatComponent()) { C->RequestLightAttack(); }
		}
	});
	ScheduleAt(12.25f, [WeakChar, ProbeGuard]()
	{
		if (!WeakChar.IsValid()) { return; }
		const float PZ = WeakChar->GetActorLocation().Z;
		const int32 PM = WeakChar->GetCharacterMovement() ? (int32)WeakChar->GetCharacterMovement()->MovementMode.GetValue() : -1;
		const float NZ = ProbeGuard->IsValid() ? ProbeGuard->Get()->GetActorLocation().Z : -1.0f;
		const int32 NM = (ProbeGuard->IsValid() && ProbeGuard->Get()->GetCharacterMovement()) ? (int32)ProbeGuard->Get()->GetCharacterMovement()->MovementMode.GetValue() : -1;
		UE_LOG(LogCWDev, Warning, TEXT("[BlackRiverProbe] GroundedCheck_PostCombo PlayerZ=%.2f Mode=%d | GuardZ=%.2f Mode=%d"), PZ, PM, NZ, NM);
	});

	ScheduleAt(12.6f, [WeakCam, WeakWorld = TWeakObjectPtr<UWorld>(World)]()
	{
		if (WeakCam.IsValid()) { WeakCam->Destroy(); }
		if (UWorld* LiveWorld = WeakWorld.Get())
		{
			TSet<FName> FoundNPCs;
			int32 FallenNPCs = 0;
			for (TActorIterator<ACWNPCCharacter> It(LiveWorld); It; ++It)
			{
				FoundNPCs.Add((*It)->NPCID);
				if ((*It)->GetActorLocation().Z < -500.0f) { ++FallenNPCs; }
			}
			int32 MissingNPCs = 0;
			if (const UCWContentRegistrySubsystem* ProbeReg = UCWContentRegistrySubsystem::Get(LiveWorld))
			{
				for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : ProbeReg->GetNPCSpecMap())
				{
					if (!FoundNPCs.Contains(NPCPair.Key)) { ++MissingNPCs; }
				}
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
			UE_LOG(LogCWDev, Warning, TEXT("[BlackRiverProbe] 场景检查 %s (FoundNPCs=%d, Missing=%d, Fallen=%d)"),
				bProbePass ? TEXT("PASS") : TEXT("FAIL"), FoundNPCs.Num(), MissingNPCs, FallenNPCs);
		}
		UE_LOG(LogCWDev, Warning, TEXT("[BlackRiverProbe] 14 机位校准截图抓取完毕 (Saved/Screenshots/WindowsEditor/BlackRiver_*.png)。"));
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
		UE_LOG(LogCWDev, Warning, TEXT("[MinimalProbe] 玩家尚未就绪，跳过探针。"));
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
		UE_LOG(LogCWDev, Warning, TEXT("[MinimalProbe] >>> Capture: %s"), *Label);
		FScreenshotRequest::RequestScreenshot(Label, true, false);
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
		UE_LOG(LogCWDev, Warning, TEXT("[MinimalProbe] 三机位截图抓取完毕。"));
		if (FParse::Param(FCommandLine::Get(), TEXT("cwminimalprobeexit")))
		{
			FPlatformMisc::RequestExit(false);
		}
	});
#endif // !UE_BUILD_SHIPPING
}
