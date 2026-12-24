// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Core/CWGameModeBase.h"
#include "Engine/World.h"
#include "Core/CWLog.h"

UCWSpecialStatsComponent::UCWSpecialStatsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	NPCGuid = FGuid::NewGuid();
}

int32 UCWSpecialStatsComponent::GetDerivedSkill(FName SkillName) const
{
	// 1. 基础三层派生公式第一层：SPECIAL 裸值派生 (基线范围 14 ~ 50)
	int32 BaseValue = 10;
	if (SkillName == TEXT("Speech"))
	{
		BaseValue = 10 + (Charisma * 3) + (Intelligence * 1);
	}
	else if (SkillName == TEXT("Barter"))
	{
		BaseValue = 10 + (Charisma * 3) + (Luck * 1);
	}
	else if (SkillName == TEXT("Sneak"))
	{
		BaseValue = 10 + (Agility * 3) + (Perception * 1);
	}
	else if (SkillName == TEXT("Lockpick"))
	{
		BaseValue = 10 + (Perception * 2) + (Agility * 2);
	}
	else if (SkillName == TEXT("Sleight"))
	{
		BaseValue = 10 + (Agility * 3) + (Luck * 1);
	}
	else if (SkillName == TEXT("Melee"))
	{
		BaseValue = 10 + (Strength * 3) + (Endurance * 1);
	}
	else if (SkillName == TEXT("Observation"))
	{
		BaseValue = 10 + (Perception * 3) + (Intelligence * 1);
	}

	// 2. 第二层：升级分配技能点数
	const int32* LevelUp = SkillLevelUpPoints.Find(SkillName);
	int32 LevelUpVal = LevelUp ? *LevelUp : 0;

	// 3. 第三层：装备/Buff 动态临时修正
	const int32* Mod = SkillModifiers.Find(SkillName);
	int32 ModVal = Mod ? *Mod : 0;

	// 限制在 0 ~ 100 整数区间
	return FMath::Clamp(BaseValue + LevelUpVal + ModVal, 0, 100);
}

void UCWSpecialStatsComponent::ArchiveSettledMemories(FName QuestID, UCWWorldSimulation* WorldSimulation)
{
	if (const AActor* OwnerActor = GetOwner())
	{
		if (UCWNPCMemoryComponent* MemComp = OwnerActor->FindComponentByClass<UCWNPCMemoryComponent>())
		{
			MemComp->MarkQuestMemoriesSettled(QuestID, WorldSimulation);
		}
	}
}

uint64 UCWSpecialStatsComponent::ComputeCheckSeed(int64 SaveGameSeed, const FGuid& InNPCGuid, FName QuestNodeID)
{
	// 采用 CityHash64 混合存盘种子、NPC GUID 与节点 ID，产生不可作弊的防 S/L 随机种子
	uint64 GuidHash = CityHash64(reinterpret_cast<const char*>(&InNPCGuid), sizeof(FGuid));
	FString NodeStr = QuestNodeID.ToString();
	FTCHARToUTF8 Converter(*NodeStr);
	uint64 NodeHash = CityHash64(Converter.Get(), Converter.Length());

	return static_cast<uint64>(SaveGameSeed) ^ GuidHash ^ NodeHash;
}

