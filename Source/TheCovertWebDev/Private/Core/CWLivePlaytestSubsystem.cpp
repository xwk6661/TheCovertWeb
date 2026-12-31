// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWLivePlaytestSubsystem.h"

#include "Character/CWCharacter.h"
#include "Character/CWLocomotionComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "TheCovertWebDevModule.h"
#include "Core/CWSaveManager.h"
#include "Interaction/CWDialogueInteractionService.h"
#include "UI/CWUIManagerSubsystem.h"
#include "Interaction/CWLootingInteractionService.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueSession.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWInteractionComponent.h"
#include "Inventory/CWItemActor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UnrealClient.h"

namespace CWLivePlaytestConstants
{
	static constexpr float CommandPollIntervalSeconds = 0.08f;
	static constexpr float MaxInteractRangeCm = 280.0f;
	static constexpr float WaypointReachRadiusCm = 75.0f;
	static constexpr float StuckCheckIntervalSeconds = 1.20f;
	static constexpr float StuckMinDisplacementCm = 25.0f;
	static constexpr float ScreenshotFlushDelaySeconds = 0.28f;
	static constexpr float FallThroughFloorZThreshold = -450.0f;
	static constexpr float WalkScreenshotMinDistanceCm = 650.0f;
	static constexpr float WalkScreenshotMaxDistanceCm = 1200.0f;
	static constexpr float WalkScreenshotCooldownSeconds = 2.0f;
	static constexpr float WalkScreenshotGoalMarginCm = 180.0f;
	static constexpr int32 WalkScreenshotMaxPerMove = 2;
	static constexpr int32 WalkScreenshotMaxPerSession = 20;
}

bool UCWLivePlaytestSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
#endif
}

void UCWLivePlaytestSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
#if !UE_BUILD_SHIPPING
	RegisterConsoleCommands();
#endif
}

void UCWLivePlaytestSubsystem::Deinitialize()
{
#if !UE_BUILD_SHIPPING
	DeactivateBridge();
	UnregisterConsoleCommands();
#endif
	Super::Deinitialize();
}

void UCWLivePlaytestSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("cwliveplaytest")))
	{
		FString CustomDir;
		FParse::Value(FCommandLine::Get(), TEXT("cwplaytestdir="), CustomDir);
		ActivateBridge(CustomDir);
	}
#endif
}

TStatId UCWLivePlaytestSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCWLivePlaytestSubsystem, STATGROUP_Tickables);
}

bool UCWLivePlaytestSubsystem::IsTickable() const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return bBridgeActive && !IsTemplate();
#endif
}

bool UCWLivePlaytestSubsystem::IsTickableWhenPaused() const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return bBridgeActive && !IsTemplate();
#endif
}

void UCWLivePlaytestSubsystem::RegisterConsoleCommands()
{
	if (CmdStartHandle || CmdStopHandle)
	{
		return;
	}

	TWeakObjectPtr<UCWLivePlaytestSubsystem> WeakSelf(this);
	CmdStartHandle = IConsoleManager::Get().RegisterConsoleCommand(
		TEXT("cw.LivePlaytest.Start"),
		TEXT("Activate the live AI playtest bridge (optional arg: custom bridge directory)."),
		FConsoleCommandWithArgsDelegate::CreateLambda([WeakSelf](const TArray<FString>& Args)
		{
			if (UCWLivePlaytestSubsystem* Self = WeakSelf.Get())
			{
				const FString CustomDir = Args.Num() > 0 ? Args[0] : TEXT("");
				Self->ActivateBridge(CustomDir);
			}
		}),
		ECVF_Default);

	CmdStopHandle = IConsoleManager::Get().RegisterConsoleCommand(
		TEXT("cw.LivePlaytest.Stop"),
		TEXT("Deactivate the live AI playtest bridge."),
		FConsoleCommandDelegate::CreateLambda([WeakSelf]()
		{
			if (UCWLivePlaytestSubsystem* Self = WeakSelf.Get())
			{
				Self->DeactivateBridge();
			}
		}),
		ECVF_Default);
}

void UCWLivePlaytestSubsystem::UnregisterConsoleCommands()
{
	if (CmdStartHandle)
	{
		IConsoleManager::Get().UnregisterConsoleObject(CmdStartHandle);
		CmdStartHandle = nullptr;
	}
	if (CmdStopHandle)
	{
		IConsoleManager::Get().UnregisterConsoleObject(CmdStopHandle);
		CmdStopHandle = nullptr;
	}
}

bool UCWLivePlaytestSubsystem::ActivateBridge(const FString& CustomBridgeDir)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	BridgeRootDir = CustomBridgeDir.IsEmpty()
		? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("TheCovertWeb/LivePlaytest"))
		: FPaths::ConvertRelativePathToFull(CustomBridgeDir);
	SessionID = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S")) + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Short).Left(6);
	ScreenshotsDir = BridgeRootDir / TEXT("screenshots") / SessionID;

	IFileManager::Get().MakeDirectory(*BridgeRootDir, true);
	IFileManager::Get().MakeDirectory(*ScreenshotsDir, true);

	// 清理上一轮残留的指令/结束信箱，避免误消费旧命令或旧结束态
	const FString CommandPath = BridgeRootDir / TEXT("command.json");
	if (IFileManager::Get().FileExists(*CommandPath))
	{
		IFileManager::Get().Delete(*CommandPath, false, true, true);
	}
	const FString EndedPath = BridgeRootDir / TEXT("session_ended.json");
	if (IFileManager::Get().FileExists(*EndedPath))
	{
		IFileManager::Get().Delete(*EndedPath, false, true, true);
	}

	bBridgeActive = true;
	Phase = EBridgePhase::Idle;
	CommandPollAccumulator = 0.0f;
	SettleTimer = 0.0f;
	WaitTimer = 0.0f;
	ScreenshotFlushTimer = 0.0f;
	ScreenshotCounter = 0;
	ActiveCommandSeq = 0;
	ActiveActionName = TEXT("init");
	ActiveActionOk = true;
	ActiveResultMessage = TEXT("实机试玩桥接已就绪。");
	StepScreenshots.Reset();
	VisitedLandmarks.Reset();
	LastOpenedGateIDs.Reset();
	LastQuestLifecycles.Reset();
	bBaselineInitialized = false;
	bLastTradeSettledThisStep = false;
	bLastStepStuck = false;
	LastStuckReason.Reset();
	WalkScreenshotRng.Initialize(static_cast<int32>(FDateTime::UtcNow().GetTicks() & 0x7FFFFFFF));
	bHasLastWalkSample = false;
	WalkDistanceSinceLastShotCm = 0.0f;
	NextWalkScreenshotThresholdCm = WalkScreenshotRng.FRandRange(
		CWLivePlaytestConstants::WalkScreenshotMinDistanceCm,
		CWLivePlaytestConstants::WalkScreenshotMaxDistanceCm);
	WalkScreenshotCooldownTimer = 0.0f;
	WalkScreenshotsThisMove = 0;
	WalkScreenshotsThisSession = 0;
	bDeathEndSequenceStarted = false;
	bSessionEnded = false;
	SessionEndReason.Reset();
	DeathExitTimer = 0.0f;

	WriteBridgeReadyFile();
	// 延迟一小拍待玩家 Pawn 与场景装配完成后写出初始状态
	Phase = EBridgePhase::Settling;
	SettleTimer = 0.60f;

	UE_LOG(LogCWDev, Display, TEXT("[LivePlaytest] 实机智能体试玩桥接已启动: Session=%s Dir=%s"), *SessionID, *BridgeRootDir);
	return true;
#endif
}

void UCWLivePlaytestSubsystem::DeactivateBridge()
{
	if (!bBridgeActive)
	{
		return;
	}
	bBridgeActive = false;
	Phase = EBridgePhase::Idle;
	ActiveMoveWaypoints.Reset();
	PendingScreenshots.Reset();
	bHasInFlightScreenshot = false;
	if (!BridgeRootDir.IsEmpty())
	{
		IFileManager::Get().Delete(*(BridgeRootDir / TEXT("bridge_ready.json")), false, true, true);
	}
	UE_LOG(LogCWDev, Display, TEXT("[LivePlaytest] 实机智能体试玩桥接已停止: Session=%s"), *SessionID);
}

void UCWLivePlaytestSubsystem::WriteBridgeReadyFile()
{
	TSharedPtr<FJsonObject> ReadyObj = MakeShared<FJsonObject>();
	ReadyObj->SetNumberField(TEXT("protocol_version"), 1);
	ReadyObj->SetStringField(TEXT("session_id"), SessionID);
	ReadyObj->SetNumberField(TEXT("pid"), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	ReadyObj->SetStringField(TEXT("started_utc"), FDateTime::UtcNow().ToIso8601());
	ReadyObj->SetStringField(TEXT("bridge_dir"), BridgeRootDir);
	ReadyObj->SetStringField(TEXT("screenshots_dir"), ScreenshotsDir);

	FString MapName = TEXT("Unknown");
	if (UWorld* World = GetWorld())
	{
		MapName = World->GetMapName();
		MapName.RemoveFromStart(World->StreamingLevelsPrefix);
	}
	ReadyObj->SetStringField(TEXT("map_name"), MapName);

	WriteJsonFileAtomic(BridgeRootDir / TEXT("bridge_ready.json"), ReadyObj);
}

void UCWLivePlaytestSubsystem::Tick(float DeltaTime)
{
#if !UE_BUILD_SHIPPING
	if (!bBridgeActive)
	{
		return;
	}

	if (Phase != EBridgePhase::ExitingAfterDeath && Phase != EBridgePhase::FlushingScreenshot)
	{
		CheckAndTriggerDeathShutdown();
	}

	switch (Phase)
	{
	case EBridgePhase::Idle:
		CommandPollAccumulator += DeltaTime;
		if (CommandPollAccumulator >= CWLivePlaytestConstants::CommandPollIntervalSeconds)
		{
			CommandPollAccumulator = 0.0f;
			PollIncomingCommand();
		}
		break;

	case EBridgePhase::Moving:
		TickActiveMovement(DeltaTime);
		break;

	case EBridgePhase::Waiting:
		WaitTimer -= DeltaTime;
		if (WaitTimer <= 0.0f)
		{
			FinishCommand(true, ActiveResultMessage, 0.10f);
		}
		break;

	case EBridgePhase::Settling:
		SettleTimer -= DeltaTime;
		if (SettleTimer <= 0.0f)
		{
			EvaluateAutoScreenshotTriggers();
			if (bHasInFlightScreenshot || PendingScreenshots.Num() > 0)
			{
				if (!bHasInFlightScreenshot)
				{
					DispatchNextPendingScreenshot();
				}
				Phase = EBridgePhase::FlushingScreenshot;
				ScreenshotFlushTimer = 0.0f;
			}
			else
			{
				FinalizeAndWriteState();
				Phase = EBridgePhase::Idle;
			}
		}
		break;

	case EBridgePhase::FlushingScreenshot:
		ScreenshotFlushTimer += DeltaTime;
		if (bHasInFlightScreenshot)
		{
			const bool bEngineBusy = FScreenshotRequest::IsScreenshotRequested();
			const bool bTimedOut = ScreenshotFlushTimer >= ScreenshotWaitMaxSeconds;
			if (!bEngineBusy || bTimedOut)
			{
				CompleteInFlightScreenshotIfReady(bTimedOut && bEngineBusy);
			}
			else
			{
				break;
			}
		}
		if (PendingScreenshots.Num() > 0)
		{
			DispatchNextPendingScreenshot();
			break;
		}
		FinalizeAndWriteState();
		if (bDeathEndSequenceStarted)
		{
			Phase = EBridgePhase::ExitingAfterDeath;
			DeathExitTimer = 0.45f;
		}
		else
		{
			Phase = EBridgePhase::Idle;
		}
		break;

	case EBridgePhase::ExitingAfterDeath:
		DeathExitTimer -= DeltaTime;
		if (DeathExitTimer <= 0.0f)
		{
			ExecuteGracefulGameExit();
		}
		break;
	}
#endif
}

void UCWLivePlaytestSubsystem::PollIncomingCommand()
{
	const FString CommandPath = BridgeRootDir / TEXT("command.json");
	if (!IFileManager::Get().FileExists(*CommandPath))
	{
		return;
	}

	FString RawJson;
	if (!FFileHelper::LoadFileToString(RawJson, *CommandPath))
	{
		return;
	}

	// 立即移除已读取的命令文件，防止重复执行
	IFileManager::Get().Delete(*CommandPath, false, true, true);

	TSharedPtr<FJsonObject> CommandObj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
	if (!FJsonSerializer::Deserialize(Reader, CommandObj) || !CommandObj.IsValid())
	{
		ActiveCommandSeq++;
		ActiveActionName = TEXT("invalid_json");
		StepScreenshots.Reset();
		FinishCommand(false, TEXT("指令 JSON 解析失败。"), 0.05f);
		return;
	}

	ExecuteCommandObject(CommandObj);
}

void UCWLivePlaytestSubsystem::ExecuteCommandObject(const TSharedPtr<FJsonObject>& CommandObj)
{
	int32 IncomingSeq = ActiveCommandSeq + 1;
	CommandObj->TryGetNumberField(TEXT("seq"), IncomingSeq);
	ActiveCommandSeq = IncomingSeq;

	FString Action = TEXT("observe");
	CommandObj->TryGetStringField(TEXT("action"), Action);
	Action = Action.TrimStartAndEnd().ToLower();
	ActiveActionName = Action;

	StepScreenshots.Reset();
	bLastTradeSettledThisStep = false;
	bLastStepStuck = false;
	LastStuckReason.Reset();

	TSharedPtr<FJsonObject> ArgsObj;
	const TSharedPtr<FJsonObject>* ArgsPtr = nullptr;
	if (CommandObj->TryGetObjectField(TEXT("args"), ArgsPtr) && ArgsPtr && ArgsPtr->IsValid())
	{
		ArgsObj = *ArgsPtr;
	}
	else
	{
		ArgsObj = MakeShared<FJsonObject>();
	}

	if (Action == TEXT("observe"))
	{
		HandleObserveAction(ArgsObj);
	}
	else if (Action == TEXT("move_to"))
	{
		HandleMoveToAction(ArgsObj);
	}
	else if (Action == TEXT("look_at"))
	{
		HandleLookAtAction(ArgsObj);
	}
	else if (Action == TEXT("interact"))
	{
		HandleInteractAction(ArgsObj);
	}
	else if (Action == TEXT("dialogue_choose"))
	{
		HandleDialogueChooseAction(ArgsObj);
	}
	else if (Action == TEXT("dialogue_back"))
	{
		HandleDialogueBackAction();
	}
	else if (Action == TEXT("trade_execute"))
	{
		HandleTradeExecuteAction(ArgsObj);
	}
	else if (Action == TEXT("trade_close"))
	{
		HandleTradeCloseAction();
	}
	else if (Action == TEXT("inventory_use"))
	{
		HandleInventoryUseAction(ArgsObj);
	}
	else if (Action == TEXT("inventory_drop"))
	{
		HandleInventoryDropAction(ArgsObj);
	}
	else if (Action == TEXT("loot_take") || Action == TEXT("loot_all") || Action == TEXT("loot_close"))
	{
		HandleLootAction(Action, ArgsObj);
	}
	else if (Action == TEXT("open_ui"))
	{
		HandleOpenUIAction(ArgsObj);
	}
	else if (Action == TEXT("close_ui"))
	{
		HandleCloseUIAction();
	}
	else if (Action == TEXT("combat_action"))
	{
		HandleCombatAction(ArgsObj);
	}
	else if (Action == TEXT("quickload"))
	{
		HandleQuickLoadAction();
	}
	else if (Action == TEXT("wait"))
	{
		HandleWaitAction(ArgsObj);
	}
	else
	{
		FinishCommand(false, FString::Printf(TEXT("未知动作: %s（仅开放玩家真实可用的固定动作集合）"), *Action), 0.05f);
	}
}

void UCWLivePlaytestSubsystem::HandleObserveAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	bool bCapture = false;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetBoolField(TEXT("capture_screenshot"), bCapture);
	}
	if (bCapture)
	{
		FString Reason = TEXT("按需主动观测截图");
		if (ArgsObj.IsValid())
		{
			ArgsObj->TryGetStringField(TEXT("reason"), Reason);
		}
		QueueAutoScreenshot(TEXT("on_demand"), Reason);
	}
	FinishCommand(true, TEXT("已刷新当前局势观测。"), 0.08f);
}

