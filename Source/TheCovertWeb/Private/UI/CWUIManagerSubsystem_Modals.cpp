// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWUIManagerSubsystem.h"
#include "AI/CWAIController.h"
#include "Blueprint/UserWidget.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Core/CWSaveManager.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Inventory/CWItemActor.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWCharacterSheetWidget.h"
#include "UI/CWInventoryWidget.h"

// ==========================================================================
// Migrated from CWHUDCompassRenderer.cpp
// ==========================================================================
/**
 * @file CWHUDCompassRenderer.cpp
 * @brief HUD 飘字伤害队列与顶部浮动通知队列的业务写入器
 *
 * 架构说明：
 * - Phase 3 UMG 收口后，罗盘/准星/战斗条/飘字/通知的屏幕渲染已全部迁入 UCWHUDRootWidget；
 * - 本文件仅负责维护 ACWHUD 上的飘字与通知数据队列，并施加有界容量与数值合法性防护。
 */



namespace CWHUDCompassDetail
{
	/** @brief 同屏飘字数据队列上限，防止高频范围攻击导致队列无限增长 */
	constexpr int32 MaxActiveFloatingDamages = 32;

	/** @brief 顶部通知队列同时保留上限（超出时按 FIFO 淘汰最早条目） */
	constexpr int32 MaxActiveNotifications = 4;

	/** @brief 单条浮动通知最短存活时长（秒），防止 0/负值导致透明度进度除零 */
	constexpr float MinNotificationDurationSec = 0.5f;

	/** @brief 飘字默认存活时长（秒） */
	constexpr float DefaultFloatingDamageLifeSec = 0.9f;
}

void UCWUIManagerSubsystem::AddFloatingDamage(ACWHUD* HUD, float InDamage, bool bInCrit, const FVector& InWorldLoc)
{
	// 入口防卫：过滤空 HUD 与 NaN/Inf 非法伤害值
	if (!HUD || !FMath::IsFinite(InDamage))
	{
		return;
	}

	static const float StaggerOffsets[5] = { 0.0f, -28.0f, 28.0f, -14.0f, 16.0f };
	FCWFloatingDamage NewDmg;
	NewDmg.Damage = InDamage;
	NewDmg.bCritical = bInCrit;
	NewDmg.WorldLocation = InWorldLoc;
	NewDmg.RemainingLife = CWHUDCompassDetail::DefaultFloatingDamageLifeSec;
	NewDmg.HorizontalOffset = StaggerOffsets[HUD->GetActiveFloatingDamages().Num() % 5];

	// 有界队列保护：超出上限时淘汰最旧的飘字条目
	if (HUD->GetActiveFloatingDamages().Num() >= CWHUDCompassDetail::MaxActiveFloatingDamages)
	{
		HUD->GetActiveFloatingDamages().RemoveAt(0);
	}
	HUD->GetActiveFloatingDamages().Add(NewDmg);
}

void UCWUIManagerSubsystem::AddCombatCallout(ACWHUD* HUD, const FString& Label, FLinearColor Color, const FVector& InWorldLoc, bool bEmphasize)
{
	if (!HUD || Label.TrimStartAndEnd().IsEmpty())
	{
		return;
	}

	static const float CalloutOffsets[4] = { -18.0f, 22.0f, -34.0f, 34.0f };
	FCWFloatingDamage NewCallout;
	NewCallout.CustomLabel = Label;
	NewCallout.CustomColor = Color;
	NewCallout.bHasCustomStyle = true;
	NewCallout.bCritical = bEmphasize;
	NewCallout.WorldLocation = InWorldLoc;
	NewCallout.RemainingLife = bEmphasize ? 1.15f : 0.95f;
	NewCallout.HorizontalOffset = CalloutOffsets[HUD->GetActiveFloatingDamages().Num() % 4];

	if (HUD->GetActiveFloatingDamages().Num() >= CWHUDCompassDetail::MaxActiveFloatingDamages)
	{
		HUD->GetActiveFloatingDamages().RemoveAt(0);
	}
	HUD->GetActiveFloatingDamages().Add(NewCallout);
}

void UCWUIManagerSubsystem::ShowNotification(ACWHUD* HUD, const FString& Message, FLinearColor Color, float Duration)
{
	// 入口防卫：忽略空 HUD 或纯空白通知，避免占满 4 槽通知条
	if (!HUD || Message.TrimStartAndEnd().IsEmpty())
	{
		return;
	}

	// 兜底合法时长：防止外部传入 0/负数或 NaN 导致 UI 淡出比例计算除零
	const float SafeDuration = FMath::IsFinite(Duration)
		? FMath::Max(Duration, CWHUDCompassDetail::MinNotificationDurationSec)
		: 3.0f;

	// 同文案去重就地刷新，防止连续出招/提示堆叠遮挡顶部罗盘
	for (FCWHUDNotification& Existing : HUD->ActiveNotifications)
	{
		if (Existing.Message == Message)
		{
			Existing.Color = Color;
			Existing.RemainingTime = SafeDuration;
			Existing.TotalDuration = SafeDuration;
			return;
		}
	}

	FCWHUDNotification Notif;
	Notif.Message = Message;
	Notif.Color = Color;
	Notif.RemainingTime = SafeDuration;
	Notif.TotalDuration = SafeDuration;

	if (HUD->ActiveNotifications.Num() >= CWHUDCompassDetail::MaxActiveNotifications)
	{
		HUD->ActiveNotifications.RemoveAt(0);
	}
	HUD->ActiveNotifications.Add(Notif);
}

