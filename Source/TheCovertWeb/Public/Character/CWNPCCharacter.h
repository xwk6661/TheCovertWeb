// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/CWTypes.h"
#include "AI/CWAIPackageTypes.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Dialogue/CWTextAssembler.h"
#include "Core/CWContentPackTypes.h"
#include "CWNPCCharacter.generated.h"

class UCWSpecialStatsComponent;
class UCWSmartObjectComponent;
class UStaticMeshComponent;
class UCWDialogueSession;
class UAnimMontage;
class UAnimSequenceBase;
class UCWNPCAIDataAsset;
class ACWAIController;
class UCWCombatComponent;
class UCWWeaponDataAsset;
class UCameraComponent;
class UCWActionRuleSetDataAsset;
class UCWNPCPerceptionComponent;
class UCWTerritoryEscalationComponent;
class UCWNPCCognitiveComponent;
class UCWNPCMemoryComponent;
class UCWNPCPlannerComponent;
class AActor;
struct FCWActionPresentationRow;

/**
 * @enum ECWNPCBehaviorPackage
 * @brief NPC 响应式行为包枚举 (P1-4 UBTPackageDispatcher)
 *
 * 定义 NPC 当前的行为状态机分支，由因果事件或感知刺激驱动切换：
 * - Sentry_Idle: 站岗巡逻，保持警戒注视与对话接待；
 * - Combat_Melee: 近战迎击，向玩家发起移动追击与扇区近战挥砍；
 * - Yield_OpenGate: 妥协放行，收起兵刃向侧方让步并收起路障；
 * - Dead_Ragdoll: 阵亡倒地，生成老滚式搜刮容器 (Corpse Container)。
 */
UENUM(BlueprintType)
enum class ECWNPCBehaviorPackage : uint8
{
	Sentry_Idle       UMETA(DisplayName = "哨卡站岗 (Sentry)"),
	Combat_Melee      UMETA(DisplayName = "近战迎击 (Combat)"),
	Yield_OpenGate    UMETA(DisplayName = "妥协放行 (Yield)"),
	Dead_Ragdoll      UMETA(DisplayName = "阵亡 (Dead)")
};

/**
 * @class ACWNPCCharacter
 * @brief 具身 NPC 角色基类
 *
 * 承担因果世界中全要素智能体功能：
 * 1. 属性特质：集成 UCWSpecialStatsComponent（7 维 SPECIAL、心理特质标签如 Trait.Craven、抗性与生命）；
 * 2. 空间感知：原生 135° 视锥 (8.5m)、360° 听觉圈 (3.5m) 与 WorldStatic 障碍物光线投射遮挡判定；
 * 3. 守卫联防：遭遇攻击时向具有视线感知的同盟守卫广播警报，实现群体协同戒备；
 * 4. 统一语境对话：集成 UCWDialogueSession，实时融合任务钩子、物证出示、情报质询与 SPECIAL 检定；
 * 5. 调试可视化：集成 F3 调试渲染，在视口中绘制 FOV 扇区、听觉环、视线射线与头顶 3D 状态看板。
 */
UCLASS()
class THECOVERTWEB_API ACWNPCCharacter : public ACharacter, public ICWCombatEntityInterface
{
	GENERATED_BODY()

	friend class UCWNPCPerceptionComponent;
	friend class UCWNPCCombatLibrary;

public:
	ACWNPCCharacter();

	/** @brief 类魂战斗组件：负责精力、架势韧性条、攻击前摇与精准判定响应 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	TObjectPtr<UCWCombatComponent> CombatComponent;

	// ==========================================
	// ICWCombatEntityInterface 契约实现
	// ==========================================
	/** @brief 获取战斗组件（指针为空时按组件类回查兜底，防止蓝图 CDO 序列化残留导致战斗静默失效） */
	virtual UCWCombatComponent* GetCombatComponent() const override;
	virtual USceneComponent* GetWeaponMeshComponent() const override;
	virtual TArray<FName> GetWeaponTraceSockets() const override;
	virtual bool CanBeLockedOn() const override { return !IsDead(); }
	virtual FVector GetLockOnTargetLocation() const override;
	virtual void OnPoiseBreak(AActor* Attacker) override;
	virtual void OnParrySuccess(AActor* Attacker) override;
	virtual void OnDeflected(const FVector& HitPoint, const FVector& HitNormal) override;
	virtual bool IsInvulnerable() const override;