void UCWLivePlaytestSubsystem::HandleMoveToAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	ACWHUD* HUD = GetPlayerHUD();
	UWorld* World = GetWorld();
	if (!PlayerChar || !World)
	{
		FinishCommand(false, TEXT("玩家角色尚未就绪，无法移动。"), 0.05f);
		return;
	}
	if (PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家已倒地阵亡，无法移动。"), 0.05f);
		return;
	}
	if (HUD && HUD->IsAnyModalOpen())
	{
		FinishCommand(false, TEXT("当前有模态界面打开，请先关闭界面再移动。"), 0.05f);
		return;
	}

	FVector GoalLoc = FVector::ZeroVector;
	FString ResolvedLabel;
	float AcceptRadius = 165.0f;
	bool bResolved = false;

	FString TargetQuery;
	if (ArgsObj.IsValid() && ArgsObj->TryGetStringField(TEXT("target"), TargetQuery) && !TargetQuery.TrimStartAndEnd().IsEmpty())
	{
		bResolved = ResolveTargetLocation(TargetQuery, GoalLoc, ResolvedLabel, AcceptRadius);
	}
	else if (ArgsObj.IsValid() && ArgsObj->HasField(TEXT("x")) && ArgsObj->HasField(TEXT("y")))
	{
		const double X = ArgsObj->GetNumberField(TEXT("x"));
		const double Y = ArgsObj->GetNumberField(TEXT("y"));
		const double Z = ArgsObj->HasField(TEXT("z")) ? ArgsObj->GetNumberField(TEXT("z")) : PlayerChar->GetActorLocation().Z;
		GoalLoc = FVector(X, Y, Z);
		ResolvedLabel = FString::Printf(TEXT("坐标(%.0f, %.0f)"), X, Y);
		AcceptRadius = 160.0f;
		bResolved = true;
	}

	if (!bResolved)
	{
		FinishCommand(false, FString::Printf(TEXT("未找到移动目标: %s"), *TargetQuery), 0.05f);
		return;
	}

	double TimeoutArg = 14.0;
	if (ArgsObj.IsValid() && ArgsObj->TryGetNumberField(TEXT("timeout"), TimeoutArg))
	{
		MoveTimeoutSeconds = FMath::Clamp(static_cast<float>(TimeoutArg), 3.0f, 30.0f);
	}
	else
	{
		MoveTimeoutSeconds = 14.0f;
	}

	const FVector StartLoc = PlayerChar->GetActorLocation();
	const float InitialDist2D = FVector::Dist2D(StartLoc, GoalLoc);
	MoveGoalLocation = GoalLoc;
	MoveTargetLabel = ResolvedLabel;
	MoveAcceptRadius = AcceptRadius;

	if (InitialDist2D <= AcceptRadius)
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			const FVector LookDir = (GoalLoc - StartLoc).GetSafeNormal2D();
			if (!LookDir.IsNearlyZero())
			{
				PC->SetControlRotation(FRotator(-8.0f, LookDir.Rotation().Yaw, 0.0f));
			}
		}
		if (!VisitedLandmarks.Contains(ResolvedLabel))
		{
			VisitedLandmarks.Add(ResolvedLabel);
			QueueAutoScreenshot(TEXT("zone_or_landmark"), FString::Printf(TEXT("抵达新地标: %s"), *ResolvedLabel));
		}
		FinishCommand(true, FString::Printf(TEXT("已在目标附近: %s（距离 %.0fcm）"), *ResolvedLabel, InitialDist2D), 0.15f);
		return;
	}

	ActiveMoveWaypoints.Reset();
	bCurrentMovePathPartial = false;

	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		UNavigationPath* NavPath = NavSys->FindPathToLocationSynchronously(World, StartLoc, GoalLoc, PlayerChar);
		if (NavPath && NavPath->IsValid() && NavPath->PathPoints.Num() > 0)
		{
			ActiveMoveWaypoints = NavPath->PathPoints;
			bCurrentMovePathPartial = NavPath->IsPartial();
		}
	}

	if (ActiveMoveWaypoints.Num() == 0)
	{
		// 即使 NavMesh 未生成完整路径，仍尝试朝目标直行一段以便通过真实碰撞检测暴露堵路问题；
		// 同时先记入寻路异常状态，若卡住会触发自动截图。
		ActiveMoveWaypoints.Add(GoalLoc);
		bCurrentMovePathPartial = true;
	}

	CurrentWaypointIndex = (ActiveMoveWaypoints.Num() > 1) ? 1 : 0;
	MoveElapsedSeconds = 0.0f;
	StuckCheckElapsed = 0.0f;
	LastStuckCheckLocation = StartLoc;
	ResetWalkScreenshotBudgetForMove(StartLoc);
	Phase = EBridgePhase::Moving;
}

void UCWLivePlaytestSubsystem::TickActiveMovement(float DeltaTime)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	ACWHUD* HUD = GetPlayerHUD();
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;

	if (!PlayerChar || !PC)
	{
		ActiveMoveWaypoints.Reset();
		FinishCommand(false, TEXT("移动中断：玩家角色失效。"), 0.10f);
		return;
	}

	if (PlayerChar->IsDead())
	{
		ActiveMoveWaypoints.Reset();
		FinishCommand(false, TEXT("移动中断：玩家已倒地阵亡。"), 0.25f);
		return;
	}

	if (HUD && HUD->IsAnyModalOpen())
	{
		ActiveMoveWaypoints.Reset();
		FinishCommand(false, TEXT("移动中断：模态界面被打开。"), 0.20f);
		return;
	}

	const FVector CurrentLoc = PlayerChar->GetActorLocation();
	if (CurrentLoc.Z < CWLivePlaytestConstants::FallThroughFloorZThreshold)
	{
		ActiveMoveWaypoints.Reset();
		bLastStepStuck = true;
		LastStuckReason = FString::Printf(TEXT("角色疑似掉出地面（Z=%.1f）"), CurrentLoc.Z);
		QueueAutoScreenshot(TEXT("stuck_or_path_anomaly"), LastStuckReason);
		FinishCommand(false, LastStuckReason, 0.15f);
		return;
	}

	const float DistToGoal2D = FVector::Dist2D(CurrentLoc, MoveGoalLocation);
	const float ZDelta = FMath::Abs(CurrentLoc.Z - MoveGoalLocation.Z);
	if (DistToGoal2D <= MoveAcceptRadius && ZDelta <= 180.0f)
	{
		ActiveMoveWaypoints.Reset();
		const FVector LookDir = (MoveGoalLocation - CurrentLoc).GetSafeNormal2D();
		if (!LookDir.IsNearlyZero())
		{
			PC->SetControlRotation(FRotator(-8.0f, LookDir.Rotation().Yaw, 0.0f));
		}
		if (!VisitedLandmarks.Contains(MoveTargetLabel))
		{
			VisitedLandmarks.Add(MoveTargetLabel);
			QueueAutoScreenshot(TEXT("zone_or_landmark"), FString::Printf(TEXT("抵达新地标: %s"), *MoveTargetLabel));
		}
		FinishCommand(true, FString::Printf(TEXT("已步行抵达 %s（剩余距离 %.0fcm，耗时 %.1fs）"), *MoveTargetLabel, DistToGoal2D, MoveElapsedSeconds), 0.20f);
		return;
	}

	while (CurrentWaypointIndex < ActiveMoveWaypoints.Num() - 1)
	{
		const float DistToWp2D = FVector::Dist2D(CurrentLoc, ActiveMoveWaypoints[CurrentWaypointIndex]);
		if (DistToWp2D <= CWLivePlaytestConstants::WaypointReachRadiusCm)
		{
			CurrentWaypointIndex++;
		}
		else
		{
			break;
		}
	}

	const FVector TargetWp = ActiveMoveWaypoints.IsValidIndex(CurrentWaypointIndex)
		? ActiveMoveWaypoints[CurrentWaypointIndex]
		: MoveGoalLocation;
	const FVector MoveDir = (TargetWp - CurrentLoc).GetSafeNormal2D();
	if (!MoveDir.IsNearlyZero())
	{
		PC->SetControlRotation(FRotator(-8.0f, MoveDir.Rotation().Yaw, 0.0f));
		PlayerChar->AddMovementInput(MoveDir, 1.0f);
	}

	MoveElapsedSeconds += DeltaTime;
	StuckCheckElapsed += DeltaTime;
	WalkScreenshotCooldownTimer = FMath::Max(0.0f, WalkScreenshotCooldownTimer - DeltaTime);
	if (bHasInFlightScreenshot && !FScreenshotRequest::IsScreenshotRequested())
	{
		CompleteInFlightScreenshotIfReady(false);
	}
	MaybeQueueWalkViewScreenshot(CurrentLoc, MoveDir, DistToGoal2D);

	if (StuckCheckElapsed >= CWLivePlaytestConstants::StuckCheckIntervalSeconds)
	{
		const float MovedDist2D = FVector::Dist2D(CurrentLoc, LastStuckCheckLocation);
		StuckCheckElapsed = 0.0f;
		LastStuckCheckLocation = CurrentLoc;

		if (MovedDist2D < CWLivePlaytestConstants::StuckMinDisplacementCm && DistToGoal2D > MoveAcceptRadius)
		{
			// 若目标是带碰撞体/切洞 NavMesh 的可交互设施（如书案/长桌），在 260cm 可交互半径内视为抵达前缘
			if (DistToGoal2D <= 260.0f && FindInteractableByQuery(MoveTargetLabel) != nullptr)
			{
				ActiveMoveWaypoints.Reset();
				const FVector LookDir = (MoveGoalLocation - CurrentLoc).GetSafeNormal2D();
				if (!LookDir.IsNearlyZero())
				{
					PC->SetControlRotation(FRotator(-8.0f, LookDir.Rotation().Yaw, 0.0f));
				}
				if (!VisitedLandmarks.Contains(MoveTargetLabel))
				{
					VisitedLandmarks.Add(MoveTargetLabel);
					QueueAutoScreenshot(TEXT("zone_or_landmark"), FString::Printf(TEXT("抵达新地标: %s"), *MoveTargetLabel));
				}
				FinishCommand(true, FString::Printf(TEXT("已抵达 %s 前缘可交互位置（剩余距离 %.0fcm，耗时 %.1fs）"), *MoveTargetLabel, DistToGoal2D, MoveElapsedSeconds), 0.20f);
				return;
			}
			ActiveMoveWaypoints.Reset();
			bLastStepStuck = true;
			LastStuckReason = FString::Printf(
				TEXT("前往 %s 时角色卡住或被障碍阻挡（%.1fs 内仅移动 %.1fcm，距目标仍 %.0fcm%s）"),
				*MoveTargetLabel,
				CWLivePlaytestConstants::StuckCheckIntervalSeconds,
				MovedDist2D,
				DistToGoal2D,
				bCurrentMovePathPartial ? TEXT("，且导航路径不完整") : TEXT(""));
			QueueAutoScreenshot(TEXT("stuck_or_path_anomaly"), LastStuckReason);
			FinishCommand(false, LastStuckReason, 0.15f);
			return;
		}
	}

	if (MoveElapsedSeconds >= MoveTimeoutSeconds)
	{
		ActiveMoveWaypoints.Reset();
		bLastStepStuck = true;
		LastStuckReason = FString::Printf(
			TEXT("前往 %s 超时（%.1fs），距目标仍 %.0fcm%s"),
			*MoveTargetLabel,
			MoveTimeoutSeconds,
			DistToGoal2D,
			bCurrentMovePathPartial ? TEXT("，导航路径不完整") : TEXT(""));
		QueueAutoScreenshot(TEXT("stuck_or_path_anomaly"), LastStuckReason);
		FinishCommand(false, LastStuckReason, 0.15f);
	}
}

void UCWLivePlaytestSubsystem::HandleLookAtAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PlayerChar || !PC)
	{
		FinishCommand(false, TEXT("玩家控制器未就绪。"), 0.05f);
		return;
	}

	FString TargetQuery;
	if (ArgsObj.IsValid() && ArgsObj->TryGetStringField(TEXT("target"), TargetQuery) && !TargetQuery.TrimStartAndEnd().IsEmpty())
	{
		FVector GoalLoc;
		FString Label;
		float AcceptRadius = 160.0f;
		if (!ResolveTargetLocation(TargetQuery, GoalLoc, Label, AcceptRadius))
		{
			FinishCommand(false, FString::Printf(TEXT("未找到注视目标: %s"), *TargetQuery), 0.05f);
			return;
		}
		const FRotator LookRot = (GoalLoc - PlayerChar->GetActorLocation()).Rotation();
		PC->SetControlRotation(FRotator(FMath::Clamp(LookRot.Pitch, -35.0f, 25.0f), LookRot.Yaw, 0.0f));
		FinishCommand(true, FString::Printf(TEXT("已转向注视 %s。"), *Label), 0.15f);
		return;
	}

	double Yaw = PC->GetControlRotation().Yaw;
	double Pitch = -8.0;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetNumberField(TEXT("yaw"), Yaw);
		ArgsObj->TryGetNumberField(TEXT("pitch"), Pitch);
	}
	PC->SetControlRotation(FRotator(FMath::Clamp(static_cast<float>(Pitch), -45.0f, 35.0f), static_cast<float>(Yaw), 0.0f));
	FinishCommand(true, FString::Printf(TEXT("已调整视角至 Yaw=%.0f, Pitch=%.0f。"), Yaw, Pitch), 0.12f);
}

void UCWLivePlaytestSubsystem::HandleInteractAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	ACWHUD* HUD = GetPlayerHUD();
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PlayerChar || !PlayerChar->InteractionComponent || !PC)
	{
		FinishCommand(false, TEXT("交互组件尚未就绪。"), 0.05f);
		return;
	}
	if (PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家已阵亡，无法交互。"), 0.05f);
		return;
	}
	if (HUD && HUD->IsAnyModalOpen())
	{
		FinishCommand(false, TEXT("当前有界面打开，请先关闭后再交互。"), 0.05f);
		return;
	}

	FString TargetQuery;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetStringField(TEXT("target"), TargetQuery);
	}
	TargetQuery = TargetQuery.TrimStartAndEnd();

	if (TargetQuery.IsEmpty())
	{
		const bool bOk = PlayerChar->InteractionComponent->TryInteract();
		FinishCommand(bOk, bOk ? TEXT("已触发准星当前聚焦目标交互。") : TEXT("准星当前未对准可交互目标。"), 0.30f);
		return;
	}

	const FVector PlayerLoc = PlayerChar->GetActorLocation();

	if (ACWNPCCharacter* NPC = FindNPCByQuery(TargetQuery))
	{
		const float Dist = FVector::Dist(PlayerLoc, NPC->GetActorLocation());
		if (Dist > CWLivePlaytestConstants::MaxInteractRangeCm)
		{
			FinishCommand(false, FString::Printf(TEXT("距离 %s 过远（%.0fcm > %.0fcm），请先 move_to 靠近。"),
				*NPC->DisplayName.ToString(), Dist, CWLivePlaytestConstants::MaxInteractRangeCm), 0.05f);
			return;
		}
		const FVector LookDir = (NPC->GetActorLocation() - PlayerLoc).GetSafeNormal2D();
		if (!LookDir.IsNearlyZero())
		{
			PC->SetControlRotation(FRotator(-6.0f, LookDir.Rotation().Yaw, 0.0f));
		}
		const bool bOk = PlayerChar->InteractionComponent->InteractWithNPC(NPC);
		FinishCommand(bOk, bOk
			? FString::Printf(TEXT("已与 %s 发起交互。"), *NPC->DisplayName.ToString())
			: FString::Printf(TEXT("无法与 %s 交互。"), *NPC->DisplayName.ToString()), 0.35f);
		return;
	}

	if (ACWInteractableActor* Prop = FindInteractableByQuery(TargetQuery))
	{
		const float Dist = FVector::Dist2D(PlayerLoc, Prop->GetActorLocation());
		const float AllowedRange = Prop->GetMaxInteractDistanceCm();
		if (Dist > AllowedRange)
		{
			FinishCommand(false, FString::Printf(TEXT("距离 %s 过远（%.0fcm > %.0fcm），请先 move_to 靠近。"),
				*Prop->DisplayName.ToString(), Dist, AllowedRange), 0.05f);
			return;
		}
		const FVector LookDir = (Prop->GetActorLocation() - PlayerLoc).GetSafeNormal2D();
		if (!LookDir.IsNearlyZero())
		{
			PC->SetControlRotation(FRotator(-10.0f, LookDir.Rotation().Yaw, 0.0f));
		}
		const bool bOk = PlayerChar->InteractionComponent->InteractWithInteractable(Prop);
		FinishCommand(bOk, bOk
			? FString::Printf(TEXT("已交互 %s。"), *Prop->DisplayName.ToString())
			: FString::Printf(TEXT("交互 %s 未触发效果。"), *Prop->DisplayName.ToString()), 0.30f);
		return;
	}

	if (ACWItemActor* Item = FindItemByQuery(TargetQuery))
	{
		const float Dist = FVector::Dist(PlayerLoc, Item->GetActorLocation());
		if (Dist > CWLivePlaytestConstants::MaxInteractRangeCm)
		{
			FinishCommand(false, FString::Printf(TEXT("距离地面物品 %s 过远（%.0fcm），请先 move_to 靠近。"),
				*Item->DisplayName.ToString(), Dist), 0.05f);
			return;
		}
		const bool bOk = PlayerChar->InteractionComponent->InteractWithItem(Item);
		FinishCommand(bOk, bOk
			? FString::Printf(TEXT("已拾取 %s。"), *Item->DisplayName.ToString())
			: FString::Printf(TEXT("拾取 %s 失败。"), *Item->DisplayName.ToString()), 0.25f);
		return;
	}

	FinishCommand(false, FString::Printf(TEXT("附近未找到可交互目标: %s"), *TargetQuery), 0.05f);
}

