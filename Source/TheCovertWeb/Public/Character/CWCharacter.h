// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/CWTypes.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "CWCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UCWInteractionComponent;
class UCWSpecialStatsComponent;
class UStaticMeshComponent;
class UAnimMontage;
class UAnimSequence;
class UCWCombatComponent;
class UCWTargetingComponent;
class UCWLocomotionComponent;
class UCWWeaponDataAsset;
struct FInputActionValue;

/**
 * @class ACWCharacter
 * @brief 玩家第三人称可控角色类
 *
 * 遵循《UE5_客户端架构与自动化测试规约》§2.2 标准：
 * 1. 视口控制：集成越肩弹簧臂 (CameraBoom) 与跟随摄像机 (FollowCamera)；
 * 2. 交互分流：挂载 UCWInteractionComponent 负责 400cm 射线探测、50cm 磁吸对齐与三通道交互分流；
 * 3. 属性与特质：挂载 UCWSpecialStatsComponent 提供 7 维 SPECIAL 核心属性、动态负重、耐力 (AP) 消耗与战斗推导；
 * 4. 表现层：胶囊体代理配合白盒圆柱武器网格 (MeleeWeaponMesh)，支持轻量化程序化挥击与动作蒙太奇插槽；
 * 5. 全要素闭环：响应世界里程碑、背包使用、快捷保存与感知调试开关；
 * 6. 类魂战斗底座：挂载 UCWCombatComponent 与 UCWTargetingComponent，实现精力/韧性、精准判定扫掠与目标锁定。
 */
UCLASS()
class THECOVERTWEB_API ACWCharacter : public ACharacter, public ICWCombatEntityInterface
{
	GENERATED_BODY()

	friend class UCWLocomotionComponent;
	friend class UCWCharacterDebugLibrary;

public:
	ACWCharacter();

	/** @brief 第三人称越肩弹簧臂组件，设定 350cm 臂长与越肩视口偏移 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	/** @brief 玩家主视口跟随摄像机 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	/** @brief 移动、潜行姿态与速度调控组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Movement")
	TObjectPtr<UCWLocomotionComponent> LocomotionComponent;

	/** @brief 获取移动与潜行组件（带组件类回查兜底） */
	UCWLocomotionComponent* GetLocomotionComponent() const;