	/** @brief 当前生效的行为包 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Behavior")
	ECWNPCBehaviorPackage CurrentBehaviorPackage = ECWNPCBehaviorPackage::Sentry_Idle;

	/** @brief 是否为纯木桩受击傀儡（在竞技场测试中不主动反击或逃跑，仅吸收攻击并展示受击反馈） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	bool bIsTrainingDummy = false;

	/** @brief 初始生成世界坐标（用于妥协放行或脱战时位移复位） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Behavior")
	FVector InitialSpawnLocation = FVector::ZeroVector;

	/** @brief 近战攻击冷却计时器（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Behavior")
	float MeleeAttackCooldown = 0.0f;

	/** @brief 是否已达成妥协放行 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Behavior")
	bool bHasYielded = false;

	/**
	 * @brief 调度切换 NPC 行为包（驱动状态机与姿态材质变换）
	 * @param NewPackage 目标行为包
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Behavior")
	void DispatchBehaviorPackage(ECWNPCBehaviorPackage NewPackage);

	/** @brief 白盒圆柱角色网格组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> AvatarMesh;

	/** @brief 近战武器圆柱网格组件（白盒挥砍与战斗姿态表现） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeleeWeaponMesh;

	/** @brief 骨骼网格体挂接的真实武器网格组件 (与玩家同款) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> EquippedWeaponMesh;

	/** @brief 对话过肩特写摄像机组件 (Dialogue Over-The-Shoulder Camera) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> DialogueCameraComponent;

	/**
	 * @brief 针对当前玩家位置计算并配置过肩特写相机角度与 NPC 瞩目朝向
	 * @param PlayerPawn 发起对话的玩家角色
	 */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void SetupDialogueCameraForPlayer(APawn* PlayerPawn);

	// ==========================================
	// 战斗状态与近战 AI
	// ==========================================

	/** @brief 是否处于战斗激活状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bIsCombatActive = false;

	/** @brief 可选近战攻击动作蒙太奇 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	TObjectPtr<UAnimMontage> AttackMontage;

	/** @brief 是否已阵亡 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bIsDead = false;

	/** @brief 当前锁定的战斗目标 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	TWeakObjectPtr<AActor> CombatTarget;

	/** @brief 是否正处于近战挥砍动画周期中 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bIsNPCAttacking = false;

	/** @brief 近战攻击计时器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	float NPCAttackTimer = 0.0f;

	/** @brief 单次挥砍中是否已对玩家施加伤害 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bDamageDeliveredThisSwing = false;

	/** @brief 攻击蒙太奇使用的 Section 名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	FName AttackSectionName = FName(TEXT("Attack_01"));

	/** @brief 阵亡倒地动画序列（默认 MM_Death_Front_01） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	TObjectPtr<UAnimSequenceBase> DeathAnimSequence;

	/** @brief 受击硬直动画序列（默认 MM_HitReact_Front_Lgt_01） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	TObjectPtr<UAnimSequenceBase> HitReactAnimSequence;

	/** @brief 受创红闪计时器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	float DamageFlashTimer = 0.0f;

	/** @brief 是否已启用官方 Manny 骨骼动画表现 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Animation")
	bool bUseSkeletalAnimation = false;

	/** @brief 本次攻击动画总时长与伤害判定时刻（秒） */
	float NPCAttackDuration = 0.42f;
	float NPCAttackDamageTime = 0.19f;

