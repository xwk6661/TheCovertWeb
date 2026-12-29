// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CWAIPackageTypes.generated.h"

/**
 * @enum ECWAIPackageType
 * @brief 上古卷轴式 NPC 行为包类型枚举 (Elder Scrolls AI Package Types)
 *
 * 参照《上古卷轴5：天际》Creation Engine Package 系统设计：
 * 行为包是 NPC 意图与日常的核心原子单元，由数据配置定义，与底层移动逻辑解耦。
 */
UENUM(BlueprintType)
enum class ECWAIPackageType : uint8
{
	/** @brief 原地哨戒/站桩 (Sentry) - 守卫固定岗哨，环顾视口，注视过路玩家 */
	Sentry         UMETA(DisplayName = "固定哨戒 (Sentry)"),

	/** @brief 区域自主游走/漫步 (Wander) - 在指定锚点与半径内随机走动、停留观察 */
	Wander         UMETA(DisplayName = "区域漫步 (Wander)"),

	/** @brief 航线巡逻 (Patrol) - 依序在巡逻路点集合间往返移动，各路点独立驻留 */
	Patrol         UMETA(DisplayName = "航线巡逻 (Patrol)"),

	/** @brief 探查/可疑搜寻 (Investigate) - 闻声或发现阴影潜行，前往目标声源勘验 */
	Investigate    UMETA(DisplayName = "可疑侦察 (Investigate)"),

	/** @brief 近战交火/追击 (Combat) - 拔刀移动合围，发动扇区近战挥砍 */
	Combat         UMETA(DisplayName = "战斗迎击 (Combat)"),

	/** @brief 恐慌逃离 (Flee) - 胆小怯懦市民遭遇威胁时向远离危险源方向疾奔 */
	Flee           UMETA(DisplayName = "恐慌逃跑 (Flee)"),

	/** @brief 对话交互驻留 (Dialogue) - 玩家交互交涉时暂停当前日常，转向注视 */
	Dialogue       UMETA(DisplayName = "交涉驻留 (Dialogue)"),

	/** @brief 妥协让路 (Yield) - 受到威慑或交涉成功后让出通道 */
	Yield          UMETA(DisplayName = "妥协放行 (Yield)"),

	/** @brief 交互工位作息 (WorkStation) - 自动向环境 SmartObject 槽位预约/对齐/执行动作/释放 */
	WorkStation    UMETA(DisplayName = "工位作息 (WorkStation)"),

	/** @brief 目击通报传达 (ReportEvent) - 携带目击记忆奔赴或步向权威节点传达事件 */
	ReportEvent    UMETA(DisplayName = "通报情报 (ReportEvent)"),

	/** @brief 非语言领地威慑驱离 (TerritoryEscort) - 警告手势、抵近施压或贴身驱离闯入者 */
	TerritoryEscort UMETA(DisplayName = "领地警戒驱离 (TerritoryEscort)"),

	/** @brief 封锁/守卫区域与闸门 (GuardZone) - 替代空心原语 LockOrGuardZone，执行守御并写区域封控态 */
	GuardZone       UMETA(DisplayName = "封控守御区域 (GuardZone)")
};

/**
 * @enum ECWPackageInterruptPolicy
 * @brief 行为包抢占打断策略
 */
UENUM(BlueprintType)
enum class ECWPackageInterruptPolicy : uint8
{
	Default              UMETA(DisplayName = "允许高优先级或效用更高的包切换"),
	LockUntilComplete    UMETA(DisplayName = "执行完成前锁定（仅战斗或对话可打断）"),
	CombatOrDialogueOnly UMETA(DisplayName = "仅允许战斗、逃跑或对话打断")
};

/**
 * @enum ECWPatrolMode
 * @brief 巡逻路点循环进阶模式
 */
UENUM(BlueprintType)
enum class ECWPatrolMode : uint8
{
	/** @brief 闭环循环 (0 -> 1 -> 2 -> 0 -> 1 ...) */
	Loop           UMETA(DisplayName = "闭环循环 (Loop)"),

	/** @brief 乒乓往返 (0 -> 1 -> 2 -> 1 -> 0 ...) */
	PingPong       UMETA(DisplayName = "乒乓往返 (PingPong)"),

	/** @brief 随机挑选下一个路点 */
	Random         UMETA(DisplayName = "随机路点 (Random)")
};

/**
 * @enum ECWAlertLevel
 * @brief NPC 当前感知警觉层级
 */
UENUM(BlueprintType)
enum class ECWAlertLevel : uint8
{
	/** @brief 平静常态 - 执行常规漫步、巡逻与日常交流 */
	Normal         UMETA(DisplayName = "平静常态 (Normal)"),

	/** @brief 起疑警觉 - 察觉潜行声响或视野边缘异动，转入侦查探寻 */
	Suspicious     UMETA(DisplayName = "起疑警觉 (Suspicious)"),

