// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Core/CWTypes.h"
#include "CWInteractableActor.generated.h"

class UStaticMeshComponent;
class ACWCharacter;
class UCWWorldSimulation;
class UCWSmartObjectComponent;

/**
 * @enum ECWInteractableType
 * @brief 场景可交互实体类别枚举
 */
UENUM(BlueprintType)
enum class ECWInteractableType : uint8
{
	Generic      UMETA(DisplayName = "通用交互物 (Generic)"),
	Chest        UMETA(DisplayName = "容器宝箱 (Chest)"),
	NoticeBoard  UMETA(DisplayName = "告示牌/文书 (NoticeBoard)"),
	Gate         UMETA(DisplayName = "城防大门 (Gate)"),
	Fireplace    UMETA(DisplayName = "销毁壁炉 (Fireplace)"),
	Corpse       UMETA(DisplayName = "可勘验遗体 (Corpse)"),
	WoodDoor     UMETA(DisplayName = "室内/偏院木门 (WoodDoor)"),
	VentHatch    UMETA(DisplayName = "潜行通风铁栅 (VentHatch)")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInteractableTriggeredSignature, ACWInteractableActor*, Interactable, ACWCharacter*, Interactor);

/**
 * @class ACWInteractableActor
 * @brief 场景通用交互物基类
 *
 * 遵循《TheCovertWeb 微型系统沙盒规范》：
 * 1. 负责场景静态/半静态物体的视线检测与准星聚焦提示；
 * 2. 派生支持容器宝箱 (Chest)、告示牌 (NoticeBoard)、可锁大门/暗道 (Gate)；
 * 3. 深度联动单写者 WorldSimulation 因果流转与事实记录。
 */
UCLASS()
class THECOVERTWEB_API ACWInteractableActor : public AActor
{
	GENERATED_BODY()

public:
	ACWInteractableActor();

