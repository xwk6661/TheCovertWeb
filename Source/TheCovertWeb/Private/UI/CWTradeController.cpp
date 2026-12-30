// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWTradeController.h"

#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWHUDRootWidget.h"
#include "UI/CWTradeWidget.h"

void UCWTradeController::Initialize(UCWHUDRootWidget* InRootWidget)
{
	RootWidget = InRootWidget;
}

void UCWTradeController::BindTradeWidget(UCWTradeWidget* InWidget)
{
	if (TradeWidget == InWidget && TradeWidget != nullptr)
	{
		return;
	}
	TradeWidget = InWidget;
	if (TradeWidget)
	{
		TradeWidget->OnTradeAction.RemoveAll(this);
		TradeWidget->OnTradeAction.AddDynamic(this, &UCWTradeController::HandleTradeAction);
	}
}

void UCWTradeController::ResetCart()
{
	StagedBuyQuantities.Reset();
	StagedSellQuantities.Reset();
	LastFeedbackMessage.Reset();
}

int32 UCWTradeController::ResolvePlayerBarterSkill(ACWHUD* HUD) const
{
	if (!HUD)
	{
		return 20;
	}
	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
		{
			if (UCWSpecialStatsComponent* Stats = PlayerChar->FindComponentByClass<UCWSpecialStatsComponent>())
			{
				return Stats->GetBarter();
			}
		}
	}
	return 20;
}