	/** @brief 敌对战斗 - 目击犯罪现行或遭受攻击，拔刀战斗或惊慌逃跑 */
	Hostile        UMETA(DisplayName = "敌对战斗 (Hostile)")
};

/**
 * @enum ECWCombatMode
 * @brief NPC 战斗战术模式枚举 (Combat Modes)
 */
UENUM(BlueprintType)
enum class ECWCombatMode : uint8
{
	/** @brief 近战突击挥砍 (Melee) */
	Melee          UMETA(DisplayName = "近战迎击 (Melee)"),

	/** @brief 远程弓弩射击 (Ranged) */
	Ranged         UMETA(DisplayName = "远程射击 (Ranged)"),

	/** @brief 魔法吟唱释放 (Magic) */
	Magic          UMETA(DisplayName = "法术释放 (Magic)"),

	/** @brief 举盾防御招架 (Defensive) */
	Defensive      UMETA(DisplayName = "举盾防御 (Defensive)")
};

/**
 * @enum ECWAIActionState
 * @brief NPC 当前细分行为执行状态
 */
UENUM(BlueprintType)
enum class ECWAIActionState : uint8
{
	Idle           UMETA(DisplayName = "闲置等待 (Idle)"),
	Dwelling       UMETA(DisplayName = "驻留观察 (Dwelling)"),
	Moving         UMETA(DisplayName = "位移行进 (Moving)"),
	Attacking      UMETA(DisplayName = "攻击挥砍 (Attacking)"),
	Fleeing        UMETA(DisplayName = "恐慌逃跑 (Fleeing)"),
	Investigating  UMETA(DisplayName = "起疑探查 (Investigating)"),
	Interacting    UMETA(DisplayName = "交涉互动 (Interacting)"),
	Yielding       UMETA(DisplayName = "求饶屈服 (Yielding)")
};