	/**
	 * @brief 承受外部传入伤害：扣减生命值、触发红闪、广播袭警警报并转入战斗行为包
	 * @param DamageAmount 伤害数值
	 * @param Attacker 攻击者 Actor
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void ReceiveDamage(float DamageAmount, AActor* Attacker, float PoiseDamageOverride = -1.0f);

	/** @brief 默认装备的类魂武器招式数据资产（开箱即用，与玩家同款） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	TObjectPtr<UCWWeaponDataAsset> DefaultMovesetAsset;

	/** @brief 为 NPC 装备指定武器数据资产并同步骨骼网格与招式表 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void EquipWeapon(UCWWeaponDataAsset* WeaponData);

	/** @brief 武器装配回调 */
	UFUNCTION()
	void HandleWeaponEquipped(UCWWeaponDataAsset* WeaponData);

	/** @brief 动态刷新 NPC 移动动画蓝图 (Weapon AnimBP / Unarmed AnimBP) */
	UFUNCTION(BlueprintCallable, Category = "CW|Animation")
	void UpdateLocomotionAnimInstance();

	/** @brief 徒手基础移动动画蓝图类 (ABP_Unarmed) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	TSubclassOf<UAnimInstance> UnarmedAnimBPClass;

	/** @brief 当前已生效的动画蓝图类 */
	UPROPERTY(Transient)
	TSubclassOf<UAnimInstance> CurrentAppliedAnimBPClass;

	/** @brief 触发近战攻击挥砍表现与判定 (由 AIController 或动作系统调用) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	bool TriggerMeleeAttack(AActor* TargetActor);

	/** @brief 请求发动类魂轻攻击连招 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	bool RequestCombatLightAttack();

	/** @brief 请求发动类魂霸体蓄力重击 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	bool RequestCombatHeavyAttack();

	/** @brief 请求发动类魂专属战技 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	bool RequestCombatWeaponArt();

	/** @brief 请求发动类魂无敌帧战术翻滚闪避 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	bool RequestCombatDodge(const FVector& Direction);

	/** @brief 请求举起/放下格挡防御 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void RequestCombatBlock(bool bEnable);

	/** @brief 请求触发类魂极限招架/弹反 (与玩家同款) */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	bool RequestCombatParry();

	/** @brief 当前是否正处于近战攻击挥砍或蒙太奇播放周期中 */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	bool IsAttacking() const;

	/** @brief 执行阵亡逻辑：禁用碰撞、转入横卧姿态并初始化尸体搜刮容器 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void Die();

	/** @brief 复活 NPC 并恢复初始巡逻状态（用于测试回溯） */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void Revive();

	/**
	 * @brief 播放指定的 NPC 社交、任务或工位姿势表演蒙太奇
	 * @param GestureName 手势或工位动作名 (Talking, Head_Nod_Yes, Dismissing_Gesture, Pointing_Gesture, Pain_Gesture, Quick_Formal_Bow, Working_On_Device, Kneeling_Inspecting, Praying, Thinking, Looking_Around, Standing_Arguing, Tender_Placement)
	 * @param PlayRate 播放速率
	 * @param bUpperBodyOnly 是否仅在 UpperBody 半身槽位叠播（使 NPC 边走边打手势）；false 使用 DefaultSlot 全身工位姿
	 * @return 是否成功触发播放
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|NPC|Animation")
	bool PlayGesture(FName GestureName, float PlayRate = 1.0f, bool bUpperBodyOnly = true);

	/** @brief 按语义标签解析 L2 演出库；未命中或无可用动画时返回 false，由调用方回落轻量手势 */
	UFUNCTION(BlueprintCallable, Category = "CW|NPC|Animation")
	bool PlayActionPresentation(FName PresentationTag);
	bool PlayActionPresentationToward(FName PresentationTag, AActor* FaceTarget);
	bool ResolveActionPresentation(FName PresentationTag, FCWActionPresentationRow& OutRow) const;

	/** @brief 获取是否阵亡 */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	bool IsDead() const { return bIsDead; }

	/** @brief 获取是否处于战斗激活状态 */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	bool IsCombatActive() const { return bIsCombatActive; }

	/** @brief 获取非战斗状态下的沉浸生活待机动画 (守卫展示哨兵站姿 MM_Standing_Idle_3，平民返回 nullptr 由 ABP_Unarmed 呈现自然呼吸 MM_Idle) */
	/**
	 * @brief 应用 NPC 视觉档案（骨骼网格 / 白盒占位几何）——由 BeginPlay 自动调用
	 *
	 * 走 UCWProjectSettings::NPCVisualProfile -> DT_NPCVisualProfiles，按 VisualArchetype 解析。
	 */
	void ApplyProjectVisualProfile();