void UCWLivePlaytestSubsystem::HandleDialogueChooseAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWHUD* HUD = GetPlayerHUD();
	if (!HUD || !HUD->IsDialogueOpen())
	{
		FinishCommand(false, TEXT("当前未打开对话窗口，无法选择对话项。"), 0.05f);
		return;
	}

	FString RequestedChoiceId;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetStringField(TEXT("choice_id"), RequestedChoiceId);
	}
	RequestedChoiceId = RequestedChoiceId.TrimStartAndEnd();

	int32 Index = -1;
	const bool bHasIndex = ArgsObj.IsValid() && ArgsObj->TryGetNumberField(TEXT("index"), Index);
	if (RequestedChoiceId.IsEmpty() && !bHasIndex)
	{
		FinishCommand(false, TEXT("dialogue_choose 缺少参数 index（从 0 开始）或 choice_id。"), 0.05f);
		return;
	}

	// 校验索引边界与禁用状态（必须与 HUD 展示与 ExecuteChannelOption 使用同一份排序及 1-based 索引）
	if (HUD->CurrentDialogueNPC && HUD->CurrentDialogueNPC->DialogueSession)
	{
		UCWDialogueSession* Session = HUD->CurrentDialogueNPC->DialogueSession;
		if (Session->bIsEnded)
		{
			FinishCommand(false, TEXT("当前对话已结束。"), 0.05f);
			return;
		}
		TArray<FCWDialogueChoice> OrderedChoices;
		TArray<int32> SessionIndices;
		TArray<int32> Tiers;
		TArray<bool> VisitedFlags;
		UCWDialogueInteractionService::GetOrderedExecutableChoices(Session, OrderedChoices, SessionIndices, Tiers, VisitedFlags);
		if (!RequestedChoiceId.IsEmpty())
		{
			Index = INDEX_NONE;
			for (int32 i = 0; i < OrderedChoices.Num(); ++i)
			{
				if (OrderedChoices[i].ChoiceID.ToString().Equals(RequestedChoiceId, ESearchCase::IgnoreCase))
				{
					Index = i;
					break;
				}
			}
			if (!OrderedChoices.IsValidIndex(Index))
			{
				FinishCommand(false, FString::Printf(TEXT("未找到匹配的对话选项 choice_id: %s"), *RequestedChoiceId), 0.05f);
				return;
			}
		}
		if (!OrderedChoices.IsValidIndex(Index))
		{
			FinishCommand(false, FString::Printf(TEXT("对话选项索引越界: %d（当前共 %d 项）"), Index, OrderedChoices.Num()), 0.05f);
			return;
		}
		FString DisabledReason;
		if (!Session->CanChooseOption(OrderedChoices[Index], DisabledReason))
		{
			FinishCommand(false, FString::Printf(TEXT("选项 [%d] 当前不可选: %s"), Index, *DisabledReason), 0.05f);
			return;
		}
	}
	else if (HUD->CurrentDialogueInteractable)
	{
		UCWDialogueInteractionService::RefreshSceneDialogueOptions(HUD);
		if (!RequestedChoiceId.IsEmpty())
		{
			Index = INDEX_NONE;
			for (int32 i = 0; i < HUD->SceneDialogueActionIDs.Num(); ++i)
			{
				if (HUD->SceneDialogueActionIDs[i].ToString().Equals(RequestedChoiceId, ESearchCase::IgnoreCase))
				{
					Index = i;
					break;
				}
			}
		}
		if (!HUD->SceneDialogueActionIDs.IsValidIndex(Index))
		{
			FinishCommand(false, FString::Printf(TEXT("场景交互选项索引越界: %d（当前共 %d 项）"), Index, HUD->SceneDialogueActionIDs.Num()), 0.05f);
			return;
		}
	}

	// 与真实玩家点击一致：若打字机尚未播完先补全，再按 HUD 约定的 1-based OptionIndex 触发
	if (!HUD->IsDialogueTypewriterComplete())
	{
		HUD->SkipDialogueTypewriter();
	}
	HUD->DialogueScrollOffset = 0;
	HUD->ExecuteChannelOption(Index + 1);
	FinishCommand(true, FString::Printf(TEXT("已执行对话选项 [%d]。"), Index), 0.35f);
}

void UCWLivePlaytestSubsystem::HandleDialogueBackAction()
{
	ACWHUD* HUD = GetPlayerHUD();
	if (!HUD || !HUD->IsDialogueOpen())
	{
		FinishCommand(false, TEXT("当前未打开对话窗口。"), 0.05f);
		return;
	}

	if (HUD->CurrentDialogueNPC && HUD->CurrentDialogueNPC->DialogueSession && HUD->CurrentDialogueNPC->DialogueSession->IsInSubmenu())
	{
		HUD->CurrentDialogueNPC->DialogueSession->PopMenuLevel();
		FinishCommand(true, TEXT("已返回上一级对话菜单。"), 0.20f);
		return;
	}

	HUD->CloseDialogue();
	FinishCommand(true, TEXT("已关闭对话窗口。"), 0.25f);
}

void UCWLivePlaytestSubsystem::HandleTradeExecuteAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWHUD* HUD = GetPlayerHUD();
	ACWGameModeBase* GM = GetCWGameMode();
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	if (!HUD || !HUD->IsTradeOpen() || !HUD->GetCurrentTradeNPC())
	{
		FinishCommand(false, TEXT("当前未打开商店交易界面，请先通过与商人对话进入交易。"), 0.05f);
		return;
	}
	if (!GM || !GM->WorldSimulation)
	{
		FinishCommand(false, TEXT("世界仿真器未就绪。"), 0.05f);
		return;
	}

	TArray<FCWBarterLineItem> BuyItems;
	TArray<FCWBarterLineItem> SellItems;

	auto ParseLineArray = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, TArray<FCWBarterLineItem>& OutList)
	{
		const TArray<TSharedPtr<FJsonValue>>* ArrPtr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(FieldName, ArrPtr) || !ArrPtr)
		{
			return;
		}
		for (const TSharedPtr<FJsonValue>& Val : *ArrPtr)
		{
			const TSharedPtr<FJsonObject> ItemObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!ItemObj.IsValid())
			{
				continue;
			}
			FString ItemIdStr;
			int32 Qty = 1;
			if (ItemObj->TryGetStringField(TEXT("item_id"), ItemIdStr) && !ItemIdStr.IsEmpty())
			{
				ItemObj->TryGetNumberField(TEXT("qty"), Qty);
				if (Qty > 0)
				{
					FCWBarterLineItem Line;
					Line.ItemID = FName(*ItemIdStr);
					Line.Quantity = Qty;
					OutList.Add(Line);
				}
			}
		}
	};

	ParseLineArray(ArgsObj, TEXT("buy"), BuyItems);
	ParseLineArray(ArgsObj, TEXT("sell"), SellItems);

	if (BuyItems.Num() == 0 && SellItems.Num() == 0)
	{
		FinishCommand(false, TEXT("trade_execute 需要至少提供 buy 或 sell 清单。"), 0.05f);
		return;
	}

	const int32 BarterSkill = (PlayerChar && PlayerChar->SpecialStats) ? PlayerChar->SpecialStats->GetBarter() : 20;
	const FName MerchantID = HUD->GetCurrentTradeNPC()->NPCID;
	const FCWBarterTransactionResult TxResult = GM->WorldSimulation->ExecuteBarterTransaction(MerchantID, BuyItems, SellItems, BarterSkill);

	if (TxResult.bSuccess)
	{
		bLastTradeSettledThisStep = true;
		HUD->ShowNotification(TxResult.Message, FLinearColor(0.95f, 0.85f, 0.35f), 3.0f);
	}
	FinishCommand(TxResult.bSuccess, TxResult.Message.IsEmpty()
		? (TxResult.bSuccess ? TEXT("交易结算成功。") : TEXT("交易结算被规则拒绝。"))
		: TxResult.Message, 0.30f);
}

void UCWLivePlaytestSubsystem::HandleTradeCloseAction()
{
	ACWHUD* HUD = GetPlayerHUD();
	if (!HUD || !HUD->IsTradeOpen())
	{
		FinishCommand(false, TEXT("当前未打开交易界面。"), 0.05f);
		return;
	}
	HUD->CloseTrade();
	FinishCommand(true, TEXT("已关闭交易界面。"), 0.20f);
}

void UCWLivePlaytestSubsystem::HandleInventoryUseAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	if (!PlayerChar || PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家已阵亡，无法使用或查阅随身物品。"), 0.05f);
		return;
	}
	ACWHUD* HUD = GetPlayerHUD();
	ACWGameModeBase* GM = GetCWGameMode();
	int32 Index = -1;
	if (!HUD || !ArgsObj.IsValid() || !ArgsObj->TryGetNumberField(TEXT("index"), Index) || Index < 0)
	{
		FinishCommand(false, TEXT("inventory_use 需要有效的背包槽位 index。"), 0.05f);
		return;
	}
	if (GM && GM->WorldState)
	{
		if (const FCWItemStackContainer* Inv = GM->WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			if (!Inv->Stacks.IsValidIndex(Index) || Inv->Stacks[Index].Count <= 0)
			{
				FinishCommand(false, FString::Printf(TEXT("背包槽位 [%d] 无有效物品。"), Index), 0.05f);
				return;
			}
		}
	}
	FCWInventoryUseResult UseRes;
	const bool bOk = UCWUIManagerSubsystem::UseInventoryItemWithResult(HUD, Index, UseRes);
	const FString Msg = !UseRes.NotificationMsg.IsEmpty()
		? UseRes.NotificationMsg
		: (bOk ? FString::Printf(TEXT("已使用背包槽位 [%d] 物品。"), Index) : FString::Printf(TEXT("无法使用背包槽位 [%d] 物品。"), Index));
	FinishCommand(bOk, Msg, 0.25f);
}

void UCWLivePlaytestSubsystem::HandleInventoryDropAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	if (!PlayerChar || PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家已阵亡，无法丢弃物品。"), 0.05f);
		return;
	}
	ACWHUD* HUD = GetPlayerHUD();
	ACWGameModeBase* GM = GetCWGameMode();
	int32 Index = -1;
	if (!HUD || !ArgsObj.IsValid() || !ArgsObj->TryGetNumberField(TEXT("index"), Index) || Index < 0)
	{
		FinishCommand(false, TEXT("inventory_drop 需要有效的背包槽位 index。"), 0.05f);
		return;
	}
	if (GM && GM->WorldState)
	{
		if (const FCWItemStackContainer* Inv = GM->WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			if (!Inv->Stacks.IsValidIndex(Index) || Inv->Stacks[Index].Count <= 0)
			{
				FinishCommand(false, FString::Printf(TEXT("背包槽位 [%d] 无有效物品。"), Index), 0.05f);
				return;
			}
			if (Inv->Stacks[Index].ItemID == FName(TEXT("Item_PlayerCoins")))
			{
				FinishCommand(false, TEXT("行省银币属于货币，无法丢弃到地面。"), 0.05f);
				return;
			}
		}
	}
	HUD->DropInventoryItem(Index);
	FinishCommand(true, FString::Printf(TEXT("已尝试丢弃背包槽位 [%d] 物品。"), Index), 0.25f);
}

void UCWLivePlaytestSubsystem::HandleLootAction(const FString& ActionName, const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	if (!PlayerChar || PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家已阵亡，无法搜刮物品。"), 0.05f);
		return;
	}
	ACWHUD* HUD = GetPlayerHUD();
	if (!HUD || !HUD->IsLootingOpen())
	{
		FinishCommand(false, TEXT("当前未打开搜刮界面。"), 0.05f);
		return;
	}
	if (ActionName == TEXT("loot_all"))
	{
		HUD->LootAllItems();
		FinishCommand(true, TEXT("已执行一键搜刮全部物品。"), 0.25f);
		return;
	}
	if (ActionName == TEXT("loot_close"))
	{
		HUD->CloseLooting();
		FinishCommand(true, TEXT("已关闭搜刮界面。"), 0.20f);
		return;
	}
	int32 Index = 0;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetNumberField(TEXT("index"), Index);
	}
	if (ACWGameModeBase* GM = GetCWGameMode(); GM && GM->WorldState)
	{
		FName ContainerID = NAME_None;
		if (HUD->CurrentLootingInteractable)
		{
			ContainerID = HUD->CurrentLootingInteractable->InteractableID;
		}
		else if (HUD->CurrentLootingNPC)
		{
			ContainerID = HUD->CurrentLootingNPC->GetPocketContainerID();
		}
		if (const FCWItemStackContainer* Cont = !ContainerID.IsNone() ? GM->WorldState->FindContainer(ContainerID) : nullptr)
		{
			if (!Cont->Stacks.IsValidIndex(Index) || Cont->Stacks[Index].Count <= 0)
			{
				FinishCommand(false, FString::Printf(TEXT("搜刮槽位 [%d] 越界或为空（当前共 %d 项）。"), Index, Cont->Stacks.Num()), 0.05f);
				return;
			}
		}
	}
	HUD->LootItem(Index);
	FinishCommand(true, FString::Printf(TEXT("已尝试搜刮槽位 [%d]。"), Index), 0.25f);
}

void UCWLivePlaytestSubsystem::HandleOpenUIAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	if (!PlayerChar || PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家已阵亡，无法打开常规界面。"), 0.05f);
		return;
	}
	ACWHUD* HUD = GetPlayerHUD();
	if (!HUD)
	{
		FinishCommand(false, TEXT("HUD 尚未就绪。"), 0.05f);
		return;
	}

	FString Panel;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetStringField(TEXT("panel"), Panel);
	}
	Panel = Panel.TrimStartAndEnd().ToLower();

	bool bOpened = false;
	if (Panel == TEXT("inventory"))
	{
		HUD->OpenInventory();
		bOpened = HUD->IsInventoryOpen();
	}
	else if (Panel == TEXT("quest_log") || Panel == TEXT("quests") || Panel == TEXT("questlog"))
	{
		HUD->OpenQuestLog();
		bOpened = HUD->IsQuestLogOpen();
	}
	else if (Panel == TEXT("map"))
	{
		HUD->OpenMap();
		bOpened = HUD->IsMapOpen();
	}
	else if (Panel == TEXT("character_sheet") || Panel == TEXT("stats") || Panel == TEXT("charactersheet"))
	{
		HUD->OpenCharacterSheet();
		bOpened = HUD->IsCharacterSheetOpen();
	}
	else
	{
		FinishCommand(false, FString::Printf(TEXT("不支持的界面名: %s（支持 inventory / quest_log / map / character_sheet）"), *Panel), 0.05f);
		return;
	}

	if (!bOpened)
	{
		FinishCommand(false, FString::Printf(TEXT("打开界面失败（当前状态受阻，仍停留在 %s）: %s"),
			*ResolveActiveModalTag(HUD), *Panel), 0.15f);
		return;
	}

	FinishCommand(true, FString::Printf(TEXT("已打开界面: %s"), *Panel), 0.30f);
}

