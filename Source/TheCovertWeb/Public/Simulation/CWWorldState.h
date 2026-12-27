// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/CWTypes.h"
#include "CWWorldState.generated.h"

class UCWWorldSimulation;
class UCWWorldStateSerializer;

/**
 * @struct FCWBeliefEntry
 * @brief 单条 NPC 局部认知条目（严格与客观 WorldTruth 隔离）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWBeliefEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Belief")
	FName Key = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Belief")
	FString Value;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Belief")
	float Confidence = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Belief")
	ECWBeliefSource Source = ECWBeliefSource::InitialKnowledge;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Belief")
	FName SourceActorID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Belief")
	int64 LastUpdatedSeqID = 0;
};

/**
 * @struct FCWBeliefSlice
 * @brief 单个 NPC 独占的局部认知账本切片（Zero Omniscience）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWBeliefSlice
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Belief")
	TMap<FName, FCWBeliefEntry> Entries;
};

/**
 * @enum ECWPlayerKnowledgeState
 * @brief 玩家独立认知条目生命周期状态（用于驱动锚点化任务栏打勾 ✓ / 划叉 ✕）
 */
UENUM(BlueprintType)
enum class ECWPlayerKnowledgeState : uint8
{
	Active      UMETA(DisplayName = "有效待查"),
	Resolved    UMETA(DisplayName = "已核实达成"),
	Invalidated UMETA(DisplayName = "已失效作废")
};

