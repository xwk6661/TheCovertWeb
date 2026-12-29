// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWHUDLootingOverlay.cpp
 * @brief 尸体/宝箱搜刮与潜行扒窃/反向栽赃的业务状态与结算控制器
 *
 * 架构说明：
 * - 统一经 UCWWorldSimulation 单写者执行容器转移、盗窃目击判定与栽赃落账；
 * - 提供 GetLootingTargetInfo 供 UCWHUDRootWidget_Looting 复用标题与容器 ID 解析。
 */

#include "Core/HUD/CWHUDLootingOverlay.h"
#include "Core/CWHUD.h"
#include "Character/CWCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWLog.h"
#include "Inventory/CWItemActor.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWAIController.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameplayTagContainer.h"

namespace
{
bool ResolveLootingTarget(ACWHUD* HUD, FName& OutContainerID, FString& OutHeaderTitle, FString& OutEmptyMsg, bool& bOutIsInteractable)
{
	if (!HUD)
	{
		return false;
	}
	if (HUD->CurrentLootingInteractable)
	{
		ACWInteractableActor* Target = HUD->CurrentLootingInteractable;
		OutContainerID = Target->InteractableID.IsNone() ? FName(TEXT("Container_AlleyChest")) : Target->InteractableID;
		const FString NameStr = Target->DisplayName.IsEmpty() ? OutContainerID.ToString() : Target->DisplayName.ToString();
		if (Target->InteractableType == ECWInteractableType::Corpse)
		{
			OutHeaderTitle = FString::Printf(TEXT("勘验搜刮 · %s"), *NameStr);
			OutEmptyMsg = TEXT("(遗体随身衣物与行囊已翻检一空)");
		}
		else if (Target->IsDeskOrTableInteractable())
		{
			OutHeaderTitle = FString::Printf(TEXT("账台物件 · %s"), *NameStr);
			OutEmptyMsg = TEXT("(此处物件已全部取走)");
		}
		else
		{
			OutHeaderTitle = FString::Printf(TEXT("容器物品 · %s"), *NameStr);
			OutEmptyMsg = TEXT("(此箱内物品已全部取走)");
		}
		bOutIsInteractable = true;
		return true;
	}
	if (HUD->CurrentLootingNPC)
	{
		OutContainerID = FName(*FString::Printf(TEXT("Corpse_%s"), *HUD->CurrentLootingNPC->NPCID.ToString()));
		OutHeaderTitle = FString::Printf(TEXT("搜刮 · %s"), *HUD->CurrentLootingNPC->DisplayName.ToString());
		OutEmptyMsg = TEXT("(此尸体已被搜刮一空，未发现任何有价值的物品)");
		bOutIsInteractable = false;
		return true;
	}
	return false;
}
	bool IsLootingPlayerDead(const ACWHUD* HUD)
	{
		if (!HUD) { return false; }
		if (const APlayerController* PC = HUD->GetOwningPlayerController())
		{
			if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
			{
				return PlayerChar->IsDead();
			}
		}
		return false;
	}
}

bool UCWHUDLootingOverlay::EvaluateStackTheftRisk(
	const UWorld* World,
	const FCWItemStack& Stack,
	bool bIsInteractable,
	bool& bOutWillMarkStolen,
	bool& bOutWitnessed,
	int32& OutEstimatedBounty,
	FString& OutOwnerDisplayName)
{
	bOutWillMarkStolen = false;
	bOutWitnessed = false;
	OutEstimatedBounty = 0;
	OutOwnerDisplayName.Reset();

	const bool bHasExternalOwner = !Stack.OriginalOwnerID.IsNone()
		&& Stack.OriginalOwnerID != FName(TEXT("Player"))
		&& Stack.OriginalOwnerID != FName(TEXT("Corpse_Messenger"));
	bOutWillMarkStolen = bIsInteractable && (Stack.bIsStolen || bHasExternalOwner);
	if (!bOutWillMarkStolen || !World)
	{
		return bOutWillMarkStolen;
	}

	UCWPreemptiveFactTracker::PreviewTheftWitnessRisk(
		World, Stack.OriginalOwnerID, bOutWitnessed, OutEstimatedBounty, OutOwnerDisplayName);
	return true;
}

void UCWHUDLootingOverlay::OpenLooting(ACWHUD* HUD, ACWNPCCharacter* InNPC)
{
	if (!HUD || !InNPC || IsLootingPlayerDead(HUD)) { return; }

	HUD->CloseAllModalStates();
	HUD->bIsLootingActive = true;
	HUD->CurrentLootingNPC = InNPC;
	HUD->HoveredLootItemIndex = -1;

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}
}

void UCWHUDLootingOverlay::OpenInteractableLooting(ACWHUD* HUD, ACWInteractableActor* InInteractable)
{
	if (!HUD || !InInteractable || IsLootingPlayerDead(HUD)) { return; }

	if (UWorld* World = HUD->GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldSimulation)
			{
				InInteractable->EnsureContainerInitialized(GM->WorldSimulation);
			}
		}
	}

	HUD->CloseAllModalStates();
	HUD->bIsLootingActive = true;
	HUD->CurrentLootingInteractable = InInteractable;
	HUD->HoveredLootItemIndex = -1;

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}
}

