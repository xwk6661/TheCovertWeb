// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWWorldSimulation.h"
#include "GameplayTagContainer.h"
#include "Core/CWLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"

namespace CWBarterDetail
{
	static const FName PlayerID(TEXT("Player"));
	static const FName PlayerInventoryID(TEXT("Player_Inventory"));
	static const FName CoinItemID(TEXT("Item_PlayerCoins"));

	static FName MakePocketContainerID(FName NPCID)
	{
		return FName(*FString::Printf(TEXT("Pocket_%s"), *NPCID.ToString()));
	}

	static const UCWContentRegistrySubsystem* GetContentRegistry(const UObject* WorldContextObj)
	{
		if (!WorldContextObj)
		{
			return nullptr;
		}
		UWorld* World = WorldContextObj->GetWorld();
		if (!World)
		{
			return nullptr;
		}
		return World->GetSubsystem<UCWContentRegistrySubsystem>();
	}

	static void ComputeMultipliers(int32 PlayerBarterSkill, int32 Relation, float& OutBuyMult, float& OutSellMult)
	{
		const int32 ClampedBarter = FMath::Clamp(PlayerBarterSkill, 0, 100);
		const int32 ClampedRelation = FMath::Clamp(Relation, -100, 100);
		OutBuyMult = FMath::Clamp(1.30f - ClampedBarter * 0.004f - ClampedRelation * 0.002f, 0.85f, 1.55f);
		OutSellMult = FMath::Clamp(0.45f + ClampedBarter * 0.0035f + ClampedRelation * 0.0015f, 0.25f, 0.80f);
	}

	static int32 CountTradableStock(
		const UCWWorldState* State,
		const UCWContentRegistrySubsystem* Reg,
		const FCWSceneNPCSpec* NPCSpec,
		FName PocketID,
		FName ItemID)
	{
		const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr;
		const bool bExplicitlyPriced = NPCSpec && NPCSpec->ItemOrServiceCoinCost.Contains(ItemID);
		if (ItemSpec && ItemSpec->Rarity == ECWItemRarity::KeyItem && !bExplicitlyPriced)
		{
			return 0;
		}

		int32 Count = 0;
		if (State)
		{
			if (const FCWItemStackContainer* Pocket = State->GetContainers().Find(PocketID))
			{
				for (const FCWItemStack& Stack : Pocket->Stacks)
				{
					if (Stack.ItemID == ItemID && Stack.Count > 0 && !Stack.bIsPlanted)
					{
						Count += Stack.Count;
					}
				}
			}
		}
		return Count;
	}
}

