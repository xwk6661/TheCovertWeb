// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Core/CWTypes.h"
#include "AI/CWAIPackageTypes.h"
#include "AI/CWHTNTypes.h"
#include "Combat/CWCombatTypes.h"
#include "Interaction/CWSmartObjectRegistrySubsystem.h"
#include "CWAIController.generated.h"

class ACWNPCCharacter;
class UCWNPCAIDataAsset;
class UBehaviorTreeComponent;
class UBlackboardComponent;

/** @brief 警觉层级变更广播委托 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCWAlertLevelChanged, ECWAlertLevel, OldLevel, ECWAlertLevel, NewLevel);

/** @brief 行为包切换广播委托 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCWAIPackageChanged, const FCWAIPackage&, OldPackage, const FCWAIPackage&, NewPackage);

/** @brief 行为细分动作状态切换广播委托 (面向扩展与动画/音效/任务挂接) */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCWAIActionStateChanged, ECWAIActionState, OldState, ECWAIActionState, NewState);

/** @brief 战斗锁定目标变更广播委托 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCWCombatTargetChanged, AActor*, NewTarget);

/** @brief WP-07 行为包完成/失败/中止多播通知 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnCWPackageCompletedSignature, FName /*PackageName*/, FName /*LinkedHTNPlanID*/, ECWPackageCompletionStatus /*Status*/);

/**
 * @class ACWAIController
 * @brief 因果世界通用 NPC AI 控制器 (Elder Scrolls Style AI Controller)
 *
 * 核心架构特色：
 * 1. 行为包优先级抢占调度 (AI Package Priority Stack):
 *    支持高优先级行为包（交涉对话 200 > 战斗/逃跑 100/80 > 侦察 50 > 寒暄注视 30 > 常态日常 10）
 *    对低优先级日常包进行无缝抢占，并在高阶事件结束后优雅退回原常态作息。
 * 2. 空间感知与动态反馈:
 *    感知玩家进入注视半径并转身瞩目；近距寒暄播报；察觉潜行声响/可疑异动转入探查；
 *    目击犯罪或遭受攻击根据胆量特质（Brave vs Craven）决策近战迎击或惊恐逃亡。
 * 3. 策划数据解耦:
 *    既支持直接读取 UCWNPCAIDataAsset 数据资产驱动，也支持关卡设计人员在实例细节面板
 *    InlineAIPackages 自定义覆盖，无需改动任何 C++ 代码。
 * 4. 双模运行能力:
 *    具备原生 UE5 行为树 (BehaviorTree & Blackboard) 接口，同时内置全确定性 C++ 步进回退机制，
 *    在无图形界面的自动化回归测试 (-nullrhi -aiwbench) 下 100% 稳定运行。
 * 5. 模块化动作处理器架构 (Extensible Action Architecture):
 *    各类行为包（巡逻、漫步、哨戒、侦察、战斗、逃跑、交涉、屈服）采用独立处理器方法隔离，
 *    提供委托事件，便于后续拓展弓箭远程、魔法吟唱、受击硬直与复杂战术走位。
 */
UCLASS()
class THECOVERTWEB_API ACWAIController : public AAIController
{
	GENERATED_BODY()

	friend class UCWAIPackageExecutor;
	friend class UCWAICombatTactics;

public:
	ACWAIController();

	// ==========================================
	// 组件与数据配置
	// ==========================================

