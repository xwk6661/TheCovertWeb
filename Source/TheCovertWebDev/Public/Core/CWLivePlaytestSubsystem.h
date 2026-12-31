// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWLivePlaytestSubsystem.generated.h"

class ACWCharacter;
class ACWHUD;
class ACWInteractableActor;
class ACWItemActor;
class ACWNPCCharacter;
class ACWGameModeBase;
class UCWContentRegistrySubsystem;
class UCWWorldSimulation;
class UCWWorldState;
class FJsonObject;
class IConsoleObject;

/**
 * @class UCWLivePlaytestSubsystem
 * @brief 轻量、非侵入式实机智能体试玩桥接子系统（外层观察者 + 固定玩家动作执行器 + 4 类关键节点自动截图）
 *
 * 设计边界：
 * 1. 仅在非 Shipping 构建且显式启用 `-cwliveplaytest`（或控制台 `cw.LivePlaytest.Start`）时激活，
 *    正常游玩零 Tick 开销，零侵入核心仿真/对话/交易逻辑；
 * 2. 通过原子文件信箱（默认 `Saved/TheCovertWeb/LivePlaytest/`）与外部 Python 驱动或 MCP 服务通信，
 *    零额外引擎模块依赖，同时兼容 `-game` 独立窗口与 UE 5.9 编辑器 PIE；
 * 3. 所有玩家动作均走游戏真实规则、真实寻路移动、真实对话/交易/战斗链路，禁止作弊绕过；
 * 4. 在 4 类关键节点自动调用 `FScreenshotRequest::RequestScreenshot` 留存含 UI 视口截图并登记清单。
 */
UCLASS()
class THECOVERTWEBDEV_API UCWLivePlaytestSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override;

	/** @brief 激活实时试玩桥接（支持命令行 -cwliveplaytest 或 PIE 控制台调用） */
	UFUNCTION(BlueprintCallable, Category = "CW|LivePlaytest")
	bool ActivateBridge(const FString& CustomBridgeDir = TEXT(""));

	/** @brief 停用实时试玩桥接 */
	UFUNCTION(BlueprintCallable, Category = "CW|LivePlaytest")
	void DeactivateBridge();

	/** @brief 当前桥接是否处于激活状态 */
	UFUNCTION(BlueprintPure, Category = "CW|LivePlaytest")
	bool IsBridgeActive() const { return bBridgeActive; }

	/** @brief 获取当前桥接根目录绝对路径 */
	UFUNCTION(BlueprintPure, Category = "CW|LivePlaytest")
	FString GetBridgeDirectory() const { return BridgeRootDir; }

