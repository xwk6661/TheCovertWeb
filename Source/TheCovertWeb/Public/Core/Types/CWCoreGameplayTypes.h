// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CWCoreGameplayTypes.generated.h"

// ==============================================================================
// 潜行、阵营态度、任务跳步、物品堆叠与世界事件通用基础类型
// ==============================================================================

/**
 * @enum ECWStealthState
 * @brief 玩家潜行感知警戒状态 (Skyrim-style Stealth Eye Awareness State)
 * 用于驱动 HUD 潜行准星指示器、NPC 空间察知几何与顺手牵羊交互分流。
 */
UENUM(BlueprintType)
enum class ECWStealthState : uint8
{
	/** 隐匿状态：未被任何活跃 NPC 目击，处于安全潜行中，偷窃不触发悬赏 */
	Hidden      UMETA(DisplayName = "HIDDEN - 隐匿"),

	/** 警觉状态：附近有 NPC 处于搜索警戒或察觉到异常动静 */
	Caution     UMETA(DisplayName = "CAUTION - 警觉"),

	/** 暴露状态：已被至少一名存活 NPC 直视或暴露于视线内，偷窃必被当场捕获 */
	Detected    UMETA(DisplayName = "DETECTED - 暴露")
};


/**
 * @enum ECWDispositionLevel
 * @brief NPC 对玩家或交互对象的社会关系好恶与处境态度层级 (NPC Dynamic Disposition Level)
 * 支撑 RPG 阵营声望、恩怨记忆与 0.5B 语义路由器对 NPC 心理状态的先验建模。
 */
UENUM(BlueprintType)
enum class ECWDispositionLevel : uint8
{
	/** 友善盟友：高度信任，提供内幕线索、大幅交易优惠与直接通关支持 */
	Friendly     UMETA(DisplayName = "友善盟友"),

	/** 中立公办：秉公办事，遵循标准交涉难度与常规市价 */
	Neutral      UMETA(DisplayName = "中立公办"),

	/** 起疑戒备：心怀戒心，交涉难度增加，需要强效物证或更高属性 */
	Suspicious   UMETA(DisplayName = "起疑戒备"),

	/** 敌对反感：仇视反感，拒绝常规交涉，除非出示致命把柄封口 */
	Hostile      UMETA(DisplayName = "敌对反感"),

	/** 威慑屈服：受力量威压或把柄死穴逼迫，不得不妥协配合 */
	Intimidated  UMETA(DisplayName = "威慑屈服")
};


/**
 * 任务图谱抢占式跳步收束策略 (Preemptive jump policy for quest graph nodes)
 * 当玩家提前获得后续关键线索或道具时，定义前置节点的自动化收束行为。
 */
UENUM(BlueprintType)
enum class ECWJumpablePolicy : uint8
{
	/** Full: 常规跑腿节点，前置条件被跳过时整段收束完成 */
	Full        UMETA(DisplayName = "常规跑腿·整段跳过"),

	/** Partial: 关键叙事锚点，保留节点但在对白中重写原由 */
	Partial     UMETA(DisplayName = "叙事锚点·保留并重写原由"),

	/** Forbidden: 剧情硬性约束，严禁跳步，必须按部就班完成 */
	Forbidden   UMETA(DisplayName = "不可跳步·强制前置插入")
};

/**
 * 任务节点运行时生命周期状态 (Quest node runtime lifecycle state)
 */
UENUM(BlueprintType)
enum class ECWQuestNodeState : uint8
{
	/** 未激活 */
	Inactive                            UMETA(DisplayName = "未激活"),

	/** 当前进行中 */
	Active                              UMETA(DisplayName = "当前激活"),

	/** 已顺利达成 */
	Completed                           UMETA(DisplayName = "已达成"),

	/** 已失败 */
	Failed                              UMETA(DisplayName = "已失败"),

	/** 因提前完成后续步骤而跳步收束 */
	Skipped_Resolved                    UMETA(DisplayName = "跳步收束"),

	/** 待叙事逻辑补接 */
	Active_PendingNarrativeCatchup      UMETA(DisplayName = "待叙事补接")
};

/**
 * 三区段谈判临界博弈筹码分类 (Chip categories for three-tier negotiation game)
 */
UENUM(BlueprintType)
enum class ECWChipType : uint8
{
	/** Situational: 时机、环境与既定事实等情境筹码 */
	Situational     UMETA(DisplayName = "情境筹码: 时机与环境事实"),

	/** TraitMatched: 针对目标 NPC 性格弱点的针对性特质筹码 */
	TraitMatched    UMETA(DisplayName = "特质筹码: 针对NPC特质弱点"),

	/** LeveragePayload: 通道三递交之强效旁证或致命把柄筹码 */
	LeveragePayload UMETA(DisplayName = "凭证筹码: 通道三递交之有效旁证/把柄")
};

/**
 * 交互通道分流分类 (Three-channel interaction routing classification)
 * 实现 0 模型开销保底与按需调用大模型。
 */
UENUM(BlueprintType)
enum class ECWInteractionChannel : uint8
{
	/** 通道一: 原生确定性常规交涉/寒暄/购买 (0 模型开销) */
	Channel1_NativeDirect     UMETA(DisplayName = "通道一: 原生确定性/常规交互 (0模型开销)"),

	/** 通道二: 基于力量/敏捷/魅力等 SPECIAL 属性检定 (0 模型开销) */
	Channel2_AttributeCheck   UMETA(DisplayName = "通道二: SPECIAL属性检定 (0模型开销)"),

