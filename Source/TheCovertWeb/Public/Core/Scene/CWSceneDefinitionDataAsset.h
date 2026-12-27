// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Core/CWContentPackTypes.h"
#include "Interaction/CWInteractableActor.h"
#include "CWSceneDefinitionDataAsset.generated.h"

/**
 * @struct FCWSceneItemSpec
 * @brief 单个容器/口袋内的物品堆叠描述（数据驱动，无需 C++ 硬编码）。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWSceneItemSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Item")
	FName ItemID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Item")
	int32 Count = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Item")
	float UnitWeight = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Item")
	int32 UnitValue = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Item")
	bool bStolen = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Item")
	bool bCanPlant = true;
};

/**
 * @struct FCWSceneNPCSpec
 * @brief 单个 NPC 的出生点、对话脚本、动作白名单与初始隔离信念。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWSceneNPCSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	FName NPCID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	FName FactionTag = FName(TEXT("Faction.Civilian"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	float Yaw = 0.0f;

	/** 允许的 9 档世界原语名（如 GrantAccess / TransferItem / UpdateBelief） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	TArray<FName> AllowedVerbs;

	/** 允许作用的目标实体白名单 [X] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	TArray<FName> ValidTargets;

	/** 该 NPC 独占的初始局部信念（Zero Omniscience 种子） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	TMap<FName, FString> InitialBeliefs;

	/** 随身口袋内的初始物品（可被扒窃） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC")
	TArray<FCWSceneItemSpec> PocketItems;

	// ---- Schema v2 扩容字段 ----

	/** 职能与性格标签（如 Trait.Brave / Role.Authority / Role.Merchant） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FName> RoleTags;

	/** 通用能力清单（如 EnforceLaw / AnalyzeSubstance / ForgeDocument / TradeTools / UnlockAccess / BlackmailTarget / HostileRival） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FName> Capabilities;

	/** 许可的社交意图（PersuadeOrNegotiate / TradeOrOffer / RequestService / ExposeOrAccuse / IntimidateOrExtort / RequestAccess） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FName> AllowedIntents;

	/** 可受理的筹码/物品标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FName> AcceptableChipTags;

	/** 服务或物品价格表（目标/物品ID -> 货币数量） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TMap<FName, int32> ItemOrServiceCoinCost;

	/** 默认 AI 行为包列表（替代 C++ 硬编码 Sentry） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FCWContentAIPackageSpec> DefaultPackages;

	/** 可选领地看守规则 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	FCWContentTerritoryRuleSpec TerritoryRule;

	/** HTN 复合任务方法表引用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	FName HTNMethodTableID = NAME_None;

	/** 内嵌 HTN 方法表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FCWContentHTNMethodSpec> HTNMethods;

	/** Phase 3 动态交易权限白名单：该 NPC 职权范围内允许签发/抵押的物品或门禁 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC")
	TArray<FName> NegotiableGrants;

	/** 初始对其他实体/玩家的关系矩阵种子 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TMap<FName, int32> InitialRelations;

	/** 面向 AI 的简明人物关系说明（如师徒、同伙、上下级、对头） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TMap<FName, FString> RelationNotes;

	/** [v2 Schema v3] 角色永恒人设/价值观/底线短文案（严禁写入易过时的动态局势描述） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v3")
	FString TimelessPersona;

	/** 7 维 SPECIAL 属性覆盖 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TMap<FName, int32> SpecialStats;

	/** 策划定义的关键叙事对话锚点 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FCWContentDialogueAnchorSpec> KeyAnchors;

	/** 优先使用动态语境对话（WP-04 起统一为 true） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	bool bPreferDynamicDialogueContext = false;

	/** 角色视觉配色（Zero 表示使用默认） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	FLinearColor AvatarColor = FLinearColor(0.28f, 0.44f, 0.62f, 1.0f);

	/** 是否使用内容包自定义视觉挂件样式 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	bool bHasAvatarColor = false;

	/** 角色视觉识别装饰件清单 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|NPC|v2")
	TArray<FCWContentVisualRolePiece> VisualRolePieces;
};

/**
 * @struct FCWScenePropSpec
 * @brief 单个场景交互实体（宝箱/门/遗体/告示牌）的完整配置。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWScenePropSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FName PropID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	ECWInteractableType Type = ECWInteractableType::Chest;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FText InteractVerb;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	float Yaw = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	bool bIsLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FName RequiredKeyID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	bool bAllowLockpickItem = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	bool bRequireStealthCrouch = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FCWSceneItemSpec PrimaryItem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FText PrimaryItemDisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FName OwnerID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	TArray<FCWSceneItemSpec> ExtraItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FText InspectionLead;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FText InvestigationPrompt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FText InvestigationResult;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop")
	FName InvestigationFactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FName InvestigationTruthKey = NAME_None;

	// ---- Schema v2 扩容字段 ----

	/** 属性驱动标签（如 Prop.Burnable / Prop.ExitGate / Prop.DestroyOnLoot / Prop.ContrabandContainer） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	TArray<FName> PropTags;

	/** 挂接在交互实体上的 SmartObject 工位列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	TArray<FCWContentSmartObjectSlotSpec> SmartObjectSlots;

	/** 出口/大门开启后触发的里程碑事实 ID（替代门名硬编码） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FName MilestoneFactID = NAME_None;

	/** 出口/大门开启后写入的里程碑展示描述 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FString MilestoneFactText;

	/** 出口/大门开启后关联写入的 WorldTruth 键 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FName OnOpenTruthKey = NAME_None;

	/** 物品焚毁时目标 WorldTruth 模板（如 Truth.Destroyed.{ItemID} 或具名 Truth 键） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FString OnDestroyTruthTemplate;

	/** 允许焚毁的物品清单（Prop.Burnable 时生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	TArray<FName> BurnableItems;

	/** 可读文档标题与正文 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FString DocumentTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FString DocumentBody;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|Prop|v2")
	FName DocumentFactID = NAME_None;
};

/**
 * @class UCWSceneDefinitionDataAsset
 * @brief 通用场景定义资产（一张关卡 = 一份数据，不再新增每关一份 SceneBuilder）
 *
 * 双通道：
 * 1. 编辑器通道：策划在编辑器中创建 .uasset 并可视化编辑；
 * 2. 命令行通道：LoadFromJsonFile() 直接读取 Content/Data/SceneDefs/*.json 构建瞬态定义，
 *    使无头测试、CI 与独立窗口 Demo 完全不依赖编辑器烘焙。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWSceneDefinitionDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	int32 SchemaVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	FName PackID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	FString SceneName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TArray<FString> EnvironmentLabels;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	FVector PlayerStartLocation = FVector(0.f, -900.f, 100.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	float PlayerStartYaw = 90.0f;

	/** 兜底地面中心（关卡无静态地面时自动生成） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	FVector GroundCenter = FVector(0.f, 0.f, -25.f);

	/** 兜底地面半尺寸（X/Y，单位 cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	FVector2D GroundExtent = FVector2D(1800.f, 1200.f);

	/** 可选地面材质资源路径 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	FString FloorMaterialPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	int32 StartingCoins = 40;

	/** > 0 时启动天亮封锁倒计时（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	float CrisisSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TMap<FName, FString> WorldTruthSeeds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TArray<FCWSceneNPCSpec> NPCs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene")
	TArray<FCWScenePropSpec> Props;

	// ---- Schema v2 内容包扩容区 ----

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentFactionSpec> Factions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentFactionRelationSeed> FactionMatrixSeeds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentZoneSpec> Zones;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentItemSpec> ItemOntologies;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TMap<FName, FString> EntityDisplayNames;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FName> ExposedWorldTruthKeys;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FString> PropagatableEventTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FName> AuthorityRoleTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentInteractionRule> InteractionRules;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentDialogueRule> DialogueRules;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentEvidenceWeightRule> EvidenceWeightRules;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentQuestFrameSpec> QuestFrames;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentCompassPOI> CompassPOIs;

	/** @brief [P0-2] 存档定位地标（可选节；缺省时 SaveManager 回落 MetadataStrings 默认地名） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TArray<FCWContentSavePOI> SaveLandmarks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TMap<FString, FString> LLMSystemPrompts;

	/** 过渡期文本映射/扩展字符串（如主题卡CSV路径、Mock语料JSON或默认对话回退映射） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scene|v2")
	TMap<FName, FString> MetadataStrings;

	/**
	 * @brief 从 Content 下的 JSON 构建瞬态场景定义（无需 .uasset）
	 * @param Outer        宿主对象
	 * @param RelativePath 相对 Content/ 的路径，如 "Data/SceneDefs/MinimalSandbox.json"
	 * @param OutError     失败原因
	 * @return 解析成功的瞬态资产；失败返回 nullptr
	 */
	static UCWSceneDefinitionDataAsset* LoadFromJsonFile(UObject* Outer, const FString& RelativePath, FString& OutError);
};
