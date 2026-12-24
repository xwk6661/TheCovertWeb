// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CWCombatTypes.h"
#include "CWCombatComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatStateChanged, ECWCombatActionState, OldState, ECWCombatActionState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnStaminaChanged, float, CurrentStamina, float, MaxStamina);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnPoiseChanged, float, CurrentPoise, float, MaxPoise);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPrecisionHitLanded, const FCWPrecisionHitResult&, HitResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCombatFeedbackCue, FName, CueTag, FVector, ImpactLocation, FVector, ImpactNormal);

class UCWWeaponDataAsset;
class UCWCharacterAnimSetDataAsset;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWeaponEquippedSignature, UCWWeaponDataAsset*, WeaponData);

/**
 * 类魂高扩展性战斗组件 (Souls-like Combat Component)
 * 职责：精力与韧性管理、动作状态机、连招步进、输入缓冲、精准打击处理与受创卡肉反馈
 */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class THECOVERTWEB_API UCWCombatComponent : public UActorComponent
{
	GENERATED_BODY()

	friend class UCWCombatTraceSolver;
	friend class UCWCombatAnimationLibrary;

public:
	UCWCombatComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// -------------------------------------------------------------------------
	// 状态机与委托
	// -------------------------------------------------------------------------
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|State")
	ECWCombatActionState CurrentCombatState = ECWCombatActionState::Idle;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatStateChanged OnCombatStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnStaminaChanged OnStaminaChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnPoiseChanged OnPoiseChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnPrecisionHitLanded OnPrecisionHitLanded;

	/** 数据驱动战斗视听反馈委托（供 Niagara / MetaSound / 蓝图表现层订阅） */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatFeedbackCue OnCombatFeedbackCue;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnWeaponEquippedSignature OnWeaponEquipped;

	UFUNCTION(BlueprintCallable, Category = "Combat|State")
	void SetCombatState(ECWCombatActionState NewState);

	/** 是否处于战斗戒备姿态（在发起攻击、受到伤害或感知敌意后激活，保持 5 秒后自动退回和平休闲待机） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Stance")
	bool bIsInCombatStance = false;

	/** 战斗戒备倒计时 (秒) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Stance")
	float CombatStanceTimer = 0.0f;

	/** 刷新/进入战斗戒备姿态 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Stance")
	void RefreshCombatStance(float Duration = 5.0f);

	/** 退出战斗戒备姿态 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Stance")
	void ExitCombatStance();

	/** 查询是否处于战斗戒备姿态 */
	UFUNCTION(BlueprintPure, Category = "Combat|Stance")
	bool IsInCombatStance() const { return bIsInCombatStance; }

	UFUNCTION(BlueprintPure, Category = "Combat|State")
	bool CanPerformAttack() const;

	UFUNCTION(BlueprintPure, Category = "Combat|State")
	bool CanPerformDodge() const;

	UFUNCTION(BlueprintPure, Category = "Combat|State")
	bool CanBlock() const;

	UFUNCTION(BlueprintPure, Category = "Combat|State")
	bool CanParry() const;

	// -------------------------------------------------------------------------
	// 手感调优：连招取消窗口 / 攻速缩放 / 位移控制 (Combat Feel Tuning)
	// -------------------------------------------------------------------------
	/**
	 * @brief 连招取消窗口比例（0~1）
	 *
	 * 当前招式播放进度超过该比例后，允许立即取消后摇接续下一段轻击（而非等动作播完）。
	 * 数值越小越"跟手"，但过小会变成无脑连点。
	 * 注意：内部会以"判定窗口 (40%) + 5%"作为下限兜底，避免取消掉尚未结算的伤害。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Feel")
	float ComboCancelRatio = 0.70f;

	/**
	 * @brief 全局攻速倍率（叠加在招式数据自带的 AttackSpeedMultiplier 之上）
	 *
	 * 1.0 = 标准类魂沉稳攻速，动作清晰具有前摇可读性；避免过快导致二人乱抽。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Feel")
	float GlobalAttackSpeedScale = 1.0f;

	/**
	 * @brief 起手前冲速度（cm/s，0 = 完全原地站桩出招）
	 *
	 * 调优为 220.0f，使普通出拳/挥砍动作在起手时带微弱向前垫步冲量，
	 * 彻底解决原地空挥、够不到身前敌人的挫败感。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Feel")
	float AttackLungeSpeed = 220.0f;

	/**
	 * @brief 终结技（第三段飞踢）原地起跳初速（cm/s，0 = 不起跳）
	 *
	 * 关闭动画根运动后，飞踢的腾空位移需要由代码补偿，否则角色会"贴地踢腿"。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Feel")
	float FinisherHopVelocity = 320.0f;

	/**
	 * @brief 获取当前正在播放的攻击蒙太奇进度 (0~1)；未处于攻击播放时返回 1.0
	 *
	 * 用于连招取消窗口判定与运行期手感诊断。
	 */
	UFUNCTION(BlueprintPure, Category = "Combat|Feel")
	float GetActiveAttackProgress() const;

	/** @brief 是否正在播放攻击蒙太奇 */
	UFUNCTION(BlueprintPure, Category = "Combat|Feel")
	bool IsAttackMontagePlaying() const;

	// -------------------------------------------------------------------------
	// 战斗碰撞与判定可视化调试
	// -------------------------------------------------------------------------
	/** @brief 是否开启当前角色武器攻击节点与受击碰撞箱的可视化调试 */
	bool bShowCombatDebug = false;

	/** @brief 全局静态开关（供快捷键统一切换） */
	static bool bGlobalCombatDebugEnabled;

	static void ToggleGlobalCombatDebug();
	static bool IsGlobalCombatDebugEnabled();
	bool IsCombatDebugVisualsEnabled() const { return bGlobalCombatDebugEnabled || bShowCombatDebug; }

	/** @brief 绘制武器节点与附近敌人受击盒的实时可视化 */
	void DrawCombatDebugVisuals();

	/** @brief 获取当前攻击动作快照数据 */
	const FCWAttackData& GetPendingAttackData() const { return PendingAttackData; }

	/**
	 * @brief 智能判定指定招式是否为腿法/踢击类型
	 *
	 * 结合显式标记 (bIsKickAttack)、专属插槽、招式类型 (Light3)、分段名 (Attack_03/Melee03) 及招式名称综合裁定，
	 * 确保回旋踢战技 (WeaponArt) 自动将判定节点无缝切换至脚掌 (foot_r/ball_r)。
	 */
	UFUNCTION(BlueprintPure, Category = "Combat|Feel")
	bool IsAttackKickType(const FCWAttackData& AttackData) const;

	// -------------------------------------------------------------------------
	// 核心数值：精力 (Stamina)
	// -------------------------------------------------------------------------
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Stamina")
	float MaxStamina = 100.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Stamina")
	float CurrentStamina = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Stamina")
	float StaminaRegenRate = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Stamina")
	float StaminaRegenDelay = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Stamina")
	float DodgeStaminaCost = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Stamina")
	float ParryStaminaCost = 15.0f;

	UFUNCTION(BlueprintCallable, Category = "Combat|Stamina")
	bool ConsumeStamina(float Amount);

	UFUNCTION(BlueprintPure, Category = "Combat|Stamina")
	bool HasEnoughStamina(float Amount) const { return CurrentStamina >= Amount; }

	// -------------------------------------------------------------------------
	// 核心数值：架势条 / 韧性 (Poise & Posture)
	// -------------------------------------------------------------------------
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise")
	float MaxPoise = 100.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Poise")
	float CurrentPoise = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise")
	float PoiseRegenRate = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise")
	float PoiseRegenDelay = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise")
	float PoiseBrokenDuration = 3.2f;

	UFUNCTION(BlueprintCallable, Category = "Combat|Poise")
	void ApplyPoiseDamage(float PoiseDamage, AActor* Attacker);

	UFUNCTION(BlueprintCallable, Category = "Combat|Poise")
	void ResetPoise();

	// -------------------------------------------------------------------------
	// 动作输入与缓冲池 (Input Buffering)
	// -------------------------------------------------------------------------
	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	bool RequestLightAttack();

	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	bool RequestHeavyAttack();

	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	bool RequestDodge(const FVector& Direction);

	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	void RequestBlock(bool bEnable);

	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	bool RequestParry();

	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	bool RequestRiposte(AActor* Target);

	/** 触发武器专属黑魂3式战技 (Weapon Art) */
	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	bool RequestWeaponArt();

	/** 动态装备/切换武器数据资产 (解耦动作表、数值与网格体) */
	UFUNCTION(BlueprintCallable, Category = "Combat|Weapon")
	bool EquipWeapon(UCWWeaponDataAsset* NewWeapon);

	UFUNCTION(BlueprintPure, Category = "Combat|Weapon")
	UCWWeaponDataAsset* GetCurrentWeapon() const { return CurrentWeapon; }

	/** 打开连招输入接纳窗口 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Window")
	void OpenComboWindow();

	/** 关闭连招接纳窗口 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Window")
	void CloseComboWindow();

	/** 结束一次挥砍或翻滚恢复 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Action")
	void EndCurrentCombatAction();

	/** 清理所有战斗定时器、动作窗与缩放（不注销组件生命周期，供死亡与重置复用） */
	void CancelAllActionsAndTimers();

	/** 从弹反姿态立即恢复到待命（供弹反成功结算及回退路径复用） */
	UFUNCTION(BlueprintCallable, Category = "Combat|State")
	void RecoverFromParry();

	/** 唤醒战斗组件 Tick（休眠优化配合外部调试/状态变更触发） */
	void EnsureCombatTickEnabled();

	// -------------------------------------------------------------------------
	// 物理骨骼真实打击仲裁与卡肉顿帧 (Precision Hit Authority & Hit Stop)
	// -------------------------------------------------------------------------
	/** 由 AnimNotifyState 扫掠碰撞检测触发，执行物理精准打击裁定 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Hit")
	void ProcessPrecisionHit(const FHitResult& SweepHit, const FVector& SwingDirection, float Damage, float PoiseDamage);

	/** 触发微小全局卡肉顿帧 (0.05~0.12s) 赋予打击肉感 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Feel")
	void TriggerHitStop(float Duration = 0.08f, float TimeDilation = 0.05f);

	/** 触发武器砍到坚固盾牌或墙体时的反弹 (弹刀) */
	UFUNCTION(BlueprintCallable, Category = "Combat|Feel")
	void TriggerDeflection(const FVector& ImpactPoint, const FVector& ImpactNormal);

	// -------------------------------------------------------------------------
	// 配置表与连招定义
	// -------------------------------------------------------------------------
	// -------------------------------------------------------------------------
	// 解耦武器数据资产 (Decoupled Weapon Data Assets)
	// -------------------------------------------------------------------------
	/** 默认初始装备的武器数据资产 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Weapon")
	TObjectPtr<UCWWeaponDataAsset> DefaultWeapon;

	/** 当前正在生效的武器数据资产 (SSOT 武器源) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Weapon")
	TObjectPtr<UCWWeaponDataAsset> CurrentWeapon;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TArray<FCWAttackData> LightAttackCombo;

	/**
	 * @brief 应用角色基础动作集（闪避/格挡/受击/连招与重击蒙太奇）
	 *
	 * 由宿主 ACWCharacter / ACWNPCCharacter 在 BeginPlay 一次性调用；
	 * 只填充当前为空的槽位，蓝图显式指定的动作优先。
	 */
	void ApplyAnimSetDefaults(const UCWCharacterAnimSetDataAsset* AnimSet);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	FCWAttackData HeavyAttack;

	/** 翻滚闪避动作蒙太奇 (Dodge Roll Montage) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimMontage> DodgeMontage;

	/** 招架/弹反动作蒙太奇（可选，未配置时使用纯时间窗口） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimMontage> ParryMontage;

	/** 招架蒙太奇使用的 Section 名（为空则从头播放） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	FName ParrySectionName = NAME_None;

	/** 招架蒙太奇播放速率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	float ParryPlayRate = 1.4f;

	/** 格挡姿态蒙太奇（可选，进入格挡时定位到 BlockPoseTime 并暂停保持架势） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimMontage> BlockMontage;

	/** 格挡蒙太奇使用的 Section 名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	FName BlockSectionName = NAME_None;

	/** 格挡姿态定格时间点（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	float BlockPoseTime = 0.2f;

	/** 弹反有效判定窗口时长（秒），窗口外仅保持架势 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	float ParryWindowDuration = 0.25f;

	/** 未受击时招架架势自动收招时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	float ParryRecoveryTime = 0.45f;

	/** 普通受创硬直恢复时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	float StaggerRecoveryTime = 0.50f;

	/** 普通受创硬直动画序列 (默认 MM_HitReact_Front_Lgt_01，被命中时打断非霸体出招并播放) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimSequenceBase> HitReactAnimSequence;

	/** 严重架势崩溃/破防瘫痪动画序列 (默认 MM_HitReact_Front_Hvy_01，韧性清空时播放) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimSequenceBase> HeavyHitReactAnimSequence;

	/** 处决动作完成后双方恢复时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	float RiposteRecoveryTime = 1.1f;

	/** 翻滚闪避基础动画序列 (若无蒙太奇可直接指定 MM_Dash / Anim_Roll_Forward 等序列) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimSequenceBase> DodgeAnimSequence;

	/** 招架动作基础动画序列 (若无蒙太奇可直接指定 Anim_Unarmed_Parry 等序列) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimSequenceBase> ParryAnimSequence;

	/** 格挡姿态基础动画序列 (若无蒙太奇可直接指定 Anim_Block_Loop 等序列) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	TObjectPtr<UAnimSequenceBase> BlockAnimSequence;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	FCWAttackData DodgeAttack;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Config")
	FCWAttackData RiposteAttack;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Combo")
	int32 CurrentComboIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Window")
	bool bIsComboWindowOpen = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Window")
	bool bIsParryWindowOpen = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Window")
	bool bIsIFrameActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Window")
	bool bIsHyperArmorActive = false;

private:
	float StaminaDelayTimer = 0.0f;
	float PoiseDelayTimer = 0.0f;
	float PoiseBrokenTimer = 0.0f;

	// 输入缓冲池记录（收紧至 0.26s，同时支持闪避与弹反预输入）
	ECWAttackType BufferedAttack = ECWAttackType::None;
	bool bBufferedDodge = false;
	bool bBufferedParry = false;
	FVector BufferedDodgeDirection = FVector::ForwardVector;
	float BufferTimer = 0.0f;
	const float MaxBufferTime = 0.26f;

	// 卡肉定时器句柄
	FTimerHandle HitStopTimerHandle;

	/** 记录上一次被命中的受创实体弱指针 */
	TWeakObjectPtr<AActor> LastHitVictimActor = nullptr;

	/** 记录所有处于局部卡肉时间膨胀中的受创实体，防止短时间内连续命中多目标时旧目标永久滞留慢放 */
	TArray<TWeakObjectPtr<AActor>> ActiveHitStopActors;
	FTimerHandle CombatActionEndTimerHandle;
	FTimerHandle ComboWindowTimerHandle;
	FTimerHandle DodgeTimerHandle;
	FTimerHandle IFrameTimerHandle;
	FTimerHandle ParryWindowTimerHandle;
	FTimerHandle ParryRecoveryTimerHandle;
	FTimerHandle StaggerRecoveryTimerHandle;
	FTimerHandle RiposteRecoveryTimerHandle;
	FTimerHandle FallbackHitTimerHandle;
	FTimerHandle FallbackRecoveryTimerHandle;
	FTimerHandle FinisherHopTimerHandle;
	FTimerHandle DeflectRecoveryTimerHandle;
	void RestoreTimeDilation();
	void SaveBaselineMovesetIfNeeded();
	void RestoreBaselineMoveset();

	/** 局部顿帧引用计数（避免多攻击者同时命中同一受害者时先结束者覆盖仍在顿帧中的时间缩放） */
	int32 HitStopRefCount = 0;

	/** 首次切换武器前缓存的默认招式与防御动作基线，防止跨武器切换残留上一把武器的覆写 */
	bool bHasSavedBaselineMoveset = false;
	TArray<FCWAttackData> BaselineLightAttackCombo;
	FCWAttackData BaselineHeavyAttack;
	FCWAttackData BaselineDodgeAttack;
	FCWAttackData BaselineRiposteAttack;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> BaselineBlockAnimSequence = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> BaselineParryAnimSequence = nullptr;

	float LastBroadcastStamina = -1.0f;
	float LastBroadcastPoise = -1.0f;

	/** 当前攻击的运行时数据快照（供无 AnimNotify 蒙太奇的原生判定回退使用） */
	FCWAttackData PendingAttackData;

	/** 处决目标弱引用（用于处决结束后恢复双方状态） */
	TWeakObjectPtr<AActor> RiposteTarget;

	/** 状态自动恢复（招架/硬直/处决/判定回退） */
	void RecoverFromStagger();
	void RecoverFromRiposte();
	void RecoverFromActiveDamage();

	/** 停止格挡/招架姿态蒙太奇 */
	void StopBlockMontage();
	void StopParryMontage();

	/** 无 CWWeaponTrace AnimNotify 时的原生刀锋扫掠判定回退（支持 Montage 与 AnimSequence） */
	bool HasWeaponTraceNotify(const UAnimSequenceBase* AnimAsset) const;
	void ExecuteFallbackHitWindow();
	void PerformNativeWeaponSweep(float Damage, float PoiseDamage);

	/** 统一受创结算：单写者账本 + 实体生命/AI 反馈 */
	void CommitDamage(AActor* Victim, AActor* Attacker, float Damage, float PoiseDamage);

	// 连招超时自动重置
	float ComboResetTimer = 0.0f;
	const float MaxComboResetDelay = 1.25f;

	// 当前攻击蒙太奇追踪（用于连招取消窗口与进度诊断）
	TWeakObjectPtr<UAnimMontage> ActiveAttackMontage;
	FName ActiveAttackSectionName = NAME_None;
	float ActiveSectionStartTime = 0.0f;
	float ActiveSectionLength = 0.0f;

	/** 运行时活跃的格挡动态蒙太奇引用 */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveBlockMontage = nullptr;

	/** 运行时活跃的武器待战姿态动态蒙太奇引用 */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveIdleMontage = nullptr;

	/** 运行时活跃的待战/站姿动画序列引用 */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> CurrentPlayingIdleSeq = nullptr;

	/** 更新/播放武器持握待战姿态（当角色站立静止且处于待命状态时自动播放） */
	void UpdateWeaponIdleAnimation(float DeltaTime);

	bool ExecuteAttack(const FCWAttackData& AttackData);

	// 注：原 `#if WITH_EDITOR` 的 FixupLocomotionBlendSpaces() 已迁入 TheCovertWebEditor 模块，
	// 由 cw.FixupBlendSpaces / UCWEditorAnimationTools::FixupLocomotionBlendSpaces() 提供。
};