void UCWLivePlaytestSubsystem::HandleCloseUIAction()
{
	ACWHUD* HUD = GetPlayerHUD();
	if (!HUD)
	{
		FinishCommand(false, TEXT("HUD 尚未就绪。"), 0.05f);
		return;
	}
	HUD->CloseAllModalStates();
	FinishCommand(true, TEXT("已关闭当前所有模态界面。"), 0.20f);
}

void UCWLivePlaytestSubsystem::HandleCombatAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	ACWHUD* HUD = GetPlayerHUD();
	if (!PlayerChar || PlayerChar->IsDead())
	{
		FinishCommand(false, TEXT("玩家无法执行战斗动作。"), 0.05f);
		return;
	}
	if (HUD && HUD->IsAnyModalOpen())
	{
		FinishCommand(false, TEXT("当前有界面打开，无法执行战斗动作。"), 0.05f);
		return;
	}

	FString MoveType;
	if (!ArgsObj.IsValid() || !ArgsObj->TryGetStringField(TEXT("type"), MoveType) || MoveType.TrimStartAndEnd().IsEmpty())
	{
		FinishCommand(false, TEXT("combat_action 缺少参数 type（支持 light_attack / heavy_attack / dodge / toggle_crouch）。"), 0.05f);
		return;
	}
	MoveType = MoveType.TrimStartAndEnd().ToLower();

	UCWCombatComponent* Combat = PlayerChar->GetCombatComponent();
	bool bOk = false;
	if (MoveType == TEXT("light_attack"))
	{
		bOk = Combat ? Combat->RequestLightAttack() : false;
	}
	else if (MoveType == TEXT("heavy_attack"))
	{
		bOk = Combat ? Combat->RequestHeavyAttack() : false;
	}
	else if (MoveType == TEXT("dodge"))
	{
		const FVector DodgeDir = -PlayerChar->GetActorForwardVector();
		bOk = Combat ? Combat->RequestDodge(DodgeDir) : false;
	}
	else if (MoveType == TEXT("toggle_crouch"))
	{
		if (UCWLocomotionComponent* Loco = PlayerChar->GetLocomotionComponent())
		{
			Loco->ToggleStealthMode();
			bOk = true;
		}
	}
	else
	{
		FinishCommand(false, FString::Printf(TEXT("不支持的战斗动作: %s（支持 light_attack / heavy_attack / dodge / toggle_crouch）"), *MoveType), 0.05f);
		return;
	}

	const float SettleSeconds = (MoveType == TEXT("dodge")) ? 0.75f : 0.45f;
	if (!bOk && Combat)
	{
		FinishCommand(false, FString::Printf(TEXT("战斗/姿态动作 %s 未触发（当前耐力 %.0f/%.0f）。"),
			*MoveType, Combat->CurrentStamina, Combat->MaxStamina), SettleSeconds);
		return;
	}
	FinishCommand(bOk, FString::Printf(TEXT("战斗/姿态动作 %s 执行%s。"), *MoveType, bOk ? TEXT("成功") : TEXT("未触发")), SettleSeconds);
}

void UCWLivePlaytestSubsystem::HandleQuickLoadAction()
{
	ACWGameModeBase* GM = GetCWGameMode();
	if (!GM || !GM->SaveManager)
	{
		FinishCommand(false, TEXT("存档管理器未就绪，无法读档。"), 0.05f);
		return;
	}
	const bool bLoaded = GM->SaveManager->QuickLoad();
	FinishCommand(bLoaded, bLoaded ? TEXT("已执行快速读档（QuickLoad）。") : TEXT("未找到可用的快速存档。"), 0.35f);
}

void UCWLivePlaytestSubsystem::HandleWaitAction(const TSharedPtr<FJsonObject>& ArgsObj)
{
	double Seconds = 1.5;
	if (ArgsObj.IsValid())
	{
		ArgsObj->TryGetNumberField(TEXT("seconds"), Seconds);
	}
	WaitTimer = FMath::Clamp(static_cast<float>(Seconds), 0.2f, 5.0f);
	ActiveResultMessage = FString::Printf(TEXT("已等待 %.1f 秒观察世界演化。"), WaitTimer);
	Phase = EBridgePhase::Waiting;
}

void UCWLivePlaytestSubsystem::FinishCommand(bool bOk, const FString& ResultMessage, float SettleDelay)
{
	ActiveActionOk = bOk;
	ActiveResultMessage = ResultMessage;
	SettleTimer = FMath::Max(0.05f, SettleDelay);
	Phase = EBridgePhase::Settling;
}

void UCWLivePlaytestSubsystem::EvaluateAutoScreenshotTriggers()
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	ACWHUD* HUD = GetPlayerHUD();
	ACWGameModeBase* GM = GetCWGameMode();
	UWorld* World = GetWorld();
	if (!PlayerChar || !HUD || !GM || !GM->WorldState || !World)
	{
		return;
	}

	const UCWWorldState* WS = GM->WorldState;
	const FVector PlayerLoc = PlayerChar->GetActorLocation();
	FString ZoneDisplayName;
	const FName CurrentZoneID = ResolvePlayerCurrentZone(PlayerLoc, ZoneDisplayName);
	const FString CurrentModalTag = ResolveActiveModalTag(HUD);

	// 统计当前战斗/死亡/门禁/赏金/任务状态
	bool bInCombat = false;
	if (UCWCombatComponent* Combat = PlayerChar->GetCombatComponent())
	{
		bInCombat = Combat->IsInCombatStance();
	}
	int32 DeadNPCCount = 0;
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		TArray<ACWNPCCharacter*> AllNPCs;
		Spatial->GetAllRegisteredNPCs(AllNPCs, false);
		for (ACWNPCCharacter* NPC : AllNPCs)
		{
			if (!NPC)
			{
				continue;
			}
			if (NPC->IsDead())
			{
				DeadNPCCount++;
			}
			else if (NPC->IsCombatActive() && FVector::Dist2D(PlayerLoc, NPC->GetActorLocation()) < 1600.0f)
			{
				bInCombat = true;
			}
		}
	}

	TSet<FName> OpenedGateIDs;
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
	{
		TArray<ACWInteractableActor*> AllProps;
		Spatial->GetAllRegisteredInteractables(AllProps);
		for (ACWInteractableActor* Prop : AllProps)
		{
			if (Prop && Prop->bIsOpened &&
				(Prop->InteractableType == ECWInteractableType::Gate ||
				 Prop->InteractableType == ECWInteractableType::WoodDoor ||
				 Prop->InteractableType == ECWInteractableType::VentHatch))
			{
				OpenedGateIDs.Add(Prop->InteractableID);
			}
		}
	}

	const bool bPlayerDead = PlayerChar->IsDead();
	const int32 CurrentBounty = WS->GetBounty(FName(TEXT("Player")));
	const int32 CurrentCoins = WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));

	TMap<FName, uint8> CurrentQuestLifecycles;
	if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
	{
		for (const FCWQuestRuntimeState& Q : QuestWeb->GetAllQuestsSnapshot(WS))
		{
			CurrentQuestLifecycles.Add(Q.QuestID, static_cast<uint8>(Q.Lifecycle));
		}
	}

	if (!bBaselineInitialized)
	{
		bBaselineInitialized = true;
		LastObservedZoneID = CurrentZoneID;
		LastActiveModalTag = CurrentModalTag;
		bLastInCombat = bInCombat;
		bLastPlayerDead = bPlayerDead;
		LastBounty = CurrentBounty;
		LastCoins = CurrentCoins;
		LastDeadNPCCount = DeadNPCCount;
		LastOpenedGateIDs = OpenedGateIDs;
		LastQuestLifecycles = CurrentQuestLifecycles;
		LastWorldEventSeqID = WS->GetCurrentSeqID();
		if (!CurrentZoneID.IsNone())
		{
			VisitedLandmarks.Add(ZoneDisplayName);
			QueueAutoScreenshot(TEXT("zone_or_landmark"), FString::Printf(TEXT("初始出生区域巡检: %s"), *ZoneDisplayName));
		}
		return;
	}

	// 1) 进入新区域
	if (!CurrentZoneID.IsNone() && CurrentZoneID != LastObservedZoneID)
	{
		QueueAutoScreenshot(TEXT("zone_or_landmark"), FString::Printf(TEXT("进入新区域: %s"), *ZoneDisplayName));
	}

	// 2) 打开重要 UI 界面（对话/商店/背包/搜刮/任务/地图/角色面板/文书）
	if (CurrentModalTag != TEXT("None") && CurrentModalTag != LastActiveModalTag)
	{
		QueueAutoScreenshot(TEXT("ui_panel_opened"), FString::Printf(TEXT("打开界面: %s"), *CurrentModalTag));
	}

	// 3) 重大状态变化（开打、倒地、门禁放行、交易结算、通缉变化、任务状态跃迁）
	TArray<FString> MajorReasons;
	if (bInCombat && !bLastInCombat)
	{
		MajorReasons.Add(TEXT("进入战斗状态"));
	}
	if (bPlayerDead && !bLastPlayerDead)
	{
		MajorReasons.Add(TEXT("玩家倒地阵亡"));
	}
	if (DeadNPCCount > LastDeadNPCCount)
	{
		MajorReasons.Add(TEXT("有 NPC 倒地阵亡"));
	}
	for (const FName& GateID : OpenedGateIDs)
	{
		if (!LastOpenedGateIDs.Contains(GateID))
		{
			MajorReasons.Add(FString::Printf(TEXT("门禁/通道已开启(%s)"), *GateID.ToString()));
		}
	}
	if (bLastTradeSettledThisStep)
	{
		MajorReasons.Add(FString::Printf(TEXT("交易结算完成(银币 %d -> %d)"), LastCoins, CurrentCoins));
	}
	if (CurrentBounty != LastBounty)
	{
		MajorReasons.Add(FString::Printf(TEXT("通缉悬赏变更(%d -> %d)"), LastBounty, CurrentBounty));
	}
	for (const TPair<FName, uint8>& Pair : CurrentQuestLifecycles)
	{
		const uint8* Prev = LastQuestLifecycles.Find(Pair.Key);
		if (Prev && *Prev != Pair.Value)
		{
			MajorReasons.Add(FString::Printf(TEXT("任务状态变更(%s)"), *Pair.Key.ToString()));
		}
	}
	if (MajorReasons.Num() > 0)
	{
		QueueAutoScreenshot(TEXT("major_state_change"), FString::Join(MajorReasons, TEXT("；")));
	}

	LastObservedZoneID = CurrentZoneID;
	LastActiveModalTag = CurrentModalTag;
	bLastInCombat = bInCombat;
	bLastPlayerDead = bPlayerDead;
	LastBounty = CurrentBounty;
	LastCoins = CurrentCoins;
	LastDeadNPCCount = DeadNPCCount;
	LastOpenedGateIDs = OpenedGateIDs;
	LastQuestLifecycles = CurrentQuestLifecycles;
}

void UCWLivePlaytestSubsystem::ResetWalkScreenshotBudgetForMove(const FVector& StartLoc)
{
	LastWalkSampleLocation = StartLoc;
	bHasLastWalkSample = true;
	WalkDistanceSinceLastShotCm = 0.0f;
	WalkScreenshotsThisMove = 0;
	NextWalkScreenshotThresholdCm = WalkScreenshotRng.FRandRange(
		CWLivePlaytestConstants::WalkScreenshotMinDistanceCm,
		CWLivePlaytestConstants::WalkScreenshotMaxDistanceCm);
}

void UCWLivePlaytestSubsystem::MaybeQueueWalkViewScreenshot(
	const FVector& CurrentLoc,
	const FVector& MoveDir,
	float DistToGoal2D)
{
	if (!bHasLastWalkSample)
	{
		LastWalkSampleLocation = CurrentLoc;
		bHasLastWalkSample = true;
		return;
	}

	const float StepMoved2D = FVector::Dist2D(CurrentLoc, LastWalkSampleLocation);
	if (StepMoved2D >= 2.0f && StepMoved2D < 250.0f)
	{
		WalkDistanceSinceLastShotCm += StepMoved2D;
	}
	LastWalkSampleLocation = CurrentLoc;

	if (WalkScreenshotsThisMove >= CWLivePlaytestConstants::WalkScreenshotMaxPerMove ||
		WalkScreenshotsThisSession >= CWLivePlaytestConstants::WalkScreenshotMaxPerSession ||
		WalkScreenshotCooldownTimer > 0.0f ||
		WalkDistanceSinceLastShotCm < NextWalkScreenshotThresholdCm ||
		DistToGoal2D <= MoveAcceptRadius + CWLivePlaytestConstants::WalkScreenshotGoalMarginCm ||
		bHasInFlightScreenshot ||
		FScreenshotRequest::IsScreenshotRequested())
	{
		return;
	}

	const float CamYaw = !MoveDir.IsNearlyZero() ? MoveDir.Rotation().Yaw : 0.0f;
	const FString Reason = FString::Printf(
		TEXT("步行途中随机视野抽检（前往 %s，距上次采样步行 %.0fcm，坐标 %.0f,%.0f，Yaw %.0f°）"),
		*MoveTargetLabel,
		WalkDistanceSinceLastShotCm,
		CurrentLoc.X,
		CurrentLoc.Y,
		CamYaw);

	WalkDistanceSinceLastShotCm = 0.0f;
	NextWalkScreenshotThresholdCm = WalkScreenshotRng.FRandRange(
		CWLivePlaytestConstants::WalkScreenshotMinDistanceCm,
		CWLivePlaytestConstants::WalkScreenshotMaxDistanceCm);
	WalkScreenshotCooldownTimer = CWLivePlaytestConstants::WalkScreenshotCooldownSeconds;
	WalkScreenshotsThisMove++;
	WalkScreenshotsThisSession++;
	QueueAutoScreenshot(TEXT("walk_random_view"), Reason, true);
}

void UCWLivePlaytestSubsystem::QueueAutoScreenshot(const FString& Trigger, const FString& Reason, bool bAllowMultiplePerStep)
{
	// 同一步骤同一触发类型默认去重（同时检查已完成队列与待拍队列），避免同帧覆盖丢失；
	// 步行途中随机视野抽检（walk_random_view）允许在单次长距离移动中按预算拍多张。
	if (!bAllowMultiplePerStep)
	{
		for (const FAutoScreenshotRecord& Existing : StepScreenshots)
		{
			if (Existing.Trigger == Trigger)
			{
				return;
			}
		}
		for (const FAutoScreenshotRecord& Queued : PendingScreenshots)
		{
			if (Queued.Trigger == Trigger)
			{
				return;
			}
		}
	}

	ScreenshotCounter++;
	const FString Stem = FString::Printf(TEXT("step_%03d_%03d_%s"), ActiveCommandSeq, ScreenshotCounter, *SanitizeFileStem(Trigger));
	const FString RequestedPath = ScreenshotsDir / (Stem + TEXT(".png"));

	FAutoScreenshotRecord Record;
	Record.FilePath = FPaths::ConvertRelativePathToFull(RequestedPath);
	Record.Trigger = Trigger;
	Record.Reason = Reason;
	Record.StepSeq = ActiveCommandSeq;
	Record.TimestampUtc = FDateTime::UtcNow().ToIso8601();

	if (ACWCharacter* PlayerChar = GetPlayerCharacter())
	{
		Record.PlayerLocation = PlayerChar->GetActorLocation();
		FString DummyZoneName;
		Record.ZoneID = ResolvePlayerCurrentZone(Record.PlayerLocation, DummyZoneName).ToString();
	}
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			Record.CameraRotation = PC->GetControlRotation();
		}
	}
	if (ACWHUD* HUD = GetPlayerHUD())
	{
		Record.ActiveUI = ResolveActiveModalTag(HUD);
	}

	PendingScreenshots.Add(Record);
	if (!bHasInFlightScreenshot && !FScreenshotRequest::IsScreenshotRequested())
	{
		DispatchNextPendingScreenshot();
	}
}

