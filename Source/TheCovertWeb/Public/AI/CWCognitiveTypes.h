// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Simulation/CWWorldState.h"
#include "Core/CWContentPackTypes.h"
#include "CWCognitiveTypes.generated.h"

/**
 * @enum ECWCognitiveGoal
 * @brief v3.0 封闭动作原语集 (Closed Action Primitive Vocabulary)
 * LLM 绝不输出自由动作，只能从此枚举中选择 1 个主目标。
 */
UENUM(BlueprintType)
enum class ECWCognitiveGoal : uint8
{
	MaintainRoutine      UMETA(DisplayName = "MaintainRoutine"),
	InspectTarget        UMETA(DisplayName = "InspectTarget"),
	ConfrontNPC          UMETA(DisplayName = "ConfrontNPC"),
	ReportToAuthority    UMETA(DisplayName = "ReportToAuthority"),
	LockOrGuardZone      UMETA(DisplayName = "LockOrGuardZone"),
	RevokeTrustAndAlert  UMETA(DisplayName = "RevokeTrustAndAlert"),
	EngageHostile        UMETA(DisplayName = "EngageHostile")
};

/**
 * @enum ECWCognitiveMode
 * @brief cw.Cognitive.Mode 运行模式 (0=LiveLLM, 1=DeterministicUtility, 2=RecordedReplay)
 */
UENUM(BlueprintType)
enum class ECWCognitiveMode : uint8
{
	LiveLLM              UMETA(DisplayName = "LiveLLM"),
	DeterministicUtility UMETA(DisplayName = "DeterministicUtility"),
	RecordedReplay       UMETA(DisplayName = "RecordedReplay")
};

/**
 * @enum ECWCircuitBreakerState
 * @brief 全局异步 LLM 熔断器状态
 */
UENUM(BlueprintType)
enum class ECWCircuitBreakerState : uint8
{
	Closed   UMETA(DisplayName = "Closed"),
	Open     UMETA(DisplayName = "Open"),
	HalfOpen UMETA(DisplayName = "HalfOpen")
};

/**
 * @enum ECWRumorStrategy
 * @brief Pipeline B 信息传播/流言策略（如实 / 隐瞒 / 歪曲）
 */
UENUM(BlueprintType)
enum class ECWRumorStrategy : uint8
{
	None     UMETA(DisplayName = "None"),
	Truthful UMETA(DisplayName = "Truthful"),
	Withhold UMETA(DisplayName = "Withhold"),
	Distort  UMETA(DisplayName = "Distort")
};

/**
 * @enum ECWTwoBeatStage
 * @brief 两拍演出阶段
 */
UENUM(BlueprintType)
enum class ECWTwoBeatStage : uint8
{
	Idle           UMETA(DisplayName = "Idle"),
	Beat1Staging   UMETA(DisplayName = "Beat1Staging"),
	Beat2Resolving UMETA(DisplayName = "Beat2Resolving")
};

/**
 * @enum ECWCognitiveRejectReason
 * @brief 三层门禁与时序一致性仲裁结果码（供 Telemetry 看板高亮显示）
 */
UENUM(BlueprintType)
enum class ECWCognitiveRejectReason : uint8
{
	Approved               UMETA(DisplayName = "APPROVED"),
	StaleEpochDropped      UMETA(DisplayName = "STALE_EPOCH_DROPPED"),
	StaleWorldDrift        UMETA(DisplayName = "STALE_WORLD_DRIFT"),
	SchemaInvalid          UMETA(DisplayName = "REJECT_SCHEMA_INVALID"),
	WhitelistViolation     UMETA(DisplayName = "REJECT_WHITELIST_VIOLATION"),
	HardGateUnauthorized   UMETA(DisplayName = "REJECT_HARD_GATE_UNAUTHORIZED"),
	HardGateTargetInvalid  UMETA(DisplayName = "REJECT_HARD_GATE_TARGET_INVALID"),
	EpistemicLeak          UMETA(DisplayName = "REJECT_EPISTEMIC_LEAK"),
	EpistemicUnanchored    UMETA(DisplayName = "REJECT_EPISTEMIC_UNANCHORED"),
	HardInvariantViolation UMETA(DisplayName = "REJECT_HARD_INVARIANT_VIOLATION"),
	ForbiddenNodeViolation UMETA(DisplayName = "REJECT_FORBIDDEN_NODE_VIOLATION"),
	HookUnreachable        UMETA(DisplayName = "REJECT_HOOK_UNREACHABLE"),
	SanitizerFallback      UMETA(DisplayName = "SANITIZER_FALLBACK"),
	TimeoutFallback        UMETA(DisplayName = "TIMEOUT_FALLBACK"),
	CircuitBreakerFallback UMETA(DisplayName = "CIRCUIT_BREAKER_FALLBACK")
};