bool UCWSpecialStatsComponent::EvaluateNegotiationCheck(
	int32 BaseDifficulty,
	int32 PersonalityMod,
	int32 LeveragePower,
	int32 BreakthroughMod,
	int64 SaveGameSeed,
	FName QuestNodeID,
	float& OutSuccessProbability,
	int32& OutDeltaNorm,
	bool& bOutTriggeredFloorProtection,
	int32 OverridePlayerSkill,
	const FGuid& OverrideNPCGuid) const
{
	bOutTriggeredFloorProtection = false;

	// 1. 从权威三层记忆组件查询严重恩怨威慑减益 (Severity >= 80 导致难度抵扣 +15)
	int32 AnchorDeterrenceMod = 0;
	if (const AActor* OwnerActor = GetOwner())
	{
		if (const UCWNPCMemoryComponent* MemComp = OwnerActor->FindComponentByClass<UCWNPCMemoryComponent>())
		{
			if (MemComp->GetMaxDeterrenceSeverity() >= 80)
			{
				AnchorDeterrenceMod += 15;
			}
		}
	}

	// 2. 最终交涉门槛 = 基础难度 + 性格修正 + 恩怨威慑 - 呈递物证加成（严重恩怨使对方更难被说服）
	int32 FinalThreshold = BaseDifficulty + PersonalityMod + AnchorDeterrenceMod - LeveragePower;
	int32 PlayerSkill = (OverridePlayerSkill >= 0) ? OverridePlayerSkill : GetSpeech();
	int32 RawDelta = PlayerSkill - FinalThreshold;
	OutDeltaNorm = RawDelta + BreakthroughMod;

	// 3. 把柄保底机制 (Floor Protection): 差值悬殊 (RawDelta < -20) 但玩家出示了有效把柄，避免彻底翻脸
	if (RawDelta < -20 && LeveragePower > 0)
	{
		bOutTriggeredFloorProtection = true;
		OutSuccessProbability = 0.0f;
		return false;
	}

	// 4. 三区段临界区间判定
	if (OutDeltaNorm >= 0)
	{
		// 绝对绿区 (稳过 100%)
		OutSuccessProbability = 1.0f;
		return true;
	}
	else if (RawDelta >= -10)
	{
		// 临界博弈带 [-10, -1]: 基础 50% + 差值修正 + 幸运加成，并经防 S/L 随机种子判定
		float BaseP = 0.50f + (RawDelta * 0.04f) + (Luck * 0.05f);
		OutSuccessProbability = FMath::Clamp(BaseP, 0.10f, 0.90f);

		const FGuid& EffectiveGuid = OverrideNPCGuid.IsValid() ? OverrideNPCGuid : NPCGuid;
		uint64 Seed = ComputeCheckSeed(SaveGameSeed, EffectiveGuid, QuestNodeID);
		FRandomStream Rng(static_cast<int32>(Seed & 0x7FFFFFFF));
		float Roll = Rng.FRand();

		return Roll <= OutSuccessProbability;
	}
	else
	{
		// 绝对红区 (稳败 0%)
		OutSuccessProbability = 0.0f;
		return false;
	}
}

void UCWSpecialStatsComponent::RecalculateCarryWeight(const TArray<FCWItemStack>& Stacks)
{
	float Total = 0.0f;
	for (const FCWItemStack& Stack : Stacks)
	{
		Total += (Stack.UnitWeight * static_cast<float>(Stack.Count));
	}
	CurrentCarryWeight = Total;
	OnCarryWeightChanged.Broadcast(CurrentCarryWeight, GetMaxCarryWeight());
}