void UCWHUDLootingOverlay::CloseLooting(ACWHUD* HUD)
{
	if (!HUD) { return; }

	HUD->bIsLootingActive = false;
	HUD->CurrentLootingNPC = nullptr;
	HUD->CurrentLootingInteractable = nullptr;
	HUD->HoveredLootItemIndex = -1;

	HUD->LastUIClosedTime = FPlatformTime::Seconds();
	if (APlayerController* MyPC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(MyPC->GetPawn()))
		{
			PlayerChar->NotifyUIClosed();
		}
		MyPC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		MyPC->SetInputMode(InputMode);
	}
}

bool UCWHUDLootingOverlay::GetLootingTargetInfo(ACWHUD* HUD, FName& OutContainerID,
	FString& OutHeaderTitle, FString& OutEmptyMsg, bool& bOutIsInteractable)
{
	return ResolveLootingTarget(HUD, OutContainerID, OutHeaderTitle, OutEmptyMsg, bOutIsInteractable);
}

void UCWHUDLootingOverlay::LootItem(ACWHUD* HUD, int32 ItemIndex)
{
	if (!HUD) { return; }

	FName ContainerID;
	FString HeaderTitle;
	FString EmptyMsg;
	bool bIsInteractable = false;
	if (!ResolveLootingTarget(HUD, ContainerID, HeaderTitle, EmptyMsg, bIsInteractable))
	{
		return;
	}

	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState) return;

	const FCWItemStackContainer* CorpseCont = GM->WorldState->FindContainer(ContainerID);
	if (!CorpseCont || !CorpseCont->Stacks.IsValidIndex(ItemIndex)) return;

	FCWItemStack TargetStack = CorpseCont->Stacks[ItemIndex];
	if (TargetStack.Count <= 0) return;

	bool bOk = GM->WorldSimulation->MoveItem(
		ContainerID,
		FName(TEXT("Player_Inventory")),
		TargetStack.ItemID,
		TargetStack.Count,
		false,
		FName(TEXT("Player"))
	);

	if (bOk)
	{
		const FString ItemName = FCWItemUtils::GetItemDisplayName(TargetStack.ItemID).ToString();

		HUD->ShowNotification(FString::Printf(TEXT("【物品拾取】获得 %s x%d"), *ItemName, TargetStack.Count), FLinearColor(1.0f, 0.88f, 0.35f));

		if (APlayerController* PC = HUD->GetOwningPlayerController())
		{
			if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
			{
				if (PlayerChar->SpecialStats)
				{
					bool bWillMarkStolen = false;
					bool bWitnessed = false;
					int32 EstBounty = 0;
					FString OwnerName;
					// Pass bWitnessPresent=false to MoveItem above so MoveItem doesn't add +50 on top of CaptureTheftFact's +20.
					if (EvaluateStackTheftRisk(World, TargetStack, bIsInteractable, bWillMarkStolen, bWitnessed, EstBounty, OwnerName))
					{
						UCWPreemptiveFactTracker::CaptureTheftFact(GM->WorldSimulation, TargetStack.ItemID, TargetStack.OriginalOwnerID);
					}
					if (const FCWItemStackContainer* PlayerInv = GM->WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
					{
						PlayerChar->SpecialStats->RecalculateCarryWeight(PlayerInv->Stacks);
					}
					PlayerChar->SpecialStats->OnSpecialStatsChanged.Broadcast();
				}
				PlayerChar->UpdateMovementConstraints();
			}
		}

		// MoveItem 可能触发 WorldState->Containers TMap 重哈希，必须重新查找避免 UAF
		int32 RemainingCount = 0;
		if (const FCWItemStackContainer* UpdatedCont = GM->WorldState->FindContainer(ContainerID))
		{
			for (const FCWItemStack& Stk : UpdatedCont->Stacks)
			{
				if (Stk.Count > 0) RemainingCount++;
			}
		}
		if (RemainingCount == 0)
		{
			if (bIsInteractable && HUD->CurrentLootingInteractable)
			{
				HUD->CurrentLootingInteractable->SyncOpenedStateFromContainer(GM->WorldState);
			}
			HUD->ShowNotification(bIsInteractable ? TEXT("【搜取完成】容器内物品已全部收入行囊！") : TEXT("【搜刮完成】尸体战利品已全部拾取！"), FLinearColor(0.3f, 1.0f, 0.45f));
			HUD->CloseLooting();
		}
	}
}

