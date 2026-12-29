// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWTypes.h"
#include "CWContentPackTypes.generated.h"

/**
 * @struct FCWContentFactionSpec
 * @brief 内容包派系定义（声望初值、权威能力标签）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentFactionSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	FName FactionID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	int32 InitialPlayerReputation = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	TArray<FName> AuthorityCapabilityTags;

	/** @brief [P2-5] 是否受保护阶级（袭击后触发赏金，取代按 ActorID 字符串猜身份） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	bool bProtectedClass = false;

	/** @brief [P2-5] 袭击该派系成员时玩家赏金增量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	int32 AssaultBounty = 40;
};

/**
 * @struct FCWContentFactionRelationSeed
 * @brief 派系间初始外交关系种子
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentFactionRelationSeed
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	FName FactionA = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	FName FactionB = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Faction")
	int32 Relation = 0;
};

/**
 * @struct FCWContentZoneArchway
 * @brief 区域间过门点参考坐标（当跨区域寻路回退时从内容包读取）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentZoneArchway
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FName ArchwayID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FVector2D AxisRangeMin = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FVector2D AxisRangeMax = FVector2D::ZeroVector;
};

/**
 * @struct FCWContentZoneSpec
 * @brief 区域定义（控制派系、警戒态、白名单标志与进入触发事件）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentZoneSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FName ZoneID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FVector Center = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FVector Extent = FVector(400.f, 400.f, 200.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FName ControllingFactionID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FName AlertStateTag = FName(TEXT("Zone.Normal"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	TMap<FName, FString> ZoneFlags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FName EnterEventTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FName EnterFactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	FString EnterFactText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Zone")
	TArray<FCWContentZoneArchway> ArchwayFallbacks;
};

/**
 * @struct FCWContentItemSpec
 * @brief 数据驱动物品元数据与因果本体规格
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentItemSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FName ItemID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FString Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	ECWItemCategory Category = ECWItemCategory::Misc;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	ECWItemRarity Rarity = ECWItemRarity::Common;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FString IconGlyph = TEXT("Item");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FLinearColor IconColor = FLinearColor(0.62f, 0.68f, 0.76f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	TArray<FName> CausalProperties;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	TArray<FString> CausalTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	bool bCanPlant = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	bool bContraband = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	bool bUsable = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	bool bReadable = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	float HealAmount = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	float APAmount = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	float UnitWeight = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	int32 UnitValue = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FName OnDestroyTruthKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FName DocumentFactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FString DocumentTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Item")
	FString DocumentBody;
};

/**
 * @struct FCWContentSmartObjectSlotSpec
 * @brief 场景交互物挂接的 SmartObject 工位规格
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentSmartObjectSlotSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	FName SlotID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	FName ActionTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	FVector LocalOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	FRotator LocalRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	FName GestureName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	bool bUseUpperBodySlot = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SmartObject")
	float UtilityWeight = 1.0f;
};

/**
 * @struct FCWContentVisualRolePiece
 * @brief NPC 角色视觉识别件描述（躯干挂接几何件参数）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentVisualRolePiece
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FName PartName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FName SocketName = FName(TEXT("spine_03"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FString MeshShape = TEXT("Cube");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FVector Offset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FVector Scale = FVector(0.3f, 0.25f, 0.35f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	FLinearColor Color = FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	bool bUseAvatarTint = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	float AvatarTintScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	float Roughness = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Visual")
	float Metallic = 0.05f;
};

/**
 * @struct FCWContentAIPackageSpec
 * @brief NPC 默认 AI 行为包规格（消除硬编码 Sentry）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentAIPackageSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName PackageName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName PackageType = FName(TEXT("Sentry"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	int32 Priority = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FVector AnchorLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float WanderRadius = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float AcceptanceRadius = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	TArray<FVector> PatrolWaypoints;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	bool bUseScheduleWindow = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float ScheduleStartHour = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float ScheduleEndHour = 24.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName DesiredSlotActionTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float SmartObjectSearchRadius = 800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float DwellTimeMin = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float DwellTimeMax = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName WorkGestureOverride = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	bool bLoopWorkGesture = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	TMap<FName, int32> TraitUtilityModifiers;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	TArray<FString> IdleBarks;
};

/**
 * @struct FCWContentTerritoryRuleSpec
 * @brief NPC 领地看守规则纯数据描述（映射至 FCWTerritoryZoneRule）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentTerritoryRuleSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName ZoneID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FVector ZoneCenter = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float ZoneRadius = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FVector GuardHomeAnchor = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float LeashDistance = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName RequiredPassFactTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName RequiredTruthOrBeliefKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	FName RequiredInventoryPassItemID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	TArray<FName> AdditionalPassItemIDs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	bool bAllowPeacefulArrestPrompt = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|AI")
	float WarningGraceSeconds = 4.0f;
};

/**
 * @struct FCWContentInteractionEffect
 * @brief 交互规则触发后提交给单写者的原子效果条目
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentInteractionEffect
{
	GENERATED_BODY()

	/** 效果操作类型: TransferItem / RemoveItem / AddItem / AddGlobalFact / SetWorldTruth / SetNPCBelief / ModifyRelation / ModifyFactionReputation / SetEntityStateFlag / AddBounty / EmitEvent / OpenGate / SetZoneControl / SetZoneFlag / SetZoneAlertState */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName EffectType = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName SubjectID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName TargetID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName KeyOrItemID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FString StringValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	int32 IntValue = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	float FloatValue = 0.2f;
};