void UCWTradeController::Refresh(ACWHUD* HUD, bool bTradeVisible)
{
	CachedHUD = HUD;
	if (!TradeWidget)
	{
		return;
	}

	FCWTradeViewModel VM;
	VM.bVisible = bTradeVisible;

	if (!bTradeVisible || !HUD)
	{
		ActiveMerchantID = NAME_None;
		ResetCart();
		TradeWidget->ApplyTradeViewModel(VM);
		return;
	}

	ACWNPCCharacter* MerchantNPC = HUD->GetCurrentTradeNPC();
	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWWorldSimulation* Sim = GM ? GM->WorldSimulation : nullptr;
	UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = World
		? World->GetSubsystem<UCWContentRegistrySubsystem>()
		: nullptr;

	if (!MerchantNPC || !Sim || !WS)
	{
		VM.bVisible = false;
		TradeWidget->ApplyTradeViewModel(VM);
		return;
	}

	const FName MerchantID = MerchantNPC->NPCID;
	if (ActiveMerchantID != MerchantID)
	{
		ActiveMerchantID = MerchantID;
		ResetCart();
	}

	const int32 PlayerBarter = ResolvePlayerBarterSkill(HUD);
	const bool bIsFence = Sim->IsOutlawOrFenceMerchant(MerchantID);
	VM.bIsOutlawFence = bIsFence;

	const FString DisplayMerchantName = !MerchantNPC->DisplayName.IsEmpty()
		? MerchantNPC->DisplayName.ToString()
		: MerchantID.ToString();
	VM.MerchantTitle = FText::FromString(bIsFence
		? FString::Printf(TEXT("%s · 暗渡黑市 / 销赃交易"), *DisplayMerchantName)
		: FString::Printf(TEXT("%s · 商铺交易 / 以物易物"), *DisplayMerchantName));

	const FName PocketID = MerchantNPC->GetPocketContainerID();
	const FName PlayerInvID(TEXT("Player_Inventory"));
	const FName CoinID(TEXT("Item_PlayerCoins"));

	// 汇总商人可售商品（口袋实物 + 显式定价商品目录）
	TMap<FName, int32> MerchantStock;
	if (const FCWItemStackContainer* Pocket = WS->GetContainers().Find(PocketID))
	{
		TSet<FName> SeenItemIDs;
		for (const FCWItemStack& Stack : Pocket->Stacks)
		{
			if (Stack.Count > 0 && Stack.ItemID != CoinID && !SeenItemIDs.Contains(Stack.ItemID))
			{
				SeenItemIDs.Add(Stack.ItemID);
				const int32 TradableCount = Sim->GetMerchantStockCount(MerchantID, Stack.ItemID);
				if (TradableCount > 0)
				{
					MerchantStock.Add(Stack.ItemID, TradableCount);
				}
			}
		}
	}
	if (const FCWSceneNPCSpec* Spec = Reg ? Reg->FindNPCSpec(MerchantID) : nullptr)
	{
		for (const TPair<FName, int32>& RetailPair : Spec->ItemOrServiceCoinCost)
		{
			if (RetailPair.Value > 0 && RetailPair.Key != CoinID && !MerchantStock.Contains(RetailPair.Key))
			{
				// 若显式零售品尚未在口袋中预置且尚未售出，展示 1 件可购库存（防无限刷货）
				const FName BoughtFactID(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *MerchantID.ToString(), *RetailPair.Key.ToString()));
				if (Reg && Reg->FindItemSpec(RetailPair.Key) != nullptr && !WS->HasGlobalFact(BoughtFactID))
				{
					MerchantStock.Add(RetailPair.Key, 1);
				}
			}
		}
	}

	TArray<FName> SortedMerchantItems;
	MerchantStock.GetKeys(SortedMerchantItems);
	SortedMerchantItems.Sort([](const FName& A, const FName& B)
	{
		return A.LexicalLess(B);
	});

	CachedMerchantRowItems.Reset();
	TArray<FCWBarterLineItem> StagedBuyLines;
	for (const FName ItemID : SortedMerchantItems)
	{
		const int32 Avail = MerchantStock.FindRef(ItemID);
		int32& Staged = StagedBuyQuantities.FindOrAdd(ItemID);
		Staged = FMath::Clamp(Staged, 0, Avail);

		const int32 UnitPrice = Sim->CalculateBarterUnitPrice(MerchantID, ItemID, true, PlayerBarter);
		const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr;
		const FString ItemLabel = (ItemSpec && !ItemSpec->DisplayName.IsEmpty()) ? ItemSpec->DisplayName : ItemID.ToString();

		FCWTradeRowViewModel Row;
		Row.ItemID = ItemID;
		Row.DisplayName = FText::FromString(ItemLabel);
		Row.AvailableCount = Avail;
		Row.StagedCount = Staged;
		Row.UnitPrice = UnitPrice;
		Row.bIsStolenOrContraband = ItemSpec && ItemSpec->bContraband;
		Row.bCanStage = (Avail > 0);
		Row.PriceAndQtyText = FText::FromString(FString::Printf(TEXT("买价 %d 银币 · 库存 %d"), UnitPrice, Avail));
		Row.ActionBadgeText = FText::FromString(Staged > 0
			? FString::Printf(TEXT("拟买 ×%d"), Staged)
			: TEXT("点击加入"));

		VM.MerchantRows.Add(Row);
		CachedMerchantRowItems.Add(ItemID);

		if (Staged > 0)
		{
			FCWBarterLineItem Line;
			Line.ItemID = ItemID;
			Line.Quantity = Staged;
			Line.UnitPrice = UnitPrice;
			Line.bIsContraband = Row.bIsStolenOrContraband;
			StagedBuyLines.Add(Line);
		}
	}

	// 汇总玩家可卖物品
	TMap<FName, int32> PlayerStock;
	TSet<FName> PlayerStolenItems;
	if (const FCWItemStackContainer* PlayerInv = WS->GetContainers().Find(PlayerInvID))
	{
		for (const FCWItemStack& Stack : PlayerInv->Stacks)
		{
			if (Stack.Count > 0 && Stack.ItemID != CoinID && !Stack.bIsPlanted)
			{
				const FCWContentItemSpec* Spec = Reg ? Reg->FindItemSpec(Stack.ItemID) : nullptr;
				if (Spec && Spec->Rarity == ECWItemRarity::KeyItem)
				{
					continue;
				}
				PlayerStock.FindOrAdd(Stack.ItemID) += Stack.Count;
				if (Stack.bIsStolen)
				{
					PlayerStolenItems.Add(Stack.ItemID);
				}
			}
		}
	}

	TArray<FName> SortedPlayerItems;
	PlayerStock.GetKeys(SortedPlayerItems);
	SortedPlayerItems.Sort([&](const FName& A, const FName& B)
	{
		FString DummyA, DummyB;
		const bool bCanA = Sim->CanMerchantBuyItem(MerchantID, A, PlayerStolenItems.Contains(A), DummyA);
		const bool bCanB = Sim->CanMerchantBuyItem(MerchantID, B, PlayerStolenItems.Contains(B), DummyB);
		if (bCanA != bCanB) { return bCanA; }
		return A.LexicalLess(B);
	});

	CachedPlayerRowItems.Reset();
	TArray<FCWBarterLineItem> StagedSellLines;
	for (const FName ItemID : SortedPlayerItems)
	{
		const int32 Avail = PlayerStock.FindRef(ItemID);
		const bool bStolen = PlayerStolenItems.Contains(ItemID);
		FString BuyReject;
		const bool bCanSell = Sim->CanMerchantBuyItem(MerchantID, ItemID, bStolen, BuyReject);

		int32& Staged = StagedSellQuantities.FindOrAdd(ItemID);
		Staged = bCanSell ? FMath::Clamp(Staged, 0, Avail) : 0;

		const int32 UnitPrice = Sim->CalculateBarterUnitPrice(MerchantID, ItemID, false, PlayerBarter);
		const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr;
		const FString ItemLabel = (ItemSpec && !ItemSpec->DisplayName.IsEmpty()) ? ItemSpec->DisplayName : ItemID.ToString();

		FCWTradeRowViewModel Row;
		Row.ItemID = ItemID;
		Row.DisplayName = FText::FromString(bStolen ? FString::Printf(TEXT("%s [赃物]"), *ItemLabel) : ItemLabel);
		Row.AvailableCount = Avail;
		Row.StagedCount = Staged;
		Row.UnitPrice = UnitPrice;
		Row.bIsStolenOrContraband = bStolen || (ItemSpec && ItemSpec->bContraband);
		Row.bCanStage = bCanSell && (Avail > 0);
		Row.PriceAndQtyText = FText::FromString(bCanSell
			? FString::Printf(TEXT("收购 %d 银币 · 持有 %d"), UnitPrice, Avail)
			: (BuyReject.Contains(TEXT("黑市")) ? TEXT("拒收赃物/违禁品（黑市可售）") : TEXT("当前商人拒收")));
		Row.ActionBadgeText = FText::FromString(!bCanSell
			? TEXT("禁售")
			: (Staged > 0 ? FString::Printf(TEXT("拟卖 ×%d"), Staged) : TEXT("点击出货")));

		VM.PlayerRows.Add(Row);
		CachedPlayerRowItems.Add(ItemID);

		if (Staged > 0)
		{
			FCWBarterLineItem Line;
			Line.ItemID = ItemID;
			Line.Quantity = Staged;
			Line.UnitPrice = UnitPrice;
			Line.bIsStolen = bStolen;
			Line.bIsContraband = ItemSpec && ItemSpec->bContraband;
			StagedSellLines.Add(Line);
		}
	}

	const FCWBarterQuote Quote = Sim->EvaluateBarterOffer(MerchantID, StagedBuyLines, StagedSellLines, PlayerBarter);
	VM.MerchantCoinsText = FText::FromString(FString::Printf(TEXT("商人银币：%d"), Quote.MerchantCoins));
	VM.PlayerCoinsText = FText::FromString(FString::Printf(TEXT("你的银币：%d"), Quote.PlayerCoins));
	VM.BarterRatesText = FText::FromString(FString::Printf(
		TEXT("议价 %d · 买入倍率 %.2fx · 收购倍率 %.2fx"),
		PlayerBarter, Quote.EffectiveBuyMultiplier, Quote.EffectiveSellMultiplier));

	if (Quote.BuySubtotal == 0 && Quote.SellSubtotal == 0)
	{
		VM.BalanceSummaryText = FText::FromString(TEXT("点击左右物品栏增减数量，支持以物易物折抵差价"));
	}
	else if (Quote.NetCoinDelta > 0)
	{
		VM.BalanceSummaryText = FText::FromString(FString::Printf(
			TEXT("买入 %d - 卖出 %d = 你需支付 %d 银币"),
			Quote.BuySubtotal, Quote.SellSubtotal, Quote.NetCoinDelta));
	}
	else if (Quote.NetCoinDelta < 0)
	{
		VM.BalanceSummaryText = FText::FromString(FString::Printf(
			TEXT("卖出 %d - 买入 %d = 商人付你 %d 银币"),
			Quote.SellSubtotal, Quote.BuySubtotal, -Quote.NetCoinDelta));
	}
	else
	{
		VM.BalanceSummaryText = FText::FromString(FString::Printf(
			TEXT("买入 %d = 卖出 %d（等价以物易物，无需补银币）"),
			Quote.BuySubtotal, Quote.SellSubtotal));
	}

	VM.bCanConfirm = Quote.bCanExecute;
	VM.StatusFeedbackText = FText::FromString(!LastFeedbackMessage.IsEmpty()
		? LastFeedbackMessage
		: (Quote.bCanExecute ? TEXT("条件满足，点击「确认成交」完成交易。") : Quote.RejectReason));

	TradeWidget->ApplyTradeViewModel(VM);
}