void UCWHUDLootingOverlay::LootAllItems(ACWHUD* HUD)
{
	if (!HUD) { return; }

	FName ContainerID;
	FString HeaderTitle;
	FString EmptyMsg;
	bool bIsInteractable = false;
	if (!ResolveLootingTarget(HUD, ContainerID, HeaderTitle, EmptyMsg, bIsInteractable))
	{
		return;
	}

	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState) return;

	const FCWItemStackContainer* CorpseCont = GM->WorldState->FindContainer(ContainerID);
	if (!CorpseCont) return;

	int32 TotalTaken = 0;
	TArray<FCWItemStack> StacksToMove = CorpseCont->Stacks;
	APlayerController* PC = HUD->GetOwningPlayerController();
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;

	for (const FCWItemStack& Stk : StacksToMove)
	{
		if (Stk.Count > 0)
		{
			bool bOk = GM->WorldSimulation->MoveItem(
				ContainerID,
				FName(TEXT("Player_Inventory")),
				Stk.ItemID,
				Stk.Count,
				false,
				FName(TEXT("Player"))
			);
			if (bOk)
			{
				TotalTaken++;
				bool bWillMarkStolen = false;
				bool bWitnessed = false;
				int32 EstBounty = 0;
				FString OwnerName;
				if (EvaluateStackTheftRisk(World, Stk, bIsInteractable, bWillMarkStolen, bWitnessed, EstBounty, OwnerName))
				{
					UCWPreemptiveFactTracker::CaptureTheftFact(GM->WorldSimulation, Stk.ItemID, Stk.OriginalOwnerID);
				}
			}
		}
	}

	if (TotalTaken > 0)
	{
		HUD->ShowNotification(TEXT("【全部拾取】已将全部物品转移至随身行囊！"), FLinearColor(0.25f, 1.0f, 0.45f));

		if (PlayerChar)
		{
			if (PlayerChar->SpecialStats)
			{
				if (const FCWItemStackContainer* PlayerInv = GM->WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
				{
					PlayerChar->SpecialStats->RecalculateCarryWeight(PlayerInv->Stacks);
				}
				PlayerChar->SpecialStats->OnSpecialStatsChanged.Broadcast();
			}
			PlayerChar->UpdateMovementConstraints();
		}
	}

	if (bIsInteractable && HUD->CurrentLootingInteractable)
	{
		HUD->CurrentLootingInteractable->SyncOpenedStateFromContainer(GM->WorldState);
	}

	HUD->CloseLooting();
}

// ============================================================================
// 活体双向顺手牵羊 / 潜行栽赃模态 (Steal / Plant)
// ============================================================================

void UCWHUDLootingOverlay::OpenPickpocketing(ACWHUD* HUD, ACWNPCCharacter* InNPC)
{
	if (!HUD || !InNPC || InNPC->IsDead() || IsLootingPlayerDead(HUD)) { return; }
	HUD->CloseAllModalStates();
	HUD->bIsPickpocketActive = true;
	HUD->CurrentPickpocketNPC = InNPC;
	HUD->HoveredStealItemIndex = -1;
	HUD->bPickpocketCloseHovered = false;

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}
}

void UCWHUDLootingOverlay::ClosePickpocketing(ACWHUD* HUD)
{
	if (!HUD) { return; }

	HUD->bIsPickpocketActive = false;
	HUD->CurrentPickpocketNPC = nullptr;
	HUD->HoveredStealItemIndex = -1;
	HUD->bPickpocketCloseHovered = false;
	HUD->PickpocketStealButtonRects.Empty();
	HUD->PickpocketSuccessChances.Empty();

	HUD->LastUIClosedTime = FPlatformTime::Seconds();
	if (APlayerController* MyPC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(MyPC->GetPawn()))
		{
			PlayerChar->NotifyUIClosed();
		}
		MyPC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		MyPC->SetInputMode(InputMode);
	}
}

void UCWHUDLootingOverlay::StealItem(ACWHUD* HUD, int32 ItemIndex)
{
	if (!HUD) { return; }

	const FCWPickpocketAttemptResult Result = UCWInteractionFlowDispatcher::ExecutePickpocketAttempt(HUD->GetWorld(), HUD->CurrentPickpocketNPC, ItemIndex);
	if (!Result.bValidAttempt)
	{
		return;
	}

	if (Result.bShouldCloseModal)
	{
		HUD->ClosePickpocketing();
	}
	if (!Result.NotificationMsg.IsEmpty())
	{
		HUD->ShowNotification(Result.NotificationMsg, Result.NotificationColor);
	}
	if (!Result.SecondaryNotificationMsg.IsEmpty())
	{
		HUD->ShowNotification(Result.SecondaryNotificationMsg, Result.SecondaryNotificationColor);
	}
}

void UCWHUDLootingOverlay::PlantItem(ACWHUD* HUD, int32 PlayerInvIndex)
{
	if (!HUD) { return; }

	const FCWPickpocketAttemptResult Result = UCWInteractionFlowDispatcher::ExecutePlantItemAttempt(HUD->GetWorld(), HUD->CurrentPickpocketNPC, PlayerInvIndex);
	if (!Result.bValidAttempt)
	{
		return;
	}
	if (Result.bShouldCloseModal)
	{
		HUD->ClosePickpocketing();
	}
	if (!Result.NotificationMsg.IsEmpty())
	{
		HUD->ShowNotification(Result.NotificationMsg, Result.NotificationColor);
	}
}
