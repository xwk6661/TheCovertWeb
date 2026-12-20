// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Core/CWTypes.h"
#include "CWSpecialStatsComponent.generated.h"

class UCWWorldState;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSpecialStatsChangedSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCarryWeightChangedSignature, float, CurrentWeight, float, MaxWeight);

/**
 * UCWSpecialStatsComponent
 * 角色核心属性与数值派生组件（SPECIAL 属性体系、三层技能公式、双层情境记忆、防 S/L 随机种子与负重计算）。
 * 
 * 核心职能：
 * 1. 管理辐射/上古卷轴风格的 7 大 SPECIAL 基础属性（1 ~ 10）；
 * 2. 运行时动态派生口才、交易、潜行、开锁、顺手牵羊、近战与观察 7 大技能（0 ~ 100）；
 * 3. 实时计算角色生存衍生属性（MaxHP、MaxAP、最大负重、近战基础伤害、暴击率与超重判定）；
 * 4. 维护 NPC 双层情境记忆（底账 AnchorLedger 与近期滑动窗 RecentWindow）；
 * 5. 执行基于 CityHash64 的防 S/L 存盘种子三区段谈判临界判定与把柄保底保护。
 */
UCLASS(ClassGroup=(CW), meta=(BlueprintSpawnableComponent))
class THECOVERTWEB_API UCWSpecialStatsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCWSpecialStatsComponent();

	// ---------------------------------------------------------------------------
	// 现代 UMG / Slate 事件驱动委托 (MVVM Event-Driven Delegates)
	// ---------------------------------------------------------------------------

	/** 属性/技能点变动或升级事件通知 (用于驱动 UMG/Slate 事件绑定，彻底消灭 Tick 轮询) */
	UPROPERTY(BlueprintAssignable, Category = "SPECIAL|Events")
	FOnSpecialStatsChangedSignature OnSpecialStatsChanged;

	/** 负重变动事件通知 (用于驱动 UMG/Slate 进度条与超重警示更新) */
	UPROPERTY(BlueprintAssignable, Category = "SPECIAL|Events")
	FOnCarryWeightChangedSignature OnCarryWeightChanged;

	// ---------------------------------------------------------------------------
	// SPECIAL 核心基础属性 (取值区间: 1 ~ 10)
	// ---------------------------------------------------------------------------

	/** 力量 (Strength): 影响物理近战伤害、负重上限及武力威慑选项 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Strength = 5;

	/** 感知 (Perception): 影响观察力、视听敏锐度与开锁基础 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Perception = 5;

	/** 耐力 (Endurance): 影响最大生命值上限与物理抗性 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Endurance = 5;

	/** 魅力 (Charisma): 影响口才、议价能力及说服治安官等高阶交涉分支 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Charisma = 5;

	/** 智力 (Intelligence): 影响逻辑推理、识破黑市线索及辨识伪证能力 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Intelligence = 5;

	/** 敏捷 (Agility): 影响行动点数上限、奔跑移速及潜行盲区把控 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Agility = 5;

	/** 幸运 (Luck): 影响暴击率、临界谈判掷骰成功率及战利品掉落品质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPECIAL")
	int32 Luck = 5;

	/** 升级分配的技能点数加成账本 (SkillName -> Points) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skills")
	TMap<FName, int32> SkillLevelUpPoints;

	/** 装备或增益状态提供的动态技能修正 (SkillName -> Modifiers) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skills")
	TMap<FName, int32> SkillModifiers;

	// ---------------------------------------------------------------------------
	// 生存数值、经验等级与负重机制
	// ---------------------------------------------------------------------------

	/** 角色当前等级 (默认为 1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression")
	int32 CharacterLevel = 1;

	/** 当前累积经验值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression")
	int32 CurrentXP = 0;

	/** 未分配的可用基础属性点数 (SPECIAL 属性自由加点) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression")
	int32 UnassignedStatPoints = 1;

	/** 未分配的可用技能点数 (7大派生技能加点) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression")
	int32 UnassignedSkillPoints = 5;

	/** 当前实时生命值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Survival")
	float CurrentHealth = 180.0f;

	/** 当前可用行动力点数 (AP: 用于冲刺、挥砍攻击等) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Survival")
	float CurrentActionPoints = 80.0f;

	/** 当前背包累计承载重量 (kg) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Survival")
	float CurrentCarryWeight = 0.0f;

	/** 最大生命值计算公式: 80.0 + (Endurance * 20.0) */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetMaxHealth() const { return 80.0f + (Endurance * 20.0f); }

	/** 最大行动力计算公式: 65.0 + (Agility * 3.0) */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetMaxActionPoints() const { return 65.0f + (Agility * 3.0f); }

	/** 最大负重计算公式: 120.0 + (Strength * 15.0) */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetMaxCarryWeight() const { return 120.0f + (Strength * 15.0f); }

	/** 基础近战伤害计算公式: 10.0 + Max(0, Strength - 5) * 3.0 */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetMeleeDamage() const { return 10.0f + (FMath::Max(0, Strength - 5) * 3.0f); }

	/** 暴击概率计算公式: Luck * 1.5% */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetCriticalChance() const { return Luck * 1.5f; }

	/** 是否处于超重状态 (当前重量 > 最大负重) */
	UFUNCTION(BlueprintPure, Category = "Survival")
	bool IsOverencumbered() const { return CurrentCarryWeight > GetMaxCarryWeight(); }

	/** 扣减当前生命值 */
	UFUNCTION(BlueprintCallable, Category = "Survival")
	void TakeDamage(float DamageAmount)
	{
		CurrentHealth = FMath::Max(0.0f, CurrentHealth - DamageAmount);
	}

	/** 治疗恢复生命值 (上限不超过 MaxHealth) */
	UFUNCTION(BlueprintCallable, Category = "Survival")
	void Heal(float HealAmount)
	{
		CurrentHealth = FMath::Min(GetMaxHealth(), CurrentHealth + HealAmount);
	}

	/** 消耗行动力点数；若不足则返回 false 拦截 */
	UFUNCTION(BlueprintCallable, Category = "Survival")
	bool ConsumeActionPoints(float Amount)
	{
		if (CurrentActionPoints >= Amount)
		{
			CurrentActionPoints -= Amount;
			return true;
		}
		return false;
	}

	/** 自然恢复行动力点数 (由 Character Tick 周期驱动) */
	UFUNCTION(BlueprintCallable, Category = "Survival")
	void RegenerateActionPoints(float DeltaTime, float Rate = 15.0f)
	{
		CurrentActionPoints = FMath::Min(GetMaxActionPoints(), CurrentActionPoints + (Rate * DeltaTime));
	}

	/** 角色是否已死亡 */
	UFUNCTION(BlueprintPure, Category = "Survival")
	bool IsDead() const { return CurrentHealth <= 0.0f; }

	/** 根据传入的容器物品堆叠列表重新汇总计算当前负重 */
	UFUNCTION(BlueprintCallable, Category = "Survival")
	void RecalculateCarryWeight(const TArray<FCWItemStack>& Stacks);

	// ---------------------------------------------------------------------------
	// 移动速度定制化方案与数值派生 (Movement Speed Customization Scheme)
	// ---------------------------------------------------------------------------

	/** 基础移动速度 (Base Walk Speed, 默认 500.0 cm/s，保留供通用计算) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float BaseWalkSpeed = 500.0f;

	/** 正常漫步速度 (Walk Speed, 默认 200.0 cm/s，契合标准 Mixamo 步行动画踏步步频，无滑步) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float WalkSpeed = 200.0f;

	/** 慢跑/奔跑速度 (Jog Speed, 默认 480.0 cm/s，契合慢跑/冲刺步频) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float JogSpeed = 480.0f;

	/** 潜行移动速度 (Sneak Speed, 默认 212.0 cm/s，Agility 6 派生 218.4 cm/s，与 1.07x MM_Sneaking_Forward 步频 219.2 cm/s 1:1 匹配) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float SneakWalkSpeed = 212.0f;

	/** 敏捷对移速的加成权重 (每点敏捷相对于基准 5 修正百分比，默认 0.03 = ±3%/点) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float AgilitySpeedModifierPerPoint = 0.03f;

	/** 耐力对移速的加成权重 (每点耐力相对于基准 5 修正百分比，默认 0.01 = ±1%/点) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float EnduranceSpeedModifierPerPoint = 0.01f;

	/** 潜行状态移速衰减乘数 (默认 0.44f，将 500cm/s 映射为 220cm/s 潜行步速) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float StealthSpeedMultiplier = 0.44f;

	/** 自定义/外部移速调节乘数 (默认 1.0f，支持环境/Debuff/AI包/角斗场配置，如 0.5f 降低 50%) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float CustomSpeedMultiplier = 1.0f;

	/**
	 * @brief 综合多属性 (敏捷/耐力/力量)、负重比例与环境/潜行因素计算最终派生移动速度
	 * 
	 * 数学模型：
	 * 1. 属性基数加权: AttributeFactor = 1.0 + (Agility - 5) * AgilityWeight + (Endurance - 5) * EnduranceWeight
	 * 2. 负重比例分段衰减:
	 *    - Ratio <= 0.50: 1.0 (轻载，无惩罚)
	 *    - 0.50 < Ratio <= 0.75: 1.0 - (Ratio - 0.50) * 0.2 (中载微调)
	 *    - 0.75 < Ratio <= 1.00: 0.95 - (Ratio - 0.75) * 0.6 (重载衰减)
	 *    - Ratio > 1.00: 0.35 (超重惩罚，严重减速)
	 * 3. 潜行乘数: bStealth ? StealthSpeedMultiplier : 1.0
	 * 4. 最终速度: Clamp(BaseSpeed * AttributeFactor * EncumbranceFactor * StealthFactor * CustomSpeedMultiplier * AdditionalMultiplier, 40.0, 1500.0)
	 */
	UFUNCTION(BlueprintPure, Category = "SPECIAL|Movement")
	float CalculateDerivedMovementSpeed(float InBaseSpeed = -1.0f, bool bStealth = false, float AdditionalMultiplier = 1.0f) const;

	/** 增加经验值；达成升级门槛后自动提升等级并赋予技能点与属性点 */
	UFUNCTION(BlueprintCallable, Category = "Progression")
	bool AddXP(int32 Amount);

	/**
	 * @brief 分配基础属性点数 (SPECIAL: Strength, Perception, Endurance, Charisma, Intelligence, Agility, Luck)
	 * @param StatName 属性名称 (如 "Strength", "Endurance")
	 * @param Points 分配点数（默认 1）
	 * @return 是否分配成功
	 */
	UFUNCTION(BlueprintCallable, Category = "SPECIAL|Progression")
	bool AllocateStatPoint(FName StatName, int32 Points = 1);

	/**
	 * @brief 分配技能点数 (Speech, Barter, Sneak, Lockpick, Sleight, Melee, Observation)
	 * @param SkillName 技能名称 (如 "Speech", "Sneak")
	 * @param Points 分配点数（默认 1）
	 * @return 是否分配成功
	 */
	UFUNCTION(BlueprintCallable, Category = "SPECIAL|Progression")
	bool AllocateSkillPoint(FName SkillName, int32 Points = 1);

	// ---------------------------------------------------------------------------
	// 人格特质、身份与对白状态
	// ---------------------------------------------------------------------------

	/** 语音角色原型标签 (VoiceArchetypeTag) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	FGameplayTag VoiceArchetypeTag;

	/** 当前对白会话中是否已播放过性格尾声 (防重复冷却标记) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
	bool bPlayedTailInCurrentSession = false;

	/** NPC 人格特质标签库 (如 Trait.Craven 怯懦, Trait.Brave 勇敢) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Personality")
	FGameplayTagContainer Traits;

	/** NPC 全局唯一运行时 GUID (用于防 S/L 随机种子哈希计算) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Identity")
	FGuid NPCGuid;

	/** NPC 身份/角色名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Identity")
	FName RoleName;

	// ---------------------------------------------------------------------------
	// 阵营声望与动态社交好恶体系 (Faction & Dynamic Disposition)
	// ---------------------------------------------------------------------------

	/** 角色归属阵营标签 (如 Faction.Guard, Faction.Civilian, Faction.Merchant, Faction.Outlaw) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Faction")
	FGameplayTag FactionTag;

	/** 查询对指定阵营的当前声望数值（统一走单写者 FactionLedger） */
	UFUNCTION(BlueprintPure, Category = "Faction")
	int32 GetFactionReputation(FGameplayTag InFaction) const;

	/** 修改对指定阵营的声望变动（统一走单写者 FactionLedger） */
	UFUNCTION(BlueprintCallable, Category = "Faction")
	void ModifyFactionReputation(FGameplayTag InFaction, int32 Delta);

	/**
	 * @brief 动态推导当前角色对目标对象的心理处境态度 (Disposition Level)
	 * 综合阵营声望、目标口才魅力、犯罪通缉悬赏与双层记忆恩怨，驱动 0.5B 语义路由先验
	 */
	UFUNCTION(BlueprintPure, Category = "Faction")
	ECWDispositionLevel GetDispositionLevelTowards(const UCWSpecialStatsComponent* OtherChar, int32 BountyAmount = 0) const;



	// ---------------------------------------------------------------------------
	// 核心业务计算函数
	// ---------------------------------------------------------------------------

	/**
	 * 计算指定技能的最终派生数值 (0 ~ 100)
	 * 公式: Clamp(基础衍生值 + 升级点数 + 动态修正, 0, 100)
	 */
	UFUNCTION(BlueprintCallable, Category = "SPECIAL|Skills")
	int32 GetDerivedSkill(FName SkillName) const;

	// 常用技能快捷查询内联函数
	int32 GetSpeech() const { return GetDerivedSkill(TEXT("Speech")); }
	int32 GetBarter() const { return GetDerivedSkill(TEXT("Barter")); }
	int32 GetSneak() const { return GetDerivedSkill(TEXT("Sneak")); }
	int32 GetLockpick() const { return GetDerivedSkill(TEXT("Lockpick")); }
	int32 GetSleight() const { return GetDerivedSkill(TEXT("Sleight")); }
	int32 GetMelee() const { return GetDerivedSkill(TEXT("Melee")); }
	int32 GetObservation() const { return GetDerivedSkill(TEXT("Observation")); }

	/**
	 * @brief 顺手牵羊/活体扒窃成功概率数学模型 (CRPG / D&D 对抗公式)
	 * @param PlayerSleight     玩家顺手牵羊/妙手技能 (0~100)
	 * @param PlayerAgility     玩家敏捷属性 (1~10)
	 * @param TargetPerception  目标 NPC 感知属性 (1~10)
	 * @param TargetObservation 目标 NPC 观察力技能 (0~100)
	 * @param ItemWeight        目标物品重量 (kg，越重越易被察觉惊动)
	 * @param ItemValue         目标物品价值 (金币，贵重物品随身看护更严密)
	 * @param bTargetAsleep     目标是否处于沉睡/昏迷状态 (大幅增加成功率)
	 * @return 最终顺手牵羊成功概率百分比 (5% ~ 95% 保护区间)
	 */
	UFUNCTION(BlueprintPure, Category = "SPECIAL|Skills")
	static float EvaluatePickpocketSuccessChance(
		int32 PlayerSleight,
		int32 PlayerAgility,
		int32 TargetPerception,
		int32 TargetObservation,
		float ItemWeight,
		int32 ItemValue,
		bool bTargetAsleep = false);

	/** 当特定任务结案达成时，将三层记忆组件中关联该任务的恩怨沉淀归档至全局事实库 */
	UFUNCTION(BlueprintCallable, Category = "Memory")
	void ArchiveSettledMemories(FName QuestID, class UCWWorldSimulation* WorldSimulation);

	/**
	 * 防 S/L 随机种子计算算法
	 * 公式: CityHash64(SaveGameSeed ^ NPCGuid ^ QuestNodeID)
	 * 确保在同一存盘与同一对话节点下，反复读档掷骰结果完全确定不可作弊
	 */
	static uint64 ComputeCheckSeed(int64 SaveGameSeed, const FGuid& InNPCGuid, FName QuestNodeID);

	/**
	 * 三区段谈判临界博弈评估核心算法 (TDD v2.5 / GDD v1.4)
	 * @param BaseDifficulty               NPC 基础交涉难度
	 * @param PersonalityMod               性格特质难度修正
	 * @param LeveragePower                玩家呈递物证/把柄的抵扣加成
	 * @param BreakthroughMod              突破增益修正
	 * @param SaveGameSeed                 世界存档随机种子
	 * @param QuestNodeID                  当前对白节点 ID
	 * @param OutSuccessProbability        [输出] 计算得出的成功概率
	 * @param OutDeltaNorm                 [输出] 归一化综合差值
	 * @param bOutTriggeredFloorProtection [输出] 是否触发了把柄保底保护
	 * @param OverridePlayerSkill          [可选] 用于测试覆盖的玩家技能值 (-1 为读取自身)
	 * @param OverrideNPCGuid              [可选] 用于测试覆盖的 NPC GUID
	 * @return 最终交涉是否成功达成
	 */
	bool EvaluateNegotiationCheck(
		int32 BaseDifficulty,
		int32 PersonalityMod,
		int32 LeveragePower,
		int32 BreakthroughMod,
		int64 SaveGameSeed,
		FName QuestNodeID,
		float& OutSuccessProbability,
		int32& OutDeltaNorm,
		bool& bOutTriggeredFloorProtection,
		int32 OverridePlayerSkill = -1,
		const FGuid& OverrideNPCGuid = FGuid()) const;
};
