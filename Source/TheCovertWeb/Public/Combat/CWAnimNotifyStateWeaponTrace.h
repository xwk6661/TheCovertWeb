// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "CWAnimNotifyStateWeaponTrace.generated.h"

/**
 * 帧间多插槽物理骨骼扫掠精准打击通知 (Precision Socket Sweep Trace)
 * 特性：彻底杜绝穿模与虚假刀光判定，由武器刀身 Socket 在帧间构建 3D 物理切削体积
 */
UCLASS()
class THECOVERTWEB_API UCWAnimNotifyStateWeaponTrace : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UCWAnimNotifyStateWeaponTrace();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	/** 扫掠球半径 (默认 7cm，贴合剑刃刃宽) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PrecisionTrace")
	float TraceRadius = 7.0f;

	/** 自定义扫掠插槽名称列表 (为空时回退至 base, mid, tip) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PrecisionTrace")
	TArray<FName> SocketNames;

	/** 基础伤害覆盖值 (0 则取攻击动作配置) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PrecisionTrace")
	float DamageOverride = 0.0f;

	/** 削韧伤害覆盖值 (0 则取攻击动作配置) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PrecisionTrace")
	float PoiseDamageOverride = 0.0f;

private:
	// 上一帧各插槽的世界绝对坐标 (按 MeshComp 句柄映射)
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TArray<FVector>> PreviousSocketPositionsMap;

	// 本次挥砍命中过的目标黑名单 (单次挥砍每个目标仅受创一次)
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TSet<TWeakObjectPtr<AActor>>> HitActorsMap;

	// 记录上次采样选择的肢体锚点（左右拳/左右脚切换时重置起点，防止扫掠跨胸腔假命中）
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FName> LastLimbSocketMap;

	TArray<FVector> SampleSocketLocations(USceneComponent* WeaponComp, USkeletalMeshComponent* MeshComp, const TArray<FName>& InSocketNames, AActor* OwnerActor, FName& OutSelectedLimb) const;
};