	/** @brief 空间交互探测组件：执行视线射线探测、磁吸捕捉与交互通道分发 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Interaction")
	TObjectPtr<UCWInteractionComponent> InteractionComponent;

	/** @brief SPECIAL 核心属性与衍生状态组件：生命值、行动点(AP)、负重与技能点 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|SPECIAL")
	TObjectPtr<UCWSpecialStatsComponent> SpecialStats;

	/** @brief 白盒角色圆柱外观网格体 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> AvatarMesh;

	/** @brief 近战武器代理圆柱网格体（用于白盒挥砍轨迹表现与动力学拉伸） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeleeWeaponMesh;

	/** @brief 独立解耦的武器网格体组件 (附着在角色右手手部骨骼插槽) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	TObjectPtr<UStaticMeshComponent> EquippedWeaponMesh;

	/** @brief 可切换武器库 (黑魂式武器轮换) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	TArray<TObjectPtr<UCWWeaponDataAsset>> AvailableWeapons;

	/**
	 * @brief 玩家默认招式数据资产（兜底装配：蓝图/关卡均未指派 DefaultWeapon 与 AvailableWeapons 时自动装载）
	 *
	 * 战斗组件的轻击/重击招式表完全依赖武器数据资产 (DA) 提供蒙太奇。
	 * 一旦 DA 缺失，组件只会执行内置的"无动画空招式"，玩家侧表现为【鼠标左键与 X 键完全打不出动作】。
	 * 本属性在 C++ 构造函数中默认指向 /Game/Data/Combat/DA_MannyCombat，可在蓝图中覆盖。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	TObjectPtr<UCWWeaponDataAsset> DefaultMovesetAsset;

	/** @brief 当前装备武器在库中的索引 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	int32 CurrentWeaponIndex = 0;

	/**
	 * @brief 是否允许蒙太奇根运动驱动角色位移
	 *
	 * true（默认）= 开启工业级蒙太奇根运动驱动 (RootMotionFromMontagesOnly)，杜绝原地踏步或脚步滑动。
	 * 同时配合出招刹车与收招输入阻断，确保动作真实扎实接地。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	bool bAllowMontageRootMotion = true;

	/** @brief 根运动模式是否已同步到动画实例（动画实例创建晚于 BeginPlay，故在 Tick 中惰性同步一次） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bRootMotionModeApplied = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	TObjectPtr<UCWCombatComponent> CombatComponent;

	/** @brief 类魂锁定镜头组件：目标锁定、八向移动对齐与左右扫视切锁 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	TObjectPtr<UCWTargetingComponent> TargetingComponent;

	// ==========================================
	// ICWCombatEntityInterface 契约实现
	// ==========================================
	/**
	 * @brief 获取战斗组件
	 *
	 * 防御性自愈：蓝图 CDO 在类重命名 / CoreRedirects 重定向后可能把该指针序列化为空，
	 * 但组件本体依然存在于组件列表中；实现内会按组件类回查兜底，
	 * 避免"鼠标左键与 X 键输入找不到战斗组件而完全静默失效"。
	 */
	virtual UCWCombatComponent* GetCombatComponent() const override;
	virtual USceneComponent* GetWeaponMeshComponent() const override;
	virtual TArray<FName> GetWeaponTraceSockets() const override;
	virtual bool IsInvulnerable() const override;
	virtual void OnAttackHitLanded(const FCWPrecisionHitResult& HitInfo) override;
	virtual void OnParrySuccess(AActor* Attacker) override;
	virtual void OnPoiseBreak(AActor* Attacker) override;
	virtual void OnDeflected(const FVector& HitPoint, const FVector& HitNormal) override;
	virtual FVector GetLockOnTargetLocation() const override;

	// ==========================================
	// 战斗状态与近战打击系统
	// ==========================================

	/** @brief 当前是否处于阵亡状态（禁止一切玩法与战斗输入，仅允许读取存档与暂停菜单） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bIsDead = false;

	/** @brief 玩家阵亡倒地动作序列（由 CharacterAnimSet->DeathAnim 注入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	TObjectPtr<UAnimSequence> DeathAnimSequence;

	/** @brief 判定玩家是否已阵亡 */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	bool IsDead() const;

	/** @brief 进入阵亡状态：停招、播倒地动画、禁用移动与碰撞、关闭模态界面 */
	void HandleDeath();

	/** @brief 玩家阵亡后延迟打开阵亡恢复菜单的定时器（为倒地动画与实机探针截图留出窗口） */
	FTimerHandle DeathScreenTimerHandle;

	/** @brief 读档复活：清除阵亡状态、恢复动画蓝图、碰撞、移动与战斗组件 */
	void ReviveFromLoad();

	/** @brief 当前是否正处于近战挥击动画周期中 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bIsAttacking = false;

	/** @brief 当前挥击时间计时器（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	float AttackTimer = 0.0f;

	/** @brief 近战单次挥击完整周期总时长（默认 0.36 秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	float AttackDuration = 0.36f;

	/** @brief 可选的角色挥砍动画蒙太奇（若未指定则自动回退至白盒程序化平滑挥砍） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Combat")
	TObjectPtr<UAnimMontage> AttackMontage;

	/** @brief 本次挥击是否已成功对目标触发碰撞与伤害判定（防止单次挥击多段判定） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	bool bHitAppliedThisSwing = false;

	/** @brief 受创受击红闪倒计时计时器（秒） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Combat")
	float DamageFlashTimer = 0.0f;

	/** @brief 在实际可见的骨骼网格体 (Manny) 上触发受击/格挡/闪避闪烁反馈 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat|Feel")
	void TriggerBodyVisualFlash(const FLinearColor& FlashColor, float Duration = 0.14f);

	/** @brief 触发相机冲击 FOV 瞬态微变，并在 Tick 中平滑阻尼回弹至基准视野 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat|Feel")
	void TriggerCameraImpact(float FOVDelta, float BlendOutSpeed = 9.0f);

	// ==========================================
	// UI 交互与输入阻断
	// ==========================================

	/** @brief 最近一次模态 UI 窗口关闭的系统时间戳，用于防误触防抖动（250ms 冷却） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|UI")
	double LastUIClosedTimestamp = 0.0;

	/**
	 * @brief 判定当前玩家输入是否被模态 UI（对话、背包、搜刮、暂停）拦截
	 * @return 若模态 UI 打开则返回 true，阻止角色移动、视口旋转与误攻击
	 */
	UFUNCTION(BlueprintPure, Category = "CW|UI")
	bool IsInputBlockedForUI() const;