	/** @brief 视觉原型 ID（对应 DT_NPCVisualProfiles 行名；留空/未命中时回落 Default 行） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Visual")
	FName VisualArchetype = FName(TEXT("HumanoidManny"));

	/**
	 * @brief 应用 L1/L2 配置层的角色基础动作集（动画蓝图 / 连招蒙太奇 / 死亡 / 受击 / 默认招式）
	 *
	 * 由 BeginPlay 自动调用；只填充"当前为空"的槽位，蓝图显式覆盖的值优先。
	 */
	void ApplyProjectAnimSet();

	virtual UAnimSequenceBase* GetPeacefulIdleAnimation() const;

	// ==========================================
	// 外观表现
	// ==========================================

	/** @brief NPC 初始默认基础着色（守卫深蓝、商人橙黄等） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Appearance")
	FLinearColor AvatarBaseColor = FLinearColor(0.12f, 0.28f, 0.65f);

	/** @brief 动态设定 NPC 外观着色 */
	UFUNCTION(BlueprintCallable, Category = "CW|Appearance")
	void SetAvatarColor(FLinearColor NewColor);

	/** @brief 触发骨骼与白盒网格的受击/弹反/破防瞬态高光闪烁 */
	UFUNCTION(BlueprintCallable, Category = "CW|Appearance")
	void TriggerBodyVisualFlash(const FLinearColor& FlashColor, float Duration = 0.14f);

	/** @brief 设定或清除敌人出招前摇警示着色（蓄势抬手期间） */
	UFUNCTION(BlueprintCallable, Category = "CW|Appearance")
	void SetBodyTelegraphTint(const FLinearColor& TintColor, bool bEnable);

	/** @brief 缓存的骨骼动态材质实例与原始基色 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BodyFlashMaterials;
	TArray<FLinearColor> BodyFlashBaseTints;
	TArray<FLinearColor> BodyFlashBaseColors;
	TArray<FLinearColor> BodyFlashBaseLogoTints;
	TArray<float> BodyFlashBaseEmissivePowers;
	TArray<uint8> BodyFlashParamMask; // bit0=PaintTint, bit1=BaseColor, bit2=Tint, bit3=LogoTint, bit4=EmissivePower
	bool bBodyFlashMatsInitialized = false;
	bool bHasBodyFlashActive = false;
	FLinearColor ActiveBodyFlashColor = FLinearColor::White;
	float ActiveBodyFlashDuration = 0.14f;
	bool bHasTelegraphTint = false;
	FLinearColor ActiveTelegraphColor = FLinearColor::White;
	float PoiseBreakPulseTime = 0.0f;
	bool bWasPoiseBreakPulsing = false;
	void EnsureBodyFlashMaterials();
	void RestoreBodyBaseMaterials();
	void ApplyBodyBlendColor(const FLinearColor& OverlayColor, float Alpha, float EmissiveBoost = 16.0f);
	void UpdateBodyVisualFlash(float DeltaTime);

	// ==========================================
	// 原生空间感知系统 (视锥 135° + 极限视距 8.5m + 听觉 3.5m + 遮挡判定)
	// ==========================================

	/** @brief NPC 默认警觉视距（850cm = 8.5m，适合城镇建筑与街区尺度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Perception")
	float PerceptionSightDistance = 850.0f;

	/** @brief NPC 听觉察知半径（350cm = 3.5m） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Perception")
	float PerceptionHearingRadius = 350.0f;

	/**
	 * @brief 判定 NPC 能否感知指定世界坐标点（结合视锥角、极限视距与静态碰撞体遮挡）
	 * @param TargetLocation 目标点世界坐标
	 * @param MaxSightDistance 最大视距（默认 850cm = 8.5m）
	 * @param FieldOfViewDegrees 视锥角（默认 135 度）
	 * @param ExtraIgnoreActor 射线检测中额外忽略的 Actor
	 * @return 若在视锥内且无遮挡（或在 3.5m 听觉圈内且无实心墙隔绝）则返回 true
	 */
	UFUNCTION(BlueprintPure, Category = "CW|Perception")
	bool CanSeeLocation(const FVector& TargetLocation, float MaxSightDistance = 850.0f, float FieldOfViewDegrees = 135.0f, const AActor* ExtraIgnoreActor = nullptr) const;