void UCWTradeController::HandleTradeAction(ECWTradeAction Action, int32 Value)
{
	ACWHUD* HUD = CachedHUD.Get();
	if (!HUD)
	{
		return;
	}

	if (Action == ECWTradeAction::Close)
	{
		ResetCart();
		HUD->CloseTrade();
		return;
	}

	if (Action == ECWTradeAction::ResetOffer)
	{
		ResetCart();
		Refresh(HUD, true);
		return;
	}

	ACWNPCCharacter* MerchantNPC = HUD->GetCurrentTradeNPC();
	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWWorldSimulation* Sim = GM ? GM->WorldSimulation : nullptr;
	UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	if (!MerchantNPC || !Sim || !WS)
	{
		return;
	}

	LastFeedbackMessage.Reset();

	if (Action == ECWTradeAction::ToggleBuyRow && CachedMerchantRowItems.IsValidIndex(Value))
	{
		const FName ItemID = CachedMerchantRowItems[Value];
		int32 AvailCount = Sim->GetMerchantStockCount(MerchantNPC->NPCID, ItemID);
		if (AvailCount == 0)
		{
			const UCWContentRegistrySubsystem* Reg = World
				? World->GetSubsystem<UCWContentRegistrySubsystem>()
				: nullptr;
			const FCWSceneNPCSpec* Spec = Reg ? Reg->FindNPCSpec(MerchantNPC->NPCID) : nullptr;
			const FName BoughtFactID(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *MerchantNPC->NPCID.ToString(), *ItemID.ToString()));
			if (Spec && Spec->ItemOrServiceCoinCost.Contains(ItemID) && !WS->HasGlobalFact(BoughtFactID))
			{
				AvailCount = 1;
			}
		}
		int32& Staged = StagedBuyQuantities.FindOrAdd(ItemID);
		Staged = (AvailCount > 0 && Staged < AvailCount) ? (Staged + 1) : 0;
		Refresh(HUD, true);
		return;
	}

	if (Action == ECWTradeAction::ToggleSellRow && CachedPlayerRowItems.IsValidIndex(Value))
	{
		const FName ItemID = CachedPlayerRowItems[Value];
		int32 SellableCount = 0;
		if (const FCWItemStackContainer* PlayerInv = WS->GetContainers().Find(FName(TEXT("Player_Inventory"))))
		{
			for (const FCWItemStack& Stack : PlayerInv->Stacks)
			{
				if (Stack.ItemID == ItemID && Stack.Count > 0 && !Stack.bIsPlanted)
				{
					SellableCount += Stack.Count;
				}
			}
		}
		int32& Staged = StagedSellQuantities.FindOrAdd(ItemID);
		Staged = (SellableCount > 0 && Staged < SellableCount) ? (Staged + 1) : 0;
		Refresh(HUD, true);
		return;
	}

	if (Action == ECWTradeAction::ConfirmDeal)
	{
		TArray<FCWBarterLineItem> BuyLines;
		for (const TPair<FName, int32>& Pair : StagedBuyQuantities)
		{
			if (Pair.Value > 0)
			{
				FCWBarterLineItem Line;
				Line.ItemID = Pair.Key;
				Line.Quantity = Pair.Value;
				BuyLines.Add(Line);
			}
		}

		TArray<FCWBarterLineItem> SellLines;
		for (const TPair<FName, int32>& Pair : StagedSellQuantities)
		{
			if (Pair.Value > 0)
			{
				FCWBarterLineItem Line;
				Line.ItemID = Pair.Key;
				Line.Quantity = Pair.Value;
				SellLines.Add(Line);
			}
		}

		const FCWBarterTransactionResult Tx = Sim->ExecuteBarterTransaction(
			MerchantNPC->NPCID,
			BuyLines,
			SellLines,
			ResolvePlayerBarterSkill(HUD));

		if (Tx.bSuccess)
		{
			ResetCart();
		}
		LastFeedbackMessage = Tx.Message;
		Refresh(HUD, true);
	}
}
