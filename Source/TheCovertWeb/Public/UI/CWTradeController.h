// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UI/CWTradeViewModel.h"
#include "CWTradeController.generated.h"

class ACWHUD;
class UCWHUDRootWidget;
class UCWTradeWidget;

/**
 * 商店 / 交易 / 以物易物控制器 (MVC Controller)
 * 负责维护待结算购物车（买入/卖出暂存数量）、向 UCWWorldSimulation 询价与提交原子结算，
 * 并将结果投影为 FCWTradeViewModel 驱动 UCWTradeWidget。
 */
UCLASS()
class THECOVERTWEB_API UCWTradeController : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(UCWHUDRootWidget* InRootWidget);
	void BindTradeWidget(UCWTradeWidget* InWidget);

	void Refresh(ACWHUD* HUD, bool bTradeVisible);
	void ResetCart();

private:
	UFUNCTION()
	void HandleTradeAction(ECWTradeAction Action, int32 Value);

	int32 ResolvePlayerBarterSkill(ACWHUD* HUD) const;

	UPROPERTY()
	TObjectPtr<UCWHUDRootWidget> RootWidget = nullptr;

	UPROPERTY()
	TObjectPtr<UCWTradeWidget> TradeWidget = nullptr;

	TWeakObjectPtr<ACWHUD> CachedHUD;
	FName ActiveMerchantID = NAME_None;

	/** 玩家拟向商人买入的暂存清单 (ItemID -> Qty) */
	TMap<FName, int32> StagedBuyQuantities;

	/** 玩家拟卖给商人的暂存清单 (ItemID -> Qty) */
	TMap<FName, int32> StagedSellQuantities;

	/** 最近一次刷新的行顺序缓存，供按钮索引回查 ItemID */
	TArray<FName> CachedMerchantRowItems;
	TArray<FName> CachedPlayerRowItems;

	FString LastFeedbackMessage;
};