float UCWSpecialStatsComponent::CalculateDerivedMovementSpeed(
	float InBaseSpeed, 
	bool bStealth, 
	float AdditionalMultiplier) const
{
	float EffectiveBase = InBaseSpeed;
	if (EffectiveBase <= 0.0f)
	{
		EffectiveBase = bStealth ? SneakWalkSpeed : BaseWalkSpeed;
	}

	// 1. 多属性基数加权 (Attribute Factor)
	// 敏捷 (Agility): 主移速影响属性，每点敏捷相对于基线 5 提供 ±3% 修正
	// 耐力 (Endurance): 辅助移速影响属性，每点耐力相对于基线 5 提供 ±1% 修正
	const float AgilityDelta = static_cast<float>(Agility - 5);
	const float EnduranceDelta = static_cast<float>(Endurance - 5);
	const float AttributeFactor = FMath::Max(0.5f, 1.0f + (AgilityDelta * AgilitySpeedModifierPerPoint) + (EnduranceDelta * EnduranceSpeedModifierPerPoint));

	// 2. 负重比例分段惩罚 (Encumbrance Factor)
	// 力量 (Strength): 间接提升最大负重上限 (GetMaxCarryWeight = 120 + Strength * 15)，从而稀释负重比
	const float MaxWeight = FMath::Max(1.0f, GetMaxCarryWeight());
	const float EncumbranceRatio = CurrentCarryWeight / MaxWeight;
	float EncumbranceFactor = 1.0f;

	if (EncumbranceRatio <= 0.50f)
	{
		// 轻载 (0% ~ 50%): 行动自如，无衰减
		EncumbranceFactor = 1.0f;
	}
	else if (EncumbranceRatio <= 0.75f)
	{
		// 中载 (50% ~ 75%): 轻度阻力，线性递减至 0.95
		EncumbranceFactor = 1.0f - ((EncumbranceRatio - 0.50f) * 0.20f);
	}
	else if (EncumbranceRatio <= 1.00f)
	{
		// 重载 (75% ~ 100%): 负重显著，线性衰减至 0.80
		EncumbranceFactor = 0.95f - ((EncumbranceRatio - 0.75f) * 0.60f);
	}
	else
	{
		// 超重 (> 100%): 严重惩罚，强制限制为 35% 移速
		EncumbranceFactor = 0.35f;
	}

	// 3. 潜行状态衰减 (Stealth Factor)
	// 当传入 InBaseSpeed > 0 时直接视为该模式指定基速，不额外乘以衰减乘数；若使用全局 BaseWalkSpeed 则折算 StealthSpeedMultiplier
	const float StealthFactor = (bStealth && InBaseSpeed <= 0.0f) ? StealthSpeedMultiplier : 1.0f;

	// 4. 综合计算派生移动速度
	float FinalSpeed = EffectiveBase * AttributeFactor * EncumbranceFactor * StealthFactor * CustomSpeedMultiplier * AdditionalMultiplier;

	// 若处于潜行模式，确保硬性上限不超过 220.0f (契约规约保底)
	if (bStealth)
	{
		FinalSpeed = FMath::Min(FinalSpeed, 220.0f);
	}

	// 保护下限与上限：最低保底 40 cm/s，最高封顶 1500 cm/s
	return FMath::Clamp(FinalSpeed, 40.0f, 1500.0f);
}

bool UCWSpecialStatsComponent::AddXP(int32 Amount)
{
	if (Amount <= 0)
	{
		return false;
	}

	CurrentXP += Amount;
	bool bLeveledUp = false;

	// 连续升级支持：满足门槛则连续升级并每级获得 5 点自由分配技能点
	while (true)
	{
		const int32 RequiredXP = CharacterLevel * 100;
		if (RequiredXP > 0 && CurrentXP >= RequiredXP)
		{
			CurrentXP -= RequiredXP;
			CharacterLevel++;
			UnassignedSkillPoints += 5;
			UnassignedStatPoints += 1;
			bLeveledUp = true;
		}
		else
		{
			break;
		}
	}

	if (bLeveledUp)
	{
		OnSpecialStatsChanged.Broadcast();
	}

	return bLeveledUp;
}