	/** @brief 行为树组件实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI")
	TObjectPtr<UBehaviorTreeComponent> BehaviorTreeComponent;

	/** @brief 黑板组件实例 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI")
	TObjectPtr<UBlackboardComponent> BlackboardComponent;

	/** @brief 当前 NPC 绑定的 AI 配置数据资产（若有） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|AI")
	TObjectPtr<UCWNPCAIDataAsset> AIDataAsset;

	/**
	 * @brief 双模调度互斥开关：
	 * - false（默认，无活跃 BehaviorTree 运行时）：由 ACWAIController::Tick 单点驱动感知与行为包；
	 * - true（或检测到 BehaviorTreeComponent->IsRunning()）：交由原生 BT 服务与 BTTask_CWExecutePackage 驱动，Tick 自动退让避免双重调用。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|AI")
	bool bDrivePackagesFromBehaviorTree = false;

	// ==========================================
	// 行为包堆栈与状态机
	// ==========================================

	/** @brief 注册的所有可用行为包列表 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Packages")
	TArray<FCWAIPackage> RegisteredPackages;

	/** @brief 当前正在执行的行为包 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Packages")
	FCWAIPackage CurrentPackage;

	/** @brief 当前是否有活跃行为包 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Packages")
	bool bHasActivePackage = false;

	/** @brief 当前细分动作执行状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|State")
	ECWAIActionState CurrentActionState = ECWAIActionState::Idle;

	/** @brief 当前巡逻路点索引 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Patrol")
	int32 CurrentWaypointIndex = 0;

	/** @brief 巡逻往返方向 (1=递增, -1=递减，PingPong 模式专用) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Patrol")
	int32 PatrolDirection = 1;

	/** @brief 当前移动目标世界坐标 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Locomotion")
	FVector CurrentDestination = FVector::ZeroVector;

	/** @brief 当前是否正在到站驻留等待中 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Timing")
	bool bIsDwelling = false;

	/** @brief 当前到站驻留计时器（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Timing")
	float CurrentDwellTimer = 0.0f;

	/** @brief 本次驻留设定的总时长（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Timing")
	float CurrentDwellDuration = 0.0f;

	// ==========================================
	// 感知与警觉状态
	// ==========================================

	/** @brief 当前警觉层级 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Alert")
	ECWAlertLevel AlertLevel = ECWAlertLevel::Normal;

	/** @brief 可疑探查的目标世界坐标 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Alert")
	FVector SuspiciousInvestigationLocation = FVector::ZeroVector;

	/** @brief 探查停留倒计时（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Alert")
	float InvestigationTimer = 0.0f;

	/** @brief 探查左右四顾扫视计时器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Alert")
	float InvestigationScanTimer = 0.0f;

	/** @brief 寒暄问候冷却计时器（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Perception")
	float GreetingCooldownTimer = 0.0f;

	/** @brief 锁定的威胁或攻击者 Actor */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	TWeakObjectPtr<AActor> ThreatActor;

	/** @brief 类魂战术战斗：行为与招式冷却计时器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float CombatActionCooldown = 0.0f;

	/** @brief 类魂战术战斗：环绕步方向 (1=顺时针/向右, -1=逆时针/向左) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	int32 StrafeDirection = 1;

	/** @brief 类魂战术战斗：环绕方向随机切换倒计时 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float StrafeDirectionTimer = 2.5f;

	/** @brief 类魂战术战斗：招式后撤拉扯倒计时 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float CombatRetreatTimer = 0.0f;

	/** @brief 类魂战术战斗：当前是否处于后撤拉扯调息状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	bool bIsCombatRetreating = false;

	/** @brief 类魂战术战斗：本轮轻击计划连招段数 (1~3) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	int32 PlannedComboHits = 1;

	/** @brief 类魂战术战斗：当前连招已执行段数 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	int32 CurrentComboStep = 0;

	/** @brief 类魂战术战斗：即时防御反应判定冷却 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float DefenseReactionCooldown = 0.0f;

	/** @brief 类魂战术战斗：举盾格挡维持计时器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float BlockHoldTimer = 0.0f;

	/** @brief 类魂战术战斗：出招蓄势与前摇起手预警倒计时（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float AttackWindupTimer = 0.0f;

	/** @brief 类魂战术战斗：当前预备释放的攻击类型 (None=非前摇态) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	ECWAttackType PlannedAttackType = ECWAttackType::None;

	/** @brief 类魂战术战斗：巡游对峙中主动举盾警戒倒计时 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Combat")
	float GuardStanceTimer = 0.0f;

	/** @brief 恐慌逃跑持续计时器 (用于判定是否脱战成功) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Flee")
	float FleeTimer = 0.0f;

	/** @brief 恐慌逃跑重寻路冷却 (避免每帧无意义抖动计算) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Flee")
	float FleeRepathCooldown = 0.0f;

	/** @brief 最近一次触发播报的台词 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|Dialogue")
	FText LastEmittedBark;

	// ==========================================
	// 动态事件委托广播 (面向外部系统扩展)
	// ==========================================

	/** @brief 警觉层级变更事件 */
	UPROPERTY(BlueprintAssignable, Category = "CW|AI|Events")
	FOnCWAlertLevelChanged OnAlertLevelChanged;

	/** @brief 行为包切换事件 */
	UPROPERTY(BlueprintAssignable, Category = "CW|AI|Events")
	FOnCWAIPackageChanged OnPackageChanged;