/**
 * @struct FCWPlayerKnowledgeEntry
 * @brief 玩家独立认知切片条目（严格隔离于 WorldTruth，含来源标注与实体锚点）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWPlayerKnowledgeEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	FName FactKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	FString Summary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	ECWBeliefSource SourceType = ECWBeliefSource::DirectWitness;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	FName SourceEntityID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	TArray<FName> AnchorEntityIDs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	ECWPlayerKnowledgeState State = ECWPlayerKnowledgeState::Active;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	int64 FirstAcquiredSeqID = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayerKnowledge")
	int64 LastUpdatedSeqID = 0;
};

/**
 * @struct FCWPlayerKnowledgeSlice
 * @brief 玩家独占的认知账本切片（取代旧版混挂 IsolatedNPCBeliefs["Player"]）
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWPlayerKnowledgeSlice
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PlayerKnowledge")
	TMap<FName, FCWPlayerKnowledgeEntry> Entries;
};

/**
 * @struct FCWPendingWitnessReport
 * @brief 时间差目击传播队列中的一条待送达通报记录
 *
 * 到期前击杀目击者可彻底截断该通报；一旦到期（或玩家离区加速）正式写入目标 NPC 认知后，
 * 后续击杀目击者绝不回滚已送达事实。
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWPendingWitnessReport
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FName ReportID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FName WitnessNPCID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FName TargetFactionID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	TArray<FName> TargetNPCIDs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FGameplayTag EventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	int64 EventSeqID = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FName EventZoneID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FName InstigatorID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FName BeliefKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	FString BeliefValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	double ReadyWorldTime = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Propagation")
	bool bCommitted = false;
};

/**
 * UCWWorldState
 * 开放世界单一真理源 (Single Source of Truth, SSOT) 状态实体。
 * 纯 C++ 运行时数据模型，与 Actor 表现层、UMG 视图层彻底解耦。
 *
 * 架构契约（Compile-Time Single-Writer）：
 * 1. 本类所有状态存储成员均为 private，仅通过 friend class UCWWorldSimulation（及序列化友元）授权访问；
 * 2. 外部系统仅可通过本类 const 查询接口只读访问状态快照；
 * 3. 所有信念读写严格 NPC 范围化（必须显式传入 NPCID），严禁跨 NPC 遍历兜底。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWWorldState : public UObject
{
	GENERATED_BODY()

	friend class UCWWorldSimulation;
	friend class UCWWorldStateSerializer;

public:
	static constexpr int32 MaxEventLogCapacity = 2048;

	UCWWorldState();

	// -----------------------------------------------------------------------
	// 编译期只读查询接口 (Const Read-Only Accessors)
	// -----------------------------------------------------------------------

	int64 GetSaveGameSeed() const { return SaveGameSeed; }

	const TMap<FName, FCWItemStackContainer>& GetContainers() const { return Containers; }
	const FCWItemStackContainer* FindContainer(FName ContainerID) const { return Containers.Find(ContainerID); }
	bool HasContainer(FName ContainerID) const { return Containers.Contains(ContainerID); }

	const TMap<FName, FCWSemanticEntry>& GetGlobalFacts() const { return GlobalFacts; }
	const TMap<FName, FString>& GetWorldTruthMap() const { return WorldTruth; }

	const TMap<FName, FCWBeliefSlice>& GetIsolatedNPCBeliefsMap() const { return IsolatedNPCBeliefs; }
	const FCWBeliefSlice* FindNPCBeliefSlice(FName NPCID) const { return NPCID.IsNone() ? nullptr : IsolatedNPCBeliefs.Find(NPCID); }

	/** [v2] 独立玩家认知切片只读访问（严禁回退查询 WorldTruth） */
	const FCWPlayerKnowledgeSlice& GetPlayerKnowledge() const { return PlayerKnowledge; }
	bool HasPlayerKnowledge(FName FactKey) const;
	bool IsPlayerKnowledgeActive(FName FactKey) const;
	const FCWPlayerKnowledgeEntry* FindPlayerKnowledgeEntry(FName FactKey) const;

	/** [v2] 时间差目击传播队列只读访问 */
	const TArray<FCWPendingWitnessReport>& GetPendingWitnessReports() const { return PendingWitnessReports; }

	/** 严格 NPC 范围化三层记忆账本只读访问（严禁跨 NPC 遍历） */
	const TMap<FName, FCWNPCMemoryBankSnapshot>& GetNPCMemoryBanksMap() const { return NPCMemoryBanks; }
	const FCWNPCMemoryBankSnapshot* FindNPCMemoryBank(FName NPCID) const { return NPCID.IsNone() ? nullptr : NPCMemoryBanks.Find(NPCID); }
	bool HasIsolatedBelief(FName NPCID, FName BeliefKey) const;
	FString GetIsolatedBeliefValue(FName NPCID, FName BeliefKey, const FString& DefaultValue = TEXT("")) const;
	const FCWBeliefEntry* FindIsolatedBeliefEntry(FName NPCID, FName BeliefKey) const;

	/** 严格 NPC 范围化信念读取（未传 NPCID 或不在此 NPC 切片内则返回 false） */
	bool GetNPCBelief(FName NPCID, FName BeliefKey, FString& OutValue) const;
	bool IsNPCBeliefTrue(FName NPCID, FName BeliefKey) const;

	const TMap<FName, int32>& GetRelationMatrix() const { return RelationMatrix; }
	const TMap<FName, float>& GetEntityHealthMap() const { return EntityHealth; }
	bool HasEntityHealth(FName EntityID) const { return EntityHealth.Contains(EntityID); }

	const TSet<FName>& GetDeadEntities() const { return DeadEntities; }
	const TMap<FName, int32>& GetBountyLedger() const { return BountyLedger; }
	int32 GetBounty(FName EntityID) const { return BountyLedger.FindRef(EntityID); }

	const FCWFactionLedger& GetFactionLedger() const { return FactionLedger; }
	int32 GetFactionReputation(FName FactionID) const { return FactionLedger.PlayerReputation.FindRef(FactionID); }
	int32 GetFactionRelation(FName FactionA, FName FactionB) const;

	const TMap<FName, FCWZoneStateRecord>& GetZoneStateLedger() const { return ZoneStateLedger; }
	const FCWZoneStateRecord* FindZoneState(FName ZoneID) const { return ZoneStateLedger.Find(ZoneID); }
	FName GetZoneControllingFaction(FName ZoneID) const;
	FString GetZoneFlag(FName ZoneID, FName FlagKey, const FString& DefaultValue = TEXT("")) const;
	static bool IsAllowedZoneFlagKey(FName FlagKey);

	FString GetEntityStateFlag(FName EntityID, FName StateKey, const FString& DefaultValue = TEXT("")) const;
	static FName MakeEntityStateFlagKey(FName EntityID, FName StateKey);

	bool HasSkillCheckPassed(FName InstigatorID, FName CheckID) const;
	static FName MakeSkillCheckKey(FName InstigatorID, FName CheckID);

	const TMap<FName, FCWQuestRuntimeState>& GetQuestWebLedger() const { return QuestWebLedger; }
	const FCWQuestRuntimeState* FindQuestState(FName QuestID) const { return QuestWebLedger.Find(QuestID); }

	const TArray<FCWActorDeltaRecord>& GetActorDeltas() const { return ActorDeltas; }
	const TArray<FCWWorldEvent>& GetEventLog() const { return EventLog; }
	int64 GetNextEventSeqID() const { return NextEventSeqID; }
	int64 GetEarliestRetainedSeqID() const { return EarliestRetainedSeqID; }
	int64 GetCurrentSeqID() const { return FMath::Max<int64>(0, NextEventSeqID - 1); }

	/** 带窗口淘汰检测的增量事件查询 */
	TArray<FCWWorldEvent> GetEventsSinceSeqID(int64 SinceSeqID, bool& bOutWindowEvicted) const;

	/** 判断指定实体是否已死亡 */
	bool IsEntityDead(FName EntityID) const { return DeadEntities.Contains(EntityID); }

	/** 获取指定实体当前生命值 (若未记录则返回默认满血值) */
	float GetEntityHealth(FName EntityID, float DefaultMaxHealth = 100.0f) const;

	/** 查询指定容器内是否持有指定数量的物品 */
	bool HasItem(FName ContainerID, FName ItemID, int32 RequiredCount = 1) const;

	/** 获取指定容器内某物品的累计持有总数 */
	int32 GetItemCount(FName ContainerID, FName ItemID) const;

	/** 查询全局世界事实库中是否包含指定事实条目 */
	bool HasGlobalFact(FName FactID) const;

	/** 构建关系矩阵键名 "SubjectID->TargetID" */
	static FName MakeRelationKey(FName SubjectID, FName TargetID);

	/** 查询客观真值层键值 */
	FString GetWorldTruth(FName TruthKey, const FString& DefaultValue = TEXT("")) const;
	bool IsWorldTruthTrue(FName TruthKey) const;

	/** 查询实体间双向关系分值 [-100, +100] */
	int32 GetRelation(FName SubjectID, FName TargetID, int32 DefaultValue = 0) const;