/**
 * @struct FCWContentHTNMethodSpec
 * @brief 数据驱动 HTN 复合任务方法表项
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentHTNMethodSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HTN")
	FName MethodID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HTN")
	FName CompoundTaskID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HTN")
	TArray<FCWPredicateGroup> PreconditionGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HTN")
	TArray<FName> SubTasks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HTN")
	int32 BaseUtility = 10;

	/** Phase 1 数据驱动回写：HTN 复合任务完成时提交给单写者的原子效果列表（替代 C++ 硬编码 switch） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HTN")
	TArray<FCWContentInteractionEffect> OnCompleteEffects;
};

/**
 * @struct FCWContentDialogueAnchorSpec
 * @brief 策划定义的关键叙事对话锚点
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentDialogueAnchorSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName AnchorID = NAME_None;

	/** 可选父锚点 ID（非空时形成 2~3 层浅层对话树，仅在父锚点被询问后解锁） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName ParentAnchorID = NAME_None;

	/** 可选归属任务 ID（任务进入 Resolved 或 Failed 终局时自动隐藏本锚点及子锚点，免去策划手写复杂否定条件） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName RelatedQuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	TArray<FCWPredicateGroup> ConditionGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FString PlayerOptionLabel;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName RequiredSkillName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	int32 SkillCheckDC = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FString NPCLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	TArray<FCWStructuredPredicate> OnSelectPredicates;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	bool bOneShot = true;
};



/**
 * @struct FCWContentInteractionRule
 * @brief 数据驱动通用交互规则（替代代码硬编码特判）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentInteractionRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName RuleID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName TriggerAction = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName ActorNPCID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName TargetID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName RequiredItemOrFactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	TArray<FCWPredicateGroup> ConditionGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName FeedbackRuleKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FString FallbackReactionLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FString NotificationMessage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FLinearColor NotificationColor = FLinearColor(0.35f, 0.92f, 0.72f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	FName EmotionTag = FName(TEXT("Calm"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Rules")
	TArray<FCWContentInteractionEffect> Effects;
};

/**
 * @struct FCWContentDialogueRule
 * @brief 纯数据驱动对话文本规则条目
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentDialogueRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName RuleKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName SpeakerID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName SpeakerRoleTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName RequiredTruthKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	TArray<FCWPredicateGroup> ConditionGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FName EmotionTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	FString Text;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Dialogue")
	int32 CooldownTurns = 1;
};

/**
 * @struct FCWContentEvidenceWeightRule
 * @brief 举证关联加成规则（替代 CWCausalOntologyLibrary 硬编码）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentEvidenceWeightRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Ontology")
	FName FactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Ontology")
	FName SuspectNPCID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Ontology")
	int32 WeightBonus = 1;
};

/**
 * @struct FCWContentQuestObjectiveSpec
 * @brief 内容包任务目标定义
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentQuestObjectiveSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FName ObjectiveID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FString LogSummary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FName JumpablePolicy = FName(TEXT("Full"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWPredicateGroup> CompletionPredicateGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWPredicateGroup> InvalidationPredicateGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWDynamicInteractionHook> InteractionHooks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWSemanticEntry> OnSkippedDefaultFacts;
};

/**
 * @struct FCWContentBeliefUpdate
 * @brief 任务终局解决时同步写入指定 NPC（或同派系成员）的局部信念条目
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentBeliefUpdate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FName NPCID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FName BeliefKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FString Value = TEXT("false");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	bool bPropagateToFaction = false;
};

/**
 * @struct FCWContentQuestFrameSpec
 * @brief 内容包任务框架定义
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentQuestFrameSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FName QuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FString Title;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FString Summary;

	/** [v2 Schema v3] 任务栏顶置的稳定一句主目标（缺省时回落 Summary） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FString MainObjectiveText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	FName InitialLifecycle = FName(TEXT("Active"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FName> InvolvedNPCs;

	/** [v2 Schema v3] 任务唯一/必须存活的受益人列表（全部身亡时触发通用不可达收敛至 Failed） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FName> RequiredBeneficiaryNPCs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FName> InvolvedFactions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FName> KeyItemTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FName> KeyZones;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FName> WatchedFacts;

	/** Phase 2 防透题：按 NPCID 或 FactionID 索引的角色视角个人利害简述（替代面向玩家的 Obj.LogSummary） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TMap<FName, FString> NPCStakeHints;

	/** 任务 Resolved 后按 NPCID 或 FactionID 索引的角色视角收尾简述（避免继续引用危机期文案） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TMap<FName, FString> ResolvedNPCStakeHints;

	/** 任务 Failed 后按 NPCID 或 FactionID 索引的角色视角受挫简述（缺省时回落通用失败文案） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TMap<FName, FString> FailedNPCStakeHints;

	/** 任务终局 Resolved 时自动同步给指定 NPC / 派系的局部信念更新 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWContentBeliefUpdate> BeliefUpdatesOnResolve;

	/** [v2 Schema v3] 任务终局 Resolved 时自动沉淀的世界级标准事实 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWSemanticEntry> OnConvergeWorldFacts;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FString> HardInvariants;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWPredicateGroup> ResolutionPredicateGroups;

	/** [v2 Schema v3] 显式失败条件（析取范式 PredicateGroups） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWPredicateGroup> FailConditionGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|Quest")
	TArray<FCWContentQuestObjectiveSpec> Objectives;
};

/**
 * @struct FCWContentCompassPOI
 * @brief 罗盘初始地标与任务追踪配置
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentCompassPOI
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HUD")
	FName POIID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HUD")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HUD")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HUD")
	FLinearColor Color = FLinearColor(0.45f, 0.85f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|HUD")
	FName TrackQuestObjectiveID = NAME_None;
};

/**
 * @struct FCWContentSavePOI
 * @brief 存档元数据定位地标（SaveManager 依据玩家落点就近判定 LocationName）
 * @note [P0-2] 取代 CWSaveManager.cpp 内原静态地标表，成为「场景资产唯一来源」
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWContentSavePOI
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SavePOI")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SavePOI")
	FVector Center = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ContentPack|SavePOI")
	float Radius = 500.0f;
};