	/**
	 * @brief 当任意模态 UI 关闭时调用，刷新防误触时间戳
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|UI")
	void NotifyUIClosed();

	// ==========================================
	// 战斗逻辑接口
	// ==========================================

	/**
	 * @brief 发起近战挥砍攻击：校验行动点(AP)消耗、启动动画曲线并重置打击状态
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void StartMeleeAttack();

	/**
	 * @brief 承受外部传入的战斗伤害：扣减生命值、受击材质红闪、施加冲量并检查阵亡
	 * @param DamageAmount 伤害数值
	 * @param Attacker 攻击发起者 Actor 指针
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Combat")
	void ReceiveDamage(float DamageAmount, AActor* Attacker, float PoiseDamageOverride = -1.0f);

	/**
	 * @brief 获取当前角色是否处于攻击进行状态
	 */
	UFUNCTION(BlueprintPure, Category = "CW|Combat")
	bool IsAttacking() const { return bIsAttacking; }

	virtual void Tick(float DeltaTime) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void PostLoad() override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;

	/**
	 * @brief 将 bAllowMontageRootMotion 同步到当前动画实例的 RootMotionMode
	 *
	 * 动画实例在 BeginPlay 阶段可能尚未创建完成，因此由 Tick 惰性调用直至成功。
	 */
	void ApplyRootMotionMode();

	// ==========================================
	// 潜行与姿态系统 (Stealth & Posture)
	// ==========================================

	/** @brief 是否处于潜行模式 (半蹲、降低脚步声、抑制 NPC 听觉与视距) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Stealth")
	bool bIsStealthMode = false;

	/** @brief 当前潜行感知警戒状态 (隐匿 Hidden / 警觉 Caution / 暴露 Detected) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Stealth")
	ECWStealthState CurrentStealthState = ECWStealthState::Hidden;

	/** @brief 切换潜行与正常站立姿态模式 (按 [C] 或 [Left Control] 触发，走原生 Crouch()/UnCrouch() 与分层混合) */
	UFUNCTION(BlueprintCallable, Category = "CW|Stealth")
	void ToggleStealthMode();

	/**
	 * @brief 显式设置潜行模式
	 * @param bEnable 是否启用潜行
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Stealth")
	void SetStealthMode(bool bEnable);

	/**
	 * @brief 获取当前是否处于潜行模式
	 */
	UFUNCTION(BlueprintPure, Category = "CW|Stealth")
	bool IsInStealthMode() const { return bIsStealthMode; }

	/**
	 * @brief 获取当前潜行感知状态
	 */
	UFUNCTION(BlueprintPure, Category = "CW|Stealth")
	ECWStealthState GetStealthState() const { return CurrentStealthState; }

