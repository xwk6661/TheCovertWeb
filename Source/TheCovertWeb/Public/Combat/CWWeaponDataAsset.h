// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Combat/CWCombatTypes.h"
#include "CWWeaponDataAsset.generated.h"

class UStaticMesh;
class USkeletalMesh;
class UAnimMontage;
class UAnimInstance;
class USoundBase;
class UParticleSystem;

/**
 * 武器持握类型枚举 (单手武器 vs 双手重武器)
 */
UENUM(BlueprintType)
enum class ECWWeaponGripStyle : uint8
{
	OneHanded    UMETA(DisplayName = "单手武器 (One-Handed)"),
	TwoHanded    UMETA(DisplayName = "双手武器 (Two-Handed)")
};

/**
 * 类魂武器数据资产 (Dark Souls Style Weapon Data Asset)
 * 核心架构：武器与人物骨骼彻底解耦，武器定义专属 3D 模型、装配插槽与独立招式表 (Moveset)。
 * 支持：轻击 2~3 段平滑连招、重攻击劈砍、黑魂3式专属战技 (Weapon Art)、防御减伤率与物理判定扫掠插槽。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWWeaponDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// -------------------------------------------------------------------------
	// 武器基础身份与视觉装配
	// -------------------------------------------------------------------------
	/** 武器唯一 ID 标识 (例如 "Weapon_StraightSword", "Weapon_HeavyAxe") */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Identity")
	FName WeaponID = FName(TEXT("Weapon_StraightSword"));

	/** 武器持握风格：单手武器 (One-Handed) 或 双手重型武器 (Two-Handed) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Identity")
	ECWWeaponGripStyle GripStyle = ECWWeaponGripStyle::OneHanded;

	/** 是否为双手重型武器 (快捷判定) */
	UFUNCTION(BlueprintPure, Category = "Weapon|Identity")
	bool IsTwoHanded() const { return GripStyle == ECWWeaponGripStyle::TwoHanded; }

	/** 武器显示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Identity")
	FText DisplayName;

	/** 武器描述信息 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Identity", meta = (MultiLine = true))
	FText Description;

	/** 武器独立静态网格体 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	TObjectPtr<UStaticMesh> WeaponMesh;

	/** 武器在角色手部插槽的相对位置偏移 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	FVector RelativeLocation = FVector::ZeroVector;

	/** 武器在手部插槽的旋转偏角 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	FRotator RelativeRotation = FRotator::ZeroRotator;

	/** 武器缩放比例 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	FVector RelativeScale = FVector(1.0f, 1.0f, 1.0f);

	/** 依附的角色骨骼插槽名称 (默认右手插槽 "hand_r_socket") */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	FName AttachSocketName = FName(TEXT("hand_r_socket"));

	/** 武器握柄吸附对齐插槽名称 (默认 "GripSocket"；若武器网格体包含此插槽，系统将自动进行 Socket-to-Socket 精准吸附，无需手动调偏移) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	FName WeaponGripSocketName = FName(TEXT("GripSocket"));

	/** 双手武器左手副握把插槽名称 (仅双手武器有效，默认 "Grip_LeftHand") */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Visual")
	FName OffhandGripSocketName = FName(TEXT("Grip_LeftHand"));

	/** 双手持握削韧加成倍率 (双手武器劈砍破防能力更强，默认 1.35) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	float TwoHandedPoiseDamageMultiplier = 1.35f;

	/** 双手持握霸体韧性减免加成 (双手武器出招更难被打断，默认 0.70 即受创韧性损伤减少 30%) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	float TwoHandedPoiseDefenseMultiplier = 0.70f;

	// -------------------------------------------------------------------------
	// 物理刀刃切削扫掠插槽 (Precision Trace Sockets)
	// -------------------------------------------------------------------------
	/** 刀刃根部物理判定插槽 (默认 "Blade_Base"；与 Blade_Tip 构成真实切削刃线) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Trace")
	FName BladeBaseSocketName = FName(TEXT("Blade_Base"));

	/** 刀刃尖端物理判定插槽 (默认 "Blade_Tip"；自动根据武器真实物理长度采样判定) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Trace")
	FName BladeTipSocketName = FName(TEXT("Blade_Tip"));

	/** 武器刀刃物理扫掠插槽列表 (为空时回退至系统沿刃长自适应几何采样) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Trace")
	TArray<FName> WeaponTraceSockets;

	/** 扫掠检测球半径 (默认 7cm，贴合刃宽) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Trace")
	float TraceRadius = 7.0f;

	// -------------------------------------------------------------------------
	// 类魂武器动作招式表 (Moveset)
	// -------------------------------------------------------------------------
	/** 轻攻击连招配置 (支持 2~3 段平滑无缝连段) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	TArray<FCWAttackData> LightAttackCombo;

	/** 重攻击蓄力劈砍 (高伤害、高削韧) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	FCWAttackData HeavyAttack;

	/** 武器战技 (Weapon Art - 类似黑魂3特殊战技/蓄力突进/回旋斩/霸体战吼) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	FCWAttackData WeaponArt;

	/** 翻滚突刺攻击 (Dodge Attack) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	FCWAttackData DodgeAttack;

	/** 处决重击 (Riposte) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	FCWAttackData RiposteAttack;

	/** 武器持握待战姿态/待机动画 (Weapon Combat Idle Stance) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	TObjectPtr<UAnimSequenceBase> IdleAnimSequence;

	/** 该武器专属移动/持握动画蓝图 (Weapon Locomotion Anim Blueprint) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Moveset")
	TSubclassOf<UAnimInstance> WeaponAnimBP;

	// -------------------------------------------------------------------------
	// 防御属性与动作
	// -------------------------------------------------------------------------
	/** 防御物理伤害减免率 (0.0~1.0，默认 0.85 即减免 85% 伤害) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Defense", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BlockDamageReduction = 0.85f;

	/** 防御精力消耗倍率 (数值越小抗击打越稳固) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Defense", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float BlockStaminaCostMultiplier = 0.75f;

	/** 该武器专属格挡姿态动画序列 (若为空则回退至战斗组件默认配置) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Defense")
	TObjectPtr<UAnimSequenceBase> BlockAnimSequence;

	/** 该武器专属弹反/招架动画序列 (若为空则回退至战斗组件默认配置) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Defense")
	TObjectPtr<UAnimSequenceBase> ParryAnimSequence;

	// -------------------------------------------------------------------------
	// 战斗表现层与视听打击反馈（数据驱动软引用，未配置时零报错安全回退）
	// -------------------------------------------------------------------------
	/** 挥砍破空音效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TSoftObjectPtr<USoundBase> SwingSFX;

	/** 刀刃命中肉体/目标音效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TSoftObjectPtr<USoundBase> HitSFX;

	/** 格挡格架金铁交鸣音效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TSoftObjectPtr<USoundBase> BlockSFX;

	/** 完美弹反音效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TSoftObjectPtr<USoundBase> ParrySFX;

	/** 命中受击火花粒子特效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TSoftObjectPtr<UParticleSystem> HitSparkVFX;

	/** 格挡/弹反火花粒子特效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation")
	TSoftObjectPtr<UParticleSystem> ParrySparkVFX;

	/** 普通命中局部顿帧时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation", meta = (ClampMin = "0.0", ClampMax = "0.35"))
	float HitStopDuration = 0.06f;

	/** 普通命中局部时间膨胀系数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float HitStopTimeDilation = 0.05f;

	/** 格挡/弹反顿帧时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon|Presentation", meta = (ClampMin = "0.0", ClampMax = "0.35"))
	float ParryHitStopDuration = 0.09f;
};
