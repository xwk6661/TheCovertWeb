// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/CWGameplayTypes.h"
#include "CWNPCMemoryComponent.generated.h"

class UCWWorldState;
class UCWWorldSimulation;

/**
 * @class UCWNPCMemoryComponent
 * @brief WP-06 三层记忆架构组件（工作记忆 <=16 / 情景记忆 <=64 / 语义长期立场记忆）
 *
 * 核心能力与契约：
 * 1. 工作记忆 (Working, Cap=16)：当前活跃目标与近期高显著刺激；
 * 2. 情景记忆 (Episodic, Cap=64)：封闭谓词 FCWStructuredPredicate + 时间戳 + 显著性衰减 + 上下文标签；
 *    容量溢出时淘汰有效显著性最低的条目，确保高优先级任务恩怨与犯罪目击不被日常琐事挤出窗外；
 * 3. 语义记忆 (Semantic)：沉淀后的长期阵营印象、结案事实与稳定立场；
 * 4. 相关性检索：按实体/派系/任务标签重叠度与衰减后显著性检索，告别 8 条时间硬截断；
 * 5. 单写者持久化：始终经 UCWWorldSimulation::UpsertNPCMemoryBank 同步至 WorldState，并随存档无损恢复。
 */
UCLASS(ClassGroup=(TheCovertWeb), meta=(BlueprintSpawnableComponent))
class THECOVERTWEB_API UCWNPCMemoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCWNPCMemoryComponent();

	static constexpr int32 MaxWorkingMemoryCapacity = 16;
	static constexpr int32 MaxEpisodicMemoryCapacity = 64;

	/** @brief 推送工作记忆（超限按最旧低优条目 FIFO 淘汰） */
	UFUNCTION(BlueprintCallable, Category = "CW|Memory")
	FName PushWorkingMemory(const FCWNPCMemoryRecord& Entry, UCWWorldSimulation* ExplicitSim = nullptr);

	/** @brief 写入情景记忆（自动生成唯一 MemoryID、容量 64 按有效显著性淘汰最低条目，并单写者同步至 WorldState） */
	UFUNCTION(BlueprintCallable, Category = "CW|Memory")
	FName RecordEpisodicMemory(
		const FCWNPCMemoryRecord& Entry,
		UCWWorldSimulation* ExplicitSim = nullptr,
		double OverrideGameHours = -1.0);

	/** @brief 沉淀/调整语义记忆（长期立场与阵营印象） */
	UFUNCTION(BlueprintCallable, Category = "CW|Memory")
	FName ConsolidateSemanticStance(
		FName StanceKey,
		const FCWStructuredPredicate& Predicate,
		float StandingDelta,
		const FString& Summary,
		FName LinkedFactionID = NAME_None,
		UCWWorldSimulation* ExplicitSim = nullptr);

	/** @brief 吸收传统 FCWMemoryEntry（来自 SpecialStats::AddMemory 桥接） */
	void IngestLegacyMemoryEntry(const FCWMemoryEntry& LegacyEntry, UCWWorldSimulation* ExplicitSim = nullptr);

	/** @brief 任务结案时将关联情景沉淀/标记为已了结 */
	UFUNCTION(BlueprintCallable, Category = "CW|Memory")
	void MarkQuestMemoriesSettled(FName QuestID, UCWWorldSimulation* ExplicitSim = nullptr);

	/**
	 * @brief 按相关性（实体/派系/任务重叠 + 衰减后显著性 + 层级权重）跨三层检索 Top-K 记忆
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Memory")
	TArray<FCWNPCMemoryRecord> RetrieveRelevantMemories(
		const TArray<FName>& FocusEntities,
		const TArray<FName>& FocusFactions,
		const TArray<FName>& FocusQuests,
		double CurrentGameHours = -1.0,
		int32 MaxResults = 8) const;

	/** @brief 按封闭谓词检索是否存在匹配的记忆 */
	UFUNCTION(BlueprintPure, Category = "CW|Memory")
	bool HasMatchingPredicateMemory(ECWPredicateOp Op, FName SubjectID = NAME_None, FName TagOrKey = NAME_None, const FString& ExpectedValue = FString(), int32 Threshold = 0) const;

	/** @brief 获取当前针对主体（或全局）的最高威慑严重度（替代旧 2 槽 AnchorLedger 判定） */
	UFUNCTION(BlueprintPure, Category = "CW|Memory")
	int32 GetMaxDeterrenceSeverity(FName SubjectID = NAME_None) const;

	/** @brief 查询派系语义立场累计印象分 [-100, +100] */
	UFUNCTION(BlueprintPure, Category = "CW|Memory")
	float GetSemanticFactionImpression(FName FactionID) const;

	/** @brief 计算含指数衰减与任务恩怨保护底线的有效显著性 */
	static float ComputeEffectiveSalience(const FCWNPCMemoryRecord& Record, double CurrentGameHours);

	/** @brief 同步/加载三层记忆快照 */
	FCWNPCMemoryBankSnapshot ExportSnapshot() const;
	void SyncToWorldState(UCWWorldSimulation* ExplicitSim = nullptr);
	bool LoadFromWorldState(const UCWWorldState* State);
	void ClearAllMemories();

	const TArray<FCWNPCMemoryRecord>& GetWorkingMemories() const { return WorkingMemories; }
	const TArray<FCWNPCMemoryRecord>& GetEpisodicMemories() const { return EpisodicMemories; }
	const TArray<FCWNPCMemoryRecord>& GetSemanticMemories() const { return SemanticMemories; }

	int32 GetWorkingMemoryCount() const { return WorkingMemories.Num(); }
	int32 GetEpisodicMemoryCount() const { return EpisodicMemories.Num(); }
	int32 GetSemanticMemoryCount() const { return SemanticMemories.Num(); }

private:
	FName ResolveOwnerNPCID() const;
	double ResolveCurrentGameHours(double OverrideHours) const;
	int64 ResolveCurrentWorldSeqID(const UCWWorldSimulation* Sim) const;
	UCWWorldSimulation* ResolveWorldSimulation(UCWWorldSimulation* ExplicitSim) const;
	FName EnsureUniqueMemoryID(FName CandidateID, FName NPCID, int64 SeqID);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Memory", meta = (AllowPrivateAccess = "true"))
	TArray<FCWNPCMemoryRecord> WorkingMemories;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Memory", meta = (AllowPrivateAccess = "true"))
	TArray<FCWNPCMemoryRecord> EpisodicMemories;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Memory", meta = (AllowPrivateAccess = "true"))
	TArray<FCWNPCMemoryRecord> SemanticMemories;

	int32 LocalMemorySerial = 0;
};