	/** 通道三: 复合凭证呈递/把柄博弈 (三区段临界判定或 0.5B 语义路由) */
	Channel3_EvidenceLeverage UMETA(DisplayName = "通道三: 复合凭证/把柄博弈 (三区段临界博弈)")
};

/**
 * 原生四档警戒状态 (Four-stage native alert levels)
 */
UENUM(BlueprintType)
enum class ECWAlertState : uint8
{
	/** 隐蔽: 警戒度 0 */
	Hidden      UMETA(DisplayName = "隐蔽 (0)"),

	/** 警觉: 警戒度 1-99，怀疑有人但未实锤 */
	Caution     UMETA(DisplayName = "警觉 (1-99)"),

	/** 察觉: 警戒度 100，完全发现目标 */
	Detected    UMETA(DisplayName = "察觉 (100)"),

	/** 交战危险: 拔刀近战追击 */
	Danger      UMETA(DisplayName = "交战危险")
};

/**
 * 三区段谈判评估区域 (Three-section negotiation evaluation band)
 */
UENUM(BlueprintType)
enum class ECWNegotiationBand : uint8
{
	/** 绝对稳过区: 难度大幅低于玩家能力，100% 成功 */
	GreenSuccess            UMETA(DisplayName = "绝对稳过区 (100%成功)"),

	/** 临界博弈带: 势均力敌，基于存档种子执行防 S/L 伪随机判定 */
	StalemateBand           UMETA(DisplayName = "临界博弈带 (防S/L掷骰)"),

	/** 绝对稳败区: 条件相差过大，必定驳回 */
	RedFailure              UMETA(DisplayName = "绝对稳败区"),

	/** 把柄保底保护: 虽判定失败但把柄有效，NPC 妥协暗示而非翻脸 */
	FloorProtectionFallback UMETA(DisplayName = "把柄保底保护 (软性引导)")
};


/**
 * NPC 情境记忆条目 (Episodic memory entry)
 * 记录历史受创、被盗、受贿事件，动态驱动 NPC 态度转变。
 */
USTRUCT(BlueprintType)
struct FCWMemoryEntry
{
	GENERATED_BODY()

	/** 事件发生的现实时间戳 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	int64 Timestamp = 0;

	/** 事件关联主体 ID (如 Player) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FName SubjectID;

	/** 事件因果标签 (如 Act.Crime.Theft, Act.Crime.Assault) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FGameplayTag EventTag;

	/** 事件文本描述或本地化简述 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FText Description;

	/** 严重度梯次：100(生死背叛), 80(重大盗窃), 60(把柄), 50(摩擦) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	int32 Severity = 50;

	/** 关联的任务唯一 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FName LinkedQuestID;

	/** 绑定的行为包修饰 ID 列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	TArray<FName> MemoryBehaviorModifiers;
};


/**
 * 世界事件可见度分类 (v2 统一目击与微观传播语义)
 */
UENUM(BlueprintType)
enum class ECWEventVisibility : uint8
{
	/** 无人目击的私密行为：严禁自动向任何不在场 NPC 传播 */
	PrivateUnwitnessed UMETA(DisplayName = "私密无人目击"),

	/** 存在现场目击者：目击者直觉入账，其余关联人走时间差/离场传播队列 */
	WitnessedMicro     UMETA(DisplayName = "现场局部目击"),

	/** 公开声明或官方通告：允许向相关阵营/区域直接广播 */
	PublicDeclared     UMETA(DisplayName = "公开声明事件")
};

/**
 * 单写者世界因果事件结构 (Immutable world event)
 * 由 UCWWorldSimulation 发射的全局不可变事实日志。
 */
USTRUCT(BlueprintType)
struct FCWWorldEvent
{
	GENERATED_BODY()

	/** 单调递增事件序列 ID */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	int64 EventSeqID = 0;

	/** 事件产生的高精度秒级时间戳 */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	double Timestamp = 0.0;

	/** 事件分类与因果标签 (如 Act.Item.Transferred, Act.Gate.Open) */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	FGameplayTag EventTag;

	/** 发起者主体 ID (如 Player, System) */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	FName InstigatorID;

	/** 作用目标主体 ID (如目标角色或容器实体 ID) */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	FName TargetID;

	/** 附加 JSON 结构化负载数据 */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	FString PayloadJSON;

	/**
	 * @brief [P2-5] 施害者身份是否未识别（目击者只见「一名穿制服的人」等遮蔽场景）
	 *
	 * 取代旧实现里把 InstigatorID 伪造成字符串 "Unknown" 的做法：
	 * 结构化标记可区分「真的不知道」与「恰好叫 Unknown 的实体」。
	 */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	bool bInstigatorUnidentified = false;

	/** @brief [P2-5] 派系级归因（bInstigatorUnidentified 时有效，如 Faction.Guard） */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	FName FactionInstigator = NAME_None;

	/** @brief [v2] 事件可见度：严格区分无人目击、局部目击与公开声明 */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	ECWEventVisibility Visibility = ECWEventVisibility::PrivateUnwitnessed;

	/** @brief [v2] 经空间视锥/听觉校验捕获的现场存活目击 NPC 列表 */
	UPROPERTY(BlueprintReadOnly, Category = "WorldEvent")
	TArray<FName> WitnessNPCIDs;
};

