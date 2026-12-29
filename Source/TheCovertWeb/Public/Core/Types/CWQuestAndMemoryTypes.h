// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Core/Types/CWCoreGameplayTypes.h"
#include "Core/Types/CWSemanticTypes.h"
#include "CWQuestAndMemoryTypes.generated.h"

// ==============================================================================
// v4.1 R2 两拍通用动作原语、派系/区域账本、封闭谓词与动态任务网络账本类型
// ==============================================================================

/**
 * @enum ECWBehaviorPrimitive
 * @brief 底层正交行为执行原语（领域无关、零剧情词汇，供动作目录与两拍/行为包统一调度）
 */
UENUM(BlueprintType)
enum class ECWBehaviorPrimitive : uint8
{
	HoldRoutine             UMETA(DisplayName = "HoldRoutine - 维持日常/工位"),
	ApproachAndInspect      UMETA(DisplayName = "ApproachAndInspect - 走近并物理查验"),
	ApproachAndEngageSocial UMETA(DisplayName = "ApproachAndEngageSocial - 走近并发起社交交涉"),
	ApproachAndRelay        UMETA(DisplayName = "ApproachAndRelay - 走近第三方传递信念/报案"),
	GuardOrLockZone         UMETA(DisplayName = "GuardOrLockZone - 接管并封锁区域"),
	EvadeOrFlee             UMETA(DisplayName = "EvadeOrFlee - 回避或逃离威胁"),
	EngageHostile           UMETA(DisplayName = "EngageHostile - 敌对交战")
};

/**
 * @enum ECWActionTargetType
 * @brief 认知动作目标类型约束（供动作目录 L1 白名单过滤与目标合法性校验）
 */
UENUM(BlueprintType)
enum class ECWActionTargetType : uint8
{
	None          UMETA(DisplayName = "无目标"),
	LivingNonSelf UMETA(DisplayName = "在场存活角色（非自身）"),
	AuthorityNPC  UMETA(DisplayName = "在场权威角色（非自身）"),
	Interactable  UMETA(DisplayName = "可交互物件/容器/尸体"),
	Zone          UMETA(DisplayName = "场景区域"),
	PlayerOnly    UMETA(DisplayName = "仅玩家")
};

/** 通用两拍动作执行原语（由原 ECWWorldVerb 演进） */
UENUM(BlueprintType)
enum class ECWTwoBeatActionType : uint8
{
	None           UMETA(DisplayName = "Action.None"),
	GrantAccess    UMETA(DisplayName = "Action.GrantAccess"),
	TransferItem   UMETA(DisplayName = "Action.TransferItem"),
	InspectTarget  UMETA(DisplayName = "Action.InspectTarget"),
	DispatchMove   UMETA(DisplayName = "Action.DispatchMove"),
	ModifyRelation UMETA(DisplayName = "Action.ModifyRelation"),
	EngageHostile  UMETA(DisplayName = "Action.EngageHostile"),
	PerformService UMETA(DisplayName = "Action.PerformService"),
	UpdateBelief   UMETA(DisplayName = "Action.UpdateBelief"),
	EngageSocial   UMETA(DisplayName = "Action.EngageSocial"),
	EvadeFlee      UMETA(DisplayName = "Action.EvadeFlee")
};

/**
 * NPC 对话与反应情绪分类（供对话会话与文本组装器使用）
 */
UENUM(BlueprintType)
enum class ECWEmotion : uint8
{
	Calm        UMETA(DisplayName = "CALM - 平静"),
	Suspicious  UMETA(DisplayName = "SUSPICIOUS - 起疑"),
	Alert       UMETA(DisplayName = "ALERT - 警告"),
	Panic       UMETA(DisplayName = "PANIC - 惊恐"),
	Greed       UMETA(DisplayName = "GREED - 贪婪"),
	Rage        UMETA(DisplayName = "RAGE - 暴怒"),
	Cooperative UMETA(DisplayName = "COOPERATIVE - 合作"),
	Defensive   UMETA(DisplayName = "DEFENSIVE - 推诿自保"),
	Fearful     UMETA(DisplayName = "FEARFUL - 畏惧"),
	Hostile     UMETA(DisplayName = "HOSTILE - 敌对")
};

/** 派系账本 (FactionLedger) */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWFactionLedger
{
	GENERATED_BODY()

	/** FactionID -> [-100, +100] */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Faction")
	TMap<FName, int32> PlayerReputation;

	/** "FactionA->FactionB" -> [-100, +100] */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Faction")
	TMap<FName, int32> FactionMatrix;
};

