// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWInventoryWidgetController.h"

#include "CWCharacterSheetModelBuilder.h"
#include "Character/CWCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWInventoryWidget.h"
#include "UI/CWUIKitMap.h"

namespace
{
	// 注意：Shipping 开启 Unity Build 后本文件与 CWInventoryController.cpp 会并入同一编译单元，
	// 匿名命名空间内不能与其 ToRarityTone / CategoryLabel 同名，故加 Widget 前缀区分。
	ECWInventoryRarityTone ToWidgetRarityTone(ECWItemRarity Rarity)
	{
		switch (Rarity)
		{
		case ECWItemRarity::KeyItem:  return ECWInventoryRarityTone::KeyItem;
		case ECWItemRarity::Rare:     return ECWInventoryRarityTone::Rare;
		case ECWItemRarity::Uncommon: return ECWInventoryRarityTone::Uncommon;
		default:                      return ECWInventoryRarityTone::Common;
		}
	}

	const TCHAR* WidgetCategoryLabel(ECWItemCategory Category)
	{
		switch (Category)
		{
		case ECWItemCategory::Consumable: return TEXT("药剂与补给");
		case ECWItemCategory::Document:   return TEXT("文书与密信");
		case ECWItemCategory::Evidence:   return TEXT("物证与钥匙");
		default:                          return TEXT("财货与器具");
		}
	}
}

void UCWInventoryWidgetController::Initialize(UCWInventoryWidget* InView)
{
	if (bIsEventsBound)
	{
		UnbindFromEvents();
	}
	View = InView;
}

void UCWInventoryWidgetController::Activate()
{
	BindToEvents();
	Refresh();
}

void UCWInventoryWidgetController::Deactivate()
{
	UnbindFromEvents();
}

UCWSpecialStatsComponent* UCWInventoryWidgetController::ResolveStats() const
{
	APlayerController* PC = View ? View->GetOwningPlayer() : nullptr;
	ACWCharacter* Character = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	return Character ? Character->FindComponentByClass<UCWSpecialStatsComponent>() : nullptr;
}

ACWHUD* UCWInventoryWidgetController::ResolveHUD() const
{
	APlayerController* PC = View ? View->GetOwningPlayer() : nullptr;
	return PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
}

void UCWInventoryWidgetController::BindToEvents()
{
	if (bIsEventsBound)
	{
		return;
	}
	bool bBoundAny = false;
	if (UCWSpecialStatsComponent* Stats = ResolveStats())
	{
		Stats->OnSpecialStatsChanged.AddDynamic(
			this, &UCWInventoryWidgetController::HandleSpecialStatsChanged);
		Stats->OnCarryWeightChanged.AddDynamic(
			this, &UCWInventoryWidgetController::HandleCarryWeightChanged);
		BoundStats = Stats;
		bBoundAny = true;
	}
	BoundWorld = View ? View->GetWorld() : nullptr;
	if (BoundWorld)
	{
		if (ACWGameModeBase* GM = BoundWorld->GetAuthGameMode<ACWGameModeBase>())
		{
			if (UCWWorldSimulation* Sim = GM->WorldSimulation)
			{
				Sim->OnWorldEventEmitted.AddDynamic(
					this, &UCWInventoryWidgetController::HandleWorldEventEmitted);
				bBoundAny = true;
			}
		}
	}
	bIsEventsBound = bBoundAny;
}

void UCWInventoryWidgetController::UnbindFromEvents()
{
	if (!bIsEventsBound)
	{
		return;
	}
	if (UCWSpecialStatsComponent* Stats = BoundStats.Get())
	{
		Stats->OnSpecialStatsChanged.RemoveDynamic(
			this, &UCWInventoryWidgetController::HandleSpecialStatsChanged);
		Stats->OnCarryWeightChanged.RemoveDynamic(
			this, &UCWInventoryWidgetController::HandleCarryWeightChanged);
	}
	BoundStats.Reset();
	if (BoundWorld)
	{
		if (ACWGameModeBase* GM = BoundWorld->GetAuthGameMode<ACWGameModeBase>())
		{
			if (UCWWorldSimulation* Sim = GM->WorldSimulation)
			{
				Sim->OnWorldEventEmitted.RemoveDynamic(
					this, &UCWInventoryWidgetController::HandleWorldEventEmitted);
			}
		}
	}
	BoundWorld = nullptr;
	bIsEventsBound = false;
}

void UCWInventoryWidgetController::HandleSpecialStatsChanged()
{
	Refresh();
}

void UCWInventoryWidgetController::HandleCarryWeightChanged(float CurrentWeight, float MaxWeight)
{
	(void)CurrentWeight;
	(void)MaxWeight;
	Refresh();
}

void UCWInventoryWidgetController::HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent)
{
	// 仅在背包/物品/存档/治疗等与面板数据直接相关的事件触发时刷新，避免无关世界事件引发无谓重建
	const FString TagName = EmittedEvent.EventTag.ToString();
	if (TagName.StartsWith(TEXT("Act.Item.")) ||
		TagName.StartsWith(TEXT("Act.Save.")) ||
		TagName.StartsWith(TEXT("Act.Combat.Heal")) ||
		TagName.StartsWith(TEXT("Act.Crime.")))
	{
		Refresh();
	}
}

