// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CWItemAndSaveTypes.generated.h"

/**
 * 上古卷轴风格容器物品堆叠 (Elder-Scrolls-style item stack)
 * 记录单件重量、单价、盗窃红标与原始所有者。
 */
USTRUCT(BlueprintType)
struct FCWItemStack
{
	GENERATED_BODY()

	/** 物品唯一静态 ID (如 Item_Silver_Candlestick, Item_Potion_Health) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	FName ItemID = NAME_None;

	/** 堆叠数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	int32 Count = 0;

	/** 是否属于红标赃物 (窃取自他人且未在黑市洗白) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	bool bIsStolen = false;

	/** 物品的合法原始拥有者 ID (用于盗窃判定与守卫物归原主) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	FName OriginalOwnerID = NAME_None;

	/** 单件物理重量 (千克)，用于 SPECIAL 负重系统计算 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	float UnitWeight = 1.0f;

	/** 单件标准基准金币价值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	int32 UnitValue = 10;

	/** 是否为玩家反向塞入他人随身口袋的栽赃物 (Step 2 PlantItem) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	bool bIsPlanted = false;

	/** 是否允许通过潜行背身交互塞入他人随身口袋 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStack")
	bool bCanPlant = false;

	FCWItemStack() = default;

	FCWItemStack(FName InID, int32 InCount, bool bInStolen = false, FName InOwner = NAME_None, float InWeight = 1.0f, int32 InValue = 10, bool bInPlanted = false, bool bInCanPlant = false)
		: ItemID(InID), Count(InCount), bIsStolen(bInStolen), OriginalOwnerID(InOwner), UnitWeight(InWeight), UnitValue(InValue), bIsPlanted(bInPlanted), bCanPlant(bInCanPlant)
	{}

	bool operator==(const FCWItemStack& Other) const
	{
		return ItemID == Other.ItemID && Count == Other.Count && bIsStolen == Other.bIsStolen && OriginalOwnerID == Other.OriginalOwnerID;
	}
};

/**
 * @enum ECWItemCategory
 * @brief 物品大类枚举（用于商业化背包分类筛选与检视标签）
 */
UENUM(BlueprintType)
enum class ECWItemCategory : uint8
{
	Consumable UMETA(DisplayName = "药剂与补给"),
	Document   UMETA(DisplayName = "文书与密信"),
	Evidence   UMETA(DisplayName = "物证与钥匙"),
	Misc       UMETA(DisplayName = "财货与器具")
};

/**
 * @enum ECWItemRarity
 * @brief 物品稀有度 / 剧情关键度（驱动格子边框与检视标题色调）
 */
UENUM(BlueprintType)
enum class ECWItemRarity : uint8
{
	Common   UMETA(DisplayName = "寻常"),
	Uncommon UMETA(DisplayName = "精良"),
	Rare     UMETA(DisplayName = "珍稀"),
	KeyItem  UMETA(DisplayName = "关键要物")
};

/**
 * @struct FCWItemMetadata
 * @brief 物品展示与UI元数据（名称、详述、分类、稀有度、占位图标符号与配色）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWItemMetadata
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	ECWItemCategory Category = ECWItemCategory::Misc;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	ECWItemRarity Rarity = ECWItemRarity::Common;

	/** @brief 占位图标印记字符（如 药/粮/币/钥/函/毒/匣/证 等） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	FString IconGlyph = TEXT("物");

	/** @brief 占位图标徽章底色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	FLinearColor IconColor = FLinearColor(0.55f, 0.62f, 0.72f, 1.0f);

	/** @brief 是否可在背包内点击使用/消耗（包含直接阅读类文书） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	bool bUsable = false;

	/** @brief 是否为可打开阅读弹窗的文书/契约/线索纸页 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemMeta")
	bool bReadable = false;
};

/**
 * @struct FCWItemUtils
 * @brief 因果世界全局物品与文本工具库
 */
struct THECOVERTWEB_API FCWItemUtils
{
	/**
	 * @brief 获取物品完整 UI 元数据（名称、详述、分类、稀有度与占位图标配置）
	 */
	static FCWItemMetadata GetItemMetadata(FName ItemID);