/**
 * @struct FCWBeliefUpdateProposal
 * @brief 认知提案附带的局部信念更新条目
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWBeliefUpdateProposal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FName Key = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString Value;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString AnchorMemoryID;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	float Confidence = 0.8f;
};

/**
 * @struct FCWRelationDeltaProposal
 * @brief 认知提案附带的关系矩阵变更条目（门禁强制钳位至 [-40, +40]）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWRelationDeltaProposal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FName TargetID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	int32 Delta = 0;
};

/**
 * @struct FCWDealProposal
 * @brief Phase 3 结构化动态交易提案（须经 D2 权限白名单校验，待玩家确认后由单写者原子交割）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWDealProposal
{
	GENERATED_BODY()

	/** 给玩家展示的交易简述（<= 40 字，经 L3 清洗） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Deal")
	FString Summary;

	/** NPC 承诺交付给玩家的原子效果（仅允许 GiveItem / AddItem / TransferItem / OpenGate / AddGlobalFact） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Deal")
	TArray<FCWContentInteractionEffect> NPCOffers;

	/** 玩家需支付给 NPC 的原子效果（仅允许 RemoveItem，含金币或物品） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Deal")
	TArray<FCWContentInteractionEffect> PlayerGives;

	bool IsValidProposal() const
	{
		return !Summary.IsEmpty() && (NPCOffers.Num() > 0 || PlayerGives.Num() > 0);
	}
};

/**
 * @struct FCWCognitiveProposal
 * @brief LLM 认知规划器输出的结构化不可信提案 (Proposal != Execution)
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWCognitiveProposal
{
	GENERATED_BODY()

	/** Phase 2 数据驱动动作 ID（如 NegotiateBackroom / EvadeThreat / ConfrontNPC） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FName ActionID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	ECWCognitiveGoal Goal = ECWCognitiveGoal::MaintainRoutine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FName TargetID = FName(TEXT("None"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FName EvidenceTag = FName(TEXT("None"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FCWBeliefUpdateProposal> BeliefUpdates;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FCWRelationDeltaProposal> RelationDeltas;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString BarkLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString GreetingBrief;

	/** 预烘焙局势评论（<=100字，响应近期任务/阵营/关系变化，供 AskStatus 0ms 消费） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString SituationComment;

	/** WP-08 Pipeline B: 社交策略（信息传播策略 / HTN 动机微调 / 动态交易或结盟条款） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Strategy")
	ECWRumorStrategy RumorStrategy = ECWRumorStrategy::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Strategy")
	TMap<FName, int32> MotiveBoosts;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Strategy")
	FString DealProposalTerms;

	/** Phase 3 结构化双边交易提案（优先于纯文本 DealProposalTerms） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive|Strategy")
	FCWDealProposal DealProposal;
};

/**
 * @struct FCWCognitiveSnapshot
 * @brief 严格去场景硬编码、零上帝视角的单个 NPC 局部认知输入快照
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWCognitiveSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FName NPCID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FString> PersonalityTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FString> Capabilities;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString CoreObjective;

	/** 仅包含该 NPC 自身已知的局部认知切片 (<= 8 条)，绝不含 WorldTruth */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FCWBeliefEntry> LocalBeliefs;

	/** 最近经历的 <= 3 条高显著性事件 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FString> RecentEvents;

	/** 该 NPC 三tier 记忆条目 ID 列表（供 WP-05/06/08 值级锚定校验） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FName> MemoryEntryIDs;

	/** 内容包显式暴露给感知/认知的公开世界真值键 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FName> ExposedWorldTruthKeys;

	/** 该 NPC 可感知到的相关任务诉求摘要（绝不含 WorldTruth / HardInvariants） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FString> VisibleQuestStakes;

	/** Phase 2 数据驱动合法动作 ID 列表（经能力/标签过滤后下发给 LLM） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FName> AllowedActionIDs;

	/** Phase 2 合法动作对应的中文语义简述（供 Prompt 自动拼装） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TMap<FName, FString> AllowedActionDescriptions;

	/** Phase 3 该 NPC 职权允许抵押/签发的标的 ID 白名单（供 D2 硬门禁核验） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FName> NegotiableGrants;

	/** Phase 3 可附带结构化交易提案的合法动作 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FName> AllowedDealActionIDs;

	/** 该 NPC 自身口袋中的实际物品数量（仅局部库存认知，不含其他容器或 WorldTruth） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TMap<FName, int32> PocketItemCounts;

	/** 该 NPC 对在场角色的关系值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TMap<FName, int32> Relations;

	/** 该 NPC 对相关人员的简明关系说明（师徒、雇主、对头等） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TMap<FName, FString> RelationNotes;

	/** 当前合法动作原语白名单 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<ECWCognitiveGoal> AllowedGoals;

	/** 当前在场合法目标实体白名单 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	TArray<FName> AllowedTargets;

	/** 发起请求时锁定的 NPC 认知纪元 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	int32 CognitiveEpoch = 1;

	/** 发起请求时锁定的世界事件序列号 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	int64 SnapshotSeqID = 0;

	/** 触发此次重规划的原因事件描述 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString TriggerReason;
};

/**
 * @struct FCWCognitiveVerdict
 * @brief 三层门禁与时序一致性仲裁输出
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWCognitiveVerdict
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	bool bApproved = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	ECWCognitiveRejectReason RejectReason = ECWCognitiveRejectReason::Approved;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FString RejectDetail;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	bool bTextSanitizedFallback = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cognitive")
	FCWCognitiveProposal Proposal;
};

/**
 * @struct FCWCognitiveTelemetryRecord
 * @brief 因果遥测看板实时记录条目
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWCognitiveTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	int64 SeqID = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	double WorldTimeSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	FName NPCID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	int32 Epoch = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	int32 ElapsedMs = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	ECWCognitiveGoal Goal = ECWCognitiveGoal::MaintainRoutine;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	FName TargetID = FName(TEXT("None"));

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	ECWCognitiveRejectReason VerdictCode = ECWCognitiveRejectReason::Approved;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	FString RawProposalJson;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry")
	FString Summary;
};

/**
 * @struct FCWQuestArbiterVerdict
 * @brief Pipeline A 任务图谱仲裁官 4D 门禁仲裁结果
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestArbiterVerdict
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuestArbiter")
	bool bApproved = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuestArbiter")
	ECWCognitiveRejectReason RejectReason = ECWCognitiveRejectReason::Approved;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuestArbiter")
	FString RejectDetail;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuestArbiter")
	int32 FailedGateDimension = 0; // 0=Passed, 1=Temporal, 2=PhysicalTruth, 3=HardInvariants/Epistemic, 4=Reachability/Hook

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuestArbiter")
	FCWQuestMutationBatch ParsedBatch;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuestArbiter")
	int64 SnapshotSeqID = 0;
};

/**
 * @struct FCWQuestArbiterTelemetryRecord
 * @brief Pipeline A 任务仲裁实时遥测条目（F8 看板用）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWQuestArbiterTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	int64 SeqID = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	FName QuestID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	int32 QuestEpoch = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	int32 ElapsedMs = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	ECWCognitiveRejectReason VerdictCode = ECWCognitiveRejectReason::Approved;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	int32 RetryCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	bool bUsedFallback = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	int32 DynamicObjectiveCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	int32 HookCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Telemetry|QuestArbiter")
	FString Summary;
};