	/** @brief 细分动作状态切换事件 */
	UPROPERTY(BlueprintAssignable, Category = "CW|AI|Events")
	FOnCWAIActionStateChanged OnActionStateChanged;

	/** @brief 战斗锁定目标变更事件 */
	UPROPERTY(BlueprintAssignable, Category = "CW|AI|Events")
	FOnCWCombatTargetChanged OnCombatTargetChanged;

	// ==========================================
	// 生命周期与核心方法
	// ==========================================

	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void Tick(float DeltaTime) override;

	/**
	 * @brief 注册/更新行为包列表
	 * @param InPackages 行为包数组
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI")
	void RegisterPackages(const TArray<FCWAIPackage>& InPackages);

	/** @brief 评估并抢占行为包堆栈 (Package Priority Evaluator)
	 * 根据当前环境标签、生命值、警觉层级、昼夜时钟与 Trait Utility 效用分值选择最优 Package
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI")
	void EvaluateActivePackage();

	/** @brief 汇总用于 TagQuery 评估的上下文标签容器（特质、阵营、时段、警觉度） */
	UFUNCTION(BlueprintPure, Category = "CW|AI")
	FGameplayTagContainer BuildEvaluationTagContainer() const;

	/** @brief 评估候选行为包是否满足条件并返回综合效用分值（不可用返回 INDEX_NONE） */
	int32 ComputePackageUtilityScore(const FCWAIPackage& CandidatePackage, const FGameplayTagContainer& ContextTags) const;

	/** @brief 动态注入或替换临时行为包（供事件通报与领地警戒使用） */
	UFUNCTION(BlueprintCallable, Category = "CW|AI")
	void EnqueueDynamicPackage(const FCWAIPackage& DynamicPackage);

	/** @brief 按行为包名移除动态派发包 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI")
	void RemoveRegisteredPackageByName(FName PackageName);

	/** @brief WP-07 叶子行为包完成/失败/中止统一通知 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI")
	void NotifyPackageFinished(FName PackageName, ECWPackageCompletionStatus Status);

	FOnCWPackageCompletedSignature OnPackageCompleted;

	/** @brief 释放当前占据的 SmartObject 工位预约 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|SmartObject")
	void ReleaseActiveSmartObjectSlot();

	/** @brief 当前占用的工位预约凭据 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|SmartObject")
	FCWSmartObjectReservation ActiveSmartObjectReservation;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|SmartObject")
	FRotator DesiredStationRotation = FRotator::ZeroRotator;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|SmartObject")
	bool bHasDesiredStationRotation = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|SmartObject")
	float WorkGestureRepeatTimer = 0.0f;

	/** @brief 非语言驱离阶段的当前手势冷却计时 */
	float EscortGestureCooldownTimer = 0.0f;

	/** @brief 情报通报抵达后的停留计时与完成标记 */
	bool bReportDelivered = false;

	/**
	 * @brief 驱动当前行为包位移与逻辑步进 (调度至独立细分处理器)
	 */
	void ExecuteCurrentPackage(float DeltaTime);

	/**
	 * @brief 步进空间感知与玩家动态反馈
	 */
	void TickPerceptionFeedback(float DeltaTime);

	/**
	 * @brief 进阶到下一个巡逻路点 (依据 Loop / PingPong / Random)
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Patrol")
	void AdvancePatrolWaypoint();

	/**
	 * @brief 在漫步半径内选取下一个随机漫步目标点
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Wander")
	void PickNextWanderDestination();

	/**
	 * @brief 触发播报对白台词 (Bark)
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Dialogue")
	void EmitBark(const FText& BarkText);

	/**
	 * @brief 设置细分动作状态并广播
	 */
	void SetActionState(ECWAIActionState NewState);