	/**
	 * @brief 获取物品的本地化友好显示名称（将底层 ItemID 转换为游戏内文本）
	 * @param ItemID 物品全局唯一标识符
	 * @return 玩家可见的本地化物品名称（如“领主银质烛台”）
	 */
	static FText GetItemDisplayName(FName ItemID);

	/**
	 * @brief 获取物品在背包检视区展示的详细文字描述
	 */
	static FText GetItemDescription(FName ItemID);
};

/**
 * 开放世界实体增量持久化记录 (Incremental actor delta record)
 * 记录大世界中道具是否被拾取、是否被移位，避免保存整个场景的冗余状态。
 */
USTRUCT(BlueprintType)
struct FCWActorDeltaRecord
{
	GENERATED_BODY()

	/** 实体的全局持久化 GUID / 唯一标识名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	FName ActorPersistentID = NAME_None;

	/** 是否已被拾取进背包 (被拾取后场景原生生成物将被隐藏销毁) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	bool bPickedUp = false;

	/** 物理位姿是否被玩家推动或抛掷移位 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	bool bPositionModified = false;

	/** 移位后的世界坐标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	FVector ModifiedLocation = FVector::ZeroVector;

	/** 移位后的世界旋转角 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	FRotator ModifiedRotation = FRotator::ZeroRotator;
};

/**
 * 物品堆叠数组包装结构 (Wrapper for TArray<FCWItemStack>)
 * 允许在 UE 反射体系中作为 TMap 的 Value 进行反射与蓝图暴露。
 */
USTRUCT(BlueprintType)
struct FCWItemStackContainer
{
	GENERATED_BODY()

	/** 容器内物品堆叠清单 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ItemStackContainer")
	TArray<FCWItemStack> Stacks;
};

/**
 * 增量世界持久化存档负载数据 (Incremental world delta save file payload)
 */
USTRUCT(BlueprintType)
struct FCWWorldDeltaSave
{
	GENERATED_BODY()

	/** 存档现实时间戳 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	int64 SaveTimestamp = 0;

	/** 存档槽位名称 (如 DeltaSave_Slot0, AutoSave_01) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	FString SaveSlotName = TEXT("DeltaSave_Slot0");

	/** 全图容器物品账本 (ContainerID -> Stacks) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	TMap<FName, FCWItemStackContainer> Containers;

	/** 全域悬赏账本 (EntityID -> Bounty) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	TMap<FName, int32> BountyLedger;

	/** 实体位姿与拾取增量变动列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DeltaSave")
	TArray<FCWActorDeltaRecord> ActorDeltas;
};

/**
 * 交易/以物易物单行报价项 (Single barter line item for buy/sell staging cart)
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWBarterLineItem
{
	GENERATED_BODY()

	/** 物品唯一标识 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	FName ItemID = NAME_None;

	/** 本次待买/待卖数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 Quantity = 0;

	/** 单价（按当前议价与好感计算） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 UnitPrice = 0;

	/** 是否带有赃物标记 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	bool bIsStolen = false;

	/** 是否为违禁品 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	bool bIsContraband = false;
};

/**
 * 交易/以物易物报价汇总 (Evaluated barter offer summary before atomic commit)
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWBarterQuote
{
	GENERATED_BODY()

	/** 玩家买入商品总价 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 BuySubtotal = 0;

	/** 玩家卖出商品总价 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 SellSubtotal = 0;

	/** 净银币差额（>0 玩家付给商人；<0 商人补给玩家；=0 恰好等价以物易物） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 NetCoinDelta = 0;

	/** 玩家当前可用银币 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 PlayerCoins = 0;

	/** 商人当前可用找零银币 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 MerchantCoins = 0;

	/** 当前买入价格系数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	float EffectiveBuyMultiplier = 1.0f;

	/** 当前卖出收购系数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	float EffectiveSellMultiplier = 0.5f;

	/** 当前是否满足全部成交条件 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	bool bCanExecute = false;

	/** 不可成交时的玩家可读原因 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	FString RejectReason;
};

/**
 * 交易/以物易物原子结算结果 (Atomic barter commit result)
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWBarterTransactionResult
{
	GENERATED_BODY()

	/** 是否成交成功 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	bool bSuccess = false;

	/** 实际结算净银币差额（>0 玩家支付；<0 玩家净收入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	int32 NetCoinDelta = 0;

	/** 玩家可读结果说明 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Barter")
	FString Message;
};