// ==========================================================================
// Migrated from CWHUDInventoryOverlay.cpp
// ==========================================================================
/**
 * @file CWHUDInventoryOverlay.cpp
 * @brief 随身行囊（物品使用/丢弃）与文书阅读模态的业务状态控制器
 *
 * 架构说明：
 * - 负责行囊开关、物品丢弃至场景地面、消耗品/文书使用结算与输入模式切换；
 * - 视觉呈现已全部迁入 UCWHUDRootWidget_Inventory。
 */




void UCWUIManagerSubsystem::ToggleInventory(ACWHUD* HUD)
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

void UCWUIManagerSubsystem::OpenInventory(ACWHUD* HUD)
{
	if (!HUD || IsOverlayPlayerDead(HUD)) { return; }

	if (HUD->bIsDialogueActive)
	{
		return;
	}

	HUD->CloseAllModalStates();
	HUD->bIsInventoryActive = true;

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

void UCWUIManagerSubsystem::DropInventoryItem(ACWHUD* HUD, int32 ItemIndex)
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

void UCWUIManagerSubsystem::UseInventoryItem(ACWHUD* HUD, int32 ItemIndex)
{
	FCWInventoryUseResult Unused;
	UseInventoryItemWithResult(HUD, ItemIndex, Unused);
}

bool UCWUIManagerSubsystem::UseInventoryItemWithResult(ACWHUD* HUD, int32 ItemIndex, FCWInventoryUseResult& OutResult)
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

void UCWUIManagerSubsystem::CloseInventory(ACWHUD* HUD)
{
	if (!HUD) { return; }

	HUD->bIsInventoryActive = false;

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

void UCWUIManagerSubsystem::OpenDocumentReader(ACWHUD* HUD, const FText& InTitle, const FText& InBody)
{
	if (!HUD || IsOverlayPlayerDead(HUD)) { return; }

	HUD->SetReadingDocument(true);
	HUD->SetActiveDocumentTitle(InTitle);
	HUD->SetActiveDocumentBody(InBody);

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

void UCWUIManagerSubsystem::CloseDocumentReader(ACWHUD* HUD)
{
	if (!HUD) { return; }

	HUD->SetReadingDocument(false);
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

// ==========================================================================
// Migrated from CWHUDCharacterSheetOverlay.cpp
// ==========================================================================
/**
 * @file CWHUDCharacterSheetOverlay.cpp
 * @brief 角色档案模态窗口（快捷键 K）的状态切换与输入模式控制器
 *
 * 职责边界：
 * - 管理角色档案开启/关闭状态互斥（调用 CloseAllModalStates）；
 * - 统一协调鼠标游标、GameAndUI/GameOnly 输入模式切换及角色关闭防穿透通知（NotifyUIClosed）；
 * - 若配置了独立蓝图子类 CharacterSheetWidgetClass，则同步维护其视口挂载生命周期。
 */



void UCWUIManagerSubsystem::ToggleCharacterSheet(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	if (HUD->bIsCharacterSheetActive)
	{
		CloseCharacterSheet(HUD);
	}
	else
	{
		OpenCharacterSheet(HUD);
	}
}

void UCWUIManagerSubsystem::OpenCharacterSheet(ACWHUD* HUD)
{
	// 对话交涉或阵亡期间禁止切换至角色档案，避免打断当前对话上下文
	if (!HUD || HUD->bIsDialogueActive)
	{
		return;
	}
	if (const APlayerController* PC = HUD->GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}

	// 互斥收口：先关闭其它所有已打开模态，再激活角色档案标志
	HUD->CloseAllModalStates();
	HUD->bIsCharacterSheetActive = true;

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);

		// 可选独立 UMG 蓝图覆盖层挂载（若项目未配置则由 UCWHUDRootWidget 统一渲染）
		if (HUD->CharacterSheetWidgetClass)
		{
			if (!HUD->ActiveCharacterSheetWidget)
			{
				HUD->ActiveCharacterSheetWidget = CreateWidget<UCWCharacterSheetWidget>(PC, HUD->CharacterSheetWidgetClass);
			}
			if (HUD->ActiveCharacterSheetWidget)
			{
				if (!HUD->ActiveCharacterSheetWidget->IsInViewport())
				{
					HUD->ActiveCharacterSheetWidget->AddToViewport(10);
				}
				HUD->ActiveCharacterSheetWidget->OnModalOpened();
			}
		}
	}
}

void UCWUIManagerSubsystem::CloseCharacterSheet(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->bIsCharacterSheetActive = false;

	if (HUD->ActiveCharacterSheetWidget && HUD->ActiveCharacterSheetWidget->IsInViewport())
	{
		HUD->ActiveCharacterSheetWidget->OnModalClosed();
		HUD->ActiveCharacterSheetWidget->RemoveFromParent();
	}

	// 记录关闭时间戳并通知角色层进入短暂防误触冷却，避免关闭瞬间左键触发攻击
	HUD->LastUIClosedTime = FPlatformTime::Seconds();
	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()))
		{
			PlayerChar->NotifyUIClosed();
		}
		PC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
	}
}