	/**
	 * @brief 判定 NPC 能否感知指定 Actor（对目标胸口与头部同时发射双射线验证）
	 */
	UFUNCTION(BlueprintPure, Category = "CW|Perception")
	bool CanSeeActor(const AActor* TargetActor, float MaxSightDistance = 850.0f, float FieldOfViewDegrees = 135.0f) const;

	/**
	 * @brief 当遭到攻击时，向视野或听觉范围内的友方守卫广播警报，实现协同防卫
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void NotifyNearbyAlliesOfAttack(AActor* Attacker);

	// ==========================================
	// 调试可视化 (F3 开关)
	// ==========================================

	/** @brief 全局感知可视化总开关（通过 F3 键切换） */
	static bool bGlobalPerceptionVisualizerEnabled;

	/** @brief 切换全局感知可视化 */
	UFUNCTION(BlueprintCallable, Category = "CW|PerceptionDebug")
	static void ToggleGlobalPerceptionVisualizer();

	/** @brief 获取当前全局感知可视化状态 */
	UFUNCTION(BlueprintPure, Category = "CW|PerceptionDebug")
	static bool IsGlobalPerceptionVisualizerEnabled() { return bGlobalPerceptionVisualizerEnabled; }

	/** @brief 单体感知可视化细粒度开关 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|PerceptionDebug")
	bool bShowPerceptionVisualizer = false;

	/** @brief 绘制视锥扇区、听觉环、遮挡射线与状态 Billboard */
	void DrawPerceptionDebug(float DeltaTime);

	virtual void Tick(float DeltaTime) override;
	virtual void CalcCamera(float DeltaTime, struct FMinimalViewInfo& OutResult) override;

	// ==========================================
	// 智能对象与对话系统挂载
	// ==========================================

	/** @brief 原生空间视锥与听觉感知组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Perception")
	TObjectPtr<UCWNPCPerceptionComponent> PerceptionComponent;

	/** @brief 通用非语言领地威慑与四级逐级驱离组件 (Layer 4) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Territory")
	TObjectPtr<UCWTerritoryEscalationComponent> TerritoryEscalation;

	/** @brief v3.0 异步认知纪元、Single-Flight 与预烘焙台词缓存组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Cognitive")
	TObjectPtr<UCWNPCCognitiveComponent> CognitiveComponent;

	/** @brief WP-06 三层记忆架构组件 (Working / Episodic / Semantic) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Memory")
	TObjectPtr<UCWNPCMemoryComponent> MemoryComponent;

	/** @brief WP-07 确定性自主 NPC HTN 规划组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|HTN")
	TObjectPtr<UCWNPCPlannerComponent> PlannerComponent;

	/** @brief 获取感知组件（带组件类回查兜底） */
	UCWNPCPerceptionComponent* GetPerceptionComponent() const;

	/** @brief 获取认知组件（带组件类回查兜底） */
	UFUNCTION(BlueprintPure, Category = "CW|Cognitive")
	UCWNPCCognitiveComponent* GetCognitiveComponent() const;

	/** @brief 获取三层记忆组件（带组件类回查兜底） */
	UFUNCTION(BlueprintPure, Category = "CW|Memory")
	UCWNPCMemoryComponent* GetMemoryComponent() const;

	/** @brief 获取确定性 HTN 规划组件（带组件类回查兜底） */
	UFUNCTION(BlueprintPure, Category = "CW|HTN")
	UCWNPCPlannerComponent* GetPlannerComponent() const;