	/** @brief 根场景组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	/** @brief 静态网格体组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	/** @brief 智能对象多工位组件（允许 NPC 预约、对齐工位并执行交互动作） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCWSmartObjectComponent> SmartObjectComponent;

	/** @brief 交互物唯一标识名 (由场景定义注入) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	FName InteractableID = FName(TEXT("Interactable_Generic"));

	/** @brief 界面展示友好名称 (如 "暗巷宝箱", "北门戒严告示牌", "北门防卫大门") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	FText DisplayName;

	/** @brief 交互动词 (如 "开启", "阅读", "推开", "调查") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	FText InteractVerb;

	/** @brief 交互物类别 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	ECWInteractableType InteractableType = ECWInteractableType::Generic;

	/** @brief 是否处于可用可交互状态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	bool bIsActive = true;

	/** @brief 是否已被开启/触发 (针对宝箱与大门) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Interaction")
	bool bIsOpened = false;

	/** @brief 是否处于上锁状态 (需要特定钥匙或事实解锁) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	bool bIsLocked = false;

	/** @brief 开锁所需物品 ID (如 "Item_GateKey") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	FName RequiredKeyID = NAME_None;

	/** @brief 开锁/放行所需世界事实标签 (如 "Fact.Guard.Yielded") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Interaction")
	FGameplayTag RequiredFactTag;

	// ==========================================
	// 宝箱专用配置 (ECWInteractableType::Chest)
	// ==========================================

	/** @brief 宝箱内置物品唯一标识 (默认失窃银烛台 "Item_Silver_Candlestick") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	FName ContainedItemID = FName(TEXT("Item_Silver_Candlestick"));

	/** @brief 宝箱内置物品展示名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	FText ContainedItemDisplayName;

	/** @brief 宝箱内置物品数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	int32 ContainedItemCount = 1;

	/** @brief 宝箱内置物品单重 (kg) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	float ContainedItemWeight = 3.5f;

	/** @brief 宝箱内置物品是否属于红标赃物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	bool bContainedItemStolen = true;

	/** @brief 宝箱内置物品原所有者 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	FName ContainedItemOwnerID = FName(TEXT("Lord_Manor"));

	/** @brief 额外内置物品列表（支持多物品箱子/遗体容器） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Chest")
	TArray<FCWItemStack> ExtraContainedItems;

	// ==========================================
	// 场景叙事与调查体验配置 (Exploration Dialogue)
	// ==========================================

	/** @brief 初次打开场景交互对话时的环境与物体状态描述 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Narrative", meta = (MultiLine = true))
	FText InspectionLeadText;

	/** @brief 调查动作按钮文本（为空则不显示额外调查按钮） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Narrative")
	FText InvestigationPromptText;

	/** @brief 执行调查动作后展示的细节发现文本 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Narrative", meta = (MultiLine = true))
	FText InvestigationResultText;

	/** @brief 调查完成后登记的全局事实 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Narrative")
	FName InvestigationFactID = NAME_None;

	/** @brief 调查完成后登记的客观真相键 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Narrative")
	FName InvestigationTruthKey = NAME_None;

	/** @brief 是否已完成现场调查/勘验动作 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Narrative")
	bool bHasBeenInvestigated = false;

	// ==========================================
	// 告示牌专用配置 (ECWInteractableType::NoticeBoard)
	// ==========================================

	/** @brief 告示牌/文书正文内容 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NoticeBoard", meta = (MultiLine = true))
	FText DocumentContent;

	/** @brief 阅读后向单写者注册的事实标签 (如 "Cat.Fact.WorldAction") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|NoticeBoard")
	FGameplayTag FactTagToRegister;

	// ==========================================
	// 大门机关专用配置 (ECWInteractableType::Gate)
	// ==========================================

	/** @brief 大门完全开启时的相对旋转偏移偏航角 (默认 90度) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Gate")
	float GateOpenTargetYaw = 90.0f;

	/** @brief 大门旋转平滑插值速度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Gate")
	float GateOpenInterpSpeed = 3.0f;

	/** @brief 是否要求潜行蹲伏才能穿过/操作（如修道院地窖通风口） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Gate")
	bool bRequireStealthCrouch = false;

	/** @brief 是否允许使用通用开锁器 Item_LockpickSet 解锁 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Gate")
	bool bAllowLockpickItem = true;

	/** @brief 大门子网格体（右扇或单门） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> GateDoorMesh;

	/** @brief 视觉组件：顶盖/瓦顶/横梁 (用于宝箱顶盖、告示牌遮雨棚、大门拱梁) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisualLidOrRoofMesh;

	/** @brief 视觉组件：左侧支柱/立柱/包角 (用于宝箱左包角、告示牌左木柱、大门左石柱) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisualLeftPostOrPillar;

	/** @brief 视觉组件：右侧支柱/立柱/包角 (用于宝箱右包角、告示牌右木柱、大门右石柱) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisualRightPostOrPillar;

	/** @brief 视觉组件：装饰锁扣/横木锁闩/告示纸面 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisualTrimOrLock;

	/** @brief 视觉组件：细部贴标/火漆印戳 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisualDetailPlacard;

	/** @brief 属性驱动标签（如 Prop.Burnable / Prop.ExitGate / Prop.DestroyOnLoot） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	TArray<FName> PropTags;

	/** @brief 开启/通过该大门或开关时写入单写者的全局里程碑事实 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	FName MilestoneFactID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	FString MilestoneFactText;

	/** @brief 开启/操作后关联写入单写者的 WorldTruth 键 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	FName OnOpenTruthKey = NAME_None;

	/** @brief 物品焚毁时目标 WorldTruth 模板（支持 {ItemID} 占位或显式 Truth 键） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	FString OnDestroyTruthTemplate;

	/** @brief Prop.Burnable 允许投入销毁的物品白名单（为空时使用内容包全局配置） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	TArray<FName> BurnableItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	FString DocumentTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|ContentPack")
	FName DocumentFactID = NAME_None;

	/** @brief 交互触发动态多播委托 */
	UPROPERTY(BlueprintAssignable, Category = "CW|Interaction")
	FOnInteractableTriggeredSignature OnInteractableTriggered;

	/** @brief 可选显式注入的世界仿真单写者 (供测试桩与单元测试依赖注入使用) */
	UPROPERTY(Transient)
	TObjectPtr<UCWWorldSimulation> WorldSimulationOverride = nullptr;

	// ==========================================
	// 虚函数与核心契约
	// ==========================================

	/**
	 * @brief 判定是否满足交互前置条件
	 * @param Interactor 发起交互的角色
	 * @param OutFailReason 若无法交互，输出具体原因
	 * @return 是否允许交互
	 */
	virtual bool CanInteract(ACWCharacter* Interactor, FString& OutFailReason) const;

	/**
	 * @brief 执行具体交互行为
	 * @param Interactor 发起交互的角色
	 * @return 交互是否成功生效
	 */
	virtual bool OnInteract(ACWCharacter* Interactor);

