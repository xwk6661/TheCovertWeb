// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "CWTypes.h"
#include "Character/CWNPCCharacter.h"
#include "CWSaveManager.generated.h"

class UWorld;
class ACWCharacter;
class ACWNPCCharacter;
class ACWItemActor;

/**
 * @enum ECWSaveSlotType
 * @brief 存档槽位类型分类（参考《上古卷轴5：天际》标准）
 */
UENUM(BlueprintType)
enum class ECWSaveSlotType : uint8
{
	Manual UMETA(DisplayName = "手动存档 (Manual)"),
	Quick  UMETA(DisplayName = "快速存档 (Quick)"),
	Auto   UMETA(DisplayName = "自动存档 (Auto)")
};

/**
 * @struct FCWSaveSlotMetadata
 * @brief 存档头部轻量级元数据块（老滚式 Header Block 规范）
 *
 * 允许在无需加载庞大关卡与反序列化全量因果世界的秒级瞬时完成读取：
 * - 槽位分类、生成时间戳与格式化日期；
 * - 角色名称、当前等级、实时生命值百分比；
 * - 所在区域地名（如“北门哨卡”、“领主广场”）；
 * - 活跃任务简要、存档版本号与文件校验状态 (bIsCorrupted)。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWSaveSlotMetadata
{
	GENERATED_BODY()

	/** @brief 存档文件名/槽位代号（如 Save_001, QuickSave, AutoSave_01） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString SlotName;

	/** @brief 存档分类（手动/快速/自动） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	ECWSaveSlotType SaveType = ECWSaveSlotType::Manual;

	/** @brief UI 展示的本地化自定义标题 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString DisplayName;

	/** @brief 真实世界 Unix 秒级时间戳（用于时间降序排序） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	int64 RealTimestamp = 0;

	/** @brief 格式化日期时间文本（如 "2026-11-06 17:30"） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString DateFormatted;

	/** @brief 累计游戏游玩时间（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	float PlayTimeSeconds = 0.0f;

	/** @brief 格式化游玩时间文本（如 "02h 15m 30s"） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString PlayTimeFormatted;

	/** @brief 玩家角色名 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString CharacterName;   // [R4] 由内容包 Save.CharacterName.Default 填充

	/** @brief 玩家角色等级 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	int32 CharacterLevel = 1;

	/** @brief 当前生命值 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	float Health = 100.0f;

	/** @brief 生命值上限 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	float MaxHealth = 100.0f;

	/** @brief 当前所处场景区域地名（[P0-2] 由内容包 MetadataStrings / SaveLandmarks 填充） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString LocationName;

	/** @brief 当前正在追踪的主线任务简述（优先取真实活跃任务标题，空时回退内容包默认文案） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString ActiveQuestSummary;

	/** @brief 存档生成时的关卡名称（用于跨关卡读档校验与诊断） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString MapName;

	/** @brief 存档生成时的内容包标识（PackID，防止跨内容包误读污染世界状态） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	FString PackID;

	/** @brief 存档结构版本号（用于向后兼容迁移） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	int32 SaveVersion = 2;

	/** @brief 磁盘文件字节大小 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	int64 FileSizeBytes = 0;

	/** @brief 校验和检查结果：若数据损坏或篡改则标为 true */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveMetadata")
	bool bIsCorrupted = false;
};