bool UCWWorldSimulation::IsOutlawOrFenceMerchant(FName MerchantNPCID) const
{
	if (MerchantNPCID.IsNone())
	{
		return false;
	}
	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);
	const FCWSceneNPCSpec* Spec = Reg ? Reg->FindNPCSpec(MerchantNPCID) : nullptr;
	if (!Spec)
	{
		return false;
	}
	for (const FName& RoleTag : Spec->RoleTags)
	{
		const FString TagStr = RoleTag.ToString();
		if (TagStr.Equals(TEXT("Role.Outlaw"), ESearchCase::IgnoreCase) ||
			TagStr.Equals(TEXT("Role.Fence"), ESearchCase::IgnoreCase) ||
			TagStr.Equals(TEXT("Role.Smuggler"), ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

bool UCWWorldSimulation::CanMerchantTradeWithPlayer(FName MerchantNPCID, FString& OutRejectReason) const
{
	OutRejectReason.Reset();
	if (!AuthoritativeState || MerchantNPCID.IsNone())
	{
		OutRejectReason = TEXT("当前无法建立交易连接。");
		return false;
	}
	if (AuthoritativeState->IsEntityDead(MerchantNPCID))
	{
		OutRejectReason = TEXT("对方已无法进行交易。");
		return false;
	}

	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		if (const ACWNPCCharacter* MerchantActor = Spatial->FindNPCByID(MerchantNPCID, false))
		{
			if (MerchantActor->IsCombatActive())
			{
				OutRejectReason = TEXT("对方正处于交战状态，拒绝交易。");
				return false;
			}
		}
	}

	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);
	const bool bIsFence = IsOutlawOrFenceMerchant(MerchantNPCID);
	const int32 Relation = AuthoritativeState->GetRelation(MerchantNPCID, CWBarterDetail::PlayerID, 0);
	const bool bRelHostile = Reg
		? Reg->IsRelationHostileForNPC(MerchantNPCID, Relation)
		: (Relation <= (bIsFence ? -75 : -50));
	if (bRelHostile)
	{
		OutRejectReason = TEXT("对方与你关系过于恶劣，拒绝交易。");
		return false;
	}

	const int32 PlayerBounty = AuthoritativeState->GetBounty(CWBarterDetail::PlayerID);
	if (PlayerBounty > 0 && !bIsFence)
	{
		OutRejectReason = TEXT("你正处于通缉状态，守法商贩拒绝与你交易；可前往黑市或暗渡销赃者处交易。");
		return false;
	}
	const FCWSceneNPCSpec* Spec = Reg ? Reg->FindNPCSpec(MerchantNPCID) : nullptr;

	bool bHasShopkeeperRole = false;
	bool bHasCatalog = false;
	bool bHasTradableStock = false;
	if (Spec)
	{
		bHasCatalog = Spec->ItemOrServiceCoinCost.Num() > 0;
		for (const FName& RoleTag : Spec->RoleTags)
		{
			const FString TagStr = RoleTag.ToString();
			if (TagStr.Equals(TEXT("Role.Merchant"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Healer"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Innkeeper"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Trader"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Fence"), ESearchCase::IgnoreCase) ||
				TagStr.Equals(TEXT("Role.Smuggler"), ESearchCase::IgnoreCase))
			{
				bHasShopkeeperRole = true;
			}
		}
		if (const FCWItemStackContainer* Pocket = AuthoritativeState->GetContainers().Find(CWBarterDetail::MakePocketContainerID(MerchantNPCID)))
		{
			for (const FCWItemStack& Stack : Pocket->Stacks)
			{
				if (Stack.Count > 0 && Stack.ItemID != CWBarterDetail::CoinItemID && !Stack.bIsPlanted)
				{
					if (GetMerchantStockCount(MerchantNPCID, Stack.ItemID) > 0)
					{
						bHasTradableStock = true;
						break;
					}
				}
			}
		}
	}

	const bool bEligibleMerchant =
		(bHasShopkeeperRole && (bHasCatalog || bHasTradableStock)) ||
		(bIsFence && (bHasCatalog || bHasTradableStock));
	if (!bEligibleMerchant)
	{
		OutRejectReason = TEXT("对方不是开设货摊的商贩，也没有可交易的货物。");
		return false;
	}

	return true;
}

bool UCWWorldSimulation::CanMerchantBuyItem(FName MerchantNPCID, FName ItemID, bool bItemIsStolen, FString& OutRejectReason) const
{
	OutRejectReason.Reset();
	if (ItemID.IsNone() || ItemID == CWBarterDetail::CoinItemID)
	{
		OutRejectReason = TEXT("银币会自动参与差额结算，无需作为商品出售。");
		return false;
	}

	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);
	const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr;
	const FCWSceneNPCSpec* NPCSpec = Reg ? Reg->FindNPCSpec(MerchantNPCID) : nullptr;
	const bool bIsContraband = ItemSpec && ItemSpec->bContraband;
	const bool bIsFence = IsOutlawOrFenceMerchant(MerchantNPCID);

	if (ItemSpec && ItemSpec->Rarity == ECWItemRarity::KeyItem && !(bIsFence && bIsContraband))
	{
		OutRejectReason = TEXT("关键任务证物或文书不可出售。");
		return false;
	}

	if (bItemIsStolen || (bIsContraband && !(NPCSpec && NPCSpec->ItemOrServiceCoinCost.Contains(ItemID))))
	{
		if (!bIsFence)
		{
			OutRejectReason = TEXT("守法商贩不收赃物或违禁品，需前往黑市或暗渡销赃者处出手。");
			return false;
		}
	}

	return true;
}

