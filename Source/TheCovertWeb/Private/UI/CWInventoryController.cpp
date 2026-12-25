#include "UI/CWInventoryController.h"

#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWInventoryScreenWidget.h"
#include "UI/CWUIKitMap.h"

namespace
{
	ECWInventoryRarityTone ToRarityTone(ECWItemRarity Rarity)
	{
		switch (Rarity)
		{
		case ECWItemRarity::KeyItem:  return ECWInventoryRarityTone::KeyItem;
		case ECWItemRarity::Rare:     return ECWInventoryRarityTone::Rare;
		case ECWItemRarity::Uncommon: return ECWInventoryRarityTone::Uncommon;
		default:                      return ECWInventoryRarityTone::Common;
		}
	}

	const TCHAR* RarityLabel(ECWItemRarity Rarity)
	{
		switch (Rarity)
		{
		case ECWItemRarity::KeyItem:  return TEXT("关键要物");
		case ECWItemRarity::Rare:     return TEXT("珍稀物事");
		case ECWItemRarity::Uncommon: return TEXT("精良物件");
		default:                      return TEXT("寻常杂物");
		}
	}

	const TCHAR* CategoryLabel(ECWItemCategory Category)
	{
		switch (Category)
		{
		case ECWItemCategory::Consumable: return TEXT("药剂与补给");
		case ECWItemCategory::Document:   return TEXT("文书与密信");
		case ECWItemCategory::Evidence:   return TEXT("物证与钥匙");
		default:                          return TEXT("财货与器具");
		}
	}

	struct FInventoryFilterDescriptor
	{
		const TCHAR* Label;
		const TCHAR* IconAssetId;
		bool bMatchAll;
		ECWItemCategory Category;
	};

	const FInventoryFilterDescriptor GInventoryFilters[] =
	{
		{ TEXT("全部"),   TEXT("UI_Cat_All"),        true,  ECWItemCategory::Misc },
		{ TEXT("消耗品"), TEXT("UI_Cat_Consumable"), false, ECWItemCategory::Consumable },
		{ TEXT("文书"),   TEXT("UI_Cat_Document"),   false, ECWItemCategory::Document },
		{ TEXT("证物"),   TEXT("UI_Cat_Evidence"),   false, ECWItemCategory::Evidence },
		{ TEXT("财货"),   TEXT("UI_Cat_Misc"),       false, ECWItemCategory::Misc },
	};

	constexpr int32 GInventoryFilterCount = UE_ARRAY_COUNT(GInventoryFilters);

	bool MatchesFilter(const FCWItemMetadata& Meta, int32 FilterIndex)
	{
		if (FilterIndex < 0 || FilterIndex >= GInventoryFilterCount)
		{
			return true;
		}
		const FInventoryFilterDescriptor& Desc = GInventoryFilters[FilterIndex];
		return Desc.bMatchAll || Meta.Category == Desc.Category;
	}
}

void UCWInventoryController::Initialize(UCWInventoryScreenWidget* InView)
{
	if (View)
	{
		View->OnInventoryAction.RemoveDynamic(this, &UCWInventoryController::HandleViewAction);
	}

	View = InView;
	if (View)
	{
		View->OnInventoryAction.AddUniqueDynamic(this, &UCWInventoryController::HandleViewAction);
	}
}