/** 区域状态账本记录 (ZoneStateLedger) */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWZoneStateRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Zone")
	FName ZoneID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Zone")
	FName ControllingFactionID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Zone")
	FName AlertStateTag = FName(TEXT("Zone.Normal"));

	/** 封闭白名单键集的区域状态标志 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Zone")
	TMap<FName, FString> ZoneFlags;
};

/** 封闭结构化谓词算子 (Schema v1, 只增不改) */
UENUM(BlueprintType)
enum class ECWPredicateOp : uint8
{
	EntityDead          UMETA(DisplayName = "EntityDead"),
	ContainerHasItem    UMETA(DisplayName = "ContainerHasItem"),
	ContainerHasTag     UMETA(DisplayName = "ContainerHasTag"),
	FactionRelationGE   UMETA(DisplayName = "FactionRelationGE"),
	FactionRelationLE   UMETA(DisplayName = "FactionRelationLE"),
	EntityRelationGE    UMETA(DisplayName = "EntityRelationGE"),
	NPCBeliefMatches    UMETA(DisplayName = "NPCBeliefMatches"),
	ZoneControlledBy    UMETA(DisplayName = "ZoneControlledBy"),
	ZoneFlagEquals      UMETA(DisplayName = "ZoneFlagEquals"),
	EntityStateEquals   UMETA(DisplayName = "EntityStateEquals"),
	SkillCheckPassed    UMETA(DisplayName = "SkillCheckPassed"),
	DealCompleted       UMETA(DisplayName = "DealCompleted"),
	GlobalFactPresent   UMETA(DisplayName = "GlobalFactPresent")
};

/** 封闭结构化谓词单元 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWStructuredPredicate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	ECWPredicateOp Op = ECWPredicateOp::GlobalFactPresent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	FName SubjectID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	FName TargetID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	FName TagOrKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	FString ExpectedValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	int32 Threshold = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	bool bNegate = false;
};

/** 谓词组（组内 AND，多个 Group 之间为 OR） */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWPredicateGroup
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Predicate")
	TArray<FCWStructuredPredicate> Predicates;
};

/** 任务生命周期状态 */
UENUM(BlueprintType)
enum class ECWQuestLifecycle : uint8
{
	Latent   UMETA(DisplayName = "Latent"),
	Active   UMETA(DisplayName = "Active"),
	Resolved UMETA(DisplayName = "Resolved"),
	Failed   UMETA(DisplayName = "Failed")
};

/** 任务目标运行态 */
UENUM(BlueprintType)
enum class ECWQuestObjectiveState : uint8
{
	Inactive                        UMETA(DisplayName = "Inactive"),
	Active                          UMETA(DisplayName = "Active"),
	Completed                       UMETA(DisplayName = "Completed"),
	Invalidated                     UMETA(DisplayName = "Invalidated"),
	SkippedResolved                 UMETA(DisplayName = "SkippedResolved"),
	ActivePendingNarrativeCatchup   UMETA(DisplayName = "ActivePendingNarrativeCatchup")
};

/** 动态交互钩子（带失效条件） */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWDynamicInteractionHook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FName HookID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FName QuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FName TargetNPCOrPropID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FText PlayerOptionLabel;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FName RequiredSkillName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	int32 SkillCheckDC = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	TArray<FName> BonusFactIDs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	int32 EvidenceBonusPerFact = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FName RequiredItemOrFactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FCWStructuredPredicate OnSelectEffectPredicate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	TArray<FCWPredicateGroup> InvalidationPredicateGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	FText ImmediateNPCReaction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	bool bOneShot = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Hook")
	bool bConsumed = false;
};

/** 任务目标记录（静态与动态统一表示） */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestObjectiveRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	FName ObjectiveID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	FText LogSummary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	bool bIsDynamic = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	ECWJumpablePolicy JumpablePolicy = ECWJumpablePolicy::Full;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	ECWQuestObjectiveState State = ECWQuestObjectiveState::Active;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	TArray<FCWPredicateGroup> CompletionPredicateGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	TArray<FCWPredicateGroup> InvalidationPredicateGroups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	TArray<FCWDynamicInteractionHook> InteractionHooks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Objective")
	TArray<FCWSemanticEntry> OnSkippedDefaultFacts;
};

/** 任务实例运行时账本（存入 UCWWorldState::QuestWebLedger） */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestRuntimeState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Runtime")
	FName QuestID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Runtime")
	ECWQuestLifecycle Lifecycle = ECWQuestLifecycle::Latent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Runtime")
	int32 QuestEpoch = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Runtime")
	FName ResolutionOutcomeTag = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Runtime")
	TArray<FCWQuestObjectiveRecord> Objectives;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest|Runtime")
	TArray<FString> DecisionHistory;
};