int32 UCWWorldSimulation::GetMerchantStockCount(FName MerchantNPCID, FName ItemID) const
{
	if (!AuthoritativeState || MerchantNPCID.IsNone() || ItemID.IsNone() || ItemID == CWBarterDetail::CoinItemID)
	{
		return 0;
	}
	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);
	const FCWSceneNPCSpec* NPCSpec = Reg ? Reg->FindNPCSpec(MerchantNPCID) : nullptr;
	return CWBarterDetail::CountTradableStock(
		AuthoritativeState,
		Reg,
		NPCSpec,
		CWBarterDetail::MakePocketContainerID(MerchantNPCID),
		ItemID);
}

int32 UCWWorldSimulation::CalculateBarterUnitPrice(FName MerchantNPCID, FName ItemID, bool bPlayerBuying, int32 PlayerBarterSkill) const
{
	if (ItemID.IsNone() || ItemID == CWBarterDetail::CoinItemID)
	{
		return 1;
	}

	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);
	const FCWSceneNPCSpec* NPCSpec = Reg ? Reg->FindNPCSpec(MerchantNPCID) : nullptr;
	const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(ItemID) : nullptr;

	int32 BaseValue = (ItemSpec && ItemSpec->UnitValue > 0) ? ItemSpec->UnitValue : 10;
	if (NPCSpec)
	{
		if (const int32* ExplicitRetail = NPCSpec->ItemOrServiceCoinCost.Find(ItemID))
		{
			if (*ExplicitRetail > 0)
			{
				BaseValue = *ExplicitRetail;
			}
		}
	}

	const int32 Relation = AuthoritativeState
		? AuthoritativeState->GetRelation(MerchantNPCID, CWBarterDetail::PlayerID, 0)
		: 0;
	float BuyMult = 1.0f;
	float SellMult = 0.5f;
	CWBarterDetail::ComputeMultipliers(PlayerBarterSkill, Relation, BuyMult, SellMult);

	const int32 BuyPrice = FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseValue) * BuyMult));
	int32 SellPrice = FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseValue) * SellMult));

	// 严禁低买高卖刷钱：同商人的收购单价严格低于买入单价
	if (BuyPrice > 1 && SellPrice >= BuyPrice)
	{
		SellPrice = BuyPrice - 1;
	}
	else if (BuyPrice == 1)
	{
		SellPrice = 1;
	}

	return bPlayerBuying ? BuyPrice : SellPrice;
}