/**
 * @struct FCWAIPackage
 * @brief 上古卷轴式通用行为包配置单元 (Elder Scrolls Style AI Package)
 *
 * 策划完全无需修改 C++ 代码，通过在数据资产中配置此结构即可驱动任意 NPC 的日常巡逻、作息与警觉反馈。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWAIPackage
{
	GENERATED_BODY()

	/** @brief 行为包唯一标识名称 (如 Patrol_Gate, Wander_Market) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage")
	FName PackageName = NAME_None;

	/** @brief 行为包类型 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage")
	ECWAIPackageType PackageType = ECWAIPackageType::Wander;

	/**
	 * @brief 优先级权重 (数值越大优先级越高，高优先级包无缝抢占低优先级包)
	 * 推荐梯队配置标准:
	 * - 10: 常态日常 (Wander / Patrol / Sentry)
	 * - 30: 玩家接近注目/招呼 (LookAt / Greeting)
	 * - 50: 可疑声响/潜行侦察 (Investigate)
	 * - 80: 恐慌逃跑 (Flee)
	 * - 100: 战斗合围 (Combat)
	 * - 200: 玩家直接交涉对话 (Dialogue)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage")
	int32 Priority = 10;

	// ----------------------------------------------------
	// 空间移动参数配置
	// ----------------------------------------------------

	/** @brief 漫步或哨戒的基础中心世界锚点 (若为零向量则以 NPC 初始出生点为准) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Movement")
	FVector AnchorLocation = FVector::ZeroVector;

	/** @brief 漫步活动半径 (厘米，默认 500cm = 5m) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Movement")
	float WanderRadius = 500.0f;

	/** @brief 巡逻路点世界坐标序列 (若为巡逻包类型生效) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Movement")
	TArray<FVector> PatrolWaypoints;

	/** @brief 巡逻循环模式 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Movement")
	ECWPatrolMode PatrolMode = ECWPatrolMode::Loop;

	/** @brief 到达路点判据容差半径 (默认 80cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Movement")
	float AcceptanceRadius = 80.0f;

	/** @brief 移动期望速度 (cm/s，漫步=140, 巡逻=200, 追击/逃跑=360) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Movement")
	float MovementSpeed = 160.0f;

	// ----------------------------------------------------
	// 停留与作息时间配置
	// ----------------------------------------------------

	/** @brief 到达路点或漫步目的地后的最小驻留等待时间 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Timing")
	float DwellTimeMin = 2.0f;

	/** @brief 到达路点或漫步目的地后的最大驻留等待时间 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Timing")
	float DwellTimeMax = 5.0f;

	// ----------------------------------------------------
	// 动态对白 / 语音反馈 (Barks)
	// ----------------------------------------------------

	/** @brief 激活该行为包时播报的台词 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Dialogue")
	FText ActivationBark;

	/** @brief 驻留停留时随机自言自语/吆喝台词 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Dialogue")
	TArray<FText> IdleBarks;

	// ----------------------------------------------------
	// 前置生效条件 (Activation Conditions)
	// ----------------------------------------------------

	/** @brief 触发该行为包所需的环境/实体事实标签 (可选，如 State.Combat, Trait.Craven) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Conditions")
	FGameplayTag RequiredStateTag;

	/** @brief 所需的多重特质或状态标签（必须全部持有） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Conditions")
	FGameplayTagContainer RequiredTraits;

	/** @brief 通用复合标签表达式查询（按 NPC 特质、身份、时段与警觉状态组合匹配） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Conditions")
	FGameplayTagQuery ActivationTagQuery;

	/** @brief 按特质加减效用分值（用于从多个可选行为包中涌现差异化日程） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Conditions")
	TMap<FGameplayTag, int32> TraitUtilityModifiers;

	/** @brief 是否受 24 小时制昼夜作息窗口约束 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Schedule")
	bool bUseScheduleWindow = false;

	/** @brief 生效起始小时 [0, 24) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Schedule", meta = (ClampMin = "0.0", ClampMax = "24.0"))
	float ScheduleStartHour = 0.0f;

	/** @brief 生效结束小时 (0, 24]（若结束小于起始则自动视作跨午夜区间） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Schedule", meta = (ClampMin = "0.0", ClampMax = "24.0"))
	float ScheduleEndHour = 24.0f;

	/** @brief 抢占打断策略 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Schedule")
	ECWPackageInterruptPolicy InterruptPolicy = ECWPackageInterruptPolicy::Default;

	// ----------------------------------------------------
	// 智能对象工位与动态指令目标 (Layer 2-4)
	// ----------------------------------------------------

	/** @brief 工位动作查询表达式（供 UCWSmartObjectRegistrySubsystem 检索可用槽位） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|SmartObject")
	FGameplayTagQuery SmartObjectSlotQuery;

	/** @brief 简化单标签工位匹配（SmartObjectSlotQuery 为空时生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|SmartObject")
	FGameplayTag DesiredSlotActionTag;

	/** @brief 搜索可用工位的最大空间半径 (厘米) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|SmartObject")
	float SmartObjectSearchRadius = 2400.0f;

	/** @brief 抵达工位后优先播放的上半身手势/姿势名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|SmartObject")
	FName WorkGestureOverride = NAME_None;

	/** @brief 工位驻留期间是否周期循环触发动作 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|SmartObject")
	bool bLoopWorkGesture = true;

	/** @brief 通报或驱离指向的目标实体 ID (ReportEvent / TerritoryEscort) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Directive")
	FName TargetEntityID = NAME_None;

	/** @brief 事件通报传达完成后写入目标的局部认知键 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Directive")
	FName ReportBeliefKey = NAME_None;

	/** @brief 事件通报传达完成后写入目标的局部认知值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Directive")
	FString ReportBeliefValue;

	/** @brief 动态派发指令截止世界时间（<=0 表示永不过期） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Directive")
	float DirectiveExpiryWorldTime = 0.0f;

	/** @brief WP-07 所属 HTN 计划帧 ID 与目标区域 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|HTN")
	FName LinkedHTNPlanID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|HTN")
	FName TargetZoneID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|HTN")
	bool bAutoCompleteAfterDwell = false;

	/** @brief 仅反应式封锁指令置 true，避免常规岗位哨戒首帧拉高 AlertLevel 与 Zone.Guarded */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|HTN")
	bool bEscalateZoneAlert = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|HTN")
	FName OnCompleteWorldEventTag = NAME_None;

	/** @brief 触发该行为包的生命值上限百分比 (如逃跑包只在 HP < 35% 生效) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Conditions")
	float MaxHealthPercent = 100.0f;

	// ----------------------------------------------------
	// 战术战斗与行为扩展参数 (Combat & Tactical Parameters)
	// ----------------------------------------------------

	/** @brief 战斗模式类型 (近战 / 远程 / 魔法 / 防御) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Combat")
	ECWCombatMode CombatMode = ECWCombatMode::Melee;

	/** @brief 近战攻击有效触达距离 (厘米，默认 140cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Combat")
	float CombatEngagementDistance = 140.0f;

	/** @brief 近战单次挥砍伤害数值 (默认 12点) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Combat")
	float AttackDamage = 12.0f;

	/** @brief 攻击后冷却重置时间 (秒，默认 1.35s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Combat")
	float AttackCooldownDuration = 1.35f;

	/** @brief 逃跑安全脱战极限距离 (厘米，脱离此范围且失去视线即可恢复平静常态) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Flee")
	float FleeSafeDistance = 850.0f;

	/** @brief 胆怯 NPC 屈服求饶生命值百分比门槛 (低于此值触发 Yield 屈服) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CWAIPackage|Combat")
	float SurrenderHealthPercent = 20.0f;

	/** @brief 计算本次驻留随机时间 */
	float GetRandomDwellTime() const
	{
		return FMath::FRandRange(FMath::Min(DwellTimeMin, DwellTimeMax), FMath::Max(DwellTimeMin, DwellTimeMax));
	}
};