void UCWInventoryWidgetController::Refresh()
{
	if (!View)
	{
		return;
	}
	FCWInventoryWidgetViewModel Model;
	BuildViewModel(Model);
	View->ApplyViewModel(Model);
}

void UCWInventoryWidgetController::BuildViewModel(FCWInventoryWidgetViewModel& OutModel) const
{
	UCWSpecialStatsComponent* Stats = ResolveStats();
	UWorld* World = View ? View->GetWorld() : nullptr;
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const FCWItemStackContainer* Inv = WS
		? WS->FindContainer(FName(TEXT("Player_Inventory")))
		: nullptr;

	if (Stats && Inv)
	{
		Stats->RecalculateCarryWeight(Inv->Stacks);
	}

	if (Inv)
	{
		OutModel.Items.Reserve(Inv->Stacks.Num());
		for (int32 StackIndex = 0; StackIndex < Inv->Stacks.Num(); ++StackIndex)
		{
			const FCWItemStack& Stack = Inv->Stacks[StackIndex];
			const FCWItemMetadata Meta = FCWItemUtils::GetItemMetadata(Stack.ItemID);
			FCWInventoryItemUIData Data;
			Data.SlotIndex = StackIndex;
			Data.ItemID = Stack.ItemID;
			Data.DisplayName = Meta.DisplayName;
			Data.Count = Stack.Count;
			Data.UnitWeight = Stack.UnitWeight;
			Data.TotalWeight = Stack.UnitWeight * static_cast<float>(Stack.Count);
			Data.UnitValue = Stack.UnitValue;
			Data.bIsStolen = Stack.bIsStolen;
			Data.OriginalOwnerID = Stack.OriginalOwnerID;
			Data.bCanUse = Meta.bUsable;
			Data.bReadable = Meta.bReadable;
			Data.bCanDrop = true;
			Data.CategoryLabel = FText::FromString(WidgetCategoryLabel(Meta.Category));
			Data.RarityTone = ToWidgetRarityTone(Meta.Rarity);
			Data.IconAssetId = CWUIKitMap::ItemIcon(Stack.ItemID);
			Data.DescriptionText = Stack.bIsStolen
				? FText::FromString(FString::Printf(
					TEXT("%s\n【脏物警示】原主：%s"),
					*Meta.Description.ToString(),
					*Stack.OriginalOwnerID.ToString()))
				: Meta.Description;
			OutModel.Items.Add(Data);
		}
	}

	if (Stats)
	{
		const int32 BountyAmount = WS
			? WS->GetBounty(FName(TEXT("Player")))
			: 0;
		const int32 CoinsAmount = WS
			? WS->GetItemCount(
				FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")))
			: 0;
		FString EvidenceLine;
		bool bHasConfirmedEvidence = false;
		if (WS)
		{
			if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(WS))
			{
				const FString EvKeyStr = Reg->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey"));
				if (!EvKeyStr.IsEmpty())
				{
					bHasConfirmedEvidence = WS->IsNPCBeliefTrue(FName(TEXT("Player")), FName(*EvKeyStr));
					EvidenceLine = bHasConfirmedEvidence
						? Reg->GetMetadataString(TEXT("HUD.Character.EvidenceConfirmed"), TEXT("✔ 已查明关键样本成分"))
						: Reg->GetMetadataString(TEXT("HUD.Character.EvidencePending"), TEXT("• 尚有可疑样本待查证"));
				}
			}
		}
		const bool bExonerated = WS
			&& WS->IsWorldTruthTrue(FName(TEXT("Truth.Player.Exonerated")));
		CWCharacterSheetModelBuilder::Fill(
			Stats, BountyAmount, CoinsAmount, EvidenceLine, bHasConfirmedEvidence, bExonerated, OutModel.CharacterSheet);
	}
}

bool UCWInventoryWidgetController::RequestAllocateStat(FName StatName)
{
	UCWSpecialStatsComponent* Stats = ResolveStats();
	const bool bOk = Stats && Stats->AllocateStatPoint(StatName);
	if (bOk)
	{
		Refresh();
	}
	return bOk;
}

bool UCWInventoryWidgetController::RequestAllocateSkill(FName SkillName)
{
	UCWSpecialStatsComponent* Stats = ResolveStats();
	const bool bOk = Stats && Stats->AllocateSkillPoint(SkillName);
	if (bOk)
	{
		Refresh();
	}
	return bOk;
}

bool UCWInventoryWidgetController::RequestDropItem(int32 SlotIndex)
{
	ACWHUD* HUD = ResolveHUD();
	if (!HUD)
	{
		return false;
	}
	HUD->DropInventoryItem(SlotIndex);
	Refresh();
	return true;
}

bool UCWInventoryWidgetController::RequestUseItem(int32 SlotIndex)
{
	ACWHUD* HUD = ResolveHUD();
	if (!HUD)
	{
		return false;
	}
	HUD->UseInventoryItem(SlotIndex);
	Refresh();
	return true;
}

void UCWInventoryWidgetController::RequestClose()
{
	if (ACWHUD* HUD = ResolveHUD())
	{
		HUD->CloseInventory();
	}
}
