// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWWorldClockSubsystem.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"

#if !UE_BUILD_SHIPPING
static UCWWorldClockSubsystem* GetCWClock(UWorld* World)
{
	return World ? World->GetSubsystem<UCWWorldClockSubsystem>() : nullptr;
}

static FAutoConsoleCommandWithWorldAndArgs GCmdSetHour(
	TEXT("cw.SetHour"),
	TEXT("设置世界时钟小时(0~24)，可选第二天数。示例: cw.SetHour 20 2"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UCWWorldClockSubsystem* Clock = GetCWClock(World);
		if (!Clock)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.SetHour] 世界时钟子系统不可用"));
			return;
		}
		if (Args.Num() < 1)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.SetHour] 用法: cw.SetHour <hour> [day]"));
			return;
		}
		const float Hour = FCString::Atof(*Args[0]);
		const int32 Day = (Args.Num() > 1) ? FCString::Atoi(*Args[1]) : -1;
		Clock->SetTimeOfDay(Hour, Day);
		UE_LOG(LogConsoleResponse, Display, TEXT("[cw.SetHour] Day=%d Hour=%.2f Phase=%s"),
			Clock->GetCurrentDay(), Clock->GetCurrentHour(), *Clock->GetTimePhaseTag().ToString());
	}));

static FAutoConsoleCommandWithWorldAndArgs GCmdAdvanceHours(
	TEXT("cw.AdvanceHours"),
	TEXT("向前推进指定游戏小时数，用于快速验证跨昼夜 HTN 作息。示例: cw.AdvanceHours 6"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UCWWorldClockSubsystem* Clock = GetCWClock(World);
		if (!Clock)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.AdvanceHours] 世界时钟子系统不可用"));
			return;
		}
		if (Args.Num() < 1)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.AdvanceHours] 用法: cw.AdvanceHours <hours>"));
			return;
		}
		Clock->AdvanceHours(FMath::Max(0.0f, FCString::Atof(*Args[0])));
		UE_LOG(LogConsoleResponse, Display, TEXT("[cw.AdvanceHours] Day=%d Hour=%.2f Phase=%s"),
			Clock->GetCurrentDay(), Clock->GetCurrentHour(), *Clock->GetTimePhaseTag().ToString());
	}));

static FAutoConsoleCommandWithWorldAndArgs GCmdSetTimeScale(
	TEXT("cw.SetTimeScale"),
	TEXT("设置世界时钟流速(每秒推进的游戏小时数)。0 为冻结。示例: cw.SetTimeScale 0.5"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UCWWorldClockSubsystem* Clock = GetCWClock(World);
		if (!Clock)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.SetTimeScale] 世界时钟子系统不可用"));
			return;
		}
		if (Args.Num() < 1)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.SetTimeScale] 用法: cw.SetTimeScale <hoursPerSecond>"));
			return;
		}
		const float Scale = FMath::Max(0.0f, FCString::Atof(*Args[0]));
		Clock->SetTimeScaleHoursPerSecond(Scale);
		UE_LOG(LogConsoleResponse, Display, TEXT("[cw.SetTimeScale] HoursPerSecond=%.4f"), Scale);
	}));

static FAutoConsoleCommandWithWorldAndArgs GCmdPauseClock(
	TEXT("cw.PauseClock"),
	TEXT("暂停/恢复世界时钟自然流逝。无参数切换；cw.PauseClock 1 暂停，cw.PauseClock 0 恢复"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UCWWorldClockSubsystem* Clock = GetCWClock(World);
		if (!Clock)
		{
			UE_LOG(LogConsoleResponse, Warning, TEXT("[cw.PauseClock] 世界时钟子系统不可用"));
			return;
		}
		const bool bPause = (Args.Num() > 0) ? (FCString::Atoi(*Args[0]) != 0) : !Clock->IsClockPaused();
		Clock->SetClockPaused(bPause);
		UE_LOG(LogConsoleResponse, Display, TEXT("[cw.PauseClock] Paused=%s"), bPause ? TEXT("true") : TEXT("false"));
	}));
#endif

void UCWWorldClockSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CurrentHour = 14.0f;
	CurrentDay = 1;
	TotalElapsedHours = 14.0f;
	LastBroadcastIntHour = 14;

	// 无头自动测试模式下默认冻结时钟自动推进，确保测试结果完全确定（可通过 AdvanceHours 显式驱动）
	const bool bIsHeadlessBench = FApp::IsUnattended() || (FParse::Param(FCommandLine::Get(), TEXT("cwbench")) || FParse::Param(FCommandLine::Get(), TEXT("aiwbench")));
	bClockPaused = bIsHeadlessBench;
}

TStatId UCWWorldClockSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCWWorldClockSubsystem, STATGROUP_Tickables);
}