	/**
	 * @brief 动态刷新当前移动与姿态动画蓝图 (Weapon AnimBP / Crouch AnimBP / Unarmed AnimBP)
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Animation")
	void UpdateLocomotionAnimInstance();

	/** @brief 潜行/蹲伏专属动画蓝图类 (ABP_Crouch) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	TSubclassOf<UAnimInstance> CrouchAnimBPClass;

	/** @brief 徒手基础移动动画蓝图类 (ABP_Unarmed) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Animation")
	TSubclassOf<UAnimInstance> UnarmedAnimBPClass;

	/** @brief 当前已生效的动画蓝图类（避免每帧重复调用 SetAnimInstanceClass 重建管线） */
	UPROPERTY(Transient)
	TSubclassOf<UAnimInstance> CurrentAppliedAnimBPClass;

	/**
	 * @brief 应用 L1/L2 配置层的角色基础动作集（白盒网格 / 动作序列 / 蒙太奇 / 动画蓝图 / 默认招式）
	 *
	 * 由 BeginPlay 自动调用；构造期不再通过 ConstructorHelpers 同步加载任何动画资产。
	 * 只填充"当前为空"的槽位，蓝图显式覆盖的值优先。
	 */
	void ApplyProjectAnimSet();

	/**
	 * @brief 武器热切换（现行基线锁定为纯徒手 DA_MannyCombat；备用架构支持单手剑/双手大剑/战斧扩展）
	 */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void OnSwapWeapon();

	/**
	 * @brief 周期刷新周围 NPC 对玩家的感知状态 (驱动 HUD 潜行警戒眼准星)
	 */
	void UpdateStealthState(float DeltaTime);

	// ==========================================
	// 玩法机制与负重约束
	// ==========================================

	/**
	 * @brief 在玩家正前方投掷生成一个具有物理模拟的测试道具，测试 0.6 秒静止休眠机制
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Gameplay")
	void DropTestItem();

	/** @brief 获取当前角色关联的背包容器标识 (统一 RPG 框架契约，玩家固定为 Player_Inventory) */
	UFUNCTION(BlueprintPure, Category = "CW|Inventory")
	virtual FName GetInventoryContainerID() const { return FName(TEXT("Player_Inventory")); }

	/**
	 * @brief 根据当前背包载重与 SPECIAL 力量上限，动态调节角色移动速度与跳跃高度（超重限制）
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Gameplay")
	void UpdateMovementConstraints();

	// ==========================================
	// 移动模式与速度调控 (Movement Mode & Speed Control)
	// ==========================================

	/** 是否处于慢速步行模式 (Toggle between Walk and Jog, 默认 false 为标准慢跑) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Movement")
	bool bIsWalking = false;

	/** 切换步行/慢跑模式 (按 [CapsLock] 触发) */
	UFUNCTION(BlueprintCallable, Exec, Category = "CW|Movement")
	void ToggleWalkRun();

	/** 显式设置步行模式 */
	UFUNCTION(BlueprintCallable, Exec, Category = "CW|Movement")
	void SetWalking(bool bEnable);

	/** 手动微调当前模式基础移动速度 (+20 或 -20) */
	UFUNCTION(BlueprintCallable, Exec, Category = "CW|Movement")
	void AdjustCurrentMovementSpeed(float DeltaSpeed);

	/** 快捷键：调低速度 (按 [ 触发) */
	void OnSpeedDecreaseKey();

	/** 快捷键：调高速度 (按 ] 触发) */
	void OnSpeedIncreaseKey();

	/** 控制台指令：设置步行基础速度: cw.SetWalkSpeed <value> */
	UFUNCTION(Exec, Category = "CW|Movement")
	void SetWalkSpeed(float NewSpeed);

	/** 控制台指令：设置慢跑基础速度: cw.SetJogSpeed <value> */
	UFUNCTION(Exec, Category = "CW|Movement")
	void SetJogSpeed(float NewSpeed);

	/** 控制台指令：设置潜行基础速度: cw.SetCrouchSpeed <value> */
	UFUNCTION(Exec, Category = "CW|Movement")
	void SetCrouchSpeed(float NewSpeed);

	/** 控制台指令：设置全局移速乘数: cw.SetSpeedMultiplier <value> */
	UFUNCTION(Exec, Category = "CW|Movement")
	void SetSpeedMultiplier(float NewMultiplier);