FCWBarterQuote UCWWorldSimulation::EvaluateBarterOffer(
	FName MerchantNPCID,
	const TArray<FCWBarterLineItem>& BuyFromMerchant,
	const TArray<FCWBarterLineItem>& SellToMerchant,
	int32 PlayerBarterSkill) const
{
	FCWBarterQuote Quote;
	if (!AuthoritativeState)
	{
		Quote.RejectReason = TEXT("世界状态未就绪。");
		return Quote;
	}

	const FName PocketID = CWBarterDetail::MakePocketContainerID(MerchantNPCID);
	Quote.PlayerCoins = AuthoritativeState->GetItemCount(CWBarterDetail::PlayerInventoryID, CWBarterDetail::CoinItemID);
	Quote.MerchantCoins = AuthoritativeState->GetItemCount(PocketID, CWBarterDetail::CoinItemID);

	const int32 Relation = AuthoritativeState->GetRelation(MerchantNPCID, CWBarterDetail::PlayerID, 0);
	CWBarterDetail::ComputeMultipliers(PlayerBarterSkill, Relation, Quote.EffectiveBuyMultiplier, Quote.EffectiveSellMultiplier);

	FString TradeReject;
	if (!CanMerchantTradeWithPlayer(MerchantNPCID, TradeReject))
	{
		Quote.RejectReason = TradeReject;
		return Quote;
	}

	if (BuyFromMerchant.Num() == 0 && SellToMerchant.Num() == 0)
	{
		Quote.RejectReason = TEXT("请先选择要买入或卖出的物品。");
		return Quote;
	}

	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);
	const FCWSceneNPCSpec* NPCSpec = Reg ? Reg->FindNPCSpec(MerchantNPCID) : nullptr;

	// 1. 校验玩家买入清单（商人库存需满足数量；若为显式定价商品且商人当前口袋已有或授权可售，按实际库存核验）
	TMap<FName, int32> BuyRequestedByItem;
	for (const FCWBarterLineItem& Line : BuyFromMerchant)
	{
		if (Line.Quantity <= 0 || Line.ItemID.IsNone() || Line.ItemID == CWBarterDetail::CoinItemID)
		{
			Quote.RejectReason = TEXT("买入清单包含无效物品或数量。");
			return Quote;
		}
		BuyRequestedByItem.FindOrAdd(Line.ItemID) += Line.Quantity;
	}

	for (const TPair<FName, int32>& Pair : BuyRequestedByItem)
	{
		const int32 PocketCount = GetMerchantStockCount(MerchantNPCID, Pair.Key);
		const bool bExplicitRetail = NPCSpec && NPCSpec->ItemOrServiceCoinCost.Contains(Pair.Key);
		const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(Pair.Key) : nullptr;
		const bool bAlreadyOwnedKeyItem = ItemSpec && ItemSpec->Rarity == ECWItemRarity::KeyItem &&
			AuthoritativeState->GetItemCount(CWBarterDetail::PlayerInventoryID, Pair.Key) > 0;
		const FName BoughtFactID(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *MerchantNPCID.ToString(), *Pair.Key.ToString()));
		const bool bCanMintOnce = bExplicitRetail && !bAlreadyOwnedKeyItem && PocketCount == 0 && Pair.Value == 1 && !AuthoritativeState->HasGlobalFact(BoughtFactID);
		// 容器库存必须足够；未预装进 Pocket 的显式零售单品最多允许单次补货（防无限刷货）
		if (PocketCount < Pair.Value && !bCanMintOnce)
		{
			Quote.RejectReason = bAlreadyOwnedKeyItem
				? TEXT("你已持有该特供凭证，无需重复购买。")
				: TEXT("商人库存不足或该特供货品已售罄。");
			return Quote;
		}
		const int32 UnitPrice = CalculateBarterUnitPrice(MerchantNPCID, Pair.Key, true, PlayerBarterSkill);
		Quote.BuySubtotal += UnitPrice * Pair.Value;
	}

	// 2. 校验玩家卖出清单
	TMap<FName, int32> SellRequestedByItem;
	for (const FCWBarterLineItem& Line : SellToMerchant)
	{
		if (Line.Quantity <= 0 || Line.ItemID.IsNone())
		{
			Quote.RejectReason = TEXT("卖出清单包含无效物品或数量。");
			return Quote;
		}
		SellRequestedByItem.FindOrAdd(Line.ItemID) += Line.Quantity;
	}

	const FCWItemStackContainer* PlayerContainer = AuthoritativeState->Containers.Find(CWBarterDetail::PlayerInventoryID);
	for (const TPair<FName, int32>& Pair : SellRequestedByItem)
	{
		if (BuyRequestedByItem.Contains(Pair.Key))
		{
			Quote.RejectReason = TEXT("同一物品不可在单次交易中同时买入与卖出。");
			return Quote;
		}

		int32 SellableOwnedCount = 0;
		bool bAnyStolen = false;
		if (PlayerContainer)
		{
			for (const FCWItemStack& Stack : PlayerContainer->Stacks)
			{
				if (Stack.ItemID == Pair.Key && Stack.Count > 0 && !Stack.bIsPlanted)
				{
					SellableOwnedCount += Stack.Count;
					if (Stack.bIsStolen)
					{
						bAnyStolen = true;
					}
				}
			}
		}
		if (SellableOwnedCount < Pair.Value)
		{
			Quote.RejectReason = TEXT("你的背包中可出售的该物品数量不足。");
			return Quote;
		}

		FString BuyReject;
		if (!CanMerchantBuyItem(MerchantNPCID, Pair.Key, bAnyStolen, BuyReject))
		{
			Quote.RejectReason = BuyReject;
			return Quote;
		}

		const int32 UnitPrice = CalculateBarterUnitPrice(MerchantNPCID, Pair.Key, false, PlayerBarterSkill);
		Quote.SellSubtotal += UnitPrice * Pair.Value;
	}

	Quote.NetCoinDelta = Quote.BuySubtotal - Quote.SellSubtotal;

	if (Quote.NetCoinDelta > 0 && Quote.PlayerCoins < Quote.NetCoinDelta)
	{
		Quote.RejectReason = FString::Printf(
			TEXT("银币不足：还差 %d 枚银币（可放入物品以物易物折抵）。"),
			Quote.NetCoinDelta - Quote.PlayerCoins);
		return Quote;
	}

	if (Quote.NetCoinDelta < 0 && Quote.MerchantCoins < (-Quote.NetCoinDelta))
	{
		Quote.RejectReason = FString::Printf(
			TEXT("商人手头现金不足（仅有 %d 银币），可换取等价货物折抵。"),
			Quote.MerchantCoins);
		return Quote;
	}

	Quote.bCanExecute = true;
	return Quote;
}