bool UCWSpecialStatsComponent::AllocateStatPoint(FName StatName, int32 Points)
{
	if (Points <= 0 || UnassignedStatPoints < Points)
	{
		return false;
	}

	const FString StatStr = StatName.ToString().ToLower();
	int32 ActualAdded = 0;
	if (StatStr == TEXT("strength") || StatStr == TEXT("s"))
	{
		const int32 NewVal = FMath::Clamp(Strength + Points, 1, 10);
		ActualAdded = NewVal - Strength;
		Strength = NewVal;
	}
	else if (StatStr == TEXT("perception") || StatStr == TEXT("p"))
	{
		const int32 NewVal = FMath::Clamp(Perception + Points, 1, 10);
		ActualAdded = NewVal - Perception;
		Perception = NewVal;
	}
	else if (StatStr == TEXT("endurance") || StatStr == TEXT("e"))
	{
		const float OldMaxHealth = GetMaxHealth();
		const int32 NewVal = FMath::Clamp(Endurance + Points, 1, 10);
		ActualAdded = NewVal - Endurance;
		Endurance = NewVal;
		CurrentHealth += (GetMaxHealth() - OldMaxHealth);
	}
	else if (StatStr == TEXT("charisma") || StatStr == TEXT("c"))
	{
		const int32 NewVal = FMath::Clamp(Charisma + Points, 1, 10);
		ActualAdded = NewVal - Charisma;
		Charisma = NewVal;
	}
	else if (StatStr == TEXT("intelligence") || StatStr == TEXT("i"))
	{
		const int32 NewVal = FMath::Clamp(Intelligence + Points, 1, 10);
		ActualAdded = NewVal - Intelligence;
		Intelligence = NewVal;
	}
	else if (StatStr == TEXT("agility") || StatStr == TEXT("a"))
	{
		const float OldMaxAP = GetMaxActionPoints();
		const int32 NewVal = FMath::Clamp(Agility + Points, 1, 10);
		ActualAdded = NewVal - Agility;
		Agility = NewVal;
		CurrentActionPoints += (GetMaxActionPoints() - OldMaxAP);
	}
	else if (StatStr == TEXT("luck") || StatStr == TEXT("l"))
	{
		const int32 NewVal = FMath::Clamp(Luck + Points, 1, 10);
		ActualAdded = NewVal - Luck;
		Luck = NewVal;
	}
	else
	{
		return false;
	}
	if (ActualAdded <= 0)
	{
		return false;
	}

	UnassignedStatPoints -= ActualAdded;
	OnSpecialStatsChanged.Broadcast();
	UE_LOG(LogCW, Log, TEXT("[Stats] 已成功分配基础属性点: %s +%d (剩余点数: %d)"),
		*StatName.ToString(), ActualAdded, UnassignedStatPoints);
	return true;
}

bool UCWSpecialStatsComponent::AllocateSkillPoint(FName SkillName, int32 Points)
{
	if (Points <= 0 || UnassignedSkillPoints < Points)
	{
		return false;
	}

	int32& CurrentAlloc = SkillLevelUpPoints.FindOrAdd(SkillName);
	const int32 NewAlloc = FMath::Clamp(CurrentAlloc + Points, 0, 100);
	const int32 ActualAdded = NewAlloc - CurrentAlloc;
	if (ActualAdded <= 0)
	{
		return false;
	}
	CurrentAlloc = NewAlloc;
	UnassignedSkillPoints -= ActualAdded;
	OnSpecialStatsChanged.Broadcast();
	UE_LOG(LogCW, Log, TEXT("[Stats] 已成功分配派生技能点: %s +%d (当前技能值: %d, 剩余点数: %d)"),
		*SkillName.ToString(), ActualAdded, GetDerivedSkill(SkillName), UnassignedSkillPoints);
	return true;
}

float UCWSpecialStatsComponent::EvaluatePickpocketSuccessChance(
	int32 PlayerSleight,
	int32 PlayerAgility,
	int32 TargetPerception,
	int32 TargetObservation,
	float ItemWeight,
	int32 ItemValue,
	bool bTargetAsleep)
{
	// 基础成功概率：45%
	float Chance = 45.0f;

	// 玩家增益项：敏捷 (每点+3%) + 顺手牵羊/妙手技能 (每点+0.5%)
	Chance += (static_cast<float>(PlayerAgility) * 3.0f);
	Chance += (static_cast<float>(PlayerSleight) * 0.5f);

	// 目标阻抗项：目标感知 (每点-4%) + 目标观察技能 (每点-0.25%)
	Chance -= (static_cast<float>(TargetPerception) * 4.0f);
	Chance -= (static_cast<float>(TargetObservation) * 0.25f);

	// 道具物理阻抗项：单重阻抗 (每公斤-6%) + 贵重度警惕性阻抗 (每金币-0.05%)
	Chance -= (ItemWeight * 6.0f);
	Chance -= (static_cast<float>(ItemValue) * 0.05f);

	// 异常状态加成：沉睡或昏厥状态加成 +30%
	if (bTargetAsleep)
	{
		Chance += 30.0f;
	}

	// 经典 CRPG / D&D 规则保护区间：保留 5% 绝对失手率与 5% 奇迹成功率 (5% ~ 95%)
	return FMath::Clamp(Chance, 5.0f, 95.0f);
}

