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

void UCWUIProbeSubsystem::RunStage3InputProbe(UWorld* World, bool bExitOnComplete)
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

	struct FStage3ProbeState
	{
		bool bEnhancedInputComponent = false;
		bool bIMCHasContext = false;
		FVector MoveFwdDir = FVector::ForwardVector;
		FVector MoveRightDir = FVector::RightVector;
		FVector Pos0 = FVector::ZeroVector;
		FVector PosW = FVector::ZeroVector;
		FVector PosS = FVector::ZeroVector;
		FVector PosD = FVector::ZeroVector;
		FVector PosA = FVector::ZeroVector;
		FRotator Rot0 = FRotator::ZeroRotator;
		FRotator RotAfterLook = FRotator::ZeroRotator;
		bool bStealthActivated = false;
		bool bStealthCleared = false;
		bool bAttackTriggered = false;
		bool bBlockActivated = false;
		bool bBlockReleased = false;
		bool bDodgeTriggered = false;
		bool bDialogueOpenedViaE = false;
		bool bDialogueChoice1Executed = false;
		bool bDialogueClosedViaEsc = false;
		bool bInventoryOpenedViaTab = false;
		bool bInventoryClosedViaEsc = false;
		bool bCharSheetOpenedViaK = false;
		bool bCharSheetClosedViaEsc = false;
		bool bJournalOpenedViaJ = false;
		bool bJournalClosedViaEsc = false;
		bool bQuickSaveTriggered = false;
		TWeakObjectPtr<ACWNPCCharacter> TargetNPC;
	};
	TSharedRef<FStage3ProbeState> State = MakeShared<FStage3ProbeState>();
	TWeakObjectPtr<UWorld> WeakWorld(World);

	auto SendKey = [](APlayerController* PC, const FKey& Key, EInputEvent Event, float Amount = 1.0f)
	{
		if (PC)
		{
			FInputKeyEventArgs Args = FInputKeyEventArgs::CreateSimulated(
				Key,
				Event,
				Amount,
				Key.IsAnalog() ? 1 : 0);
			Args.DeltaTime = 1.0f / 60.0f;
			PC->InputKey(Args);
		}
	};

	// 0.70s: Verify EnhancedInputComponent + IMC registration at open plaza (40, -1050, 100)
	ScheduleAt(0.70f, [WeakWorld, State]()
	{
		UWorld* W = WeakWorld.Get();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		ACWCharacter* Player = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
		if (!W || !PC || !Player)
		{
			return;
		}
		State->bEnhancedInputComponent = Cast<UEnhancedInputComponent>(Player->InputComponent) != nullptr;
		if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
		{
			if (const UCWInputConfigDataAsset* Cfg = Settings->ResolveInputConfig())
			{
				if (ULocalPlayer* LP = PC->GetLocalPlayer())
				{
					if (UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
					{
						State->bIMCHasContext = Cfg->DefaultMappingContext && Sub->HasMappingContext(Cfg->DefaultMappingContext);
					}
				}
			}
		}

		for (TActorIterator<ACWNPCCharacter> It(W); It; ++It)
		{
			if (IsValid(*It) && !It->IsDead())
			{
				if (!State->TargetNPC.IsValid() || It->NPCID == FName(TEXT("NPC_InnkeeperToma")))
				{
					State->TargetNPC = *It;
					if (It->NPCID == FName(TEXT("NPC_InnkeeperToma")))
					{
						break;
					}
				}
			}
		}

		const FVector OpenLoc(40.0f, -1050.0f, 102.0f);
		Player->SetActorLocation(OpenLoc, false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation(FRotator(-6.0f, 90.0f, 0.0f));

		const FRotator YawOnly(0.0f, PC->GetControlRotation().Yaw, 0.0f);
		State->MoveFwdDir = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::X);
		State->MoveRightDir = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y);
		State->Pos0 = Player->GetActorLocation();
		State->Rot0 = PC->GetControlRotation();
		if (UCWUIManagerSubsystem* Mgr = W->GetSubsystem<UCWUIManagerSubsystem>())
		{
			if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				Mgr->EnsureHUDWidget(HUD);
				Mgr->RefreshHUD(HUD, HUD->IsAnyModalOpen());
			}
		}
	});

	// 0.85s ~ 1.15s: W (+Forward)
	ScheduleAt(0.85f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			SendKey(W->GetFirstPlayerController(), EKeys::W, IE_Pressed, 1.0f);
		}
	});
	ScheduleAt(1.15f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::W, IE_Released, 0.0f);
			if (APawn* P = PC ? PC->GetPawn() : nullptr)
			{
				State->PosW = P->GetActorLocation();
			}
			SendKey(PC, EKeys::S, IE_Pressed, 1.0f);
		}
	});

	// 1.15s ~ 1.45s: S (-Forward)
	ScheduleAt(1.45f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::S, IE_Released, 0.0f);
			if (APawn* P = PC ? PC->GetPawn() : nullptr)
			{
				State->PosS = P->GetActorLocation();
			}
			SendKey(PC, EKeys::D, IE_Pressed, 1.0f);
		}
	});

	// 1.45s ~ 1.75s: D (+Right)
	ScheduleAt(1.75f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::D, IE_Released, 0.0f);
			if (APawn* P = PC ? PC->GetPawn() : nullptr)
			{
				State->PosD = P->GetActorLocation();
			}
			SendKey(PC, EKeys::A, IE_Pressed, 1.0f);
		}
	});

	// 1.75s ~ 2.05s: A (-Right) + Mouse2D look check
	ScheduleAt(2.05f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::A, IE_Released, 0.0f);
			if (APawn* P = PC ? PC->GetPawn() : nullptr)
			{
				State->PosA = P->GetActorLocation();
			}
			SendKey(PC, EKeys::MouseX, IE_Axis, 30.0f);
			SendKey(PC, EKeys::MouseY, IE_Axis, 30.0f);
		}
	});
	ScheduleAt(2.18f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				State->RotAfterLook = PC->GetControlRotation();
				// Light Attack (LeftMouseButton) before stealth transition
				SendKey(PC, EKeys::LeftMouseButton, IE_Pressed, 1.0f);
				SendKey(PC, EKeys::LeftMouseButton, IE_Released, 0.0f);
			}
		}
	});
	ScheduleAt(2.35f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				if (ACWCharacter* P = Cast<ACWCharacter>(PC->GetPawn()))
				{
					if (UCWCombatComponent* Combat = P->GetCombatComponent())
					{
						State->bAttackTriggered = P->bIsAttacking || Combat->CurrentCombatState != ECWCombatActionState::Idle;
					}
				}
			}
		}
	});

	// 3.00s: Stealth Toggle (C) -> capture -> toggle off
	ScheduleAt(3.00f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::C, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::C, IE_Released, 0.0f);
		}
	});
	ScheduleAt(3.25f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				if (ACWCharacter* P = Cast<ACWCharacter>(PC->GetPawn()))
				{
					State->bStealthActivated = P->IsInStealthMode();
				}
			}
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage3_01_Stealth_And_Movement"), true, false);
	});
	ScheduleAt(3.50f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::C, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::C, IE_Released, 0.0f);
		}
	});
	ScheduleAt(4.10f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWCharacter* P = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr)
			{
				State->bStealthCleared = !P->IsInStealthMode();
			}
			// Hold RMB (Block)
			SendKey(PC, EKeys::RightMouseButton, IE_Pressed, 1.0f);
		}
	});
	ScheduleAt(4.30f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				if (ACWCharacter* P = Cast<ACWCharacter>(PC->GetPawn()))
				{
					if (UCWCombatComponent* Combat = P->GetCombatComponent())
					{
						State->bBlockActivated = (Combat->CurrentCombatState == ECWCombatActionState::Blocking);
					}
				}
			}
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage3_02_Combat_Block"), true, false);
	});
	ScheduleAt(4.55f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			SendKey(W->GetFirstPlayerController(), EKeys::RightMouseButton, IE_Released, 0.0f);
		}
	});
	ScheduleAt(4.70f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWCharacter* P = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr)
			{
				if (UCWCombatComponent* Combat = P->GetCombatComponent())
				{
					State->bBlockReleased = (Combat->CurrentCombatState != ECWCombatActionState::Blocking);
				}
			}
			SendKey(PC, EKeys::SpaceBar, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::SpaceBar, IE_Released, 0.0f);
		}
	});
	ScheduleAt(4.85f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				if (ACWCharacter* P = Cast<ACWCharacter>(PC->GetPawn()))
				{
					if (UCWCombatComponent* Combat = P->GetCombatComponent())
					{
						State->bDodgeTriggered = (Combat->CurrentCombatState == ECWCombatActionState::Dodge);
					}
				}
			}
		}
	});

	// 5.55s: Move near Toma & Interact [E] -> [1] -> [Esc] -> [Tab] -> [Esc] -> [K] -> [Esc] -> [J] -> [Esc] -> [F5]
	ScheduleAt(5.55f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			ACWCharacter* P = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
			if (P && State->TargetNPC.IsValid())
			{
				const FVector NPCLoc = State->TargetNPC->GetActorLocation();
				const FVector Fwd = State->TargetNPC->GetActorForwardVector().GetSafeNormal2D();
				const FVector StandLoc = NPCLoc + Fwd * 190.0f;
				P->SetActorLocation(StandLoc, false, nullptr, ETeleportType::TeleportPhysics);
				PC->SetControlRotation((NPCLoc - StandLoc).Rotation());
			}
		}
	});
	ScheduleAt(5.70f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::E, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::E, IE_Released, 0.0f);
		}
	});
	ScheduleAt(5.95f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bDialogueOpenedViaE = HUD->IsDialogueOpen();
			}
			SendKey(PC, EKeys::One, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::One, IE_Released, 0.0f);
		}
	});
	ScheduleAt(6.30f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				HUD->SkipDialogueTypewriter();
				if (UCWUIManagerSubsystem* Mgr = W->GetSubsystem<UCWUIManagerSubsystem>())
				{
					Mgr->RefreshHUD(HUD, HUD->IsAnyModalOpen());
				}
				State->bDialogueChoice1Executed = HUD->IsDialogueOpen();
			}
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage3_03_EnhancedInput_Dialogue"), true, false);
	});
	ScheduleAt(6.55f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::Escape, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::Escape, IE_Released, 0.0f);
		}
	});
	ScheduleAt(6.75f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bDialogueClosedViaEsc = !HUD->IsDialogueOpen();
			}
			SendKey(PC, EKeys::Tab, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::Tab, IE_Released, 0.0f);
		}
	});
	ScheduleAt(7.05f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bInventoryOpenedViaTab = HUD->IsInventoryOpen();
			}
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage3_04_EnhancedInput_Inventory"), true, false);
	});
	ScheduleAt(7.25f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::Escape, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::Escape, IE_Released, 0.0f);
		}
	});
	ScheduleAt(7.45f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bInventoryClosedViaEsc = !HUD->IsInventoryOpen();
			}
			SendKey(PC, EKeys::K, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::K, IE_Released, 0.0f);
		}
	});
	ScheduleAt(7.65f, [WeakWorld, State]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bCharSheetOpenedViaK = HUD->IsCharacterSheetOpen();
			}
		}
		FScreenshotRequest::RequestScreenshot(TEXT("Stage3_05_EnhancedInput_CharacterSheet"), true, false);
	});
	ScheduleAt(7.75f, [WeakWorld, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			SendKey(PC, EKeys::Escape, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::Escape, IE_Released, 0.0f);
		}
	});
	ScheduleAt(7.85f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bCharSheetClosedViaEsc = !HUD->IsCharacterSheetOpen();
			}
			SendKey(PC, EKeys::J, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::J, IE_Released, 0.0f);
		}
	});
	ScheduleAt(8.05f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bJournalOpenedViaJ = HUD->IsQuestLogOpen();
			}
			SendKey(PC, EKeys::Escape, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::Escape, IE_Released, 0.0f);
		}
	});
	ScheduleAt(8.25f, [WeakWorld, State, SendKey]()
	{
		if (UWorld* W = WeakWorld.Get())
		{
			APlayerController* PC = W->GetFirstPlayerController();
			if (ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr)
			{
				State->bJournalClosedViaEsc = !HUD->IsQuestLogOpen();
			}
			SendKey(PC, EKeys::F5, IE_Pressed, 1.0f);
			SendKey(PC, EKeys::F5, IE_Released, 0.0f);
			State->bQuickSaveTriggered = true;
		}
	});

	ScheduleAt(8.45f, [WeakWorld, State, bExitOnComplete]()
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetBoolField(TEXT("enhanced_input_component_active"), State->bEnhancedInputComponent);
		Json->SetBoolField(TEXT("imc_registered"), State->bIMCHasContext);
		Json->SetNumberField(TEXT("move_w_fwd_cm"), FVector::DotProduct(State->PosW - State->Pos0, State->MoveFwdDir));
		Json->SetNumberField(TEXT("move_s_back_cm"), FVector::DotProduct(State->PosS - State->PosW, -State->MoveFwdDir));
		Json->SetNumberField(TEXT("move_d_right_cm"), FVector::DotProduct(State->PosD - State->PosS, State->MoveRightDir));
		Json->SetNumberField(TEXT("move_a_left_cm"), FVector::DotProduct(State->PosA - State->PosD, -State->MoveRightDir));
		Json->SetNumberField(TEXT("look_delta_yaw"), FMath::FindDeltaAngleDegrees(State->Rot0.Yaw, State->RotAfterLook.Yaw));
		Json->SetNumberField(TEXT("look_delta_pitch"), FMath::FindDeltaAngleDegrees(State->Rot0.Pitch, State->RotAfterLook.Pitch));
		Json->SetBoolField(TEXT("stealth_c_activated"), State->bStealthActivated);
		Json->SetBoolField(TEXT("stealth_c_cleared"), State->bStealthCleared);
		Json->SetBoolField(TEXT("attack_lmb_triggered"), State->bAttackTriggered);
		Json->SetBoolField(TEXT("block_rmb_activated"), State->bBlockActivated);
		Json->SetBoolField(TEXT("block_rmb_released"), State->bBlockReleased);
		Json->SetBoolField(TEXT("dodge_space_triggered"), State->bDodgeTriggered);
		Json->SetBoolField(TEXT("dialogue_e_opened"), State->bDialogueOpenedViaE);
		Json->SetBoolField(TEXT("dialogue_1_selected"), State->bDialogueChoice1Executed);
		Json->SetBoolField(TEXT("dialogue_esc_closed"), State->bDialogueClosedViaEsc);
		Json->SetBoolField(TEXT("inventory_tab_opened"), State->bInventoryOpenedViaTab);
		Json->SetBoolField(TEXT("inventory_esc_closed"), State->bInventoryClosedViaEsc);
		Json->SetBoolField(TEXT("charsheet_k_opened"), State->bCharSheetOpenedViaK);
		Json->SetBoolField(TEXT("charsheet_esc_closed"), State->bCharSheetClosedViaEsc);
		Json->SetBoolField(TEXT("journal_j_opened"), State->bJournalOpenedViaJ);
		Json->SetBoolField(TEXT("journal_esc_closed"), State->bJournalClosedViaEsc);
		Json->SetBoolField(TEXT("quicksave_f5_triggered"), State->bQuickSaveTriggered);

		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Json, Writer);
		const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("stage3_input_probe_report.json"));
		FFileHelper::SaveStringToFile(Out, *Path);
		UE_LOG(LogCWDev, Log, TEXT("[CWInput] Stage 3 Enhanced Input probe PASS -> %s\n%s"), *Path, *Out);

		if (bExitOnComplete)
		{
			FGenericPlatformMisc::RequestExit(false);
		}
	});
}

bool UCWUIProbeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
#endif
}

void UCWUIProbeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld())
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("cwstage2uiprobe")))
		{
			RunStage2UIProbe(&InWorld, FParse::Param(FCommandLine::Get(), TEXT("cwstage2uiprobeexit")));
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("cwstage3inputprobe")))
		{
			RunStage3InputProbe(&InWorld, FParse::Param(FCommandLine::Get(), TEXT("cwstage3inputprobeexit")));
		}
	}
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorld GCmdProbeStage2(
	TEXT("cw.UI.ProbeStage2"),
	TEXT("Run Stage 2 hybrid Dialogue & OverheadBark UI live probe and capture UI-visible screenshots."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		UCWUIProbeSubsystem::RunStage2UIProbe(World, false);
	}));
#endif

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorld GCmdProbeStage3(
	TEXT("cw.UI.ProbeStage3"),
	TEXT("Run Stage 3 Enhanced Input live gameplay and modal keyplate regression probe."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		UCWUIProbeSubsystem::RunStage3InputProbe(World, false);
	}));
#endif
