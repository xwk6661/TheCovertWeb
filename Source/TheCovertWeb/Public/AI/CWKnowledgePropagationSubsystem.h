// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "AI/CWCognitiveTypes.h"
#include "Core/CWTypes.h"
#include "CWKnowledgePropagationSubsystem.generated.h"

class UCWWorldSimulation;
class ACWNPCCharacter;

/**
 * @struct FCWWitnessMemory
 * @brief 目击证人脑中尚未传达或已存档的世界事件刺激记录
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWWitnessMemory
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FName WitnessNPCID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FGameplayTag EventTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FName InstigatorID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FName TargetID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FVector EventLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	float WitnessedWorldTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FName SuggestedBeliefKey = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FString SuggestedBeliefValue;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	FCWStructuredPredicate WitnessPredicate;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Knowledge")
	bool bDispatchedReport = false;
};

/**
 * @class UCWKnowledgePropagationSubsystem
 * @brief 通用目击者 -> 线人通报 -> 权威节点认知写入事件传播总线 (Layer 3)
 *
 * 脱离具体剧情写死的生态因果总线：
 * 1. 自动订阅单写者 UCWWorldSimulation::OnWorldEventEmitted 广播；
 * 2. 通过空间视锥感知筛选周围活体目击 NPC，生成 FCWWitnessMemory；
 * 3. 为非执法目击者自动派发 ECWAIPackageType::ReportEvent 行为包，携目击事实步向最近守卫/权威节点传达；
 * 4. 所有目标认知键 (NPCBeliefs) 均严格通过 UCWWorldSimulation::SetNPCBelief 写回真理源。
 */
UCLASS()
class THECOVERTWEB_API UCWKnowledgePropagationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** @brief 显式绑定到世界仿真器多播总线（幂等安全） */
	UFUNCTION(BlueprintCallable, Category = "CW|Knowledge")
	void BindToWorldSimulation(UCWWorldSimulation* Simulation);

	/** @brief [v2] 统一传闻与流言策略分发入口（收口原散落的 DispatchRumorWithPolicy） */
	UFUNCTION(BlueprintCallable, Category = "CW|Knowledge")
	bool DispatchRumorWithPolicy(
		FName SpeakerNPCID,
		FName ListenerNPCID,
		FName BeliefKey,
		ECWRumorStrategy Policy,
		const FString& DistortedClaimValue = TEXT(""));

	/** @brief [v2] 主动推进时间差目击传播队列（由周期 Ticker 或测试触发） */
	UFUNCTION(BlueprintCallable, Category = "CW|Knowledge")
	int32 TickDelayedWitnessReports(double ExplicitWorldTime = -1.0, FName ExplicitPlayerZone = NAME_None);

	/**
	 * @brief [v2] 统一里程碑事件社交传播入口（收口已退役的 CWNPCStrategyServiceRipple）
	 * @details 单向无重入地向当事方、同阵营近邻与非敌对 1 跳熟人写入局部认知，并按需置脏微树与配置正向主动赠礼。
	 */
	bool PropagateWorldMilestoneEvent(
		FName EventKey,
		const FString& EventCategory,
		const FString& EventSummary,
		FName PrimaryNPCID,
		const TArray<FName>& HintInvolvedNPCs,
		FName RelatedQuestID = NAME_None,
		bool bAllowPositiveRewards = true,
		bool bHasEventLocation = false,
		const FVector& EventLocation = FVector::ZeroVector);

	/** @brief 查询指定里程碑事件是否已由统一传播总线完成扩散 */
	UFUNCTION(BlueprintPure, Category = "CW|Knowledge")
	bool HasPropagatedMilestone(FName EventKey) const;

	/** @brief 新开局/换场景时重置里程碑传播去重集 */
	void ClearSessionMilestoneState();

	/** @brief 手动或测试直接注入一条目击记忆并调度最近的线人向权威节点通报 */
	UFUNCTION(BlueprintCallable, Category = "CW|Knowledge")
	bool RecordWitnessedStimulus(
		FName WitnessNPCID,
		FGameplayTag EventTag,
		FName InstigatorID,
		FName TargetID,
		const FVector& EventLocation,
		FName BeliefKey,
		const FString& BeliefValue,
		FName ExplicitAuthorityNPCID = NAME_None);

	/** @brief 查询指定证人是否已目击特定事件标签 */
	UFUNCTION(BlueprintPure, Category = "CW|Knowledge")
	bool HasWitnessedEvent(FName WitnessNPCID, FGameplayTag EventTag) const;

	/** @brief 获取累计捕获的目击记忆数量 */
	UFUNCTION(BlueprintPure, Category = "CW|Knowledge")
	int32 GetWitnessMemoryCount() const { return WitnessMemories.Num(); }

	/** @brief 获取因 RumorPolicy=Withhold 被压制的上报次数 */
	UFUNCTION(BlueprintPure, Category = "CW|Knowledge")
	int32 GetWithheldReportCount() const { return WithheldReportCount; }

	/** @brief 获取因 RumorPolicy=Distort 生成的扭曲通报次数 */
	UFUNCTION(BlueprintPure, Category = "CW|Knowledge")
	int32 GetDistortedRumorCount() const { return DistortedRumorCount; }

	/** @brief 获取成功写入的单跳社交转述条数 */
	UFUNCTION(BlueprintPure, Category = "CW|Knowledge")
	int32 GetSocialPropagationCount() const { return SocialPropagationCount; }

	/** @brief 寻找距离指定位置最近的存活守卫/权威执法节点 NPC */
	ACWNPCCharacter* FindNearestAuthorityNPC(const FVector& NearLocation, FName ExcludeNPCID = NAME_None, FName PreferredID = NAME_None) const;

	/** @brief 判定 NPC 是否具备权威/执法身份 */
	static bool IsAuthorityNPC(const ACWNPCCharacter* NPC);

	/**
	 * @brief [R5] 目击信念键解析（纯函数，无副作用）
	 *
	 * 结构化归因契约：身份未识别但有派系归因时产出 `...Unknown@Faction.X`，
	 * 供派系路由与回归断言共用同一口径。
	 */
	void ResolveDefaultBeliefForEvent(const FCWWorldEvent& Event, FName& OutBeliefKey, FString& OutBeliefValue) const;

	/** @brief [R5] 目击谓词解析（纯静态）：未识别施害者时 Subject 落到派系实体 */
	static FCWStructuredPredicate ResolveDefaultPredicateForEvent(const FCWWorldEvent& Event, FName BeliefKey);

