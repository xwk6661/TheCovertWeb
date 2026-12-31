#include "UI/CWLootingController.h"

#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "Interaction/CWLootingInteractionService.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWUIKitMap.h"
#include "UI/CWUITheme.h"

namespace
{
	constexpr int32 MaxLootRows = 8;
	constexpr int32 MaxPickpocketRows = 6;

	FLinearColor ChanceColor(float Chance)
	{
		if (Chance < 50.0f)
		{
			return CWUITheme::VitalDanger;
		}
		if (Chance < 75.0f)
		{
			return CWUITheme::GoldTitle;
		}
		return CWUITheme::VitalAP;
	}
}

void UCWLootingController::Initialize(UCWHUDRootWidget* InView)
{
	View = InView;
}

void UCWLootingController::Refresh(ACWHUD* InHUD, bool bLootingOpen, bool bPickpocketOpen)
{
	BoundHUD = InHUD;
	BuildLootingViewModel(BoundHUD, LootingViewModel);
	LootingViewModel.bVisible = bLootingOpen && BoundHUD != nullptr
		&& (BoundHUD->CurrentLootingNPC || BoundHUD->CurrentLootingInteractable);
	BuildPickpocketViewModel(BoundHUD, PickpocketViewModel);
	PickpocketViewModel.bVisible = bPickpocketOpen && BoundHUD != nullptr
		&& BoundHUD->CurrentPickpocketNPC && !BoundHUD->CurrentPickpocketNPC->IsDead();
}

void UCWLootingController::BuildLootingViewModel(
	ACWHUD* HUD,
	FCWLootingViewModel& OutModel) const
{
	OutModel = FCWLootingViewModel();
	if (!HUD)
	{
		return;
	}

	FName ContainerID;
	FString HeaderTitle;
	FString EmptyMsg;
	bool bIsInteractable = false;
	if (!UCWLootingInteractionService::GetLootingTargetInfo(
		HUD, ContainerID, HeaderTitle, EmptyMsg, bIsInteractable))
	{
		return;
	}

	OutModel.TitleText = FText::FromString(HeaderTitle);
	OutModel.EmptyText = FText::FromString(EmptyMsg);

	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GameMode = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const FCWItemStackContainer* Container = (GameMode && GameMode->WorldState)
		? GameMode->WorldState->FindContainer(ContainerID)
		: nullptr;

	TArray<int32> ValidIndices;
	if (Container)
	{
		for (int32 StackIndex = 0; StackIndex < Container->Stacks.Num(); ++StackIndex)
		{
			if (Container->Stacks[StackIndex].Count > 0)
			{
				ValidIndices.Add(StackIndex);
			}
		}
	}
	OutModel.TotalItemCount = ValidIndices.Num();
	OutModel.bShowEmpty = ValidIndices.Num() == 0;
	OutModel.Rows.SetNum(FMath::Min(ValidIndices.Num(), MaxLootRows));

	bool bAnyTheftRisk = false;
	for (int32 RowIndex = 0; RowIndex < OutModel.Rows.Num(); ++RowIndex)
	{
		const int32 SourceIndex = ValidIndices[RowIndex];
		const FCWItemStack& Stack = Container->Stacks[SourceIndex];
		FCWLootRowViewModel& Row = OutModel.Rows[RowIndex];
		Row.bVisible = true;
		Row.SourceIndex = SourceIndex;
		Row.IconAssetId = CWUIKitMap::ItemIcon(Stack.ItemID);

		bool bWillSteal = false;
		bool bWitnessed = false;
		int32 EstBounty = 0;
		FString OwnerName;
		UCWLootingInteractionService::EvaluateStackTheftRisk(
			World, Stack, bIsInteractable, bWillSteal, bWitnessed, EstBounty, OwnerName);
		Row.bWillSteal = bWillSteal;
		Row.bWitnessedBountyRisk = bWitnessed;
		Row.EstimatedBounty = EstBounty;
		Row.OwnerID = Stack.OriginalOwnerID;
		if (bWillSteal)
		{
			bAnyTheftRisk = true;
		}

		FString Suffix;
		if (bWillSteal && !OwnerName.IsEmpty() && !Stack.OriginalOwnerID.IsNone())
		{
			Suffix = FString::Printf(TEXT("  [窃取·%s所有]"), *OwnerName);
		}
		else if (bWillSteal || Stack.bIsStolen)
		{
			Suffix = TEXT("  [敏感/赃物]");
		}

		Row.NameText = FText::FromString(FString::Printf(TEXT("%s  x%d%s"),
			*FCWItemUtils::GetItemDisplayName(Stack.ItemID).ToString(), Stack.Count, *Suffix));
		Row.DetailText = FText::FromString(FString::Printf(TEXT("%.1f kg  ·  %d 币"),
			Stack.UnitWeight * Stack.Count, Stack.UnitValue * Stack.Count));
		if (bWillSteal)
		{
			Row.ActionText = (bWitnessed && EstBounty > 0)
				? FText::FromString(FString::Printf(TEXT("窃取 (+%d通缉)"), EstBounty))
				: FText::FromString(TEXT("窃取 (无人目击)"));
			Row.NameColor = CWUITheme::VitalDanger;
			Row.ActionColor = bWitnessed ? CWUITheme::VitalDanger : CWUITheme::GoldTitle;
		}
		else
		{
			Row.ActionText = FText::FromString(TEXT("拾取"));
			Row.NameColor = Stack.bIsStolen ? CWUITheme::VitalDanger : CWUITheme::TextPrimary;
			Row.ActionColor = CWUITheme::TextPrimary;
		}
	}
	if (bAnyTheftRisk)
	{
		OutModel.TitleText = FText::FromString(HeaderTitle + TEXT(" · 含他人财物"));
	}
}

