// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWHUDInventoryOverlay.cpp
 * @brief 随身行囊（物品使用/丢弃）与文书阅读模态的业务状态控制器
 *
 * 架构说明：
 * - 负责行囊开关、物品丢弃至场景地面、消耗品/文书使用结算与输入模式切换；
 * - 视觉呈现已全部迁入 UCWHUDRootWidget_Inventory。
 */

#include "Core/HUD/CWHUDInventoryOverlay.h"
#include "Core/CWHUD.h"
#include "UI/CWInventoryWidget.h"
#include "Blueprint/UserWidget.h"
#include "Character/CWCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWLog.h"
#include "Inventory/CWItemActor.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWAIController.h"
#include "Interaction/CWInteractionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameplayTagContainer.h"



void UCWHUDInventoryOverlay::ToggleInventory(ACWHUD* HUD)
{
	if (!HUD) { return; }

	if (HUD->bIsInventoryActive)
	{
		HUD->CloseInventory();
	}
	else
	{
		OpenInventory(HUD);
	}
}

namespace
{
	bool IsOverlayPlayerDead(const ACWHUD* HUD)
	{
		if (!HUD)
		{
			return false;
		}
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

void UCWHUDInventoryOverlay::OpenInventory(ACWHUD* HUD)
{
	if (!HUD || IsOverlayPlayerDead(HUD)) { return; }

	if (HUD->bIsDialogueActive)
	{
		return;
	}

	HUD->CloseAllModalStates();
	HUD->bIsInventoryActive = true;
	HUD->bCloseButtonHovered = false;
	HUD->InventoryCategoryFilter = 0;
	HUD->SelectedInventorySlotIndex = 0;
	HUD->HoveredInventorySlotIndex = -1;

	// Seamless inventory modal - world ticks smoothly without pause stutter

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);

		// 现代化 UMG 控件托管与装配
		if (HUD->InventoryWidgetClass)
		{
			if (!HUD->ActiveInventoryWidget)
			{
				HUD->ActiveInventoryWidget = CreateWidget<UCWInventoryWidget>(PC, HUD->InventoryWidgetClass);
			}
			if (HUD->ActiveInventoryWidget)
			{
				if (!HUD->ActiveInventoryWidget->IsInViewport())
				{
					HUD->ActiveInventoryWidget->AddToViewport(10);
				}
				HUD->ActiveInventoryWidget->OnModalOpened();
			}
		}
	}
}

void UCWHUDInventoryOverlay::DropInventoryItem(ACWHUD* HUD, int32 ItemIndex)
{
	if (!HUD) { return; }
	if (IsOverlayPlayerDead(HUD))
	{
		HUD->ShowNotification(TEXT("【阵亡状态】无法丢弃物品。"), FLinearColor(1.0f, 0.35f, 0.28f), 2.5f);
		return;
	}

	UWorld* World = HUD->GetWorld();
	if (!World)
	{
		return;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldState || !GM->WorldSimulation)
	{
		return;
	}

	const FName PlayerInvID(TEXT("Player_Inventory"));
	const FCWItemStackContainer* Inv = GM->WorldState->FindContainer(PlayerInvID);
	if (!Inv || !Inv->Stacks.IsValidIndex(ItemIndex))
	{
		return;
	}

	const FCWItemStack DroppedStack = Inv->Stacks[ItemIndex];
	const FName ItemID = DroppedStack.ItemID;
	if (ItemID == FName(TEXT("Item_PlayerCoins")))
	{
		HUD->ShowNotification(TEXT("【行囊】行省银币无法丢弃到地面。"), FLinearColor(0.96f, 0.78f, 0.30f), 2.5f);
		return;
	}
	const bool bStolen = DroppedStack.bIsStolen;
	const FName OriginalOwner = DroppedStack.OriginalOwnerID;

	APlayerController* PC = HUD->GetOwningPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}

	// 1. Perform transaction via single-writer WorldSimulation
	const FName GroundContainerID(TEXT("Ground"));
	const bool bTransferred = GM->WorldSimulation->MoveItem(PlayerInvID, GroundContainerID, ItemID, 1, false, FName(TEXT("Player")));
	if (!bTransferred)
	{
		UE_LOG(LogCW, Warning, TEXT("[Inventory] MoveItem rejected dropping %s"), *ItemID.ToString());
		return;
	}

	// 2. Spawn physical item actor into world with physics launch
	const FVector Forward = Pawn->GetActorForwardVector();
	const FVector SpawnLoc = Pawn->GetActorLocation() + (Forward * 85.0f) + FVector(0.f, 0.f, 25.0f);
	const FVector LaunchVel = (Forward * 260.0f) + FVector(0.f, 0.f, 160.0f);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACWItemActor* DroppedActor = World->SpawnActor<ACWItemActor>(ACWItemActor::StaticClass(), SpawnLoc, FRotator::ZeroRotator, SpawnParams);
	if (DroppedActor)
	{
		DroppedActor->Tags.AddUnique(FName(TEXT("CWRuntimeDropped")));
		DroppedActor->ItemUniqueId = ItemID;
		DroppedActor->Count = 1;
		DroppedActor->bIsStolen = bStolen;
		DroppedActor->OriginalOwnerID = OriginalOwner;

		DroppedActor->DisplayName = FCWItemUtils::GetItemDisplayName(ItemID);

		DroppedActor->DropFrom(SpawnLoc, LaunchVel);
	}

	// 3. Recalculate carry weight & update movement constraints (重新查询容器，防止 MoveItem 扩容 TMap 后旧指针悬空)
	UCWSpecialStatsComponent* Stats = Pawn->FindComponentByClass<UCWSpecialStatsComponent>();
	if (Stats)
	{
		if (const FCWItemStackContainer* UpdatedInv = GM->WorldState->FindContainer(PlayerInvID))
		{
			Stats->RecalculateCarryWeight(UpdatedInv->Stacks);
		}
	}

	ACWCharacter* AIChar = Cast<ACWCharacter>(Pawn);
	if (AIChar)
	{
		AIChar->UpdateMovementConstraints();
	}

	UE_LOG(LogCW, Log, TEXT("[Inventory] Player dropped 1x %s into world at %s. New carry weight: %.1f kg"),
		*ItemID.ToString(), *SpawnLoc.ToString(), Stats ? Stats->CurrentCarryWeight : 0.f);
}