protected:
	UFUNCTION()
	void HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent);

private:
	/**
	 * @note [P2-5] 本数组**不是**记忆权威账本，只是「同证人同事件 15s 去重 + 权威通报派发」的瞬态缓存；
	 * 目击记忆的真实落账走 UCWNPCMemoryComponent::RecordEpisodicMemory → WorldState NPCMemoryBanks（单写者）。
	 * 因此无需按影子结构退役，仅保留派发簿记职责。
	 */
	UPROPERTY()
	TArray<FCWWitnessMemory> WitnessMemories;

	UPROPERTY()
	TWeakObjectPtr<UCWWorldSimulation> BoundSimulation;

	bool IsPropagatableEventTag(const FGameplayTag& EventTag) const;
	FVector ResolveEventWorldLocation(const FCWWorldEvent& Event) const;
	ACWNPCCharacter* FindNPCByID(FName TargetNPCID) const;

	/** @brief 在 300~500cm 内执行受策略约束的单跳同派系/中立转述（空间网格查询，无全图扫描） */
	void TrySocialPropagation(ACWNPCCharacter* Witness, FName BeliefKey, ECWRumorStrategy Policy);

	int32 WithheldReportCount = 0;
	int32 DistortedRumorCount = 0;
	int32 SocialPropagationCount = 0;

	/** @brief 同一发送者的社交转述冷却，避免短时间刷屏 */
	TMap<FName, float> LastSocialPropagationTime;

	/** @brief [v2] 延迟目击通报队列定时冲刷句柄（2.0s 周期，Deinitialize 时清理） */
	FTSTicker::FDelegateHandle DelayedReportTickerHandle;

	/** @brief [v2] 已由统一传播总线完成的里程碑事件去重键 */
	TSet<FName> PropagatedMilestoneKeys;
};
