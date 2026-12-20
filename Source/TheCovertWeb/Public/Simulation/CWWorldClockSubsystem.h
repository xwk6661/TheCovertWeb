// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "CWWorldClockSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWorldClockHourChangedSignature, int32, NewHour, int32, DayIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCrisisExpiredSignature);

/**
 * @class UCWWorldClockSubsystem
 * @brief 通用开放世界昼夜与作息时钟子系统 (24 小时制)
 *
 * 脱离具体关卡的纯泛用时钟驱动器：
 * - 为 NPC 行为包调度器 (ACWAIController) 提供当前小时 [0, 24) 与时段标签；
 * - 支持真实时间推进、暂停冻结与无头测试人工步进 (AdvanceHours)；
 * - 支持通过存档系统序列化与恢复。
 */
UCLASS()
class THECOVERTWEB_API UCWWorldClockSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableInEditor() const override { return false; }

	/** @brief 获取当前小时 (0.0 ~ 24.0) */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	float GetCurrentHour() const { return CurrentHour; }

	/** @brief 获取当前整数小时 (0 ~ 23) */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	int32 GetCurrentIntHour() const { return FMath::Clamp(FMath::FloorToInt(CurrentHour), 0, 23); }

	/** @brief 获取当前天数 (从 1 计数) */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	int32 GetCurrentDay() const { return CurrentDay; }

	/** @brief 获取累计流逝游戏小时数 */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	float GetTotalElapsedHours() const { return TotalElapsedHours; }

	/** @brief 直接设定当前时刻与天数 */
	UFUNCTION(BlueprintCallable, Category = "CW|WorldClock")
	void SetTimeOfDay(float InHour, int32 InDay = -1);

	/** @brief 推进指定小时数（测试与休息跳时统一入口） */
	UFUNCTION(BlueprintCallable, Category = "CW|WorldClock")
	void AdvanceHours(float DeltaHours);

	/** @brief 设定时间流速（每秒推进的游戏小时数，默认约 1 分钟 = 1 游戏小时） */
	UFUNCTION(BlueprintCallable, Category = "CW|WorldClock")
	void SetTimeScaleHoursPerSecond(float InHoursPerSecond) { TimeScaleHoursPerSecond = FMath::Max(0.0f, InHoursPerSecond); }

	/** @brief 获取时间流速（每秒推进的游戏小时数） */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	float GetTimeScaleHoursPerSecond() const { return TimeScaleHoursPerSecond; }

	/** @brief 暂停或恢复时钟自然流逝 */
	UFUNCTION(BlueprintCallable, Category = "CW|WorldClock")
	void SetClockPaused(bool bPaused) { bClockPaused = bPaused; }

	/** @brief 查询时钟是否处于暂停状态 */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	bool IsClockPaused() const { return bClockPaused; }

	/** @brief 校验目标小时是否位于作息窗口内，自动处理跨午夜区间 (例如 20.0 -> 06.0) */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	static bool IsHourWithinWindow(float Hour, float StartHour, float EndHour);

	/** @brief 获取当前时刻对应的抽象时段 GameplayTag (Dawn / Day / Dusk / Night) */
	UFUNCTION(BlueprintPure, Category = "CW|WorldClock")
	FGameplayTag GetTimePhaseTag() const;

	/** @brief 小时整数跳变多播事件（用于触发全员作息重新评估） */
	UPROPERTY(BlueprintAssignable, Category = "CW|WorldClock")
	FOnWorldClockHourChangedSignature OnHourChanged;

	/** @brief v3.0 危机倒计时（如黑盐修道院 5 分钟天亮封锁倒计时） */
	UFUNCTION(BlueprintCallable, Category = "CW|CrisisClock")
	void StartCrisisCountdown(float DurationSeconds = 300.0f);

	UFUNCTION(BlueprintCallable, Category = "CW|CrisisClock")
	void StopCrisisCountdown();

	UFUNCTION(BlueprintPure, Category = "CW|CrisisClock")
	float GetCrisisRemainingSeconds() const { return CrisisRemainingSeconds; }

	UFUNCTION(BlueprintPure, Category = "CW|CrisisClock")
	bool IsCrisisActive() const { return bCrisisActive; }

	UFUNCTION(BlueprintPure, Category = "CW|CrisisClock")
	bool IsCrisisExpired() const { return bCrisisExpired; }

	/** @brief 读档恢复危机倒计时状态 */
	void RestoreCrisisState(bool bInActive, float InRemainingSeconds, bool bInExpired)
	{
		bCrisisActive = bInActive;
		CrisisRemainingSeconds = FMath::Max(0.0f, InRemainingSeconds);
		bCrisisExpired = bInExpired;
	}

	UPROPERTY(BlueprintAssignable, Category = "CW|CrisisClock")
	FOnCrisisExpiredSignature OnCrisisExpired;

private:
	/** @brief 当前小时数，默认 14:00 (日间活跃时段) */
	float CurrentHour = 14.0f;

	/** @brief 当前天数 */
	int32 CurrentDay = 1;

	/** @brief 累计游戏小时 */
	float TotalElapsedHours = 14.0f;

	/** @brief 时间流速：每秒推进小时数 (默认 1/60 = 1 real min -> 1 game hour) */
	float TimeScaleHoursPerSecond = 1.0f / 60.0f;

	/** @brief 上次广播的整数小时 */
	int32 LastBroadcastIntHour = 14;

	/** @brief 暂停开关 */
	bool bClockPaused = false;

	/** @brief 危机倒计时状态 */
	bool bCrisisActive = false;
	bool bCrisisExpired = false;
	float CrisisRemainingSeconds = 300.0f;
};