FCWBarterTransactionResult UCWWorldSimulation::ExecuteBarterTransaction(
	FName MerchantNPCID,
	const TArray<FCWBarterLineItem>& BuyFromMerchant,
	const TArray<FCWBarterLineItem>& SellToMerchant,
	int32 PlayerBarterSkill)
{
	FCWBarterTransactionResult Result;
	const FCWBarterQuote Quote = EvaluateBarterOffer(MerchantNPCID, BuyFromMerchant, SellToMerchant, PlayerBarterSkill);
	if (!Quote.bCanExecute)
	{
		Result.bSuccess = false;
		Result.Message = Quote.RejectReason.IsEmpty() ? TEXT("交易条件未满足。") : Quote.RejectReason;
		return Result;
	}

	const FName PocketID = CWBarterDetail::MakePocketContainerID(MerchantNPCID);
	const UCWContentRegistrySubsystem* Reg = CWBarterDetail::GetContentRegistry(this);

	// 事务前快照双方容器，任何一步交割失败均完整回滚，杜绝半截扣货或幽灵事实
	const bool bHadPocketBefore = AuthoritativeState->Containers.Contains(PocketID);
	const bool bHadPlayerInvBefore = AuthoritativeState->Containers.Contains(CWBarterDetail::PlayerInventoryID);
	const FCWItemStackContainer PocketSnapshot = bHadPocketBefore ? AuthoritativeState->Containers[PocketID] : FCWItemStackContainer();
	const FCWItemStackContainer PlayerInvSnapshot = bHadPlayerInvBefore ? AuthoritativeState->Containers[CWBarterDetail::PlayerInventoryID] : FCWItemStackContainer();

	// 1. 转移玩家买入的货物（商人容器 -> 玩家背包，走合法授权交割通道不打脏标）
	TMap<FName, int32> MergedBuy;
	for (const FCWBarterLineItem& Line : BuyFromMerchant)
	{
		MergedBuy.FindOrAdd(Line.ItemID) += Line.Quantity;
	}
	bool bAllMovesOk = true;
	for (const TPair<FName, int32>& Pair : MergedBuy)
	{
		const int32 PocketCount = GetMerchantStockCount(MerchantNPCID, Pair.Key);
		if (PocketCount >= Pair.Value)
		{
			bAllMovesOk &= MoveItem(PocketID, CWBarterDetail::PlayerInventoryID, Pair.Key, Pair.Value, false, CWBarterDetail::PlayerID, /*bAuthorizedTransfer=*/true);
		}
		else
		{
			// 显式目录零售单品按 ItemSpec 规范合法入包，所有权归属玩家
			const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(Pair.Key) : nullptr;
			FCWItemStack MintStack(
				Pair.Key,
				Pair.Value,
				false,
				CWBarterDetail::PlayerID,
				ItemSpec ? ItemSpec->UnitWeight : 0.5f,
				ItemSpec ? ItemSpec->UnitValue : 10,
				false,
				ItemSpec ? ItemSpec->bCanPlant : false);
			AddItemStack(CWBarterDetail::PlayerInventoryID, MintStack);
		}
	}

	// 2. 转移玩家卖出的货物（玩家背包 -> 商人容器）
	TMap<FName, int32> MergedSell;
	for (const FCWBarterLineItem& Line : SellToMerchant)
	{
		MergedSell.FindOrAdd(Line.ItemID) += Line.Quantity;
	}
	for (const TPair<FName, int32>& Pair : MergedSell)
	{
		bAllMovesOk &= MoveItem(CWBarterDetail::PlayerInventoryID, PocketID, Pair.Key, Pair.Value, false, CWBarterDetail::PlayerID, /*bAuthorizedTransfer=*/true);
	}

	// 3. 结算差额银币
	if (Quote.NetCoinDelta > 0)
	{
		bAllMovesOk &= MoveItem(CWBarterDetail::PlayerInventoryID, PocketID, CWBarterDetail::CoinItemID, Quote.NetCoinDelta, false, CWBarterDetail::PlayerID, /*bAuthorizedTransfer=*/true);
	}
	else if (Quote.NetCoinDelta < 0)
	{
		bAllMovesOk &= MoveItem(PocketID, CWBarterDetail::PlayerInventoryID, CWBarterDetail::CoinItemID, -Quote.NetCoinDelta, false, MerchantNPCID, /*bAuthorizedTransfer=*/true);
	}
	if (!bAllMovesOk)
	{
		if (bHadPocketBefore)
		{
			AuthoritativeState->Containers.Add(PocketID, PocketSnapshot);
		}
		else
		{
			AuthoritativeState->Containers.Remove(PocketID);
		}
		if (bHadPlayerInvBefore)
		{
			AuthoritativeState->Containers.Add(CWBarterDetail::PlayerInventoryID, PlayerInvSnapshot);
		}
		else
		{
			AuthoritativeState->Containers.Remove(CWBarterDetail::PlayerInventoryID);
		}
		UE_LOG(LogCW, Warning, TEXT("[Barter] One or more MoveItem calls failed during trade with %s; rolled back containers."), *MerchantNPCID.ToString());
		Result.bSuccess = false;
		Result.Message = TEXT("交易交割校验未通过，已回滚本次全部物品转移。");
		return Result;
	}

	// 全部交割确认无误后，再写入合法购买事实，供对话防循环退货及任务/世界记忆识别
	for (const TPair<FName, int32>& Pair : MergedBuy)
	{
		FCWSemanticEntry BoughtFact;
		BoughtFact.EntryID = FName(*FString::Printf(TEXT("Fact.RetailBought.%s.%s"), *MerchantNPCID.ToString(), *Pair.Key.ToString()));
		BoughtFact.DisplayName = FText::FromString(FString::Printf(TEXT("向%s购得%s"), *MerchantNPCID.ToString(), *Pair.Key.ToString()));
		AddGlobalFact(BoughtFact);
	}

	// 4. 公平交易小幅提升好感并广播世界事件
	const int32 TotalVolume = Quote.BuySubtotal + Quote.SellSubtotal;
	if (TotalVolume >= 30)
	{
		const int32 RelationBump = (TotalVolume >= 100) ? 3 : 1;
		ModifyRelation(MerchantNPCID, CWBarterDetail::PlayerID, RelationBump, false);
	}

	const FString Payload = FString::Printf(
		TEXT("{\"merchant\":\"%s\",\"buy_subtotal\":%d,\"sell_subtotal\":%d,\"net_coin_delta\":%d}"),
		*MerchantNPCID.ToString(),
		Quote.BuySubtotal,
		Quote.SellSubtotal,
		Quote.NetCoinDelta);
	EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Transferred"), false), CWBarterDetail::PlayerID, MerchantNPCID, Payload);

	Result.bSuccess = true;
	Result.NetCoinDelta = Quote.NetCoinDelta;
	if (Quote.NetCoinDelta > 0)
	{
		Result.Message = FString::Printf(TEXT("交易达成，支付了 %d 枚银币。"), Quote.NetCoinDelta);
	}
	else if (Quote.NetCoinDelta < 0)
	{
		Result.Message = FString::Printf(TEXT("交易达成，获得了 %d 枚银币。"), -Quote.NetCoinDelta);
	}
	else
	{
		Result.Message = TEXT("以物易物达成，双方等价成交。");
	}

	UE_LOG(LogCW, Log, TEXT("[Barter] Committed trade with %s: Buy=%d Sell=%d Net=%d"),
		*MerchantNPCID.ToString(), Quote.BuySubtotal, Quote.SellSubtotal, Quote.NetCoinDelta);
	return Result;
}