	/** @brief 获取头顶 3D 准星吸附坐标 */
	virtual FVector GetOverheadPromptLocation() const;

	/** @brief 获取当前上下文的屏幕提示文本 */
	virtual FString GetFormattedPromptText() const;

	/** @brief 确保多物品容器已在单写者 WorldState 中初始化 */
	void EnsureContainerInitialized(UCWWorldSimulation* Sim);

	/** @brief 获取容器内剩余物品条目数 */
	int32 GetRemainingContainerItemCount(const class UCWWorldState* State) const;

	/** @brief 执行一次现场细节调查/勘验动作并登记线索事实 */
	bool ExecuteInvestigation(ACWCharacter* Interactor, FString& OutResultText);

	/** @brief 获取场景物体的状态描述文本 */
	FString GetSceneDescriptionText() const;

	/** @brief 同步刷新从单写者容器扣减后的状态（用于无头直取或搜刮完毕同步） */
	void SyncOpenedStateFromContainer(const class UCWWorldState* State);

	/** @brief 物理大门开启驱动 (支持单写者 Act.Gate.Open 广播驱动) */
	UFUNCTION(BlueprintCallable, Category = "CW|Gate")
	void TriggerOpenGate();

	/** @brief 读档恢复交互物持久化状态（激活、开关、锁具、调查完成态及门扇视觉/碰撞） */
	void ApplySavedState(bool bInActive, bool bInOpened, bool bInLocked, bool bInInvestigated);

	/** @brief 响应单写者广播的全局因果事件 */
	UFUNCTION()
	void OnWorldEventReceived(const FCWWorldEvent& EmittedEvent);

	/** @brief 应用类别专属真实材质与几何造型组装 */
	void ApplyVisualStyling();

	/** @brief 设置交互物类别并同步刷新视觉材质组装 */
	UFUNCTION(BlueprintCallable, Category = "CW|Interaction")
	void SetInteractableType(ECWInteractableType NewType);

	/** @brief 是否属于门禁类交互物 (Gate / WoodDoor / VentHatch) */
	bool IsGateLikeType() const
	{
		return InteractableType == ECWInteractableType::Gate ||
			InteractableType == ECWInteractableType::WoodDoor ||
			InteractableType == ECWInteractableType::VentHatch;
	}

	/** @brief 是否属于可搜寻/勘验类容器 (Chest / Corpse) */
	bool IsContainerLikeType() const
	{
		return InteractableType == ECWInteractableType::Chest ||
			InteractableType == ECWInteractableType::Corpse;
	}

	/** @brief 是否属于桌案/账台类交互物（数据驱动 Prop.Desk 标签或非容器 Generic 站台） */
	bool IsDeskOrTableInteractable() const
	{
		return PropTags.Contains(FName(TEXT("Prop.Desk"))) ||
			InteractableType == ECWInteractableType::Generic;
	}

	/** @brief 获取当前交互物的最大允许交互水平距离 (cm) */
	float GetMaxInteractDistanceCm() const
	{
		if (IsGateLikeType() || InteractableType == ECWInteractableType::NoticeBoard)
		{
			return 340.0f;
		}
		return 280.0f;
	}

	static constexpr float MaxLockpickDistanceCm = 220.0f;

	/** @brief 校验当前玩家是否满足撬锁开箱的距离、非交战与无目击条件 */
	bool CanLockpickContainer(const ACWCharacter* Interactor, const UCWWorldSimulation* Sim, FString& OutFailReason) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 解决单写者世界仿真指针 */
	UCWWorldSimulation* ResolveWorldSimulation() const;

	/** 判定世界事实库是否已满足 RequiredFactTag */
	bool HasRequiredFact(const UCWWorldSimulation* Sim) const;

	/** 判定玩家背包是否持有 RequiredKeyID 对应钥匙 */
	bool HasRequiredKey(const UCWWorldSimulation* Sim) const;

	/** 判定玩家是否处于潜行且避开守卫视线满足开锁/绕行门槛 */
	bool CanStealthBypass(const ACWCharacter* Interactor, const UCWWorldSimulation* Sim) const;

private:
	/** 大门开启过程中的当前平滑 Yaw */
	float CurrentGateYaw = 0.0f;
	FRotator InitialGateRelativeRotation;
	bool bIsOpeningGateAnimation = false;
};