/**
 * @struct FCWPlayerSaveRecord
 * @brief 玩家实体持久化序列化记录
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWPlayerSaveRecord
{
	GENERATED_BODY()

	/** @brief 玩家世界坐标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	FVector Location = FVector::ZeroVector;

	/** @brief 玩家朝向旋转角 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	FRotator Rotation = FRotator::ZeroRotator;

	/** @brief 移动模式枚举 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	uint8 MovementMode = 1;

	// SPECIAL 核心 7 维属性
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Strength = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Perception = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Endurance = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Charisma = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Intelligence = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Agility = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 Luck = 5;

	// 成长与生存数值
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 CharacterLevel = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 CurrentXP = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	int32 UnassignedSkillPoints = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	float CurrentHealth = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	float CurrentActionPoints = 80.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	float CurrentCarryWeight = 0.0f;

	/** @brief 手动分配的技能加点表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	TMap<FName, int32> SkillLevelUpPoints;

	/** @brief 装备与临时状态带来的技能修正表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	TMap<FName, int32> SkillModifiers;

	/** @brief 是否处于潜行半蹲姿态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerSave")
	bool bIsStealthMode = false;
};

/**
 * @struct FCWNPCSaveRecord
 * @brief NPC 状态持久化记录
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWNPCSaveRecord
{
	GENERATED_BODY()

	/** @brief NPC 唯一标识 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	FName NPCID = NAME_None;

	/** @brief 本地化显示名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	FString DisplayName;

	/** @brief NPC 世界坐标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	FVector Location = FVector::ZeroVector;

	/** @brief NPC 旋转角 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	FRotator Rotation = FRotator::ZeroRotator;

	/** @brief 当前生命值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	float CurrentHealth = 100.0f;

	/** @brief 是否已阵亡 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	bool bIsDead = false;

	/** @brief 当前生效的行为包 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	ECWNPCBehaviorPackage BehaviorPackage = ECWNPCBehaviorPackage::Sentry_Idle;

	/** @brief 活跃对话记忆节点 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	FName CurrentDialogueNode = FName(TEXT("Greeting"));

	/** @brief 躯干网格体着色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	FLinearColor AvatarBaseColor = FLinearColor(0.12f, 0.28f, 0.65f);

	/** @brief 是否已妥协放行 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPCSave")
	bool bHasYielded = false;
};

/**
 * @struct FCWItemSaveRecord
 * @brief 地面物理动态道具持久化记录
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWItemSaveRecord
{
	GENERATED_BODY()

	/** @brief 物品唯一标识 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	FName ItemUniqueID = NAME_None;

	/** @brief 显示名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	FString DisplayName;

	/** @brief 堆叠数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	int32 Count = 1;

	/** @brief 是否被标记为盗窃赃物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	bool bIsStolen = false;

	/** @brief 原物主标识 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	FName OriginalOwnerID = NAME_None;

	/** @brief 掉落世界坐标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	FVector Location = FVector::ZeroVector;

	/** @brief 掉落旋转角 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	FRotator Rotation = FRotator::ZeroRotator;

	/** @brief 是否处于 0.6 秒静止休眠状态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemSave")
	bool bIsAsleep = true;
};

/**
 * @class UCWSaveManager
 * @brief 工业级存档与读档管理子系统
 *
 * 遵循老滚/贝塞斯达工业级标准：
 * 1. 快速元数据检索 (EnumerateSaveSlots / ReadSaveHeader)：秒级读取头部摘要，不触发庞大场景反序列化；
 * 2. 原子化写保护 (Atomic Write): 写入临时文件 `.tmp` -> 归档备份 `.bak` -> 重命名覆盖正式目标，杜绝断电损坏；
 * 3. 校验和防篡改校验 (ComputePayloadChecksum)；
 * 4. 三层槽位流转：多槽位手动存档、F5/F9 极速快存快读、3 槽位 FIFO 自动存档轮转；
 * 5. 全状态全要素恢复：玩家属性、背包容器、NPC 状态、地面物理物件与因果历史全量镜像。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWSaveManager : public UObject
{
	GENERATED_BODY()

	friend class UCWSaveSerializer;

public:
	UCWSaveManager();

	/** @brief 获取存档管理器单例实例 */
	static UCWSaveManager* Get(const UObject* WorldContextObject);

	/** @brief 初始化存档管理器并绑定当前关卡 */
	void Initialize(UWorld* InWorld);

	/** @brief 每帧更新累计游玩时间 */
	void TickPlayTime(float DeltaSeconds);

	/** @brief 获取存档根目录绝对路径 */
	UFUNCTION(BlueprintPure, Category = "SaveSystem")
	FString GetSaveDirectory() const;

	/** @brief 获取指定槽位存档文件的绝对路径 */
	UFUNCTION(BlueprintPure, Category = "SaveSystem")
	FString GetSaveFilePath(const FString& SlotName) const;

	/**
	 * @brief 快速枚举所有磁盘可用存档槽位（仅解析元数据标头）
	 * @param OutSlots 输出元数据列表
	 * @param bSortByTimestamp 是否按时间戳降序排序（最新在最前）
	 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	void EnumerateSaveSlots(TArray<FCWSaveSlotMetadata>& OutSlots, bool bSortByTimestamp = true);

	/** @brief 快速读取指定文件的 Header 元数据块 */
	bool ReadSaveHeader(const FString& FilePath, FCWSaveSlotMetadata& OutMeta);

	/** @brief 检查存档槽位是否与当前激活内容包兼容且未损坏 */
	bool IsSlotCompatibleWithCurrentWorld(const FCWSaveSlotMetadata& Meta) const;

	/**
	 * @brief 保存游戏到指定槽位（包含原子写入保护与校验和）
	 * @param SlotName 槽位代号
	 * @param SaveType 存档分类
	 * @param CustomDisplayName 自定义显示名
	 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	bool SaveGame(const FString& SlotName, ECWSaveSlotType SaveType = ECWSaveSlotType::Manual, const FString& CustomDisplayName = TEXT(""));

	/**
	 * @brief 从指定槽位加载并恢复游戏状态
	 * @param SlotName 槽位代号
	 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	bool LoadGame(const FString& SlotName);

	/** @brief 删除指定槽位存档及其关联备份 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	bool DeleteSaveSlot(const FString& SlotName);

	/** @brief 快捷保存 (F5): 写入 QuickSave 槽位 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	bool QuickSave();

	/** @brief 快捷读取 (F9): 自动寻觅最新有效存档恢复 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	bool QuickLoad();

	/**
	 * @brief 触发 3 槽位 FIFO 自动存档轮转 (AutoSave_01 -> AutoSave_02 -> AutoSave_03)
	 * @param ContextReason 触发自动存档的情境缘由（如“关卡切入”、“关键决策后”）
	 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	bool TriggerAutoSave(const FString& ContextReason = TEXT(""));

	/** @brief 生成下一个默认的手动存档槽位名（如 Save_001, Save_002） */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	FString GenerateNewManualSlotName();

	/** @brief 根据世界坐标解析本地化场景地名 */
	UFUNCTION(BlueprintPure, Category = "SaveSystem")
	FString ResolveLocationName(const FVector& Location) const;

	/** @brief 获取当前累计游玩时间（秒） */
	UFUNCTION(BlueprintPure, Category = "SaveSystem")
	float GetAccumulatedPlayTime() const { return AccumulatedPlayTime; }

	/** @brief 设定累计游玩时间 */
	UFUNCTION(BlueprintCallable, Category = "SaveSystem")
	void SetAccumulatedPlayTime(float InTime) { AccumulatedPlayTime = InTime; }

	/** @brief 缓存的元数据列表（供 UI 菜单绑定渲染） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SaveSystem")
	TArray<FCWSaveSlotMetadata> CachedMetadataList;

private:
	UPROPERTY()
	TWeakObjectPtr<UWorld> CachedWorld;

	float AccumulatedPlayTime = 0.0f;
	int32 AutoSaveIndex = 1;
	int32 NextManualSlotIndex = 1;

	static FString FormatPlayTime(float TotalSeconds);
	static FString FormatTimestamp(int64 UnixTimestamp);
	static uint32 ComputePayloadChecksum(const FString& PayloadJson);
};