	/** @brief 已触发区域里程碑集合（由内容包 Zones 配置驱动） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Milestone")
	TSet<FName> EnteredZoneMilestones;

	// ==========================================
	// 存档与读档支持
	// ==========================================

	/**
	 * @brief 快速保存游戏（F5）：执行非破坏性增量差分序列化并写入磁盘镜像
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|SaveLoad")
	void QuickSaveGame();

	/**
	 * @brief 快速加载游戏（F9）：从磁盘快照回溯还原世界事务、容器背包与属性
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|SaveLoad")
	void QuickLoadGame();

	/**
	 * @brief 切换全局 NPC 感知调试可视化（快捷键 N）：绘制 135° 视锥、3.5m 听觉圈与遮挡射线
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Debug")
	void OnTogglePerceptionDebug();

	/**
	 * @brief 切换战斗碰撞与攻击判定可视化 (快捷键 B)
	 */
	void OnToggleCombatDebug();

	/**
	 * @brief 切换全局时间流速慢放 (快捷键 G: 1.0x -> 0.2x -> 0.05x -> 1.0x)
	 */
	void OnToggleSlomo();
	float CurrentTimeDilation = 1.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// 轴映射处理函数
	void MoveForward(float Value);
	void MoveRight(float Value);
	void Turn(float Value);
	void LookUp(float Value);

	// 核心按键行为绑定
	void OnInteract();
	void OnDropItem();
	void OnToggleInventory();
	void OnToggleCharacterSheet();
	void OnToggleJournal();
	void OnToggleMap();
	void OnToggleCausalTelemetry();

	// 类魂战斗核心按键
	void OnLightAttack();
	void OnHeavyAttack();

	/**
	 * @brief 过滤"同一次物理按键被重复派发"的战斗输入（防御性去抖）
	 *
	 * 引擎会把 ActionMapping 派生与 BindKey 派生的输入各自派发一次，若两者重复绑定同一键位，
	 * 一次点击会被执行两次。此处以 60ms 时间窗兜底（远低于人类双击间隔，不影响连点）。
	 * @return true 表示应忽略本次输入
	 */
	bool IsDuplicateCombatInput(float Window = 0.06f);

	/** @brief 最近一次战斗输入的时间戳（秒） */
	double LastCombatInputTime = 0.0;

	/** @brief 骨骼网格体动态材质实例缓存（供受击/弹反/闪避高亮闪烁使用） */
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

	/** @brief 相机冲击 FOV 偏移与基准视野 */
	float BaseCameraFOV = 90.0f;
	float CurrentCameraFOVOffset = 0.0f;
	float CameraFOVBlendSpeed = 9.0f;
	void EnsureBodyFlashMaterials();
	void UpdateBodyVisualFlash(float DeltaTime);
	void UpdateCameraImpact(float DeltaTime);
	void OnStartBlock();
	void OnStopBlock();
	void OnParry();
	void OnDodgeRoll();
	void OnToggleLockOn();
	void OnWeaponArt();

	UFUNCTION()
	void HandleWeaponEquipped(UCWWeaponDataAsset* WeaponData);

	// 对话通道数字键快捷选择 (1~6)
	void OnKeyOne();
	void OnKeyTwo();
	void OnKeyThree();
	void OnKeyFour();
	void OnKeyFive();
	void OnKeySix();
	void OnKeyEscape();
	void OnLeftClick();

	// 鼠标滚轮翻页（对话选项滚动等）
	void OnMouseScrollUp();
	void OnMouseScrollDown();

	// Stage 3（P2）：Enhanced Input 通道辅助（仅在 bUseEnhancedInput=true 且 InputConfig 有效时激活）
	void RegisterEnhancedInputMappingContext(APlayerController* PC);
	bool TryBindEnhancedInput(UInputComponent* PlayerInputComponent);
	void HandleEnhancedMove(const FInputActionValue& Value);
	void HandleEnhancedLook(const FInputActionValue& Value);
};