bool UCWLivePlaytestSubsystem::DispatchNextPendingScreenshot()
{
	if (PendingScreenshots.Num() == 0 || FScreenshotRequest::IsScreenshotRequested())
	{
		return false;
	}

	FAutoScreenshotRecord Record = PendingScreenshots[0];
	PendingScreenshots.RemoveAt(0);

	// Ensure target directory exists before requesting screenshot (prevents silent drops on missing dirs).
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Record.FilePath), true);
	FScreenshotRequest::RequestScreenshot(Record.FilePath, true, false);
	FString ActualPath = FScreenshotRequest::GetFilename();
	if (!ActualPath.IsEmpty())
	{
		Record.FilePath = FPaths::ConvertRelativePathToFull(ActualPath);
	}

	ActiveInFlightScreenshot = Record;
	bHasInFlightScreenshot = true;
	ScreenshotFlushTimer = 0.0f;
	return true;
}

void UCWLivePlaytestSubsystem::CompleteInFlightScreenshotIfReady(bool bTimedOut)
{
	if (!bHasInFlightScreenshot)
	{
		return;
	}
	const FAutoScreenshotRecord Record = ActiveInFlightScreenshot;
	bHasInFlightScreenshot = false;
	ScreenshotFlushTimer = 0.0f;
	ActiveInFlightScreenshot = FAutoScreenshotRecord();

	const int64 FileSize = FPaths::FileExists(Record.FilePath) ? IFileManager::Get().FileSize(*Record.FilePath) : -1;
	const bool bFileValid = (FileSize > 0);
	if (bFileValid)
	{
		StepScreenshots.Add(Record);
		AppendScreenshotManifest(Record);
		UE_LOG(LogCWDev, Log, TEXT("[LivePlaytest] AutoScreenshot [%s] -> %s (%lld bytes, %s)"),
			*Record.Trigger, *Record.FilePath, FileSize, *Record.Reason);
	}
	else
	{
		UE_LOG(LogCWDev, Warning, TEXT("[LivePlaytest] AutoScreenshot DROPPED [%s] -> %s (timed_out=%d, file_size=%lld, %s)"),
			*Record.Trigger, *Record.FilePath, bTimedOut ? 1 : 0, FileSize, *Record.Reason);
		// Record failure transparently in manifest without pretending PNG exists.
		AppendScreenshotManifest(Record);
	}
}

void UCWLivePlaytestSubsystem::AppendScreenshotManifest(const FAutoScreenshotRecord& Record)
{
	const int64 FileSize = FPaths::FileExists(Record.FilePath) ? IFileManager::Get().FileSize(*Record.FilePath) : -1;
	const bool bFileExists = (FileSize > 0);
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("session_id"), SessionID);
	Obj->SetNumberField(TEXT("step_seq"), Record.StepSeq);
	Obj->SetStringField(TEXT("trigger"), Record.Trigger);
	Obj->SetStringField(TEXT("reason"), Record.Reason);
	Obj->SetStringField(TEXT("path"), Record.FilePath);
	Obj->SetBoolField(TEXT("file_exists"), bFileExists);
	Obj->SetNumberField(TEXT("file_size_bytes"), bFileExists ? static_cast<double>(FileSize) : 0.0);
	Obj->SetStringField(TEXT("zone_id"), Record.ZoneID);
	Obj->SetStringField(TEXT("active_ui"), Record.ActiveUI);
	Obj->SetStringField(TEXT("timestamp_utc"), Record.TimestampUtc);

	TArray<TSharedPtr<FJsonValue>> LocArr;
	LocArr.Add(MakeShared<FJsonValueNumber>(Record.PlayerLocation.X));
	LocArr.Add(MakeShared<FJsonValueNumber>(Record.PlayerLocation.Y));
	LocArr.Add(MakeShared<FJsonValueNumber>(Record.PlayerLocation.Z));
	Obj->SetArrayField(TEXT("player_location"), LocArr);

	TArray<TSharedPtr<FJsonValue>> RotArr;
	RotArr.Add(MakeShared<FJsonValueNumber>(Record.CameraRotation.Pitch));
	RotArr.Add(MakeShared<FJsonValueNumber>(Record.CameraRotation.Yaw));
	RotArr.Add(MakeShared<FJsonValueNumber>(Record.CameraRotation.Roll));
	Obj->SetArrayField(TEXT("camera_rotation"), RotArr);

	FString Line;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
	FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
	Line += TEXT("\n");

	const FString ManifestPath = BridgeRootDir / TEXT("screenshots_manifest.jsonl");
	FFileHelper::SaveStringToFile(
		Line,
		*ManifestPath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(),
		FILEWRITE_Append);
}

void UCWLivePlaytestSubsystem::FinalizeAndWriteState()
{
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	ACWHUD* HUD = GetPlayerHUD();
	ACWGameModeBase* GM = GetCWGameMode();
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(GetWorld());

	TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
	RootObj->SetNumberField(TEXT("protocol_version"), 1);
	RootObj->SetStringField(TEXT("session_id"), SessionID);
	RootObj->SetNumberField(TEXT("seq"), ActiveCommandSeq);
	RootObj->SetStringField(TEXT("action"), ActiveActionName);
	RootObj->SetBoolField(TEXT("ok"), ActiveActionOk);
	RootObj->SetStringField(TEXT("result_message"), ActiveResultMessage);
	RootObj->SetStringField(TEXT("timestamp_utc"), FDateTime::UtcNow().ToIso8601());
	RootObj->SetBoolField(TEXT("stuck_detected"), bLastStepStuck);
	if (bLastStepStuck)
	{
		RootObj->SetStringField(TEXT("stuck_reason"), LastStuckReason);
	}
	if (bSessionEnded)
	{
		RootObj->SetBoolField(TEXT("session_ended"), true);
		RootObj->SetStringField(TEXT("end_reason"), SessionEndReason);

		TSharedPtr<FJsonObject> DeathObj = MakeShared<FJsonObject>();
		if (PlayerChar)
		{
			FString ZoneName;
			const FVector Loc = PlayerChar->GetActorLocation();
			const FName ZoneID = ResolvePlayerCurrentZone(Loc, ZoneName);
			DeathObj->SetStringField(TEXT("zone_id"), ZoneID.ToString());
			DeathObj->SetStringField(TEXT("zone_name"), ZoneName);
			TArray<TSharedPtr<FJsonValue>> LocArr;
			LocArr.Add(MakeShared<FJsonValueNumber>(Loc.X));
			LocArr.Add(MakeShared<FJsonValueNumber>(Loc.Y));
			LocArr.Add(MakeShared<FJsonValueNumber>(Loc.Z));
			DeathObj->SetArrayField(TEXT("location"), LocArr);
			if (PlayerChar->SpecialStats)
			{
				DeathObj->SetNumberField(TEXT("hp"), PlayerChar->SpecialStats->CurrentHealth);
				DeathObj->SetNumberField(TEXT("max_hp"), PlayerChar->SpecialStats->GetMaxHealth());
			}
		}
		if (GM && GM->WorldState)
		{
			DeathObj->SetNumberField(TEXT("bounty"), GM->WorldState->GetBounty(FName(TEXT("Player"))));
			DeathObj->SetNumberField(TEXT("coins"), GM->WorldState->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins"))));
			if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(GetWorld()))
			{
				int32 ResolvedCount = 0;
				TArray<TSharedPtr<FJsonValue>> ResolvedArr;
				for (const FCWQuestRuntimeState& Q : QuestWeb->GetAllQuestsSnapshot(GM->WorldState))
				{
					if (Q.Lifecycle == ECWQuestLifecycle::Resolved)
					{
						ResolvedCount++;
						ResolvedArr.Add(MakeShared<FJsonValueString>(Q.QuestID.ToString()));
					}
				}
				DeathObj->SetNumberField(TEXT("resolved_quest_count"), ResolvedCount);
				DeathObj->SetArrayField(TEXT("resolved_quests"), ResolvedArr);
			}
		}
		RootObj->SetObjectField(TEXT("death_summary"), DeathObj);
	}

	const FString TextFrame = BuildConciseTextFrame(PlayerChar, HUD, GM, Reg);
	RootObj->SetStringField(TEXT("text_frame"), TextFrame);

	TSharedPtr<FJsonObject> StructuredState = BuildStructuredStateObject(PlayerChar, HUD, GM, Reg);
	RootObj->SetObjectField(TEXT("structured_state"), StructuredState);

	TArray<TSharedPtr<FJsonValue>> ShotsArr;
	for (const FAutoScreenshotRecord& Shot : StepScreenshots)
	{
		TSharedPtr<FJsonObject> ShotObj = MakeShared<FJsonObject>();
		ShotObj->SetStringField(TEXT("path"), Shot.FilePath);
		ShotObj->SetStringField(TEXT("trigger"), Shot.Trigger);
		ShotObj->SetStringField(TEXT("reason"), Shot.Reason);
		ShotObj->SetStringField(TEXT("zone_id"), Shot.ZoneID);
		ShotObj->SetStringField(TEXT("active_ui"), Shot.ActiveUI);
		ShotObj->SetNumberField(TEXT("step_seq"), Shot.StepSeq);
		ShotObj->SetStringField(TEXT("timestamp_utc"), Shot.TimestampUtc);
		ShotsArr.Add(MakeShared<FJsonValueObject>(ShotObj));
	}
	RootObj->SetArrayField(TEXT("auto_screenshots"), ShotsArr);

	if (GM && GM->WorldState)
	{
		LastWorldEventSeqID = GM->WorldState->GetCurrentSeqID();
	}

	WriteJsonFileAtomic(BridgeRootDir / TEXT("state.json"), RootObj);
	if (bSessionEnded)
	{
		WriteSessionEndedFile(RootObj);
	}
}

void UCWLivePlaytestSubsystem::CheckAndTriggerDeathShutdown()
{
	if (bDeathEndSequenceStarted || !bBaselineInitialized)
	{
		return;
	}
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	if (!PlayerChar || !PlayerChar->IsDead())
	{
		return;
	}

	bDeathEndSequenceStarted = true;
	bSessionEnded = true;
	SessionEndReason = TEXT("player_dead");
	bLastPlayerDead = true;
	ActiveMoveWaypoints.Reset();

	// 确保即使玩家在 Idle 间隔期间死亡，也会递增 seq 并写出明确结束信息与死亡截图
	if (Phase == EBridgePhase::Idle)
	{
		ActiveCommandSeq++;
		ActiveActionName = TEXT("player_death_exit");
		StepScreenshots.Reset();
	}

	FString ZoneName = TEXT("未知区域");
	const FVector PlayerLoc = PlayerChar->GetActorLocation();
	ResolvePlayerCurrentZone(PlayerLoc, ZoneName);

	int32 Bounty = 0;
	int32 Coins = 0;
	int32 ResolvedCount = 0;
	if (ACWGameModeBase* GM = GetCWGameMode())
	{
		if (GM->WorldState)
		{
			Bounty = GM->WorldState->GetBounty(FName(TEXT("Player")));
			Coins = GM->WorldState->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
			if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(GetWorld()))
			{
				for (const FCWQuestRuntimeState& Q : QuestWeb->GetAllQuestsSnapshot(GM->WorldState))
				{
					if (Q.Lifecycle == ECWQuestLifecycle::Resolved)
					{
						ResolvedCount++;
					}
				}
			}
		}
	}

	ActiveActionOk = false;
	ActiveResultMessage = FString::Printf(
		TEXT("【试玩结束：玩家阵亡】位于 %s (%.0f, %.0f)，通缉=%d，银币=%d，已达成任务=%d 个；已保存死亡快照并自动退出游戏。"),
		*ZoneName, PlayerLoc.X, PlayerLoc.Y, Bounty, Coins, ResolvedCount);

	QueueAutoScreenshot(TEXT("major_state_change"), TEXT("玩家倒地阵亡，实机试玩会话自动结束"));
	if (!bHasInFlightScreenshot && PendingScreenshots.Num() > 0)
	{
		DispatchNextPendingScreenshot();
	}
	Phase = EBridgePhase::FlushingScreenshot;
	ScreenshotFlushTimer = 0.0f;
	UE_LOG(LogCWDev, Warning, TEXT("[LivePlaytest] %s"), *ActiveResultMessage);
}

void UCWLivePlaytestSubsystem::WriteSessionEndedFile(const TSharedPtr<FJsonObject>& FinalStateObj)
{
	if (!FinalStateObj.IsValid())
	{
		return;
	}
	TSharedPtr<FJsonObject> EndObj = MakeShared<FJsonObject>();
	EndObj->SetNumberField(TEXT("protocol_version"), 1);
	EndObj->SetStringField(TEXT("session_id"), SessionID);
	EndObj->SetNumberField(TEXT("final_seq"), ActiveCommandSeq);
	EndObj->SetStringField(TEXT("end_reason"), SessionEndReason);
	EndObj->SetStringField(TEXT("result_message"), ActiveResultMessage);
	EndObj->SetStringField(TEXT("timestamp_utc"), FDateTime::UtcNow().ToIso8601());
	const TSharedPtr<FJsonObject>* DeathPtr = nullptr;
	if (FinalStateObj->TryGetObjectField(TEXT("death_summary"), DeathPtr) && DeathPtr && DeathPtr->IsValid())
	{
		EndObj->SetObjectField(TEXT("death_summary"), *DeathPtr);
	}
	const TArray<TSharedPtr<FJsonValue>>* ShotsPtr = nullptr;
	if (FinalStateObj->TryGetArrayField(TEXT("auto_screenshots"), ShotsPtr) && ShotsPtr)
	{
		EndObj->SetArrayField(TEXT("auto_screenshots"), *ShotsPtr);
	}
	WriteJsonFileAtomic(BridgeRootDir / TEXT("session_ended.json"), EndObj);
}

void UCWLivePlaytestSubsystem::ExecuteGracefulGameExit()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	UE_LOG(LogCWDev, Warning, TEXT("[LivePlaytest] 正在自动退出游戏进程 (Session=%s, Reason=%s)"), *SessionID, *SessionEndReason);
	DeactivateBridge();
	if (World)
	{
		UKismetSystemLibrary::QuitGame(World, PC, EQuitPreference::Quit, false);
	}
}

FName UCWLivePlaytestSubsystem::ResolvePlayerCurrentZone(const FVector& PlayerLoc, FString& OutZoneDisplayName) const
{
	OutZoneDisplayName = TEXT("野外/通道");
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(GetWorld());
	if (!Reg)
	{
		return NAME_None;
	}

	FName BestZoneID = NAME_None;
	float BestDistSq = TNumericLimits<float>::Max();
	for (const FCWContentZoneSpec& Zone : Reg->GetAllZones())
	{
		const FVector Delta = PlayerLoc - Zone.Center;
		if (FMath::Abs(Delta.X) <= Zone.Extent.X && FMath::Abs(Delta.Y) <= Zone.Extent.Y)
		{
			OutZoneDisplayName = Zone.DisplayName.IsEmpty() ? Zone.ZoneID.ToString() : Zone.DisplayName;
			return Zone.ZoneID;
		}
		const float DistSq = FVector::DistSquared2D(PlayerLoc, Zone.Center);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestZoneID = Zone.ZoneID;
			OutZoneDisplayName = (Zone.DisplayName.IsEmpty() ? Zone.ZoneID.ToString() : Zone.DisplayName) + TEXT("(周边)");
		}
	}
	return BestZoneID;
}