	/**
	 * @brief 判定遭遇外部威胁时，当前 NPC 是否应当采取恐慌逃窜决策 (Flee)
	 * 守卫阵营 (Faction.Guard) 或具有 Trait.Brave 的角色拔刀战斗；
	 * 仅平民/胆怯特质角色会恐慌逃跑。
	 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Combat")
	bool ShouldFleeFromThreat(AActor* InThreatActor) const;

	/**
	 * @brief 判定是否由于重伤濒死或极度怯懦而选择妥协求饶 (Yield)
	 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Combat")
	bool ShouldYieldFromThreat(AActor* InThreatActor) const;

	// ==========================================
	// 动态感知与因果事件触发器
	// ==========================================

	/**
	 * @brief 触发起疑声响探查 (如潜行暴露、踩碎陶罐、可疑动静)
	 * @param SuspiciousLocation 声源世界坐标
	 * @param OptionalBark 可选起疑台词
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Alert")
	void TriggerSuspiciousInvestigation(const FVector& SuspiciousLocation, const FText& OptionalBark = FText::GetEmpty());

	/**
	 * @brief 触发敌对战斗迎击 (守卫/勇敢 NPC 目击罪行或遭受攻击)
	 * @param InAttacker 攻击者或罪犯 Actor
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Alert")
	void TriggerHostileCombat(AActor* InAttacker);

	/**
	 * @brief 触发恐慌逃窜 (胆怯 NPC 遭遇威胁或目睹暴行)
	 * @param InThreatActor 威胁源 Actor
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Alert")
	void TriggerFlee(AActor* InThreatActor);

	/**
	 * @brief 触发妥协求饶/让路 (受到威慑或濒死认输)
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Combat")
	void TriggerYield(AActor* InThreatActor);

	/**
	 * @brief 玩家开启对话通知
	 * @param DialoguePartner 玩家 Actor
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Dialogue")
	void NotifyDialogueStarted(AActor* DialoguePartner);

	/**
	 * @brief 对话结束关闭通知
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Dialogue")
	void NotifyDialogueEnded();

	// ==========================================
	// Step 2 Beat 0 沉吟表现与 Two-Beat 两拍实体物理演出
	// ==========================================

	/** @brief 是否处于 Beat 0 思索沉吟期（等待异步语义路由期间） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	bool bIsContemplating = false;

	/** @brief 是否正在执行 Two-Beat（InspectTarget / DispatchMove / EngageHostile） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	bool bTwoBeatActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	ECWTwoBeatActionType TwoBeatVerb = ECWTwoBeatActionType::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	FName TwoBeatTargetID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	FVector TwoBeatDestination = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	float TwoBeatPreferredDistance = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|AI|TwoBeat")
	bool bTwoBeatFaceTarget = true;

	/** @brief 启动 Beat 0 沉吟（0.6s~0.8s 遮掩异步延迟） */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|TwoBeat")
	void StartContemplation(float DurationSeconds = 0.7f);

	/** @brief 结束 Beat 0 沉吟 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|TwoBeat")
	void StopContemplation();

	/** @brief 启动两拍行动：Beat 1 物理走向目标点，抵达后触发 Beat 2 真相结算 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|TwoBeat")
	void StartTwoBeatAction(
		ECWTwoBeatActionType InVerb,
		FName InTargetID,
		const FVector& InDestination,
		float InHoldDurationSeconds = 30.0f,
		FName InPresentationTag = NAME_None,
		float InPreferredDistance = 0.0f,
		bool bInFaceTarget = true);

	FName GetTwoBeatPresentationTag() const { return TwoBeatPresentationTag; }
	float GetTwoBeatHoldRemaining() const { return TwoBeatHoldRemaining; }

	/** @brief 立即完成两拍行动抵达判定与 Beat-2 真相结算（用于无头验证或瞬时抵达边界） */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|TwoBeat")
	void ForceCompleteTwoBeatArrival();

	/**
	 * @brief 设定警觉层级
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Alert")
	void SetAlertLevel(ECWAlertLevel NewLevel);

	/** @brief 获取当前警觉层级 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Alert")
	ECWAlertLevel GetAlertLevel() const { return AlertLevel; }

	/** @brief 获取当前细分动作状态 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|State")
	ECWAIActionState GetActionState() const { return CurrentActionState; }

	/** @brief 获取当前生效的行为包类型 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Packages")
	ECWAIPackageType GetCurrentPackageType() const { return CurrentPackage.PackageType; }

	/** @brief 获取当前生效的行为包详情 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Packages")
	const FCWAIPackage& GetCurrentPackage() const { return CurrentPackage; }

	/** @brief 是否有活跃的行为包 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Packages")
	bool HasActivePackage() const { return bHasActivePackage; }

	/** @brief 当前是否由原生 BehaviorTree 独占驱动感知与行为包步进（与 Tick 严格互斥） */
	UFUNCTION(BlueprintPure, Category = "CW|AI")
	bool IsDrivenByBehaviorTree() const;

