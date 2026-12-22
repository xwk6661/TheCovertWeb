// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CWItemActor.generated.h"

class UStaticMeshComponent;

/**
 * ACWItemActor
 * 世界场景物理掉落物实体 Actor（集成 Chaos 刚体物理与 0.6 秒着陆自适应休眠机制）。
 * 
 * 核心机制：
 * 1. 掉落与抛掷时激活物理模拟，具备刚体冲量与碰撞弹跳；
 * 2. 着陆静止超过 0.6 秒后，自动调用 PutRigidBodyToSleep() 并切断物理 Tick，清零 CPU 物理模拟开销；
 * 3. 处于休眠状态时对 Pawn 通道转为 Overlap，避免玩家走过时绊脚卡顿；
 * 4. 红色高亮呈现红标赃物（bIsStolen = true），普通物品呈现科技青蓝色。
 */
UCLASS()
class THECOVERTWEB_API ACWItemActor : public AActor
{
	GENERATED_BODY()

public:
	ACWItemActor();

	/** 静态网格体组件 (RootComponent) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	/** 物品子网格体1 (如烛台立柱、匕首护手、斧头刀身) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> SubMeshComponent1;

	/** 物品子网格体2 (如白蜡烛芯、匕首手柄、斧头锋刃) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> SubMeshComponent2;

	/** 物品子网格体3 (如金色烛火、匕首剑首) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> SubMeshComponent3;

	/** 物品静态唯一标识符 (如 "Item_Silver_Candlestick", "Item_Woodcutter_Axe") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Item")
	FName ItemUniqueId = NAME_None;

	/** 用户界面友好显示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Item")
	FText DisplayName;

	/** 物品堆叠数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Item")
	int32 Count = 1;

	/** 是否属于红标赃物 (窃取自他人且未在黑市销赃洗白) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Item")
	bool bIsStolen = false;

	/** 物品的原始所有者 ID (用于守卫查赃与物归原主) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Item")
	FName OriginalOwnerID = FName(TEXT("Town"));

	/** 当前是否处于物理休眠状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Physics")
	bool bIsAsleep = false;

	/** 当前是否正在执行物理模拟 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Physics")
	bool bSimulatingPhysics = false;

	/** 着陆静止判定窗口时间 (秒，规约要求为 0.6s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Physics")
	float SleepDelaySeconds = 0.6f;

	/**
	 * 在世界中生成或抛掷物品
	 * @param SpawnLocation   出生/抛掷原点
	 * @param InitialVelocity 赋予的初速度冲量向量
	 */
	UFUNCTION(BlueprintCallable, Category = "CW|Item")
	void DropFrom(const FVector& SpawnLocation, const FVector& InitialVelocity = FVector::ZeroVector);

	/** 强制使物理道具进入休眠状态 (关闭物理模拟，Pawn 通道设为 Overlap) */
	UFUNCTION(BlueprintCallable, Category = "CW|Item")
	void PutPhysicalItemToSleep();

	/** 唤醒物理道具，切入 Chaos 刚体碰撞模拟 */
	UFUNCTION(BlueprintCallable, Category = "CW|Item")
	void WakePhysicalItem();

	/** 获取道具头顶 3D 棱形标识的浮动坐标 */
	FVector GetOverheadPromptLocation() const { return GetActorLocation() + FVector(0.f, 0.f, 25.0f); }

	virtual void Tick(float DeltaSeconds) override;

	/** 碰撞击中回调函数 */
	UFUNCTION()
	void OnComponentHit(
		UPrimitiveComponent* HitComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	/** 应用材质外观与红标赃物着色 */
	void ApplyStyle();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	FTimerHandle SleepTimerHandle;
	float RestAccumulatedTime = 0.0f;
	bool bHasAppliedStyle = false;
};