void UCWInventoryController::Refresh(ACWHUD* InHUD)
{
	BoundHUD = InHUD;
	if (!BoundHUD)
	{
		return;
	}

	APlayerController* PC = BoundHUD->GetOwningPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	UCWSpecialStatsComponent* Stats = Pawn
		? Pawn->FindComponentByClass<UCWSpecialStatsComponent>()
		: nullptr;
	UWorld* World = BoundHUD->GetWorld();
	ACWGameModeBase* GameMode = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WorldState = GameMode ? GameMode->WorldState : nullptr;
	const FCWItemStackContainer* Inventory = WorldState
		? WorldState->FindContainer(FName(TEXT("Player_Inventory")))
		: nullptr;
	if (Stats && Inventory)
	{
		Stats->RecalculateCarryWeight(Inventory->Stacks);
	}

	FCWInventoryScreenViewModel& Model = ViewModel;
	Model = FCWInventoryScreenViewModel();

	const float CurrentWeight = Stats ? Stats->CurrentCarryWeight : 0.0f;
	const float MaxWeight = Stats ? Stats->GetMaxCarryWeight() : 150.0f;
	const bool bOverweight = Stats ? Stats->IsOverencumbered() : false;
	const int32 Coins = WorldState
		? WorldState->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")))
		: 0;
	Model.Wealth.bOverweight = bOverweight;
	Model.Wealth.Text = FText::FromString(FString::Printf(
		TEXT("银币 %d   ·   负重 %.1f / %.1f kg%s"),
		Coins, CurrentWeight, MaxWeight, bOverweight ? TEXT(" (已超重!)") : TEXT("")));

	const int32 CurrentFilter = FMath::Clamp(BoundHUD->GetInventoryCategoryFilter(), 0, GInventoryFilterCount - 1);
	Model.ActiveFilterIndex = CurrentFilter;
	Model.Filters.SetNum(GInventoryFilterCount);
	for (int32 FilterIndex = 0; FilterIndex < GInventoryFilterCount; ++FilterIndex)
	{
		FCWInventoryFilterViewModel& Filter = Model.Filters[FilterIndex];
		Filter.bSelected = CurrentFilter == FilterIndex;
		Filter.Label = FText::FromString(GInventoryFilters[FilterIndex].Label);
		Filter.IconAssetId = FName(GInventoryFilters[FilterIndex].IconAssetId);
	}

	TArray<int32> FilteredIndices;
	if (Inventory)
	{
		for (int32 StackIndex = 0; StackIndex < Inventory->Stacks.Num(); ++StackIndex)
		{
			const FCWItemStack& Stack = Inventory->Stacks[StackIndex];
			if (Stack.Count <= 0)
			{
				continue;
			}
			const FCWItemMetadata Meta = FCWItemUtils::GetItemMetadata(Stack.ItemID);
			if (MatchesFilter(Meta, CurrentFilter))
			{
				FilteredIndices.Add(StackIndex);
			}
		}
	}

	int32 SelectedSlot = BoundHUD->GetSelectedInventorySlotIndex();
	if (FilteredIndices.Num() > 0 && !FilteredIndices.Contains(SelectedSlot))
	{
		SelectedSlot = FilteredIndices[0];
	}
	else if (FilteredIndices.Num() == 0)
	{
		SelectedSlot = INDEX_NONE;
	}
	if (BoundHUD->GetSelectedInventorySlotIndex() != SelectedSlot)
	{
		BoundHUD->SetSelectedInventorySlotIndex(SelectedSlot);
	}

	Model.Slots.SetNum(20);
	for (int32 SlotIndex = 0; SlotIndex < Model.Slots.Num(); ++SlotIndex)
	{
		FCWInventorySlotViewModel& Slot = Model.Slots[SlotIndex];
		const int32 BackingIndex = FilteredIndices.IsValidIndex(SlotIndex)
			? FilteredIndices[SlotIndex]
			: INDEX_NONE;
		if (!Inventory || !Inventory->Stacks.IsValidIndex(BackingIndex))
		{
			continue;
		}

		const FCWItemStack& Stack = Inventory->Stacks[BackingIndex];
		const FCWItemMetadata Meta = FCWItemUtils::GetItemMetadata(Stack.ItemID);
		Slot.bVisible = true;
		Slot.SourceIndex = BackingIndex;
		Slot.DisplayName = Meta.DisplayName;
		Slot.CountText = FText::FromString(FString::Printf(TEXT("×%d"), Stack.Count));
		Slot.bShowCount = Stack.Count > 1;
		Slot.bStolen = Stack.bIsStolen;
		Slot.bSelected = SelectedSlot == BackingIndex;
		Slot.IconAssetId = CWUIKitMap::ItemIcon(Stack.ItemID);
		Slot.RarityTone = ToRarityTone(Meta.Rarity);
	}

	if (Inventory && Inventory->Stacks.IsValidIndex(SelectedSlot))
	{
		const FCWItemStack& SelectedStack = Inventory->Stacks[SelectedSlot];
		const FCWItemMetadata SelectedMeta = FCWItemUtils::GetItemMetadata(SelectedStack.ItemID);
		FCWInventoryInspectorViewModel& Inspector = Model.Inspector;
		Inspector.bHasSelection = true;
		Inspector.IconAssetId = CWUIKitMap::ItemIcon(SelectedStack.ItemID);
		Inspector.RarityTone = ToRarityTone(SelectedMeta.Rarity);
		Inspector.NameText = SelectedMeta.DisplayName;
		Inspector.MetaText = FText::FromString(FString::Printf(
			TEXT("%s  ·  %s"),
			RarityLabel(SelectedMeta.Rarity),
			CategoryLabel(SelectedMeta.Category)));
		Inspector.bShowStolen = SelectedStack.bIsStolen;
		Inspector.StolenText = FText::FromString(FString::Printf(
			TEXT("⚠ 赃物（原主: %s）"),
			*SelectedStack.OriginalOwnerID.ToString()));

		const bool bTinyWeight = SelectedStack.UnitWeight > 0.0f && SelectedStack.UnitWeight < 0.1f;
		const FString UnitWeight = bTinyWeight
			? FString::Printf(TEXT("%.2f kg"), SelectedStack.UnitWeight)
			: FString::Printf(TEXT("%.1f kg"), SelectedStack.UnitWeight);
		const TCHAR* TradeFlag = (SelectedMeta.Category == ECWItemCategory::Consumable)
			? TEXT("常规补给")
			: TEXT("可作交涉筹码");
		Inspector.StatsText = FText::FromString(FString::Printf(
			TEXT("数量 %d 件   |   总重 %.2f kg   |   总估值 %d 枚\n单重 %s   •   单价 %d 枚   •   %s"),
			SelectedStack.Count,
			SelectedStack.UnitWeight * SelectedStack.Count,
			SelectedStack.UnitValue * SelectedStack.Count,
			*UnitWeight,
			SelectedStack.UnitValue,
			TradeFlag));
		Inspector.DescriptionText = SelectedMeta.Description;
		Inspector.bShowDescriptionTitle = true;
		Inspector.bShowUseButton = SelectedMeta.bUsable || SelectedMeta.bReadable;
		const bool bIsUnknownSubstance = UCWCausalOntologyLibrary::HasCausalProperty(
			SelectedStack.ItemID, ECWCausalProperty::UnknownSubstance);
		const TCHAR* ActionLabel = SelectedMeta.bReadable
			? TEXT("研读全文")
			: (bIsUnknownSubstance
				? TEXT("自主鉴毒 / 审视")
				: TEXT("使用 / 消耗"));
		Inspector.UseButtonText = FText::FromString(ActionLabel);
		Inspector.bShowDropButton = true;
	}
	else
	{
		Model.Inspector.IconAssetId = FName(TEXT("UI_Icon_EmptyPouch"));
		Model.Inspector.NameText = FText::FromString(TEXT("该分类下行囊空空如也"));
		Model.Inspector.MetaText = FText::FromString(
			TEXT("在场景中对准物件按 [E] 拾取，或切换上方物品分类筛选。"));
	}
	Model.TotalCount = Inventory ? Inventory->Stacks.Num() : 0;
	Model.FilteredCount = FilteredIndices.Num();

	if (View)
	{
		View->ApplyViewModel(Model);
	}
}