FString UCWLivePlaytestSubsystem::ResolveActiveModalTag(const ACWHUD* HUD) const
{
	if (!HUD)
	{
		return TEXT("None");
	}
	if (HUD->IsTradeOpen()) { return TEXT("Trade"); }
	if (HUD->IsDialogueOpen()) { return HUD->CurrentDialogueNPC ? TEXT("Dialogue") : TEXT("SceneDialogue"); }
	if (HUD->IsLootingOpen()) { return TEXT("Looting"); }
	if (HUD->IsPickpocketOpen()) { return TEXT("Pickpocket"); }
	if (HUD->IsInventoryOpen()) { return TEXT("Inventory"); }
	if (HUD->IsQuestLogOpen()) { return TEXT("QuestLog"); }
	if (HUD->IsMapOpen()) { return TEXT("Map"); }
	if (HUD->IsCharacterSheetOpen()) { return TEXT("CharacterSheet"); }
	if (HUD->IsReadingDocumentOpen()) { return TEXT("DocumentReader"); }
	if (HUD->IsPauseMenuOpen()) { return TEXT("PauseMenu"); }
	return TEXT("None");
}

TSharedPtr<FJsonObject> UCWLivePlaytestSubsystem::BuildStructuredStateObject(
	ACWCharacter* PlayerChar,
	ACWHUD* HUD,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg) const
{
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	UWorld* World = GetWorld();
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWWorldSimulation* Sim = GM ? GM->WorldSimulation : nullptr;

	// 1. 玩家基础状态
	TSharedPtr<FJsonObject> PlayerObj = MakeShared<FJsonObject>();
	FVector PlayerLoc = FVector::ZeroVector;
	if (PlayerChar)
	{
		PlayerLoc = PlayerChar->GetActorLocation();
		FString ZoneName;
		const FName ZoneID = ResolvePlayerCurrentZone(PlayerLoc, ZoneName);
		PlayerObj->SetStringField(TEXT("zone_id"), ZoneID.ToString());
		PlayerObj->SetStringField(TEXT("zone_name"), ZoneName);
		PlayerObj->SetBoolField(TEXT("is_dead"), PlayerChar->IsDead());
		PlayerObj->SetBoolField(TEXT("is_crouched"), PlayerChar->bIsCrouched);

		TArray<TSharedPtr<FJsonValue>> LocArr;
		LocArr.Add(MakeShared<FJsonValueNumber>(PlayerLoc.X));
		LocArr.Add(MakeShared<FJsonValueNumber>(PlayerLoc.Y));
		LocArr.Add(MakeShared<FJsonValueNumber>(PlayerLoc.Z));
		PlayerObj->SetArrayField(TEXT("location"), LocArr);

		if (PlayerChar->SpecialStats)
		{
			PlayerObj->SetNumberField(TEXT("hp"), PlayerChar->SpecialStats->CurrentHealth);
			PlayerObj->SetNumberField(TEXT("max_hp"), PlayerChar->SpecialStats->GetMaxHealth());
			PlayerObj->SetNumberField(TEXT("ap"), PlayerChar->SpecialStats->CurrentActionPoints);
			PlayerObj->SetNumberField(TEXT("max_ap"), PlayerChar->SpecialStats->GetMaxActionPoints());
			PlayerObj->SetNumberField(TEXT("barter"), PlayerChar->SpecialStats->GetBarter());
		}
		if (UCWCombatComponent* Combat = PlayerChar->GetCombatComponent())
		{
			PlayerObj->SetBoolField(TEXT("in_combat_stance"), Combat->IsInCombatStance());
			PlayerObj->SetNumberField(TEXT("stamina"), Combat->CurrentStamina);
			PlayerObj->SetNumberField(TEXT("max_stamina"), Combat->MaxStamina);
		}
		if (USkeletalMeshComponent* SkelMesh = PlayerChar->GetMesh())
		{
			PlayerObj->SetNumberField(TEXT("mesh_rel_z"), SkelMesh->GetRelativeLocation().Z);
			if (SkelMesh->DoesSocketExist(FName(TEXT("ball_l"))))
			{
				PlayerObj->SetNumberField(TEXT("ball_l_z"), SkelMesh->GetSocketLocation(FName(TEXT("ball_l"))).Z);
			}
			if (SkelMesh->DoesSocketExist(FName(TEXT("ball_r"))))
			{
				PlayerObj->SetNumberField(TEXT("ball_r_z"), SkelMesh->GetSocketLocation(FName(TEXT("ball_r"))).Z);
			}
		}
	}
	if (WS)
	{
		const int32 Coins = WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
		const int32 Bounty = WS->GetBounty(FName(TEXT("Player")));
		PlayerObj->SetNumberField(TEXT("coins"), Coins);
		PlayerObj->SetNumberField(TEXT("bounty"), Bounty);
		PlayerObj->SetBoolField(TEXT("wanted"), Bounty > 0);
	}
	Obj->SetObjectField(TEXT("player"), PlayerObj);

	// 2. 当前 UI 状态
	const FString ActiveModal = ResolveActiveModalTag(HUD);
	Obj->SetStringField(TEXT("active_ui"), ActiveModal);

	// 3. 背包清单
	TArray<TSharedPtr<FJsonValue>> InvArr;
	if (WS)
	{
		if (const FCWItemStackContainer* Inv = WS->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			for (int32 Idx = 0; Idx < Inv->Stacks.Num(); ++Idx)
			{
				const FCWItemStack& Stack = Inv->Stacks[Idx];
				if (Stack.Count <= 0 || Stack.ItemID == FName(TEXT("Item_PlayerCoins")))
				{
					continue;
				}
				TSharedPtr<FJsonObject> ItemObj = MakeShared<FJsonObject>();
				ItemObj->SetNumberField(TEXT("slot_index"), Idx);
				ItemObj->SetStringField(TEXT("item_id"), Stack.ItemID.ToString());
				const FString Name = Reg ? Reg->ResolveEntityDisplayName(Stack.ItemID) : Stack.ItemID.ToString();
				ItemObj->SetStringField(TEXT("name"), Name.IsEmpty() ? Stack.ItemID.ToString() : Name);
				ItemObj->SetNumberField(TEXT("qty"), Stack.Count);
				ItemObj->SetBoolField(TEXT("stolen"), Stack.bIsStolen);
				InvArr.Add(MakeShared<FJsonValueObject>(ItemObj));
			}
		}
	}
	Obj->SetArrayField(TEXT("inventory"), InvArr);

	// 4. 周围实体（NPC / 交互物 / 地面物品，走 UCWSpatialRegistrySubsystem）
	TArray<TSharedPtr<FJsonValue>> NearbyNPCsArr;
	TArray<TSharedPtr<FJsonValue>> NearbyPropsArr;
	TArray<TSharedPtr<FJsonValue>> NearbyItemsArr;
	if (World && PlayerChar)
	{
		if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
		{
			TArray<ACWNPCCharacter*> NPCs;
			Spatial->QueryNPCsInRadius(PlayerLoc, 2200.0f, NPCs, false);
			NPCs.RemoveAll([](const ACWNPCCharacter* P) { return P == nullptr; });
			NPCs.Sort([PlayerLoc](const ACWNPCCharacter& A, const ACWNPCCharacter& B)
			{
				return FVector::DistSquared2D(PlayerLoc, A.GetActorLocation()) < FVector::DistSquared2D(PlayerLoc, B.GetActorLocation());
			});
			for (ACWNPCCharacter* NPC : NPCs)
			{
				if (!NPC) { continue; }
				TSharedPtr<FJsonObject> NObj = MakeShared<FJsonObject>();
				NObj->SetStringField(TEXT("id"), NPC->NPCID.ToString());
				NObj->SetStringField(TEXT("name"), NPC->DisplayName.ToString());
				NObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToFloat(FVector::Dist2D(PlayerLoc, NPC->GetActorLocation())));
				NObj->SetBoolField(TEXT("dead"), NPC->IsDead());
				NObj->SetBoolField(TEXT("combat"), NPC->IsCombatActive());
				NObj->SetBoolField(TEXT("yielded"), NPC->bHasYielded);
				NearbyNPCsArr.Add(MakeShared<FJsonValueObject>(NObj));
			}

			TArray<ACWInteractableActor*> Props;
			Spatial->QueryInteractablesInRadius(PlayerLoc, 1800.0f, Props);
			Props.RemoveAll([](const ACWInteractableActor* P) { return P == nullptr; });
			Props.Sort([PlayerLoc](const ACWInteractableActor& A, const ACWInteractableActor& B)
			{
				return FVector::DistSquared2D(PlayerLoc, A.GetActorLocation()) < FVector::DistSquared2D(PlayerLoc, B.GetActorLocation());
			});
			for (ACWInteractableActor* Prop : Props)
			{
				if (!Prop || !Prop->bIsActive) { continue; }
				TSharedPtr<FJsonObject> PObj = MakeShared<FJsonObject>();
				PObj->SetStringField(TEXT("id"), Prop->InteractableID.ToString());
				PObj->SetStringField(TEXT("name"), Prop->DisplayName.ToString());
				PObj->SetStringField(TEXT("verb"), Prop->InteractVerb.ToString());
				PObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToFloat(FVector::Dist2D(PlayerLoc, Prop->GetActorLocation())));
				PObj->SetBoolField(TEXT("locked"), Prop->bIsLocked);
				PObj->SetBoolField(TEXT("opened"), Prop->bIsOpened);
				NearbyPropsArr.Add(MakeShared<FJsonValueObject>(PObj));
			}

			TArray<ACWItemActor*> Items;
			Spatial->QueryItemsInRadius(PlayerLoc, 1200.0f, Items);
			for (ACWItemActor* Item : Items)
			{
				if (!Item || Item->IsHidden()) { continue; }
				TSharedPtr<FJsonObject> IObj = MakeShared<FJsonObject>();
				IObj->SetStringField(TEXT("id"), Item->ItemUniqueId.ToString());
				IObj->SetStringField(TEXT("name"), Item->DisplayName.ToString());
				IObj->SetNumberField(TEXT("qty"), Item->Count);
				IObj->SetBoolField(TEXT("stolen"), Item->bIsStolen);
				IObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToFloat(FVector::Dist2D(PlayerLoc, Item->GetActorLocation())));
				NearbyItemsArr.Add(MakeShared<FJsonValueObject>(IObj));
			}
		}
	}
	Obj->SetArrayField(TEXT("nearby_npcs"), NearbyNPCsArr);
	Obj->SetArrayField(TEXT("nearby_interactables"), NearbyPropsArr);
	Obj->SetArrayField(TEXT("nearby_items"), NearbyItemsArr);

	// 5. 地标列表
	TArray<TSharedPtr<FJsonValue>> LandmarksArr;
	if (Reg)
	{
		for (const FCWContentZoneSpec& Zone : Reg->GetAllZones())
		{
			TSharedPtr<FJsonObject> ZObj = MakeShared<FJsonObject>();
			ZObj->SetStringField(TEXT("id"), Zone.ZoneID.ToString());
			ZObj->SetStringField(TEXT("name"), Zone.DisplayName);
			ZObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToFloat(FVector::Dist2D(PlayerLoc, Zone.Center)));
			LandmarksArr.Add(MakeShared<FJsonValueObject>(ZObj));
		}
	}
	Obj->SetArrayField(TEXT("landmarks"), LandmarksArr);

	// 6. 活跃任务与玩家线索
	TArray<TSharedPtr<FJsonValue>> QuestsArr;
	if (World && WS)
	{
		if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
		{
			for (const FCWQuestRuntimeState& Q : QuestWeb->GetVisibleQuestsSnapshot(WS))
			{
				TSharedPtr<FJsonObject> QObj = MakeShared<FJsonObject>();
				QObj->SetStringField(TEXT("quest_id"), Q.QuestID.ToString());
				QObj->SetStringField(TEXT("title"), QuestWeb->GetQuestTitle(Q.QuestID));
				QObj->SetStringField(TEXT("objective"), QuestWeb->GetQuestCurrentObjectiveText(Q));
				QObj->SetStringField(TEXT("main_objective"), QuestWeb->GetQuestMainObjectiveText(Q.QuestID));
				FString StateStr = TEXT("Active");
				if (Q.Lifecycle == ECWQuestLifecycle::Resolved) { StateStr = TEXT("Resolved"); }
				else if (Q.Lifecycle == ECWQuestLifecycle::Failed) { StateStr = TEXT("Failed"); }
				QObj->SetStringField(TEXT("state"), StateStr);
				QuestsArr.Add(MakeShared<FJsonValueObject>(QObj));
			}
		}
	}
	Obj->SetArrayField(TEXT("quests"), QuestsArr);

	// 7. 对话内容与选项
	if (HUD && HUD->IsDialogueOpen())
	{
		TSharedPtr<FJsonObject> DlgObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> ChoicesArr;
		if (HUD->CurrentDialogueNPC && HUD->CurrentDialogueNPC->DialogueSession && !HUD->CurrentDialogueNPC->DialogueSession->bIsEnded)
		{
			UCWDialogueSession* Session = HUD->CurrentDialogueNPC->DialogueSession;
			DlgObj->SetStringField(TEXT("speaker"), HUD->CurrentDialogueNPC->DisplayName.ToString());
			DlgObj->SetStringField(TEXT("speaker_id"), HUD->CurrentDialogueNPC->NPCID.ToString());
			DlgObj->SetStringField(TEXT("line"), Session->GetCurrentDialogueFullText());
			DlgObj->SetBoolField(TEXT("in_submenu"), Session->IsInSubmenu());
			DlgObj->SetBoolField(TEXT("typewriter_complete"), HUD->IsDialogueTypewriterComplete());

			TArray<FCWDialogueChoice> Choices;
			TArray<int32> SessionIndices;
			TArray<int32> Tiers;
			TArray<bool> VisitedFlags;
			UCWDialogueInteractionService::GetOrderedExecutableChoices(Session, Choices, SessionIndices, Tiers, VisitedFlags);
			for (int32 i = 0; i < Choices.Num(); ++i)
			{
				FString DisabledReason;
				const bool bCanChoose = Session->CanChooseOption(Choices[i], DisabledReason);
				TSharedPtr<FJsonObject> CObj = MakeShared<FJsonObject>();
				CObj->SetNumberField(TEXT("index"), i);
				CObj->SetStringField(TEXT("choice_id"), Choices[i].ChoiceID.ToString());
				CObj->SetStringField(TEXT("text"), Choices[i].ChoiceText.ToString());
				CObj->SetBoolField(TEXT("enabled"), bCanChoose);
				if (!Choices[i].RequiredStatName.IsNone() && Choices[i].SkillCheckDC > 0)
				{
					const FString SkillCN = CWDialogueLocalization::ResolveSkillDisplayName(Choices[i].RequiredStatName);
					int32 PlayerScore = 0;
					if (PlayerChar && PlayerChar->SpecialStats)
					{
						const FString StatKey = Choices[i].RequiredStatName.ToString();
						if (StatKey.Equals(TEXT("Speech"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->GetSpeech(); }
						else if (StatKey.Equals(TEXT("Barter"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->GetBarter(); }
						else if (StatKey.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Charisma * 10; }
						else if (StatKey.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Strength * 10; }
						else if (StatKey.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Intelligence * 10; }
						else if (StatKey.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Perception * 10; }
						else if (StatKey.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Agility * 10; }
					}
					CObj->SetStringField(TEXT("required_stat"), Choices[i].RequiredStatName.ToString());
					CObj->SetNumberField(TEXT("skill_check_dc"), Choices[i].SkillCheckDC);
					CObj->SetNumberField(TEXT("player_skill_score"), PlayerScore);
					CObj->SetStringField(TEXT("tag_label"), FString::Printf(TEXT("%s %d/%d"), *SkillCN, PlayerScore, Choices[i].SkillCheckDC));
				}
				if (!bCanChoose)
				{
					CObj->SetStringField(TEXT("disabled_reason"), DisabledReason);
				}
				ChoicesArr.Add(MakeShared<FJsonValueObject>(CObj));
			}
		}
		else if (HUD->CurrentDialogueInteractable)
		{
			UCWDialogueInteractionService::RefreshSceneDialogueOptions(HUD);
			DlgObj->SetStringField(TEXT("speaker"), HUD->CurrentDialogueInteractable->DisplayName.ToString());
			DlgObj->SetStringField(TEXT("line"), HUD->SceneDialogueBodyText);
			DlgObj->SetBoolField(TEXT("typewriter_complete"), HUD->IsDialogueTypewriterComplete());
			for (int32 i = 0; i < HUD->SceneDialogueActionLabels.Num(); ++i)
			{
				TSharedPtr<FJsonObject> CObj = MakeShared<FJsonObject>();
				CObj->SetNumberField(TEXT("index"), i);
				CObj->SetStringField(TEXT("text"), HUD->SceneDialogueActionLabels[i]);
				CObj->SetBoolField(TEXT("enabled"), true);
				ChoicesArr.Add(MakeShared<FJsonValueObject>(CObj));
			}
		}
		DlgObj->SetArrayField(TEXT("choices"), ChoicesArr);
		Obj->SetObjectField(TEXT("dialogue"), DlgObj);
	}

	// 7.5 文书阅读器正文
	if (HUD && HUD->IsReadingDocumentOpen())
	{
		TSharedPtr<FJsonObject> DocObj = MakeShared<FJsonObject>();
		DocObj->SetStringField(TEXT("title"), HUD->GetActiveDocumentTitle().ToString());
		DocObj->SetStringField(TEXT("body"), HUD->GetActiveDocumentBody().ToString());
		Obj->SetObjectField(TEXT("document"), DocObj);
	}

	// 8. 商店货架与价格
	if (HUD && HUD->IsTradeOpen() && HUD->GetCurrentTradeNPC() && WS && Sim)
	{
		ACWNPCCharacter* Merchant = HUD->GetCurrentTradeNPC();
		const FName MerchantID = Merchant->NPCID;
		const int32 BarterSkill = (PlayerChar && PlayerChar->SpecialStats) ? PlayerChar->SpecialStats->GetBarter() : 20;

		TSharedPtr<FJsonObject> TradeObj = MakeShared<FJsonObject>();
		TradeObj->SetStringField(TEXT("merchant_id"), MerchantID.ToString());
		TradeObj->SetStringField(TEXT("merchant_name"), Merchant->DisplayName.ToString());
		TradeObj->SetBoolField(TEXT("is_fence"), Sim->IsOutlawOrFenceMerchant(MerchantID));
		TradeObj->SetNumberField(TEXT("merchant_coins"), WS->GetItemCount(Merchant->GetPocketContainerID(), FName(TEXT("Item_PlayerCoins"))));

		TArray<TSharedPtr<FJsonValue>> ShelfArr;
		TSet<FName> SeenMerchantItems;
		if (const FCWItemStackContainer* Pocket = WS->FindContainer(Merchant->GetPocketContainerID()))
		{
			for (const FCWItemStack& Stack : Pocket->Stacks)
			{
				if (Stack.Count <= 0 || Stack.ItemID == FName(TEXT("Item_PlayerCoins")) || SeenMerchantItems.Contains(Stack.ItemID))
				{
					continue;
				}
				SeenMerchantItems.Add(Stack.ItemID);
				const int32 Stock = Sim->GetMerchantStockCount(MerchantID, Stack.ItemID);
				if (Stock <= 0) { continue; }
				TSharedPtr<FJsonObject> SObj = MakeShared<FJsonObject>();
				SObj->SetStringField(TEXT("item_id"), Stack.ItemID.ToString());
				SObj->SetStringField(TEXT("name"), Reg ? Reg->ResolveEntityDisplayName(Stack.ItemID) : Stack.ItemID.ToString());
				SObj->SetNumberField(TEXT("qty"), Stock);
				SObj->SetNumberField(TEXT("buy_price"), Sim->CalculateBarterUnitPrice(MerchantID, Stack.ItemID, true, BarterSkill));
				ShelfArr.Add(MakeShared<FJsonValueObject>(SObj));
			}
		}
		if (const FCWSceneNPCSpec* MerchantSpec = Reg ? Reg->FindNPCSpec(MerchantID) : nullptr)
		{
			for (const TPair<FName, int32>& RetailPair : MerchantSpec->ItemOrServiceCoinCost)
			{
				if (RetailPair.Value > 0 && RetailPair.Key != FName(TEXT("Item_PlayerCoins")) && !SeenMerchantItems.Contains(RetailPair.Key))
				{
					const FName BoughtFactID(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *MerchantID.ToString(), *RetailPair.Key.ToString()));
					if (Reg && Reg->FindItemSpec(RetailPair.Key) != nullptr && !WS->HasGlobalFact(BoughtFactID))
					{
						SeenMerchantItems.Add(RetailPair.Key);
						TSharedPtr<FJsonObject> SObj = MakeShared<FJsonObject>();
						SObj->SetStringField(TEXT("item_id"), RetailPair.Key.ToString());
						SObj->SetStringField(TEXT("name"), Reg->ResolveEntityDisplayName(RetailPair.Key));
						SObj->SetNumberField(TEXT("qty"), 1);
						SObj->SetNumberField(TEXT("buy_price"), Sim->CalculateBarterUnitPrice(MerchantID, RetailPair.Key, true, BarterSkill));
						ShelfArr.Add(MakeShared<FJsonValueObject>(SObj));
					}
				}
			}
		}
		TradeObj->SetArrayField(TEXT("merchant_shelf"), ShelfArr);
		Obj->SetObjectField(TEXT("trade"), TradeObj);
	}

	// 9. 搜刮容器内容
	if (HUD && HUD->IsLootingOpen() && WS)
	{
		FName ContainerID;
		FString HeaderTitle;
		FString EmptyMsg;
		bool bIsInteractable = false;
		if (UCWLootingInteractionService::GetLootingTargetInfo(HUD, ContainerID, HeaderTitle, EmptyMsg, bIsInteractable))
		{
			TSharedPtr<FJsonObject> LootObj = MakeShared<FJsonObject>();
			LootObj->SetStringField(TEXT("title"), HeaderTitle);
			TArray<TSharedPtr<FJsonValue>> LootArr;
			if (const FCWItemStackContainer* Container = WS->FindContainer(ContainerID))
			{
				for (int32 i = 0; i < Container->Stacks.Num(); ++i)
				{
					const FCWItemStack& Stack = Container->Stacks[i];
					if (Stack.Count <= 0) { continue; }
					TSharedPtr<FJsonObject> LObj = MakeShared<FJsonObject>();
					LObj->SetNumberField(TEXT("index"), i);
					LObj->SetStringField(TEXT("item_id"), Stack.ItemID.ToString());
					LObj->SetStringField(TEXT("name"), Reg ? Reg->ResolveEntityDisplayName(Stack.ItemID) : Stack.ItemID.ToString());
					LObj->SetNumberField(TEXT("qty"), Stack.Count);
					bool bWillSteal = false;
					bool bWitnessed = false;
					int32 EstBounty = 0;
					FString OwnerName;
					UCWLootingInteractionService::EvaluateStackTheftRisk(
						World, Stack, bIsInteractable, bWillSteal, bWitnessed, EstBounty, OwnerName);
					LObj->SetBoolField(TEXT("will_steal"), bWillSteal);
					LObj->SetStringField(TEXT("owner_id"), Stack.OriginalOwnerID.ToString());
					LObj->SetStringField(TEXT("owner_name"), OwnerName);
					LObj->SetBoolField(TEXT("witnessed"), bWitnessed);
					LObj->SetNumberField(TEXT("estimated_bounty"), EstBounty);
					LootArr.Add(MakeShared<FJsonValueObject>(LObj));
				}
			}
			LootObj->SetArrayField(TEXT("items"), LootArr);
			Obj->SetObjectField(TEXT("looting"), LootObj);
		}
	}

	// 10. 最近通知与头顶台词
	TArray<TSharedPtr<FJsonValue>> NotifArr;
	if (HUD)
	{
		for (const FCWHUDNotification& N : HUD->ActiveNotifications)
		{
			NotifArr.Add(MakeShared<FJsonValueString>(N.Message));
		}
	}
	Obj->SetArrayField(TEXT("notifications"), NotifArr);

	TArray<TSharedPtr<FJsonValue>> BarkArr;
	if (HUD)
	{
		for (const FCWOverheadBark& B : HUD->ActiveOverheadBarks)
		{
			BarkArr.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s: %s"), *B.SpeakerName, *B.Message)));
		}
	}
	Obj->SetArrayField(TEXT("overhead_barks"), BarkArr);

	// 11. 本步新增世界事件（供异常审计器核对账本）
	TArray<TSharedPtr<FJsonValue>> EventsArr;
	if (WS)
	{
		bool bEvicted = false;
		for (const FCWWorldEvent& Ev : WS->GetEventsSinceSeqID(LastWorldEventSeqID, bEvicted))
		{
			TSharedPtr<FJsonObject> EObj = MakeShared<FJsonObject>();
			EObj->SetNumberField(TEXT("seq_id"), static_cast<double>(Ev.EventSeqID));
			EObj->SetStringField(TEXT("tag"), Ev.EventTag.ToString());
			EObj->SetStringField(TEXT("instigator"), Ev.InstigatorID.ToString());
			EObj->SetStringField(TEXT("target"), Ev.TargetID.ToString());
			EventsArr.Add(MakeShared<FJsonValueObject>(EObj));
		}
	}
	Obj->SetArrayField(TEXT("recent_world_events"), EventsArr);

	return Obj;
}

FString UCWLivePlaytestSubsystem::BuildConciseTextFrame(
	ACWCharacter* PlayerChar,
	ACWHUD* HUD,
	ACWGameModeBase* GM,
	const UCWContentRegistrySubsystem* Reg) const
{
	TArray<FString> Lines;
	UWorld* World = GetWorld();
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWWorldSimulation* Sim = GM ? GM->WorldSimulation : nullptr;

	FVector PlayerLoc = FVector::ZeroVector;
	FString ZoneName = TEXT("未知");
	float HP = 0.0f, MaxHP = 100.0f, AP = 0.0f, MaxAP = 80.0f;
	bool bDead = false, bCrouched = false, bCombat = false;
	if (PlayerChar)
	{
		PlayerLoc = PlayerChar->GetActorLocation();
		ResolvePlayerCurrentZone(PlayerLoc, ZoneName);
		bDead = PlayerChar->IsDead();
		bCrouched = PlayerChar->bIsCrouched;
		if (PlayerChar->SpecialStats)
		{
			HP = PlayerChar->SpecialStats->CurrentHealth;
			MaxHP = PlayerChar->SpecialStats->GetMaxHealth();
			AP = PlayerChar->SpecialStats->CurrentActionPoints;
			MaxAP = PlayerChar->SpecialStats->GetMaxActionPoints();
		}
		if (UCWCombatComponent* Combat = PlayerChar->GetCombatComponent())
		{
			bCombat = Combat->IsInCombatStance();
		}
	}

	const int32 Coins = WS ? WS->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins"))) : 0;
	const int32 Bounty = WS ? WS->GetBounty(FName(TEXT("Player"))) : 0;
	const FString ActiveUI = ResolveActiveModalTag(HUD);

	Lines.Add(FString::Printf(
		TEXT("【局势】位置=%s (%.0f, %.0f) | 生命=%.0f/%.0f | 精力=%.0f/%.0f | 银币=%d | 通缉=%s(%d) | 姿态=%s | 界面=%s"),
		*ZoneName, PlayerLoc.X, PlayerLoc.Y, HP, MaxHP, AP, MaxAP, Coins,
		Bounty > 0 ? TEXT("通缉中") : TEXT("清白"), Bounty,
		bDead ? TEXT("阵亡") : (bCombat ? TEXT("交战") : (bCrouched ? TEXT("潜行") : TEXT("常态"))),
		*ActiveUI));

	if (!ActiveResultMessage.IsEmpty())
	{
		Lines.Add(FString::Printf(TEXT("【上步结果】(%s) %s"), ActiveActionOk ? TEXT("成功") : TEXT("未完成"), *ActiveResultMessage));
	}

	// 背包摘要
	if (WS)
	{
		TArray<FString> InvParts;
		if (const FCWItemStackContainer* Inv = WS->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			for (int32 i = 0; i < Inv->Stacks.Num(); ++i)
			{
				const FCWItemStack& S = Inv->Stacks[i];
				if (S.Count <= 0 || S.ItemID == FName(TEXT("Item_PlayerCoins"))) { continue; }
				const FString Name = Reg ? Reg->ResolveEntityDisplayName(S.ItemID) : S.ItemID.ToString();
				InvParts.Add(FString::Printf(TEXT("[%d]%s×%d%s"), i, *(Name.IsEmpty() ? S.ItemID.ToString() : Name), S.Count, S.bIsStolen ? TEXT("(赃)") : TEXT("")));
			}
		}
		Lines.Add(TEXT("【背包】") + (InvParts.Num() > 0 ? FString::Join(InvParts, TEXT("、")) : TEXT("空")));
	}

	// 活跃任务摘要
	if (World && WS)
	{
		if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
		{
			TArray<FString> QParts;
			for (const FCWQuestRuntimeState& Q : QuestWeb->GetVisibleQuestsSnapshot(WS))
			{
				const FString Tag = (Q.Lifecycle == ECWQuestLifecycle::Resolved) ? TEXT("已完成")
					: ((Q.Lifecycle == ECWQuestLifecycle::Failed) ? TEXT("已失败") : TEXT("进行中"));
				QParts.Add(FString::Printf(TEXT("[%s]%s：%s"), *Tag, *QuestWeb->GetQuestTitle(Q.QuestID), *QuestWeb->GetQuestCurrentObjectiveText(Q)));
			}
			if (QParts.Num() > 0)
			{
				Lines.Add(TEXT("【任务】") + FString::Join(QParts, TEXT(" | ")));
			}
		}
	}

	// 界面详情（对话 / 交易 / 搜刮）
	if (HUD && HUD->IsDialogueOpen())
	{
		if (HUD->CurrentDialogueNPC && HUD->CurrentDialogueNPC->DialogueSession && !HUD->CurrentDialogueNPC->DialogueSession->bIsEnded)
		{
			UCWDialogueSession* Session = HUD->CurrentDialogueNPC->DialogueSession;
			Lines.Add(FString::Printf(TEXT("【对话中·%s】%s"), *HUD->CurrentDialogueNPC->DisplayName.ToString(), *Session->GetCurrentDialogueFullText()));
			TArray<FCWDialogueChoice> Choices;
			TArray<int32> SessionIndices;
			TArray<int32> Tiers;
			TArray<bool> VisitedFlags;
			UCWDialogueInteractionService::GetOrderedExecutableChoices(Session, Choices, SessionIndices, Tiers, VisitedFlags);
			for (int32 i = 0; i < Choices.Num(); ++i)
			{
				FString Reason;
				const bool bOk = Session->CanChooseOption(Choices[i], Reason);
				FString SkillSuffix;
				if (!Choices[i].RequiredStatName.IsNone() && Choices[i].SkillCheckDC > 0)
				{
					const FString SkillCN = CWDialogueLocalization::ResolveSkillDisplayName(Choices[i].RequiredStatName);
					int32 PlayerScore = 0;
					if (PlayerChar && PlayerChar->SpecialStats)
					{
						const FString StatKey = Choices[i].RequiredStatName.ToString();
						if (StatKey.Equals(TEXT("Speech"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->GetSpeech(); }
						else if (StatKey.Equals(TEXT("Barter"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->GetBarter(); }
						else if (StatKey.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Charisma * 10; }
						else if (StatKey.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Strength * 10; }
						else if (StatKey.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Intelligence * 10; }
						else if (StatKey.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Perception * 10; }
						else if (StatKey.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) { PlayerScore = PlayerChar->SpecialStats->Agility * 10; }
					}
					SkillSuffix = FString::Printf(TEXT(" [%s %d/%d]"), *SkillCN, PlayerScore, Choices[i].SkillCheckDC);
				}
				Lines.Add(FString::Printf(TEXT("  (%d) %s%s%s"), i, *Choices[i].ChoiceText.ToString(), *SkillSuffix, bOk ? TEXT("") : *FString::Printf(TEXT(" [不可选:%s]"), *Reason)));
			}
		}
		else if (HUD->CurrentDialogueInteractable)
		{
			UCWDialogueInteractionService::RefreshSceneDialogueOptions(HUD);
			Lines.Add(FString::Printf(TEXT("【探索交互·%s】%s"), *HUD->CurrentDialogueInteractable->DisplayName.ToString(), *HUD->SceneDialogueBodyText));
			for (int32 i = 0; i < HUD->SceneDialogueActionLabels.Num(); ++i)
			{
				Lines.Add(FString::Printf(TEXT("  (%d) %s"), i, *HUD->SceneDialogueActionLabels[i]));
			}
		}
	}
	else if (HUD && HUD->IsReadingDocumentOpen())
	{
		Lines.Add(FString::Printf(TEXT("【文书阅读·%s】%s"), *HUD->GetActiveDocumentTitle().ToString(), *HUD->GetActiveDocumentBody().ToString()));
	}
	else if (HUD && HUD->IsLootingOpen() && WS)
	{
		FName ContainerID;
		FString HeaderTitle;
		FString EmptyMsg;
		bool bIsInteractable = false;
		TArray<FString> LootParts;
		if (UCWLootingInteractionService::GetLootingTargetInfo(HUD, ContainerID, HeaderTitle, EmptyMsg, bIsInteractable))
		{
			if (const FCWItemStackContainer* Container = WS->FindContainer(ContainerID))
			{
				for (int32 i = 0; i < Container->Stacks.Num(); ++i)
				{
					const FCWItemStack& Stack = Container->Stacks[i];
					if (Stack.Count <= 0) { continue; }
					const FString Name = Reg ? Reg->ResolveEntityDisplayName(Stack.ItemID) : Stack.ItemID.ToString();
					bool bWillSteal = false;
					bool bWitnessed = false;
					int32 EstBounty = 0;
					FString OwnerName;
					UCWLootingInteractionService::EvaluateStackTheftRisk(
						World, Stack, bIsInteractable, bWillSteal, bWitnessed, EstBounty, OwnerName);
					const FString TheftTag = bWillSteal
						? (bWitnessed && EstBounty > 0 ? FString::Printf(TEXT(" [窃取 +%d通缉]"), EstBounty) : TEXT(" [窃取]"))
						: TEXT("");
					LootParts.Add(FString::Printf(TEXT("[%d]%s×%d%s"), i, *Name, Stack.Count, *TheftTag));
				}
			}
			const FString CleanLootHeader = HeaderTitle.StartsWith(TEXT("搜刮")) ? HeaderTitle : FString::Printf(TEXT("搜刮 · %s"), *HeaderTitle);
			Lines.Add(FString::Printf(TEXT("【%s】%s"), *CleanLootHeader, LootParts.Num() > 0 ? *FString::Join(LootParts, TEXT("、")) : *EmptyMsg));
		}
	}
	else if (HUD && HUD->IsTradeOpen() && HUD->GetCurrentTradeNPC() && WS && Sim)
	{
		ACWNPCCharacter* Merchant = HUD->GetCurrentTradeNPC();
		const int32 BarterSkill = (PlayerChar && PlayerChar->SpecialStats) ? PlayerChar->SpecialStats->GetBarter() : 20;
		TArray<FString> ShelfParts;
		TSet<FName> Seen;
		if (const FCWItemStackContainer* Pocket = WS->FindContainer(Merchant->GetPocketContainerID()))
		{
			for (const FCWItemStack& Stack : Pocket->Stacks)
			{
				if (Stack.Count <= 0 || Stack.ItemID == FName(TEXT("Item_PlayerCoins")) || Seen.Contains(Stack.ItemID)) { continue; }
				Seen.Add(Stack.ItemID);
				const int32 Stock = Sim->GetMerchantStockCount(Merchant->NPCID, Stack.ItemID);
				if (Stock <= 0) { continue; }
				const int32 Price = Sim->CalculateBarterUnitPrice(Merchant->NPCID, Stack.ItemID, true, BarterSkill);
				const FString Name = Reg ? Reg->ResolveEntityDisplayName(Stack.ItemID) : Stack.ItemID.ToString();
				ShelfParts.Add(FString::Printf(TEXT("%s(%s)×%d 买价%d"), *Name, *Stack.ItemID.ToString(), Stock, Price));
			}
		}
		Lines.Add(FString::Printf(TEXT("【商店货架·%s】%s"), *Merchant->DisplayName.ToString(),
			ShelfParts.Num() > 0 ? *FString::Join(ShelfParts, TEXT("、")) : TEXT("暂无可购商品")));
	}
	else if (World && PlayerChar)
	{
		// 探索态列出周围人物、交互物与可前往地标
		if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
		{
			TArray<ACWNPCCharacter*> NPCs;
			Spatial->QueryNPCsInRadius(PlayerLoc, 1800.0f, NPCs, false);
			NPCs.RemoveAll([](const ACWNPCCharacter* P) { return P == nullptr; });
			NPCs.Sort([PlayerLoc](const ACWNPCCharacter& A, const ACWNPCCharacter& B)
			{
				return FVector::DistSquared2D(PlayerLoc, A.GetActorLocation()) < FVector::DistSquared2D(PlayerLoc, B.GetActorLocation());
			});
			TArray<FString> NPCParts;
			for (int32 i = 0; i < FMath::Min(8, NPCs.Num()); ++i)
			{
				ACWNPCCharacter* N = NPCs[i];
				if (!N) { continue; }
				const float Dist = FVector::Dist2D(PlayerLoc, N->GetActorLocation());
				NPCParts.Add(FString::Printf(TEXT("%s(%.0fm%s)"), *N->DisplayName.ToString(), Dist / 100.0f,
					N->IsDead() ? TEXT(",倒地") : (N->IsCombatActive() ? TEXT(",交战") : TEXT(""))));
			}
			Lines.Add(TEXT("【周围人物】") + (NPCParts.Num() > 0 ? FString::Join(NPCParts, TEXT("、")) : TEXT("附近无人")));

			TArray<ACWInteractableActor*> Props;
			Spatial->QueryInteractablesInRadius(PlayerLoc, 1500.0f, Props);
			Props.RemoveAll([](const ACWInteractableActor* P) { return P == nullptr; });
			Props.Sort([PlayerLoc](const ACWInteractableActor& A, const ACWInteractableActor& B)
			{
				return FVector::DistSquared2D(PlayerLoc, A.GetActorLocation()) < FVector::DistSquared2D(PlayerLoc, B.GetActorLocation());
			});
			TArray<FString> PropParts;
			for (int32 i = 0; i < FMath::Min(8, Props.Num()); ++i)
			{
				ACWInteractableActor* P = Props[i];
				if (!P || !P->bIsActive) { continue; }
				const float Dist = FVector::Dist2D(PlayerLoc, P->GetActorLocation());
				PropParts.Add(FString::Printf(TEXT("%s(%.0fm%s)"), *P->DisplayName.ToString(), Dist / 100.0f,
					P->bIsLocked ? TEXT(",上锁") : (P->bIsOpened ? TEXT(",已开") : TEXT(""))));
			}
			if (PropParts.Num() > 0)
			{
				Lines.Add(TEXT("【附近交互物】") + FString::Join(PropParts, TEXT("、")));
			}

			TArray<ACWItemActor*> GroundItems;
			Spatial->QueryItemsInRadius(PlayerLoc, 1200.0f, GroundItems);
			TArray<FString> ItemParts;
			for (int32 i = 0; i < FMath::Min(8, GroundItems.Num()); ++i)
			{
				ACWItemActor* It = GroundItems[i];
				if (!It || It->IsHidden()) { continue; }
				ItemParts.Add(FString::Printf(TEXT("%s×%d(%.0fm)"), *It->DisplayName.ToString(), It->Count, FVector::Dist2D(PlayerLoc, It->GetActorLocation()) / 100.0f));
			}
			if (ItemParts.Num() > 0)
			{
				Lines.Add(TEXT("【地面物品】") + FString::Join(ItemParts, TEXT("、")));
			}
		}

		if (Reg && Reg->GetAllZones().Num() > 0)
		{
			TArray<FString> ZoneParts;
			for (const FCWContentZoneSpec& Z : Reg->GetAllZones())
			{
				ZoneParts.Add(FString::Printf(TEXT("%s(%.0fm)"), *Z.DisplayName, FVector::Dist2D(PlayerLoc, Z.Center) / 100.0f));
			}
			Lines.Add(TEXT("【可前往区域】") + FString::Join(ZoneParts, TEXT("、")));
		}
	}

	if (HUD && HUD->ActiveNotifications.Num() > 0)
	{
		TArray<FString> Notifs;
		for (const FCWHUDNotification& N : HUD->ActiveNotifications)
		{
			Notifs.Add(N.Message);
		}
		Lines.Add(TEXT("【提示横幅】") + FString::Join(Notifs, TEXT(" | ")));
	}

	return FString::Join(Lines, TEXT("\n"));
}

bool UCWLivePlaytestSubsystem::ResolveTargetLocation(
	const FString& TargetQuery,
	FVector& OutLocation,
	FString& OutResolvedLabel,
	float& OutAcceptRadius) const
{
	const FString Clean = TargetQuery.TrimStartAndEnd();
	if (Clean.IsEmpty())
	{
		return false;
	}

	if (ACWNPCCharacter* NPC = FindNPCByQuery(Clean))
	{
		OutLocation = NPC->GetActorLocation();
		OutResolvedLabel = NPC->DisplayName.ToString();
		OutAcceptRadius = 175.0f;
		return true;
	}
	if (ACWInteractableActor* Prop = FindInteractableByQuery(Clean))
	{
		const FVector RawPropLoc = Prop->GetActorLocation();
		OutLocation = RawPropLoc;
		OutResolvedLabel = Prop->DisplayName.ToString();
		// 与真实交互/撬锁距离保持一致：若 NavMesh 投影把目标点推离物体中心，相应收缩停靠半径以免“已抵达但够不着”
		float ProjectedOffset = 0.0f;
		if (UWorld* World = GetWorld())
		{
			if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
			{
				FNavLocation Projected;
				if (NavSys->ProjectPointToNavigation(RawPropLoc, Projected, FVector(280.0f, 280.0f, 120.0f)))
				{
					OutLocation = Projected.Location;
					ProjectedOffset = FVector::Dist2D(RawPropLoc, OutLocation);
				}
			}
		}
		const float TargetInteractRadius = Prop->bIsLocked ? 210.0f : (CWLivePlaytestConstants::MaxInteractRangeCm - 20.0f);
		OutAcceptRadius = FMath::Clamp(TargetInteractRadius - ProjectedOffset, 85.0f, 180.0f);
		return true;
	}
	if (ACWItemActor* Item = FindItemByQuery(Clean))
	{
		OutLocation = Item->GetActorLocation();
		OutResolvedLabel = Item->DisplayName.ToString();
		OutAcceptRadius = 135.0f;
		return true;
	}

	if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(GetWorld()))
	{
		for (const FCWContentZoneSpec& Zone : Reg->GetAllZones())
		{
			if (Zone.ZoneID.ToString().Equals(Clean, ESearchCase::IgnoreCase) ||
				Zone.DisplayName.Equals(Clean, ESearchCase::IgnoreCase) ||
				Zone.DisplayName.Contains(Clean))
			{
				OutLocation = Zone.Center;
				OutResolvedLabel = Zone.DisplayName.IsEmpty() ? Zone.ZoneID.ToString() : Zone.DisplayName;
				OutAcceptRadius = 210.0f;
				return true;
			}
		}
		for (const FCWContentCompassPOI& POI : Reg->GetCompassPOIs())
		{
			if (POI.POIID.ToString().Equals(Clean, ESearchCase::IgnoreCase) ||
				POI.DisplayName.Equals(Clean, ESearchCase::IgnoreCase) ||
				POI.DisplayName.Contains(Clean))
			{
				OutLocation = POI.Location;
				OutResolvedLabel = POI.DisplayName.IsEmpty() ? POI.POIID.ToString() : POI.DisplayName;
				OutAcceptRadius = 210.0f;
				return true;
			}
		}
	}

	return false;
}

ACWNPCCharacter* UCWLivePlaytestSubsystem::FindNPCByQuery(const FString& Query) const
{
	UWorld* World = GetWorld();
	UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World);
	if (!Spatial)
	{
		return nullptr;
	}
	if (ACWNPCCharacter* Exact = Spatial->FindNPCByID(FName(*Query), false))
	{
		return Exact;
	}

	TArray<ACWNPCCharacter*> AllNPCs;
	Spatial->GetAllRegisteredNPCs(AllNPCs, false);
	for (ACWNPCCharacter* NPC : AllNPCs)
	{
		if (!NPC) { continue; }
		const FString NameStr = NPC->DisplayName.ToString();
		if (NameStr.Equals(Query, ESearchCase::IgnoreCase) || NameStr.Contains(Query))
		{
			return NPC;
		}
	}
	return nullptr;
}

ACWInteractableActor* UCWLivePlaytestSubsystem::FindInteractableByQuery(const FString& Query) const
{
	UWorld* World = GetWorld();
	UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World);
	if (!Spatial)
	{
		return nullptr;
	}
	if (ACWInteractableActor* Exact = Spatial->FindInteractableByID(FName(*Query)))
	{
		return Exact;
	}

	TArray<ACWInteractableActor*> AllProps;
	Spatial->GetAllRegisteredInteractables(AllProps);
	for (ACWInteractableActor* Prop : AllProps)
	{
		if (!Prop) { continue; }
		const FString NameStr = Prop->DisplayName.ToString();
		if (NameStr.Equals(Query, ESearchCase::IgnoreCase) || NameStr.Contains(Query))
		{
			return Prop;
		}
	}
	return nullptr;
}

ACWItemActor* UCWLivePlaytestSubsystem::FindItemByQuery(const FString& Query) const
{
	UWorld* World = GetWorld();
	ACWCharacter* PlayerChar = GetPlayerCharacter();
	UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World);
	if (!Spatial || !PlayerChar)
	{
		return nullptr;
	}

	TArray<ACWItemActor*> NearbyItems;
	Spatial->QueryItemsInRadius(PlayerChar->GetActorLocation(), 2400.0f, NearbyItems);
	for (ACWItemActor* Item : NearbyItems)
	{
		if (!Item || Item->IsHidden()) { continue; }
		if (Item->ItemUniqueId.ToString().Equals(Query, ESearchCase::IgnoreCase) ||
			Item->DisplayName.ToString().Equals(Query, ESearchCase::IgnoreCase) ||
			Item->DisplayName.ToString().Contains(Query))
		{
			return Item;
		}
	}
	return nullptr;
}

ACWCharacter* UCWLivePlaytestSubsystem::GetPlayerCharacter() const
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
}

ACWHUD* UCWLivePlaytestSubsystem::GetPlayerHUD() const
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
}