private:
	// -----------------------------------------------------------------------
	// 编译期单写者受控状态存储 (仅 UCWWorldSimulation 可写入)
	// -----------------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	int64 SaveGameSeed = 0x123456789ABCDEF0LL;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FCWItemStackContainer> Containers;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FCWSemanticEntry> GlobalFacts;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|DualLayer", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FString> WorldTruth;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|DualLayer", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FCWBeliefSlice> IsolatedNPCBeliefs;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|PlayerKnowledge", meta = (AllowPrivateAccess = "true"))
	FCWPlayerKnowledgeSlice PlayerKnowledge;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Propagation", meta = (AllowPrivateAccess = "true"))
	TArray<FCWPendingWitnessReport> PendingWitnessReports;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Memory", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FCWNPCMemoryBankSnapshot> NPCMemoryBanks;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|DualLayer", meta = (AllowPrivateAccess = "true"))
	TMap<FName, int32> RelationMatrix;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Faction", meta = (AllowPrivateAccess = "true"))
	FCWFactionLedger FactionLedger;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Zone", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FCWZoneStateRecord> ZoneStateLedger;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Entity", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FString> EntityStateFlags;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|SkillCheck", meta = (AllowPrivateAccess = "true"))
	TMap<FName, bool> SkillCheckResults;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState|Quest", meta = (AllowPrivateAccess = "true"))
	TMap<FName, FCWQuestRuntimeState> QuestWebLedger;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TMap<FName, float> EntityHealth;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TSet<FName> DeadEntities;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TMap<FName, int32> BountyLedger;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TArray<FCWActorDeltaRecord> ActorDeltas;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	TArray<FCWWorldEvent> EventLog;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	int64 NextEventSeqID = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WorldState", meta = (AllowPrivateAccess = "true"))
	int64 EarliestRetainedSeqID = 1;

	/** 仅允许 UCWWorldSimulation 调用的内部状态修改辅助 */
	void SetEntityHealth(FName EntityID, float NewHealth);
	void MarkEntityDead(FName EntityID);
	void ResetState();
};