/** 任务图谱原子变更动作类型 */
UENUM(BlueprintType)
enum class ECWQuestMutationActionType : uint8
{
	ActivateQuest       UMETA(DisplayName = "ActivateQuest"),
	ResolveQuest        UMETA(DisplayName = "ResolveQuest"),
	FailQuest           UMETA(DisplayName = "FailQuest"),
	SatisfyObjective    UMETA(DisplayName = "SatisfyObjective"),
	InvalidateObjective UMETA(DisplayName = "InvalidateObjective"),
	SkipObjective       UMETA(DisplayName = "SkipObjective"),
	AddDynamicObjective UMETA(DisplayName = "AddDynamicObjective"),
	ConsumeHook         UMETA(DisplayName = "ConsumeHook")
};

/** 任务图谱单步原子变更 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestMutationAction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	ECWQuestMutationActionType ActionType = ECWQuestMutationActionType::SatisfyObjective;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	FName QuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	FName ObjectiveID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	FName HookID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	FName ResolutionOutcomeTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	FString ReasonOrSummary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Mutation")
	FCWQuestObjectiveRecord NewObjective;
};

/** 跨任务因果传导信号 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWCrossQuestSignal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Signal")
	FName TargetQuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Signal")
	FName SignalTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Signal")
	FString Summary;
};

/** 管线 A 产出的事实级可见性钩子（严禁直接写 NPC 私有信念） */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWVisibilityHook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Visibility")
	FName FactTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Visibility")
	FName ZoneID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Visibility")
	FName WitnessCriteria = NAME_None;
};

/** 经门禁核准提交的任务网络变更批处理 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestMutationBatch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Batch")
	FName PrimaryQuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Batch")
	int32 ExpectedQuestEpoch = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Batch")
	TArray<FCWQuestMutationAction> Actions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Batch")
	TArray<FCWCrossQuestSignal> CrossQuestSignals;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Batch")
	TArray<FCWVisibilityHook> VisibilityHooks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Batch")
	TArray<FCWSemanticEntry> FactsToCommit;
};

/**
 * @enum ECWBeliefSource
 * @brief 局部认知与三层记忆来源（用于 Epistemic 溯源与抗幻觉验证）
 */
UENUM(BlueprintType)
enum class ECWBeliefSource : uint8
{
	InitialKnowledge   UMETA(DisplayName = "InitialKnowledge"),
	DirectWitness      UMETA(DisplayName = "DirectWitness"),
	HeardFromNPC       UMETA(DisplayName = "HeardFromNPC"),
	PlayerClaim        UMETA(DisplayName = "PlayerClaim"),
	PhysicalInspection UMETA(DisplayName = "PhysicalInspection")
};

/** 三层记忆层级 (Working=工作记忆 / Episodic=情景记忆 / Semantic=语义记忆) */
UENUM(BlueprintType)
enum class ECWNPCMemoryTier : uint8
{
	Working  UMETA(DisplayName = "Working"),
	Episodic UMETA(DisplayName = "Episodic"),
	Semantic UMETA(DisplayName = "Semantic")
};

/**
 * @struct FCWNPCMemoryRecord
 * @brief WP-06 三层记忆统一封闭谓词记录条目
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWNPCMemoryRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FName MemoryID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	ECWNPCMemoryTier Tier = ECWNPCMemoryTier::Episodic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FCWStructuredPredicate Predicate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FString Summary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	TArray<FName> ContextTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FName LinkedQuestID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FName LinkedFactionID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	float InitialSalience = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	float DecayRatePerGameHour = 0.02f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	int32 Severity = 25;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	double CreatedGameHours = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	int64 CreatedSeqID = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	ECWBeliefSource Source = ECWBeliefSource::DirectWitness;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	FName SourceActorID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	float Confidence = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	float StandingScore = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Memory")
	bool bSettled = false;
};

/**
 * @struct FCWNPCMemoryBankSnapshot
 * @brief 单个 NPC 的三层记忆持久化账本 (Working<=16, Episodic<=64, Semantic)
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWNPCMemoryBankSnapshot
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Memory")
	TArray<FCWNPCMemoryRecord> WorkingMemories;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Memory")
	TArray<FCWNPCMemoryRecord> EpisodicMemories;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Memory")
	TArray<FCWNPCMemoryRecord> SemanticMemories;
};