void UCWInventoryController::HandleViewAction(ECWInventoryAction Action, int32 Value)
{
	DispatchAction(Action, Value);
}

void UCWInventoryController::RequestAction(ECWInventoryAction Action, int32 Value)
{
	DispatchAction(Action, Value);
}

void UCWInventoryController::DispatchAction(ECWInventoryAction Action, int32 Value)
{
	if (!BoundHUD)
	{
		return;
	}

	switch (Action)
	{
	case ECWInventoryAction::Close:
		BoundHUD->CloseInventory();
		return;
	case ECWInventoryAction::OpenCharacterSheet:
		BoundHUD->CloseInventory();
		BoundHUD->OpenCharacterSheet();
		return;
	case ECWInventoryAction::OpenQuestLog:
		BoundHUD->CloseInventory();
		BoundHUD->OpenQuestLog();
		return;
	case ECWInventoryAction::OpenMap:
		BoundHUD->CloseInventory();
		BoundHUD->OpenMap();
		return;
	case ECWInventoryAction::SetFilter:
		BoundHUD->SetInventoryCategoryFilter(Value);
		break;
	case ECWInventoryAction::SelectSlot:
		BoundHUD->SetSelectedInventorySlotIndex(Value);
		break;
	case ECWInventoryAction::UseSelected:
		BoundHUD->UseInventoryItem(BoundHUD->GetSelectedInventorySlotIndex());
		break;
	case ECWInventoryAction::DropSelected:
		BoundHUD->DropInventoryItem(BoundHUD->GetSelectedInventorySlotIndex());
		break;
	default:
		break;
	}

	Refresh(BoundHUD);
}