private:
	enum class EBridgePhase : uint8
	{
		Idle,
		Moving,
		Waiting,
		Settling,
		FlushingScreenshot,
		ExitingAfterDeath
	};

	struct FAutoScreenshotRecord
	{
		FString FilePath;
		FString Trigger;
		FString Reason;
		FString ZoneID;
		FString ActiveUI;
		FVector PlayerLocation = FVector::ZeroVector;
		FRotator CameraRotation = FRotator::ZeroRotator;
		int32 StepSeq = 0;
		FString TimestampUtc;
	};

	void RegisterConsoleCommands();
	void UnregisterConsoleCommands();
	void WriteBridgeReadyFile();
	void PollIncomingCommand();
	void ExecuteCommandObject(const TSharedPtr<FJsonObject>& CommandObj);

	// 固定玩家动作执行器（全部走真实玩法链路）
	void HandleMoveToAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleLookAtAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleInteractAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleDialogueChooseAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleDialogueBackAction();
	void HandleTradeExecuteAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleTradeCloseAction();
	void HandleInventoryUseAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleInventoryDropAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleLootAction(const FString& ActionName, const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleOpenUIAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleCloseUIAction();
	void HandleCombatAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleQuickLoadAction();
	void HandleWaitAction(const TSharedPtr<FJsonObject>& ArgsObj);
	void HandleObserveAction(const TSharedPtr<FJsonObject>& ArgsObj);

	// 寻路与移动状态机（走真实 AddMovementInput，不做瞬移）
	void TickActiveMovement(float DeltaTime);
	void FinishCommand(bool bOk, const FString& ResultMessage, float SettleDelay = 0.20f);
	void FinalizeAndWriteState();
	void CheckAndTriggerDeathShutdown();
	void WriteSessionEndedFile(const TSharedPtr<FJsonObject>& FinalStateObj);
	void ExecuteGracefulGameExit();

	// 4 类关键节点自动截图 + 步行途中随机视野完备性抽检
	void EvaluateAutoScreenshotTriggers();
	void QueueAutoScreenshot(const FString& Trigger, const FString& Reason, bool bAllowMultiplePerStep = false);
	void ResetWalkScreenshotBudgetForMove(const FVector& StartLoc);
	void MaybeQueueWalkViewScreenshot(const FVector& CurrentLoc, const FVector& MoveDir, float DistToGoal2D);
	bool DispatchNextPendingScreenshot();
	void AppendScreenshotManifest(const FAutoScreenshotRecord& Record);

	// 状态采集与极简中文局势文本生成
	FName ResolvePlayerCurrentZone(const FVector& PlayerLoc, FString& OutZoneDisplayName) const;
	FString ResolveActiveModalTag(const ACWHUD* HUD) const;
	TSharedPtr<FJsonObject> BuildStructuredStateObject(
		ACWCharacter* PlayerChar,
		ACWHUD* HUD,
		ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg) const;
	FString BuildConciseTextFrame(
		ACWCharacter* PlayerChar,
		ACWHUD* HUD,
		ACWGameModeBase* GM,
		const UCWContentRegistrySubsystem* Reg) const;

	// 目标名称/ID 解析辅助
	bool ResolveTargetLocation(
		const FString& TargetQuery,
		FVector& OutLocation,
		FString& OutResolvedLabel,
		float& OutAcceptRadius) const;
	ACWNPCCharacter* FindNPCByQuery(const FString& Query) const;
	ACWInteractableActor* FindInteractableByQuery(const FString& Query) const;
	ACWItemActor* FindItemByQuery(const FString& Query) const;

	// 通用上下文解析与原子文件写入
	ACWCharacter* GetPlayerCharacter() const;
	ACWHUD* GetPlayerHUD() const;
	ACWGameModeBase* GetCWGameMode() const;
	bool WriteJsonFileAtomic(const FString& TargetPath, const TSharedPtr<FJsonObject>& JsonObj) const;
	static FString SanitizeFileStem(const FString& Raw);

	bool bBridgeActive = false;
	EBridgePhase Phase = EBridgePhase::Idle;
	FString BridgeRootDir;
	FString ScreenshotsDir;
	FString SessionID;

	float CommandPollAccumulator = 0.0f;
	float SettleTimer = 0.0f;
	float WaitTimer = 0.0f;
	float ScreenshotFlushTimer = 0.0f;
	int32 ScreenshotCounter = 0;

	// 当前正在处理的指令上下文
	int32 ActiveCommandSeq = 0;
	FString ActiveActionName = TEXT("init");
	bool ActiveActionOk = true;
	FString ActiveResultMessage;
	TArray<FAutoScreenshotRecord> PendingScreenshots;
	TArray<FAutoScreenshotRecord> StepScreenshots;
	FAutoScreenshotRecord ActiveInFlightScreenshot;
	bool bHasInFlightScreenshot = false;
	float ScreenshotWaitMaxSeconds = 2.0f;
	void CompleteInFlightScreenshotIfReady(bool bTimedOut);

	// 真实移动寻路状态
	TArray<FVector> ActiveMoveWaypoints;
	int32 CurrentWaypointIndex = 0;
	FVector MoveGoalLocation = FVector::ZeroVector;
	FString MoveTargetLabel;
	float MoveAcceptRadius = 165.0f;
	float MoveElapsedSeconds = 0.0f;
	float MoveTimeoutSeconds = 14.0f;
	float StuckCheckElapsed = 0.0f;
	FVector LastStuckCheckLocation = FVector::ZeroVector;
	bool bCurrentMovePathPartial = false;
	bool bLastStepStuck = false;
	FString LastStuckReason;

	// 步行途中随机视野抽检（验证关卡在玩家自然视野里的完备性）
	FRandomStream WalkScreenshotRng;
	FVector LastWalkSampleLocation = FVector::ZeroVector;
	bool bHasLastWalkSample = false;
	float WalkDistanceSinceLastShotCm = 0.0f;
	float NextWalkScreenshotThresholdCm = 900.0f;
	float WalkScreenshotCooldownTimer = 0.0f;
	int32 WalkScreenshotsThisMove = 0;
	int32 WalkScreenshotsThisSession = 0;

	// 玩家阵亡自动结束并回传反馈状态
	bool bDeathEndSequenceStarted = false;
	bool bSessionEnded = false;
	FString SessionEndReason;
	float DeathExitTimer = 0.0f;

	// 跨步骤变化追踪（用于触发 4 类关键节点自动截图）
	FName LastObservedZoneID = NAME_None;
	TSet<FString> VisitedLandmarks;
	FString LastActiveModalTag = TEXT("None");
	bool bLastInCombat = false;
	bool bLastPlayerDead = false;
	int32 LastBounty = 0;
	int32 LastCoins = 0;
	int32 LastDeadNPCCount = 0;
	int64 LastWorldEventSeqID = 0;
	TSet<FName> LastOpenedGateIDs;
	TMap<FName, uint8> LastQuestLifecycles;
	bool bLastTradeSettledThisStep = false;
	bool bBaselineInitialized = false;

	IConsoleObject* CmdStartHandle = nullptr;
	IConsoleObject* CmdStopHandle = nullptr;
};