	/** @brief SPECIAL 核心属性组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|SPECIAL")
	TObjectPtr<UCWSpecialStatsComponent> SpecialStats;

	/** @brief 智能对象组件（支持动作标签比对与交互槽位匹配） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|SmartObject")
	TObjectPtr<UCWSmartObjectComponent> SmartObject;

	/** @brief 活跃的对话会话运行实例（唯一统一语境对话会话） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	TObjectPtr<UCWDialogueSession> DialogueSession;

	/** @brief 优先启用动态语境对话模式（统一模式保留兼容字段，默认启用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Dialogue")
	bool bPreferDynamicDialogueContext = true;

	/** @brief 职能与性格标签（由内容包注入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NPC")
	TArray<FName> RoleTags;

	/** @brief 通用职能能力清单（由内容包注入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NPC")
	TArray<FName> Capabilities;

	/** @brief 视觉装饰挂件清单（由内容包注入，替代硬编码角色装饰） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Visual")
	TArray<FCWContentVisualRolePiece> VisualRolePieces;

	/** @brief 应用当前 VisualRolePieces 至骨骼插槽 */
	void ApplyVisualRolePieces();

	/** @brief 当前对话激活的节点名（具有持久化记忆能力） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	FName CurrentDialogueNode = FName(TEXT("Greeting"));

	/** @brief Step 2 NPC 动作原语与目标权限白名单资产 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Dialogue")
	TObjectPtr<UCWActionRuleSetDataAsset> ActionRuleSet;

	/** @brief Step 2 对话反疲劳与两拍动词上下文状态（RingBuffer 深度 3） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Dialogue")
	FCWNPCDialogueState DialogueState;

	/** @brief NPC 唯一标识符（由场景定义/内容包注入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NPC")
	FName NPCID = NAME_None;

	/** @brief 视口与 HUD 显示的本地化名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NPC")
	FText DisplayName;

	/** @brief 基础交涉检定难度阈值（DC，默认 60） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NPC")
	int32 BaseNegotiationDifficulty = 60;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** @brief 设置当前对话节点 */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void SetCurrentDialogueNode(FName NewNode) { CurrentDialogueNode = NewNode; }

	/** @brief 初始化并解析对白脚本资源 */
	UFUNCTION(BlueprintCallable, Category = "CW|Dialogue")
	void InitializeDialogue();

	/** @brief 获取头顶交互菱形提示框与名牌的世界坐标 */
	FVector GetOverheadPromptLocation() const;

	// ==========================================
	// 活体随身口袋与顺手牵羊 (Pickpocketing)
	// ==========================================

	/** @brief 获取当前 NPC 活体随身口袋容器标识 (默认 Pocket_<NPCID>) */
	UFUNCTION(BlueprintPure, Category = "CW|Pickpocket")
	FName GetPocketContainerID() const;

	/** @brief 获取当前角色关联的背包容器标识 (统一 RPG 框架契约，复用随身口袋容器) */
	UFUNCTION(BlueprintPure, Category = "CW|Inventory")
	FName GetInventoryContainerID() const { return GetPocketContainerID(); }

	/**
	 * @brief 根据当前随身口袋载重与 SPECIAL 核心属性，动态派生并同步 NPC 移动速度与物理约束
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Gameplay")
	void UpdateMovementConstraints();

	/** @brief 初始化 NPC 随身携带的可扒窃道具口袋容器 */
	UFUNCTION(BlueprintCallable, Category = "CW|Pickpocket")
	void InitializePocketContainer();

	// ==========================================
	// 通用 AI 框架与上古卷轴式行为包 (AI Package Framework)
	// ==========================================

	/** @brief 关联的 NPC AI 行为配置数据资产 (DataAsset) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|AI")
	TObjectPtr<UCWNPCAIDataAsset> AIDataAsset;

	/** @brief 实例级内联配置的行为包列表 (策划可直接在关卡细节面板自由配置，与代码完全解耦) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|AI")
	TArray<FCWAIPackage> InlineAIPackages;

	/** @brief 获取该 NPC 的专用 AI 控制器实例 */
	UFUNCTION(BlueprintPure, Category = "CW|AI")
	ACWAIController* GetCWAIController() const;
};
