// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWUIProbeSubsystem.h"
// Split from CWUIManagerSubsystem.cpp: runtime UI/Input probe & console commands.

#include "UI/CWUIManagerSubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Character/CWCharacter.h"
#include "Character/CWInputConfigDataAsset.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWCombatTypes.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "TheCovertWebDevModule.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Core/CWProjectSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "InputCoreTypes.h"
#include "Interaction/CWInteractableActor.h"
#include "Json.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Simulation/CWWorldState.h"
#include "TimerManager.h"
#include "UI/CWHUDRootWidget.h"
#include "UnrealClient.h"


void UCWUIProbeSubsystem::RunStage2UIProbe(UWorld* World, bool bExitOnComplete)
{
	if (!World)
	{
		return;
	}
	if (GEngine)
	{
		GEngine->Exec(World, TEXT("DisableAllScreenMessages"));
	}

	auto ScheduleAt = [World](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, MoveTemp(Fn), Delay, false);
	};

	TWeakObjectPtr<UWorld> WeakWorld(World);

	ScheduleAt(0.75f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (!W || !PC || !Pawn || !HUD)
		{
			return;
		}

		ACWNPCCharacter* PrimaryNPC = nullptr;
		TArray<ACWNPCCharacter*> AllNPCs;
		for (TActorIterator<ACWNPCCharacter> It(W); It; ++It)
		{
			if (IsValid(*It) && !It->IsDead())
			{
				AllNPCs.Add(*It);
				if (It->NPCID == FName(TEXT("NPC_InnkeeperToma")))
				{
					PrimaryNPC = *It;
				}
			}
		}
		if (!PrimaryNPC && AllNPCs.Num() > 0)
		{
			PrimaryNPC = AllNPCs[0];
		}
		if (!PrimaryNPC)
		{
			return;
		}

		const FVector NPCLoc = PrimaryNPC->GetActorLocation();
		const FVector ForwardDir = PrimaryNPC->GetActorForwardVector().GetSafeNormal2D();
		const FVector StandLoc = NPCLoc + ForwardDir * 270.0f;
		Pawn->SetActorLocation(StandLoc, false, nullptr, ETeleportType::TeleportPhysics);
		const FRotator LookRot = (NPCLoc + FVector(0.0f, 0.0f, 45.0f) - StandLoc).Rotation();
		PC->SetControlRotation(LookRot);

		HUD->CloseDialogue();
		HUD->ShowOverheadBark(PrimaryNPC,
			PrimaryNPC->DisplayName.IsEmpty() ? TEXT("掌柜托马") : PrimaryNPC->DisplayName.ToString(),
			TEXT("风雪越下越大了，先进黑河客栈喝碗热汤暖暖身子。"),
			FLinearColor(0.86f, 0.68f, 0.30f, 1.0f), 6.5f);

		ACWNPCCharacter* NearestOther = nullptr;
		float BestDistSq = FMath::Square(1800.0f);
		for (ACWNPCCharacter* Cand : AllNPCs)
		{
			if (Cand && Cand != PrimaryNPC)
			{
				const float DistSq = FVector::DistSquared(Cand->GetActorLocation(), NPCLoc);
				if (DistSq < BestDistSq)
				{
					BestDistSq = DistSq;
					NearestOther = Cand;
				}
			}
		}
		if (NearestOther)
		{
			HUD->ShowOverheadBark(NearestOther,
				NearestOther->DisplayName.IsEmpty() ? NearestOther->NPCID.ToString() : NearestOther->DisplayName.ToString(),
				TEXT("北门盘查令刚贴出来，过往行商都得核验双印路条。"),
				FLinearColor(0.32f, 0.72f, 0.86f, 1.0f), 6.5f);
		}
		if (UCWUIManagerSubsystem* Mgr = W->GetSubsystem<UCWUIManagerSubsystem>())
		{
			Mgr->EnsureHUDWidget(HUD);
			Mgr->RefreshHUD(HUD, HUD->IsAnyModalOpen());
		}
	});

	ScheduleAt(1.25f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		UCWUIManagerSubsystem* Mgr = W ? W->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
		if (Mgr && HUD)
		{
			Mgr->DumpProbe(HUD, FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage2_probe_bark.json")));
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage2_01_OverheadBark"), true, false);
	});

	ScheduleAt(1.65f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (!W || !HUD)
		{
			return;
		}
		ACWNPCCharacter* TargetNPC = nullptr;
		for (TActorIterator<ACWNPCCharacter> It(W); It; ++It)
		{
			if (IsValid(*It) && !It->IsDead())
			{
				TargetNPC = *It;
				if (It->NPCID == FName(TEXT("NPC_InnkeeperToma")))
				{
					break;
				}
			}
		}
		if (TargetNPC)
		{
			HUD->OpenDialogue(TargetNPC);
		}
	});

	ScheduleAt(2.05f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		UCWUIManagerSubsystem* Mgr = W ? W->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
		if (Mgr && HUD)
		{
			Mgr->DumpProbe(HUD, FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage2_probe_typewriter.json")));
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage2_02_Dialogue_Typewriter"), true, false);
	});

	ScheduleAt(2.45f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (HUD)
		{
			HUD->SkipDialogueTypewriter();
		}
	});

	ScheduleAt(2.65f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		UCWUIManagerSubsystem* Mgr = W ? W->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
		if (Mgr && HUD)
		{
			Mgr->RefreshHUD(HUD, HUD->IsAnyModalOpen());
			Mgr->DumpProbe(HUD, FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage2_probe_skipped.json")));
		}
		if (HUD)
		{
			HUD->ExecuteChannelOption(1);
		}
	});

	ScheduleAt(3.15f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (HUD)
		{
			HUD->SkipDialogueTypewriter();
		}
	});

	ScheduleAt(3.45f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		UCWUIManagerSubsystem* Mgr = W ? W->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
		if (Mgr && HUD)
		{
			Mgr->DumpProbe(HUD, FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage2_probe_full.json")));
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage2_03_Dialogue_Full"), true, false);
	});

	ScheduleAt(3.85f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (HUD)
		{
			HUD->SetDialogueHistoryVisible(true);
			HUD->SetDialogueHistoryScrollOffset(0);
		}
	});

	ScheduleAt(4.20f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		UCWUIManagerSubsystem* Mgr = W ? W->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
		if (Mgr && HUD)
		{
			Mgr->DumpProbe(HUD, FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage2_probe_history.json")));
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage2_04_Dialogue_History"), true, false);
	});

	ScheduleAt(4.60f, [WeakWorld]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		if (HUD)
		{
			HUD->CloseDialogue();
		}
	});

	ScheduleAt(4.95f, [WeakWorld, bExitOnComplete]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
		UCWUIManagerSubsystem* Mgr = W ? W->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
		if (Mgr && HUD)
		{
			Mgr->DumpProbe(HUD, FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage2_probe_closed.json")));
		}
		UE_LOG(LogCWDev, Log, TEXT("[CWUMG] Stage 2 hybrid UI probe completed."));
		if (bExitOnComplete)
		{
			FGenericPlatformMisc::RequestExit(false);
		}
	});
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorld GCmdAuditWBPCutover(
	TEXT("cw.UI.AuditWBPCutover"),
	TEXT("单次导出全部模态面板的 WBP 接管状态到 Saved/umg_wbp_cutover_audit.json（供 UE 5.9 MCP 自动化校对）。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (!World)
		{
			return;
		}
		if (UCWUIManagerSubsystem* Manager = World->GetSubsystem<UCWUIManagerSubsystem>())
		{
			ACWHUD* HUD = nullptr;
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				HUD = Cast<ACWHUD>(PC->GetHUD());
			}
			if (HUD)
			{
				Manager->EnsureHUDWidget(HUD);
				Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
			}
			const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("umg_wbp_cutover_audit.json"));
			Manager->DumpProbe(HUD, OutPath);
		}
	}));
#endif