int32 UCWSpecialStatsComponent::GetFactionReputation(FGameplayTag InFaction) const
{
	if (!InFaction.IsValid())
	{
		return 0;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldState)
			{
				return GM->WorldState->GetFactionReputation(InFaction.GetTagName());
			}
		}
	}
	return 0;
}

void UCWSpecialStatsComponent::ModifyFactionReputation(FGameplayTag InFaction, int32 Delta)
{
	if (!InFaction.IsValid())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation)
			{
				GM->WorldSimulation->ModifyFactionReputation(InFaction.GetTagName(), Delta);
			}
		}
	}
}

ECWDispositionLevel UCWSpecialStatsComponent::GetDispositionLevelTowards(const UCWSpecialStatsComponent* OtherChar, int32 BountyAmount) const
{
	// 1. 若角色具备怯懦特质 (Trait.Craven) 且对方力量高强 (>=6)，直接陷入威慑屈服
	if (Traits.HasTag(FGameplayTag::RequestGameplayTag(TEXT("Trait.Craven"), false)))
	{
		if (OtherChar && OtherChar->Strength >= 6)
		{
			return ECWDispositionLevel::Intimidated;
		}
	}

	// 2. 从权威三层记忆组件检查针对对方的仇恨/威慑记忆
	if (OtherChar)
	{
		if (const AActor* OwnerActor = GetOwner())
		{
			if (const UCWNPCMemoryComponent* MemComp = OwnerActor->FindComponentByClass<UCWNPCMemoryComponent>())
			{
				const int32 SeverityOther = OtherChar->RoleName.IsNone() ? 0 : MemComp->GetMaxDeterrenceSeverity(OtherChar->RoleName);
				const int32 SeverityPlayer = MemComp->GetMaxDeterrenceSeverity(FName(TEXT("Player")));
				if (FMath::Max(SeverityOther, SeverityPlayer) >= 50)
				{
					return ECWDispositionLevel::Hostile;
				}
			}
		}
	}

	// 3. 通缉犯处置：若是守卫阵营且玩家有悬赏，直接转入敌对或高度警觉
	if (FactionTag.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Faction.Guard"), false)))
	{
		if (BountyAmount >= 100)
		{
			return ECWDispositionLevel::Hostile;
		}
		else if (BountyAmount > 0)
		{
			return ECWDispositionLevel::Suspicious;
		}
	}

	// 4. 阵营声望综合推算
	int32 NetScore = 0;
	if (OtherChar && OtherChar->FactionTag.IsValid())
	{
		NetScore += GetFactionReputation(OtherChar->FactionTag);
	}

	// 对方魅力与口才提供正向好感加成 (口才每 10 点 +5 初始好感)
	if (OtherChar)
	{
		NetScore += (OtherChar->Charisma - 5) * 5;
		NetScore += (OtherChar->GetSpeech() / 10) * 5;
	}

	// 5. 分级映射
	if (NetScore >= 35)
	{
		return ECWDispositionLevel::Friendly;
	}
	else if (NetScore <= -35)
	{
		return ECWDispositionLevel::Hostile;
	}
	else if (NetScore < -10)
	{
		return ECWDispositionLevel::Suspicious;
	}

	return ECWDispositionLevel::Neutral;
}