	/** @brief 获取最近一次播报台词 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Dialogue")
	FText GetLastEmittedBark() const { return LastEmittedBark; }

	/** @brief 获取被控制的 NPC 角色 */
	UFUNCTION(BlueprintPure, Category = "CW|AI")
	ACWNPCCharacter* GetControlledNPC() const;

	/** @brief 获取当前锁定的威胁目标 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Combat")
	AActor* GetThreatActor() const { return ThreatActor.Get(); }

	/** @brief 当前是否正与玩家处于对话交互中 */
	UFUNCTION(BlueprintPure, Category = "CW|AI|Dialogue")
	bool IsInDialogue() const { return CurrentDialoguePartner.IsValid(); }

	/** @brief WP-09: 根据与玩家距离及交战态更新基于距离的 Tick 降频 (近景1x / 中远景0.2~0.5s) */
	UFUNCTION(BlueprintCallable, Category = "CW|AI|Optimization")
	void UpdateDistanceTickThrottling();

	UFUNCTION(BlueprintPure, Category = "CW|AI|Optimization")
	float GetCurrentAITickInterval() const { return GetActorTickInterval(); }

protected:
	// ==========================================
	// 模块化细分行为包执行器 (Modular Action Handlers)
	// ==========================================

	/** @brief 巡逻包执行 */
	void ExecutePatrolPackage(float DeltaTime);

	/** @brief 区域漫步包执行 */
	void ExecuteWanderPackage(float DeltaTime);

	/** @brief 岗哨哨戒包执行 */
	void ExecuteSentryPackage(float DeltaTime);

	/** @brief 可疑探查包执行 */
	void ExecuteInvestigatePackage(float DeltaTime);

	/** @brief 战术战斗迎击包执行 */
	void ExecuteCombatPackage(float DeltaTime);

	/** @brief 恐慌逃跑包执行 */
	void ExecuteFleePackage(float DeltaTime);

	/** @brief 交涉对话包执行 */
	void ExecuteDialoguePackage(float DeltaTime);

	/** @brief 妥协让路/求饶包执行 */
	void ExecuteYieldPackage(float DeltaTime);

	/** @brief 智能对象工位作息包执行 (Layer 2) */
	void ExecuteWorkStationPackage(float DeltaTime);

	/** @brief 证人目击情报通报执行 (Layer 3) */
	void ExecuteReportEventPackage(float DeltaTime);

	/** @brief 非语言领地威慑与驱离包执行 (Layer 4) */
	void ExecuteTerritoryEscortPackage(float DeltaTime);

	/** @brief 封控守御区域包执行 (WP-07 GuardZone) */
	void ExecuteGuardZonePackage(float DeltaTime);

	/**
	 * @brief 单通道目标移动驱动：优先尝试 NavMesh MoveToLocation 寻路；
	 * 当缺少 NavMesh（如白盒空图或无头测试）时退回单次 AddMovementInput，彻底根除 MoveTo + AddActorWorldOffset + AddMovementInput 三方叠用冲突。
	 */
	void DriveMovementTowards(const FVector& TargetLocation, float AcceptanceRadius, float InputScale = 1.0f, bool bAllowNavMeshPathfinding = true);

	/** @brief 单通道方向移动驱动（用于环绕/拉扯/后撤微调，自动中止冲突路径请求） */
	void DriveMovementAlongDirection(const FVector& WorldDirection, float InputScale = 1.0f);

private:
	/** @brief 当前对话交互对象 */
	TWeakObjectPtr<AActor> CurrentDialoguePartner;

	/** @brief 上一次评估时的警觉层级，用于捕捉状态跳变 */
	ECWAlertLevel PreviousAlertLevel = ECWAlertLevel::Normal;

	/** @brief 帧级去重守卫：防止 BT 任务与 Controller Tick 在同一帧重复步进 */
	uint64 LastPackageExecutedFrame = MAX_uint64;
	uint64 LastPerceptionTickFrame = MAX_uint64;

	/** @brief Step 2 Beat 0 / Two-Beat 内部计时器 */
	float ContemplationRemaining = 0.0f;
	bool bTwoBeatArrived = false;
	float TwoBeatHoldRemaining = 0.0f;
	float TwoBeatElapsed = 0.0f;
	FName TwoBeatPresentationTag = NAME_None;
	float DistanceThrottleSyncTimer = 0.0f;
	float CombatPackageEvalCooldown = 0.0f;

	void TickTwoBeatAction(float DeltaTime);
};
