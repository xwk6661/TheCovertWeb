// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stats/Stats.h"

/**
 * @file CWProfiling.h
 * @brief TheCovertWeb 统一性能剖析与 Unreal Insights 埋点宏定义
 *
 * 同时支持：
 *   1. Unreal Insights CPU Profiler（TRACE_CPUPROFILER_EVENT_SCOPE）—— 配合 -trace=cpu,frame,memory,loadtime 采集；
 *   2. 引擎内实时统计面板（stat TheCovertWeb）—— 通过 DECLARE_STATS_GROUP + SCOPE_CYCLE_COUNTER 输出。
 */

DECLARE_STATS_GROUP(TEXT("TheCovertWeb"), STATGROUP_TheCovertWeb, STATCAT_Advanced);

DECLARE_CYCLE_STAT_EXTERN(TEXT("WorldSim Transaction"), STAT_CW_WorldSimTransaction, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Spatial Grid Update"), STAT_CW_SpatialGridUpdate, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Spatial Radius Query"), STAT_CW_SpatialRadiusQuery, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("HTN EvaluateFiveMotives"), STAT_CW_HTNEvaluateMotives, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("HTN Parallel Motive Batch"), STAT_CW_HTNParallelBatch, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("HTN EvaluateAndPlan"), STAT_CW_HTNEvaluateAndPlan, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Combat Tick"), STAT_CW_CombatTick, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Combat Weapon Trace"), STAT_CW_CombatWeaponTrace, STATGROUP_TheCovertWeb, THECOVERTWEB_API);
DECLARE_CYCLE_STAT_EXTERN(TEXT("Asset Streaming Request"), STAT_CW_AssetStreaming, STATGROUP_TheCovertWeb, THECOVERTWEB_API);

#define CW_PROFILE_SCOPE(ScopeName) TRACE_CPUPROFILER_EVENT_SCOPE(ScopeName)
#define CW_SCOPE_CYCLE_COUNTER(StatName) SCOPE_CYCLE_COUNTER(StatName)