// ==========================================================================
// Migrated from CWHUDPauseOverlay.cpp
// ==========================================================================
/**
 * @file CWHUDPauseOverlay.cpp
 * @brief 系统暂停菜单与存/读档浏览器状态控制器
 *
 * 职责边界：
 * - 控制暂停主菜单、存档浏览器、读档浏览器三态子页面流转；
 * - 统一管理输入模式切换与关闭防穿透冷却；
 * - 通过 UCWSaveManager 刷新槽位列表缓存，供 UCWHUDRootWidget_PauseMenu 渲染消费。
 */



void UCWUIManagerSubsystem::OpenPauseMenu(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	// 互斥关闭其他模态并重置到暂停主菜单根页
	HUD->CloseAllModalStates();
	HUD->bIsPauseMenuActive = true;
	HUD->bDeathScreenMode = false;
	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;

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

void UCWUIManagerSubsystem::OpenDeathMenu(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->CloseAllModalStates();
	HUD->bIsPauseMenuActive = true;
	HUD->bDeathScreenMode = true;
	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;
	HUD->RefreshSaveSlotList();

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

void UCWUIManagerSubsystem::ClosePauseMenu(ACWHUD* HUD)
{
	if (!HUD || HUD->bDeathScreenMode)
	{
		return;
	}

	HUD->bIsPauseMenuActive = false;
	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;

	// 记录关闭时刻并恢复纯游戏操作输入模式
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

void UCWUIManagerSubsystem::TogglePauseMenu(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	if (HUD->bIsPauseMenuActive)
	{
		// 若当前处于存/读档二级子页，按 Esc 优先返回暂停主菜单而非直接退出
		if (HUD->PauseSubMenuMode != ECWPauseSubMenuMode::Main)
		{
			HUD->BackToPauseMainMenu();
		}
		else if (!HUD->bDeathScreenMode)
		{
			HUD->ClosePauseMenu();
		}
	}
	else
	{
		OpenPauseMenu(HUD);
	}
}

void UCWUIManagerSubsystem::OpenSaveGameBrowser(ACWHUD* HUD)
{
	if (!HUD || HUD->bDeathScreenMode)
	{
		return;
	}

	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::SaveGameBrowser;
	HUD->RefreshSaveSlotList();
}

void UCWUIManagerSubsystem::OpenLoadGameBrowser(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::LoadGameBrowser;
	HUD->RefreshSaveSlotList();
}

void UCWUIManagerSubsystem::BackToPauseMainMenu(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;
}

void UCWUIManagerSubsystem::RefreshSaveSlotList(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	if (UCWSaveManager* SaveMgr = UCWSaveManager::Get(HUD))
	{
		SaveMgr->EnumerateSaveSlots(HUD->GetCachedSaveSlots(), true);
	}
}

// ==========================================================================
// Migrated from CWHUDQuestLogOverlay.cpp
// ==========================================================================
/**
 * @file CWHUDQuestLogOverlay.cpp
 * @brief 任务图谱状态角标与生命周期文案格式化实现
 *
 * 架构说明：
 * - Phase 3 UMG 收口后，任务图谱视觉渲染已统一由 UCWHUDRootWidget（CWHUDRootWidget_QuestLog.cpp）承担；
 * - 本文件仅保留无状态的中文角标映射纯函数，供 UMG 视图层与遥测/诊断模块复用。
 */


FString UCWUIManagerSubsystem::FormatObjectiveStateBadge(ECWQuestObjectiveState State)
{
	switch (State)
	{
	case ECWQuestObjectiveState::Active:                        return TEXT("[进行中]");
	case ECWQuestObjectiveState::Completed:                     return TEXT("[已完成]");
	case ECWQuestObjectiveState::Invalidated:                   return TEXT("[前提已破坏]");
	case ECWQuestObjectiveState::SkippedResolved:               return TEXT("[已跳过收束]");
	case ECWQuestObjectiveState::ActivePendingNarrativeCatchup: return TEXT("[待叙事补述]");
	default:                                                    return TEXT("[未激活]");
	}
}

FString UCWUIManagerSubsystem::FormatLifecycleBadge(ECWQuestLifecycle Lifecycle)
{
	switch (Lifecycle)
	{
	case ECWQuestLifecycle::Active:   return TEXT("活跃");
	case ECWQuestLifecycle::Resolved: return TEXT("已解决");
	case ECWQuestLifecycle::Failed:   return TEXT("已失败");
	default:                          return TEXT("潜伏");
	}
}
