// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "CWTerritoryEscalationComponent.generated.h"

class ACWNPCCharacter;
class ACWCharacter;

/**
 * @enum ECWTerritoryEscalationStage
 * @brief 非语言领地威慑与逐级驱离四阶段枚举
 */
UENUM(BlueprintType)
enum class ECWTerritoryEscalationStage : uint8
{
	None                    UMETA(DisplayName = "常态放行 (None)"),
	CautionWatch            UMETA(DisplayName = "注视警惕 (CautionWatch)"),
	VerbalAndGestureWarning UMETA(DisplayName = "挥手口头警告 (Warning)"),
	EscortIntercept         UMETA(DisplayName = "抵近贴身驱离 (EscortIntercept)"),
	HostileArrest           UMETA(DisplayName = "越界缉拿交战 (HostileArrest)")
};

/**
 * @struct FCWTerritoryZoneRule
 * @brief 通用禁区/岗位守护领地规则配置 (脱离特定地图逻辑的纯数据规则)
 */
USTRUCT(BlueprintType)
struct THECOVERTWEB_API FCWTerritoryZoneRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	FName ZoneID = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	FVector ZoneCenter = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	float ZoneRadius = 380.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	FVector GuardHomeAnchor = FVector::ZeroVector;

	/** @brief 警告驱离时允许离开岗位的最大牵引半径 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	float LeashDistance = 900.0f;

	/** @brief 豁免通行的世界事实标签（任一命中即合法放行） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	FGameplayTag RequiredPassFactTag;

	/** @brief 豁免通行的 WorldTruth / NPCBelief 键（当值为 "true" 时放行） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	FName RequiredTruthOrBeliefKey = NAME_None;

	/** @brief 豁免通行的随身凭证物品 ID（如 Item_RoyalPass） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	FName RequiredInventoryPassItemID = NAME_None;

	/** @brief 额外豁免通行的随身凭证物品 ID（如调解书） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	TArray<FName> AdditionalPassItemIDs;

	/** @brief 无视禁令时是否先弹出和平缉拿/缴罚对话缓冲 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	bool bAllowPeacefulArrestPrompt = true;

	/** @brief 无视禁令驻留多久触发最终捉拿 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Territory")
	float WarningGraceSeconds = 6.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnTerritoryEscalationChangedSignature, FName, ZoneID, ECWTerritoryEscalationStage, OldStage, ECWTerritoryEscalationStage, NewStage);

/**
 * @class UCWTerritoryEscalationComponent
 * @brief 通用非语言领地威慑与驱离组件 (Layer 4)
 *
 * 挂载在 ACWNPCCharacter 上，默认关闭（仅当 SceneBuilder/设计师配置 TerritoryRule 时激活）：
 * 1. 自动检视玩家是否携合法通行凭证、事实标签或潜行隐匿；
 * 2. 若玩家未经许可踏入限制区域，全流程在 3D 空间内不中断游戏，通过四级状态渐进升级：
 *    CautionWatch -> VerbalAndGestureWarning(UpperBody 驱离手势) -> EscortIntercept(抵近拦阻) -> HostileArrest；
 * 3. 若玩家在最后倒计时前主动退回，自动降级退回常态巡逻/哨戒包。
 */
UCLASS(ClassGroup = (CW), meta = (BlueprintSpawnableComponent))
class THECOVERTWEB_API UCWTerritoryEscalationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCWTerritoryEscalationComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** @brief 是否启用领地守护逻辑 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Territory")
	bool bHasRestrictedTerritory = false;

	/** @brief 领地规则配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CW|Territory")
	FCWTerritoryZoneRule TerritoryRule;

	/** @brief 当前驱离升级阶段 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Territory")
	ECWTerritoryEscalationStage CurrentStage = ECWTerritoryEscalationStage::None;

	/** @brief 警告持续时间累计器 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CW|Territory")
	float TrespassElapsedSeconds = 0.0f;

	/** @brief 配置领地规则并激活守护 */
	UFUNCTION(BlueprintCallable, Category = "CW|Territory")
	void ConfigureTerritoryRule(const FCWTerritoryZoneRule& InRule);

	/** @brief 显式步进领地评估（供 Tick 与无头测试复用） */
	UFUNCTION(BlueprintCallable, Category = "CW|Territory")
	void EvaluateTerritory(float DeltaTime);

	/** @brief 判定目标玩家当前是否持有合法通行许可 */
	UFUNCTION(BlueprintPure, Category = "CW|Territory")
	bool DoesIntruderHoldValidPass(const ACWCharacter* PlayerChar) const;

	UPROPERTY(BlueprintAssignable, Category = "CW|Territory")
	FOnTerritoryEscalationChangedSignature OnEscalationStageChanged;

private:
	ACWNPCCharacter* GetOwnerNPC() const;
	void TransitionStage(ECWTerritoryEscalationStage NewStage, ACWCharacter* PlayerChar);
	void DisengageEscort();

	/** 上次触发擅闯悬赏的世界时间（防止在禁区边界反复进出无限叠悬赏） */
	double LastTrespassBountyWorldTime = -1000.0;

	/** 上次弹出和平缉拿对话的世界时间（防止重复弹窗） */
	double LastArrestOfferWorldTime = -1000.0;

	/** 模态界面关闭后的宽限倒计时（秒），防止反复开关面板导致瞬间被捕 */
	float PostModalGraceSeconds = 0.0f;

	/** 上一帧是否被模态界面暂停了越界计时 */
	bool bWasModalPaused = false;
};
