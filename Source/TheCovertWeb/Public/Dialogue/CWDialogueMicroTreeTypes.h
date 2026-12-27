// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/CWTypes.h"
#include "CWDialogueMicroTreeTypes.generated.h"

/**
 * @enum ECWMicroTreeNodeKind
 * @brief 微树选项类型：严格区分抽屉 3（当场打听 ask）与抽屉 4（当场拍板 commit）
 */
UENUM(BlueprintType)
enum class ECWMicroTreeNodeKind : uint8
{
	/** 抽屉 3：纯信息问询，effects 强制为空，点完变灰标 [已问] 不销毁当前微树 */
	Ask    UMETA(DisplayName = "打听 (Ask)"),

	/** 抽屉 4：真正改变世界状态的拍板选项，可附带前置检定与 0ms 预烘焙挽回子分支 */
	Commit UMETA(DisplayName = "拍板 (Commit)")
};

/**
 * @enum ECWMicroTreePrimitiveOp
 * @brief v2 五类封闭世界状态变更原语（全游戏通用，不随关卡扩张）
 */
UENUM(BlueprintType)
enum class ECWMicroTreePrimitiveOp : uint8
{
	None                 UMETA(DisplayName = "无状态变更"),
	TransferItem         UMETA(DisplayName = "物品与货币原子转移"),
	WriteBelief          UMETA(DisplayName = "写入局部认知或玩家认知"),
	ModifyTrust          UMETA(DisplayName = "调整个体关系值 [-20, +20]"),
	SetEntityOrGateState UMETA(DisplayName = "变更门锁或实体状态"),
	SetHostilityOrBounty UMETA(DisplayName = "触发敌对或变更通缉赏金")
};

/**
 * @struct FCWMicroTreeEffect
 * @brief 单条受控世界状态原语效果
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWMicroTreeEffect
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWMicroTreePrimitiveOp Op = ECWMicroTreePrimitiveOp::None;

	/** @brief 发起/源实体 ID（如 Player 或具体 NPCID） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName SourceID = NAME_None;

	/** @brief 目标实体 ID（如 Player、NPCID 或 Gate/Prop ID） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName TargetID = NAME_None;

	/** @brief 物品 ID、信念键名或状态键名（受动态 json_schema 枚举白名单约束） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName ItemOrKeyID = NAME_None;

	/** @brief 信念值或状态值（严禁包含内部英文标识符） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString StringValue;

	/** @brief 数量、关系增量（硬钳制 [-20, +20]）或赏金增量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	int32 IntValue = 0;
};

/**
 * @struct FCWMicroTreeJournalLead
 * @brief 微树节点附带的锚点化任务栏活线索（文案由 AI 写人话，生命周期由引擎按锚点自动 ✓/✕）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWMicroTreeJournalLead
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName FactKey = NAME_None;

	/** @brief 面向玩家的自然中文短句，强制标明来源（亲见/听某人说） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString Summary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWBeliefSource SourceType = ECWBeliefSource::HeardFromNPC;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName SourceEntityID = NAME_None;

	/** @brief 1~2 个合法实体锚点（NPC ID 或 Item ID），用于实体死亡/毁物/入包时自动打勾或划叉 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	TArray<FName> AnchorEntityIDs;

	bool IsValid() const { return !FactKey.IsNone() && !Summary.IsEmpty(); }
};

/**
 * @struct FCWMicroTreeRecoveryOption
 * @brief 检定/交涉失败后的 0ms 预烘焙挽回子选项（每节点最多 2 条，总深度硬封顶为 1 层）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWMicroTreeRecoveryOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName OptionID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString PlayerText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString NPCResponse;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWEmotion Mood = ECWEmotion::Calm;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	TArray<FCWMicroTreeEffect> Effects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName RequiredItemID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	int32 RequiredMinCoins = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	bool bIsExit = false;
};

/**
 * @struct FCWMicroTreeNode
 * @brief 双通道微树中的单条玩家选项节点（Ask 或 Commit）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWMicroTreeNode
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName NodeID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWMicroTreeNodeKind Kind = ECWMicroTreeNodeKind::Ask;

	/** @brief 所属任务话题 ID（可选，供抽屉 2 话题目录分组使用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName TopicQuestID = NAME_None;

	/** @brief 面向玩家的中文按钮文本（硬控 <= 26 汉字，适配 WBP 40px 固定行高） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString PlayerText;

	// ---- 客户端 0ms 本地前置断言 ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName RequiredItemID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	int32 RequiredMinCoins = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName RequiredAliveEntityID = NAME_None;

	// ---- 可选前置技能检定 ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName SkillName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	int32 SkillCheckDC = 0;

	// ---- 成功分支 ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString OnSuccessLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWEmotion OnSuccessMood = ECWEmotion::Calm;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	TArray<FCWMicroTreeEffect> OnSuccessEffects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FCWMicroTreeJournalLead OnSuccessJournalLead;

	// ---- 失败分支与 0ms 预烘焙挽回子选项 ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString OnFailLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWEmotion OnFailMood = ECWEmotion::Defensive;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	TArray<FCWMicroTreeEffect> OnFailEffects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	TArray<FCWMicroTreeRecoveryOption> OnFailRecoveryOptions;

	// ---- 运行时状态（随微树一并持久化于 Payload.DialogueMicroTrees） ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	bool bVisited = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	bool bConsumed = false;
};

/**
 * @struct FCWDialogueMicroTree
 * @brief 单个 NPC 的已编译双通道微树缓存（通道 1 纯 NPC 开场白 + 通道 2 玩家增量选项树）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWDialogueMicroTree
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FName NPCID = NAME_None;

	/** @brief 通道 1 产出的纯 NPC 视角开场白（物理隔离，绝不含玩家秘密） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	FString OpeningLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	ECWEmotion OpeningMood = ECWEmotion::Calm;

	/** @brief 通道 1 生成时的 NPC 视角指纹（不变时直接复用 OpeningLine，不重调通道 1） */
	uint32 OpeningBeliefHash = 0;

	/** @brief 通道 2 生成时的相关筹码/认知指纹（不变时跳过 LLM，发出 0 请求） */
	uint32 SourceStateHash = 0;

	/** @brief 生成时的 NPC 认知纪元 */
	uint32 SnapshotEpoch = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	double GeneratedWorldTime = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|MicroTree")
	TArray<FCWMicroTreeNode> Nodes;

	bool HasValidOpening() const { return !OpeningLine.IsEmpty(); }
	bool HasNodes() const { return Nodes.Num() > 0; }
	void Reset()
	{
		NPCID = NAME_None;
		OpeningLine.Reset();
		OpeningMood = ECWEmotion::Calm;
		OpeningBeliefHash = 0;
		SourceStateHash = 0;
		SnapshotEpoch = 0;
		GeneratedWorldTime = 0.0;
		Nodes.Reset();
	}
};
