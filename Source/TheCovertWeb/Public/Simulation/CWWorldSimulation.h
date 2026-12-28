// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Core/CWTypes.h"
#include "Simulation/CWWorldState.h"
#include "CWWorldSimulation.generated.h"

/** 世界事件派发动态多播委托签名 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWorldEventEmittedSignature, const FCWWorldEvent&, EmittedEvent);

/**
 * UCWWorldSimulation
 * 世界仿真唯一的权威单写者（Authoritative Single-Writer）。
 * 
 * 架构契约：
 * 1. 任何涉及物品流转、犯罪悬赏、生命扣减、世界事实沉淀与任务状态跃迁的写操作，
 *    必须且只能通过本类提供的事务接口执行；
 * 2. 严禁外部系统越过本类直写 UCWWorldState；
 * 3. 每一个成功执行的事务均会向全局广播不可变 FCWWorldEvent 事件并登记入审计日志。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWWorldSimulation : public UObject
{
	GENERATED_BODY()

public:
	UCWWorldSimulation();

	/** 指向底层唯一的权威世界状态真理源实体 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Simulation")
	UCWWorldState* AuthoritativeState;

	/** 世界事件广播分发器 (供任务系统、UI 通知、NPC 行为树监听) */
	UPROPERTY(BlueprintAssignable, Category = "Simulation|Events")
	FOnWorldEventEmittedSignature OnWorldEventEmitted;

	/** 初始化单写者并绑定权威状态实体 */
	void Initialize(UCWWorldState* InState);

	/**
	 * 单写者原子物品转移事务
	 * @param SourceContainerID  源容器 ID (如 "Ground", "Container_Chest", "Player_Inventory")
	 * @param DestContainerID    目标容器 ID
	 * @param ItemID             转移的物品 ID
	 * @param Quantity           转移数量
	 * @param bWitnessPresent    现场是否有守卫或目击者 (若为盗窃他人财物且有目击者，自动追加悬赏并广播犯罪事件)
	 * @param ActorID            操作者实体 ID (如 "Player")
	 * @return 转移成功返回 true；若源容器库存不足则回滚返回 false
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	bool MoveItem(FName SourceContainerID, FName DestContainerID, FName ItemID, int32 Quantity, bool bWitnessPresent = false, FName ActorID = NAME_None, bool bAuthorizedTransfer = false);

	/**
	 * 向指定容器直接注入物品堆叠 (支持同属性堆叠合并)
	 * @param ContainerID 目标容器 ID
	 * @param NewStack    新增的物品堆叠数据
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	void AddItemStack(FName ContainerID, const FCWItemStack& NewStack);

	/**
	 * 单写者原子物品消耗/移除事务
	 * @param ContainerID 目标容器 ID (如 "Player_Inventory")
	 * @param ItemID      消耗的物品 ID (如 "Item_Potion_Health")
	 * @param Quantity    消耗数量
	 * @return 成功消耗扣除返回 true；若余量不足则回滚返回 false
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	bool RemoveItemStack(FName ContainerID, FName ItemID, int32 Quantity, bool bStolenOnly = false);

	/**
	 * 向全局事实库注册一条新的既定因果事实
	 * @param Fact 事实条目数据 (发射 Cat.Fact.WorldAction 事件)
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	void AddGlobalFact(const FCWSemanticEntry& Fact);

	/**
	 * Step 2: 单写者写入客观真值隔离层 WorldTruth（不自动同步给未目击 NPC）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|DualLayer")
	void SetWorldTruth(FName TruthKey, const FString& Value);

	/**
	 * v3.0+: 单写者写入指定 NPC 的严格隔离局部认知切片 (NPCID -> FCWBeliefEntry)
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|DualLayer")
	void SetIsolatedNPCBelief(
		FName NPCID,
		FName BeliefKey,
		const FString& Value,
		float Confidence = 1.0f,
		ECWBeliefSource Source = ECWBeliefSource::DirectWitness,
		FName SourceActorID = NAME_None);

	/**
	 * [v2] 单写者写入或更新独立玩家认知切片（首次写入锁定 FirstAcquiredSeqID，后续更新不刷屏）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|PlayerKnowledge")
	bool UpsertPlayerKnowledge(
		FName FactKey,
		const FString& Summary,
		ECWBeliefSource SourceType,
		FName SourceEntityID,
		const TArray<FName>& AnchorEntityIDs,
		ECWPlayerKnowledgeState State = ECWPlayerKnowledgeState::Active);

	/**
	 * [v2] 单写者更新玩家认知条目生命周期状态（Active -> Resolved ✓ / Invalidated ✕）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|PlayerKnowledge")
	bool SetPlayerKnowledgeState(FName FactKey, ECWPlayerKnowledgeState NewState);

	/**
	 * [v2] 登记一条时间差目击传播记录（目击者须存活；未到期前击杀目击者可截断）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Propagation")
	bool EnqueuePendingWitnessReport(const FCWPendingWitnessReport& Report);

	/**
	 * [v2] 目击者身亡/失能时取消其尚未送达的延迟通报（绝不撤销已正式提交的认知事实）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Propagation")
	int32 CancelPendingWitnessReportsByWitness(FName WitnessNPCID);

	/**
	 * [v2] 推进时间差目击传播队列：到期或玩家离开事发区时正式提交至目标 NPC 局部认知账本
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Propagation")
	int32 FlushDueWitnessReports(double CurrentWorldTime, FName PlayerCurrentZoneID = NAME_None, bool bAccelerateOnZoneExit = false);

	/**
	 * WP-06: 单写者覆写/同步指定 NPC 的三层记忆账本（供存档与 CWNPCMemoryComponent 持久化使用）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Memory")
	void UpsertNPCMemoryBank(FName NPCID, const FCWNPCMemoryBankSnapshot& Snapshot);

	/**
	 * v4.1: 单写者修改玩家对某派系声望 [-100, +100]
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Faction")
	int32 ModifyFactionReputation(FName FactionID, int32 Delta);

	/**
	 * v4.1: 单写者修改派系间双向关系 [-100, +100]
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Faction")
	int32 ModifyFactionRelation(FName FactionA, FName FactionB, int32 Delta);

	/**
	 * v4.1: 单写者设置区域控制派系
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Zone")
	void SetZoneControl(FName ZoneID, FName ControllingFactionID);

	/**
	 * v4.1: 单写者设置区域警戒状态标签
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Zone")
	void SetZoneAlertState(FName ZoneID, FName AlertStateTag);

	/**
	 * v4.1: 单写者设置区域状态标志（仅限封闭白名单键集）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Zone")
	bool SetZoneFlag(FName ZoneID, FName FlagKey, const FString& Value);

	/**
	 * v4.1: 单写者设置实体运行态标志（如 Arrested / Escorted / Sabotaged）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Entity")
	void SetEntityStateFlag(FName EntityID, FName StateKey, const FString& Value);

	/**
	 * v4.1: 单写者记录技能检定结果
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|SkillCheck")
	void RecordSkillCheckResult(FName CheckID, FName InstigatorID, bool bPassed);

	/**
	 * v4.1: 唯一允许修改 WorldState::QuestWebLedger 的原子批处理提交接口
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Quest")
	bool CommitQuestMutationBatch(const FCWQuestMutationBatch& ApprovedBatch);

	/**
	 * 同帧多任务两阶段原子提交：先写完所有任务状态并统一递增 QuestEpoch，再广播 Act.Quest.Mutated，
	 * 避免同一轮评估内先解决任务的因果扩散被后续同时解决的任务签名漂移作废。
	 */
	bool CommitQuestMutationBatches(const TArray<FCWQuestMutationBatch>& ApprovedBatches);

	/**
	 * v4.1: 单写者初始化或覆写任务运行态条目（供内容包装配使用）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Quest")
	void UpsertQuestRuntimeState(const FCWQuestRuntimeState& QuestState);

	/**
	 * 单写者清空并重置世界状态 (用于关卡初始化或无头固件复位)
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Lifecycle")
	void ResetWorldState();

	/**
	 * 单写者设置世界随机种子
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Lifecycle")
	void SetSaveGameSeed(int64 NewSeed);

	/**
	 * 单写者确保指定容器存在
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Containers")
	void EnsureContainerExists(FName ContainerID);

	/**
	 * 单写者清空指定容器堆叠
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Containers")
	void ClearContainer(FName ContainerID);

	/**
	 * 单写者替换指定容器全部堆叠（如初始化 NPC 口袋或尸体容器）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Containers")
	void SetContainerStacks(FName ContainerID, const TArray<FCWItemStack>& InStacks);

	/**
	 * 单写者无损转移容器全部物品（如 NPC 阵亡后随身口袋继承到尸体容器）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Containers")
	bool TransferAllContainerItems(FName SourceContainerID, FName DestContainerID, bool bClearSource = true);

	/**
	 * 单写者将实体直接标记为阵亡
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Combat")
	void MarkEntityDead(FName TargetID, FName KillerID = NAME_None);

	/**
	 * 单写者登记或更新 Actor 增量位姿记录
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Persistence")
	void UpsertActorDelta(const FCWActorDeltaRecord& DeltaRecord);

	/**
	 * Step 2: 单写者修改实体双向关系矩阵 [-100, +100]（发射 Act.Relation.Modified 事件）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|DualLayer")
	int32 ModifyRelation(FName SubjectID, FName TargetID, int32 DeltaOrAbsolute, bool bIsAbsolute = false);

	/**
	 * Step 2: 单写者背身反向塞物栽赃（MoveItem 逆向扩展，置 bIsPlanted=true 并写入 Truth.ItemPlanted.*）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	bool PlantItem(FName SourceContainerID, FName TargetNPCID, FName ItemID, int32 Quantity = 1, FName ActorID = TEXT("Player"), bool bWitnessPresent = false);

	/**
	 * 单写者物理销毁关键道具并写入客观真值（如 Truth.Destroyed.<ItemID> = true）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	bool DestroyItemWithTruth(FName ContainerID, FName ItemID, int32 Quantity, FName TruthFlagKey, FName ActorID = TEXT("Player"));

	/**
	 * 为指定实体增加全域通缉悬赏金额
	 * @param EntityID    受罚实体 ID (如 "Player")
	 * @param BountyDelta 增加的悬赏金额
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	void AddBounty(FName EntityID, int32 BountyDelta);

	/**
	 * 撤销/清空指定实体的全域通缉悬赏 (如在黑市销赃成功或向守卫缴清罚金后)
	 * @param EntityID 赦免实体 ID (如 "Player")
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Actions")
	void ClearBounty(FName EntityID);

	/**
	 * 单写者权威伤害与生死裁决结算
	 * @param AttackerID      攻击者 ID
	 * @param TargetID        受创受害者 ID
	 * @param DamageAmount    基础伤害数值
	 * @param DamageTypeTag   伤害类型标签 (如 Damage.Type.Physical.Melee)
	 * @param bOutKilled      [输出] 目标是否在此次攻击中被斩杀
	 * @return 成功施加伤害返回 true
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Combat")
	bool ApplyDamage(FName AttackerID, FName TargetID, float DamageAmount, FGameplayTag DamageTypeTag, bool& bOutKilled);

	/**
	 * 单写者同步实体生命值（用于角色初始化、复活或读档还原）
	 * @param TargetID   实体 ID（玩家为 "Player"，NPC 为 NPCID）
	 * @param NewHealth  目标生命值（> 0 时同步移出死亡名单）
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Combat")
	void SyncEntityHealth(FName TargetID, float NewHealth);

	/**
	 * 单写者权威生命恢复事务（治疗药剂 / 恢复效果专用）
	 * @param TargetID     实体 ID
	 * @param HealAmount   恢复量（需 > 0）
	 * @param MaxHealth    目标最大生命上限
	 * @param OutNewHealth 恢复后的权威生命值
	 * @return 恢复成功返回 true；目标已阵亡或状态无效返回 false
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Combat")
	bool HealEntity(FName TargetID, float HealAmount, float MaxHealth, float& OutNewHealth);

	/**
	 * 将世界增量状态导出为 JSON 字符串 (供老滚式增量存档使用)
	 * @param OutJsonString [输出] 序列化后的 JSON 文本
	 * @return 导出成功返回 true
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Persistence")
	bool ExportDeltaSave(FString& OutJsonString) const;

	/**
	 * 从 JSON 字符串增量还原世界状态 (供读档与场景重置使用)
	 * @param InJsonString 输入的增量 JSON 文本
	 * @return 恢复成功返回 true
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Persistence")
	bool ImportDeltaSave(const FString& InJsonString);

	/**
	 * 发射不可变全局因果世界事件
	 * @param EventTag     事件标签 (如 Act.Item.Transferred, Act.Gate.Open)
	 * @param InstigatorID 发起者 ID
	 * @param TargetID     受体 ID
	 * @param PayloadJSON  附加结构化 JSON 负载字符串
	 * @return 生成的不可变世界事件对象
	 */
	/**
	 * @brief 发射一条不可变世界事件
	 * @param bInstigatorUnidentified [P2-5] 施害者身份未识别（目击者只见「一名穿制服的人」等遮蔽场景）
	 * @param FactionInstigator      [P2-5] 派系级归因，bInstigatorUnidentified 为真时写入事件供派系路由
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Events")
	FCWWorldEvent EmitEvent(
		FGameplayTag EventTag,
		FName InstigatorID,
		FName TargetID,
		const FString& PayloadJSON = TEXT("{}"),
		bool bInstigatorUnidentified = false,
		FName FactionInstigator = NAME_None);

	/**
	 * @brief [v2] 发射带可见度分类与现场目击者名单的不可变世界事件
	 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Events")
	FCWWorldEvent EmitEventWithWitnesses(
		FGameplayTag EventTag,
		FName InstigatorID,
		FName TargetID,
		const FString& PayloadJSON,
		ECWEventVisibility Visibility,
		const TArray<FName>& WitnessNPCIDs,
		bool bInstigatorUnidentified = false,
		FName FactionInstigator = NAME_None);


	// -----------------------------------------------------------------------
	// 容器驱动的商店 / 交易 / 以物易物系统 (FNV/Skyrim 风格单写者结算)
	// -----------------------------------------------------------------------

	/** 判断指定 NPC 是否属于黑市/销赃/暗渡类商人（允许通缉期交易与收赃） */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Barter")
	bool IsOutlawOrFenceMerchant(FName MerchantNPCID) const;

	/** 检查指定 NPC 当前是否允许与玩家开启交易面板 */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Barter")
	bool CanMerchantTradeWithPlayer(FName MerchantNPCID, FString& OutRejectReason) const;

	/** 检查指定商人是否愿意收购指定物品（拦截银币本身及守法商贩拒收赃物/违禁品） */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Barter")
	bool CanMerchantBuyItem(FName MerchantNPCID, FName ItemID, bool bItemIsStolen, FString& OutRejectReason) const;

	/** 获取商人当前可出售的指定物品数量（排除玩家栽赃堆，未标价的 KeyItem 不进入普通货架） */
	UFUNCTION(BlueprintPure, Category = "Simulation|Barter")
	int32 GetMerchantStockCount(FName MerchantNPCID, FName ItemID) const;

	/** 计算单件物品在当前议价技能与好感度下的实时买入/卖出单价（严格保证卖出价 < 买入价防刷钱） */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Barter")
	int32 CalculateBarterUnitPrice(FName MerchantNPCID, FName ItemID, bool bPlayerBuying, int32 PlayerBarterSkill = 20) const;

	/** 预演以物易物购物车报价，返回差额、双方银币与可成交状态（零状态写入） */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Barter")
	FCWBarterQuote EvaluateBarterOffer(
		FName MerchantNPCID,
		const TArray<FCWBarterLineItem>& BuyFromMerchant,
		const TArray<FCWBarterLineItem>& SellToMerchant,
		int32 PlayerBarterSkill = 20) const;

	/** 原子执行商店/以物易物结算（校验失败时零写入；成功时同步转移物品、差额银币、交易事实与事件） */
	UFUNCTION(BlueprintCallable, Category = "Simulation|Barter")
	FCWBarterTransactionResult ExecuteBarterTransaction(
		FName MerchantNPCID,
		const TArray<FCWBarterLineItem>& BuyFromMerchant,
		const TArray<FCWBarterLineItem>& SellToMerchant,
		int32 PlayerBarterSkill = 20);

private:
	static constexpr int32 MaxEventEmitDepth = 16;
	int32 EventEmitDepth = 0;
};