ACWGameModeBase* UCWLivePlaytestSubsystem::GetCWGameMode() const
{
	UWorld* World = GetWorld();
	return World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
}

bool UCWLivePlaytestSubsystem::WriteJsonFileAtomic(const FString& TargetPath, const TSharedPtr<FJsonObject>& JsonObj) const
{
	if (!JsonObj.IsValid())
	{
		return false;
	}

	FString OutputStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputStr);
	if (!FJsonSerializer::Serialize(JsonObj.ToSharedRef(), Writer))
	{
		return false;
	}

	const FString TempPath = FString::Printf(TEXT("%s.%d.%u.tmp"), *TargetPath, ActiveCommandSeq, FPlatformProcess::GetCurrentProcessId());
	if (!FFileHelper::SaveStringToFile(OutputStr, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		return false;
	}
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		if (IFileManager::Get().Move(*TargetPath, *TempPath, true, true, false, true))
		{
			return true;
		}
		FPlatformProcess::Sleep(0.02f);
	}
	UE_LOG(LogCWDev, Warning, TEXT("[LivePlaytest] 原子写入目标文件失败（可能被外部进程占用）: %s"), *TargetPath);
	return false;
}

FString UCWLivePlaytestSubsystem::SanitizeFileStem(const FString& Raw)
{
	FString Out;
	Out.Reserve(Raw.Len());
	for (const TCHAR Ch : Raw)
	{
		if (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-'))
		{
			Out.AppendChar(Ch);
		}
		else
		{
			Out.AppendChar(TEXT('_'));
		}
	}
	return Out.IsEmpty() ? TEXT("shot") : Out;
}