void UCWLootingController::BuildPickpocketViewModel(
	ACWHUD* HUD,
	FCWPickpocketViewModel& OutModel) const
{
	OutModel = FCWPickpocketViewModel();
	if (!HUD || !HUD->CurrentPickpocketNPC)
	{
		return;
	}

	ACWNPCCharacter* NPC = HUD->CurrentPickpocketNPC;
	APlayerController* PC = HUD->GetOwningPlayerController();
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	const int32 PlayerAGI = PlayerChar && PlayerChar->SpecialStats
		? PlayerChar->SpecialStats->Agility : 5;
	const int32 PlayerSleight = PlayerChar && PlayerChar->SpecialStats
		? PlayerChar->SpecialStats->GetSleight() : 15;
	const int32 TargetPER = NPC->SpecialStats ? NPC->SpecialStats->Perception : 5;
	const int32 TargetOBS = NPC->SpecialStats ? NPC->SpecialStats->GetObservation() : 10;

	OutModel.TitleText = FText::FromString(FString::Printf(
		TEXT("顺手牵羊 · %s"), *NPC->DisplayName.ToString()));
	OutModel.StatsText = FText::FromString(FString::Printf(
		TEXT("敏捷 %d · 巧手 %d   对阵   感知 %d · 警觉 %d"),
		PlayerAGI, PlayerSleight, TargetPER, TargetOBS));
	OutModel.bPlantTab = HUD->IsPickpocketPlantTab();
	OutModel.StealTabColor = OutModel.bPlantTab ? CWUITheme::TextSecondary : CWUITheme::GoldTitle;
	OutModel.PlantTabColor = OutModel.bPlantTab ? CWUITheme::GoldTitle : CWUITheme::TextSecondary;
	OutModel.FooterText = FText::FromString(OutModel.bPlantTab
		? TEXT("点击物品行将物证栽赃入目标口袋  ·  [Esc] 收手退出")
		: TEXT("点击物品行下手窃取  ·  [Esc] 收手退出"));

	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GameMode = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const FName PocketID = NPC->GetPocketContainerID();
	const FCWItemStackContainer* Pocket = (GameMode && GameMode->WorldState)
		? GameMode->WorldState->FindContainer(PocketID)
		: nullptr;
	const FCWItemStackContainer* PlayerInventory = (GameMode && GameMode->WorldState)
		? GameMode->WorldState->FindContainer(FName(TEXT("Player_Inventory")))
		: nullptr;

	TArray<int32> StealIndices;
	if (Pocket)
	{
		for (int32 StackIndex = 0; StackIndex < Pocket->Stacks.Num(); ++StackIndex)
		{
			if (Pocket->Stacks[StackIndex].Count > 0)
			{
				StealIndices.Add(StackIndex);
			}
		}
	}

	TArray<int32> PlantIndices;
	if (PlayerInventory)
	{
		for (int32 StackIndex = 0; StackIndex < PlayerInventory->Stacks.Num(); ++StackIndex)
		{
			const FCWItemStack& Stack = PlayerInventory->Stacks[StackIndex];
			if (Stack.Count > 0 && Stack.bCanPlant)
			{
				PlantIndices.Add(StackIndex);
			}
		}
	}

	OutModel.StealCount = StealIndices.Num();
	OutModel.PlantCount = PlantIndices.Num();
	OutModel.bShowEmpty = (OutModel.bPlantTab ? PlantIndices.Num() : StealIndices.Num()) == 0;
	OutModel.EmptyText = FText::FromString(OutModel.bPlantTab
		? TEXT("背包内暂无可塞入他人兜里的密匣、文书等栽赃物品。")
		: TEXT("目标随身口袋空空如也。"));

	const int32 StealRowCount = OutModel.bPlantTab ? 0 : FMath::Min(StealIndices.Num(), MaxPickpocketRows);
	OutModel.StealRows.SetNum(StealRowCount);
	for (int32 RowIndex = 0; RowIndex < StealRowCount; ++RowIndex)
	{
		const int32 SourceIndex = StealIndices[RowIndex];
		const FCWItemStack& Stack = Pocket->Stacks[SourceIndex];
		const float StackWeight = Stack.UnitWeight * Stack.Count;
		const int32 StackValue = Stack.UnitValue * Stack.Count;
		const float Chance = UCWSpecialStatsComponent::EvaluatePickpocketSuccessChance(
			PlayerSleight, PlayerAGI, TargetPER, TargetOBS, StackWeight, StackValue);

		FCWPickpocketRowViewModel& Row = OutModel.StealRows[RowIndex];
		Row.bVisible = true;
		Row.SourceIndex = SourceIndex;
		Row.IconAssetId = CWUIKitMap::ItemIcon(Stack.ItemID);
		Row.NameText = FText::FromString(FString::Printf(TEXT("%s  x%d"),
			*FCWItemUtils::GetItemDisplayName(Stack.ItemID).ToString(), Stack.Count));
		Row.DetailText = FText::FromString(FString::Printf(TEXT("%.1f kg  ·  %d 币"),
			StackWeight, StackValue));
		Row.ActionText = FText::FromString(FString::Printf(TEXT("窃取 %.0f%%"), Chance));
		Row.ActionColor = ChanceColor(Chance);
	}

	const int32 PlantRowCount = OutModel.bPlantTab ? FMath::Min(PlantIndices.Num(), MaxPickpocketRows) : 0;
	OutModel.PlantRows.SetNum(PlantRowCount);
	for (int32 RowIndex = 0; RowIndex < PlantRowCount; ++RowIndex)
	{
		const int32 SourceIndex = PlantIndices[RowIndex];
		const FCWItemStack& Stack = PlayerInventory->Stacks[SourceIndex];
		FCWPickpocketRowViewModel& Row = OutModel.PlantRows[RowIndex];
		Row.bVisible = true;
		Row.SourceIndex = SourceIndex;
		Row.IconAssetId = CWUIKitMap::ItemIcon(Stack.ItemID);
		Row.NameText = FCWItemUtils::GetItemDisplayName(Stack.ItemID);
		Row.DetailText = FText::FromString(FString::Printf(TEXT("x%d  ·  %.1f kg"),
			Stack.Count, Stack.UnitWeight * Stack.Count));
		Row.ActionText = FText::FromString(TEXT("暗中塞入"));
		Row.ActionColor = CWUITheme::VitalAP;
	}
}

void UCWLootingController::RequestCloseLooting()
{
	if (BoundHUD)
	{
		BoundHUD->CloseLooting();
	}
}

void UCWLootingController::RequestClosePickpocket()
{
	if (BoundHUD)
	{
		BoundHUD->ClosePickpocketing();
	}
}

void UCWLootingController::RequestTakeAll()
{
	if (BoundHUD)
	{
		BoundHUD->LootAllItems();
	}
}

void UCWLootingController::RequestLootRow(int32 SourceIndex)
{
	if (BoundHUD && SourceIndex != INDEX_NONE)
	{
		BoundHUD->LootItem(SourceIndex);
	}
}

void UCWLootingController::RequestPickpocketTab(bool bPlant)
{
	if (BoundHUD)
	{
		BoundHUD->SetPickpocketPlantMode(bPlant);
	}
}

void UCWLootingController::RequestStealRow(int32 SourceIndex)
{
	if (BoundHUD && SourceIndex != INDEX_NONE)
	{
		BoundHUD->StealItem(SourceIndex);
	}
}

void UCWLootingController::RequestPlantRow(int32 SourceIndex)
{
	if (BoundHUD && SourceIndex != INDEX_NONE)
	{
		BoundHUD->PlantItem(SourceIndex);
	}
}