void UCWHUDInventoryOverlay::UseInventoryItem(ACWHUD* HUD, int32 ItemIndex)
{
	FCWInventoryUseResult Unused;
	UseInventoryItemWithResult(HUD, ItemIndex, Unused);
}

bool UCWHUDInventoryOverlay::UseInventoryItemWithResult(ACWHUD* HUD, int32 ItemIndex, FCWInventoryUseResult& OutResult)
{
	OutResult = FCWInventoryUseResult();
	if (!HUD) { return false; }

	OutResult = UCWInteractionFlowDispatcher::ExecuteUseInventoryItem(HUD->GetWorld(), ItemIndex);
	if (!OutResult.NotificationMsg.IsEmpty())
	{
		HUD->ShowNotification(OutResult.NotificationMsg, OutResult.NotificationColor, OutResult.NotificationDuration);
	}
	if (!OutResult.bHandled)
	{
		return false;
	}

	if (OutResult.bOpenDocument)
	{
		OpenDocumentReader(HUD, OutResult.DocumentTitle, OutResult.DocumentContent);
	}
	if (OutResult.bShowFloatingHeal)
	{
		HUD->AddFloatingDamage(OutResult.HealAmount, true, OutResult.FloatingLocation);
	}
	return true;
}

void UCWHUDInventoryOverlay::CloseInventory(ACWHUD* HUD)
{
	if (!HUD) { return; }

	HUD->bIsInventoryActive = false;
	HUD->bCloseButtonHovered = false;

	if (HUD->ActiveInventoryWidget && HUD->ActiveInventoryWidget->IsInViewport())
	{
		HUD->ActiveInventoryWidget->OnModalClosed();
		HUD->ActiveInventoryWidget->RemoveFromParent();
	}

	HUD->LastUIClosedTime = FPlatformTime::Seconds();
	if (APlayerController* MyPC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(MyPC->GetPawn()))
		{
			PlayerChar->NotifyUIClosed();
		}
	}

	if (!HUD->IsAnyModalOpen())
	{
		if (APlayerController* PC = HUD->GetOwningPlayerController())
		{
			PC->bShowMouseCursor = false;
			FInputModeGameOnly InputMode;
			PC->SetInputMode(InputMode);
		}
	}
}

void UCWHUDInventoryOverlay::OpenDocumentReader(ACWHUD* HUD, const FText& InTitle, const FText& InBody)
{
	if (!HUD || IsOverlayPlayerDead(HUD)) { return; }

	HUD->bIsReadingDocument = true;
	HUD->ActiveDocumentTitle = InTitle;
	HUD->ActiveDocumentBody = InBody;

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

void UCWHUDInventoryOverlay::CloseDocumentReader(ACWHUD* HUD)
{
	if (!HUD) { return; }

	HUD->bIsReadingDocument = false;
	HUD->LastUIClosedTime = FPlatformTime::Seconds();

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
		{
			PlayerChar->NotifyUIClosed();
		}

		if (HUD->bIsInventoryActive || HUD->bIsDialogueActive || HUD->bIsCharacterSheetActive ||
			HUD->bIsQuestLogActive || HUD->bIsMapActive || HUD->bIsLootingActive ||
			HUD->bIsPickpocketActive || HUD->bIsPauseMenuActive)
		{
			PC->bShowMouseCursor = true;
			PC->bEnableClickEvents = true;
			PC->bEnableMouseOverEvents = true;
			FInputModeGameAndUI InputMode;
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			InputMode.SetHideCursorDuringCapture(false);
			PC->SetInputMode(InputMode);
		}
		else
		{
			PC->bShowMouseCursor = false;
			FInputModeGameOnly InputMode;
			PC->SetInputMode(InputMode);
		}
	}
}