bool UCWWorldClockSubsystem::IsTickable() const
{
	return !bClockPaused && (TimeScaleHoursPerSecond > 0.0f || (bCrisisActive && !bCrisisExpired)) && GetWorld() != nullptr && GetWorld()->IsGameWorld();
}

void UCWWorldClockSubsystem::Tick(float DeltaTime)
{
	if (!IsTickable() || !FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f)
	{
		return;
	}
	if (TimeScaleHoursPerSecond > 0.0f)
	{
		AdvanceHours(DeltaTime * TimeScaleHoursPerSecond);
	}

	if (bCrisisActive && !bCrisisExpired)
	{
		CrisisRemainingSeconds = FMath::Max(0.0f, CrisisRemainingSeconds - DeltaTime);
		if (CrisisRemainingSeconds <= 0.0f)
		{
			bCrisisExpired = true;
			bCrisisActive = false;
			OnCrisisExpired.Broadcast();
		}
	}
}

void UCWWorldClockSubsystem::StartCrisisCountdown(float DurationSeconds)
{
	CrisisRemainingSeconds = FMath::Max(1.0f, DurationSeconds);
	bCrisisActive = true;
	bCrisisExpired = false;
}

void UCWWorldClockSubsystem::StopCrisisCountdown()
{
	bCrisisActive = false;
}

void UCWWorldClockSubsystem::SetTimeOfDay(float InHour, int32 InDay)
{
	float WrappedHour = FMath::Fmod(InHour, 24.0f);
	if (WrappedHour < 0.0f)
	{
		WrappedHour += 24.0f;
	}
	CurrentHour = WrappedHour;
	if (InDay >= 1)
	{
		CurrentDay = InDay;
	}
	TotalElapsedHours = static_cast<float>(FMath::Max(0, CurrentDay - 1)) * 24.0f + CurrentHour;

	const int32 NewIntHour = GetCurrentIntHour();
	if (NewIntHour != LastBroadcastIntHour)
	{
		LastBroadcastIntHour = NewIntHour;
		OnHourChanged.Broadcast(NewIntHour, CurrentDay);
	}
}

void UCWWorldClockSubsystem::AdvanceHours(float DeltaHours)
{
	if (!FMath::IsFinite(DeltaHours) || DeltaHours <= 0.0f)
	{
		return;
	}

	TotalElapsedHours += DeltaHours;
	const float RawHour = CurrentHour + DeltaHours;
	const int32 DaysAdvanced = FMath::FloorToInt(RawHour / 24.0f);
	CurrentDay += FMath::Max(0, DaysAdvanced);
	CurrentHour = RawHour - static_cast<float>(FMath::Max(0, DaysAdvanced)) * 24.0f;

	const int32 NewIntHour = GetCurrentIntHour();
	if (NewIntHour != LastBroadcastIntHour)
	{
		LastBroadcastIntHour = NewIntHour;
		OnHourChanged.Broadcast(NewIntHour, CurrentDay);
	}
}

bool UCWWorldClockSubsystem::IsHourWithinWindow(float Hour, float StartHour, float EndHour)
{
	float NormHour = FMath::Fmod(Hour, 24.0f);
	if (NormHour < 0.0f)
	{
		NormHour += 24.0f;
	}

	// [0, 24] 或起止相等视为全天候窗口
	if (FMath::IsNearlyEqual(StartHour, EndHour, 0.01f) || (StartHour <= 0.01f && EndHour >= 23.99f))
	{
		return true;
	}

	float NormStart = FMath::Fmod(StartHour, 24.0f);
	if (NormStart < 0.0f) { NormStart += 24.0f; }
	float NormEnd = FMath::Fmod(EndHour, 24.0f);
	if (NormEnd < 0.0f) { NormEnd += 24.0f; }

	if (NormStart < NormEnd)
	{
		return NormHour >= NormStart && NormHour < NormEnd;
	}
	// 跨午夜区间 (例如 20:00 -> 06:00)
	return NormHour >= NormStart || NormHour < NormEnd;
}

FGameplayTag UCWWorldClockSubsystem::GetTimePhaseTag() const
{
	if (CurrentHour >= 5.0f && CurrentHour < 8.0f)
	{
		return FGameplayTag::RequestGameplayTag(FName(TEXT("Time.Phase.Dawn")), false);
	}
	if (CurrentHour >= 8.0f && CurrentHour < 18.0f)
	{
		return FGameplayTag::RequestGameplayTag(FName(TEXT("Time.Phase.Day")), false);
	}
	if (CurrentHour >= 18.0f && CurrentHour < 21.0f)
	{
		return FGameplayTag::RequestGameplayTag(FName(TEXT("Time.Phase.Dusk")), false);
	}
	return FGameplayTag::RequestGameplayTag(FName(TEXT("Time.Phase.Night")), false);
}
