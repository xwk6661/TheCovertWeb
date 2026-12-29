// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWHUDPauseOverlay.cpp
 * @brief 系统暂停菜单与存/读档浏览器状态控制器
 *
 * 职责边界：
 * - 控制暂停主菜单、存档浏览器、读档浏览器三态子页面流转；
 * - 统一管理输入模式切换与关闭防穿透冷却；
 * - 通过 UCWSaveManager 刷新槽位列表缓存，供 UCWHUDRootWidget_PauseMenu 渲染消费。
 */

#include "Core/HUD/CWHUDPauseOverlay.h"

#include "Character/CWCharacter.h"
#include "Core/CWHUD.h"
#include "Core/CWSaveManager.h"
#include "GameFramework/PlayerController.h"

void UCWHUDPauseOverlay::OpenPauseMenu(ACWHUD* HUD)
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
	HUD->HoveredPauseMenuItem = -1;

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

void UCWHUDPauseOverlay::OpenDeathMenu(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->CloseAllModalStates();
	HUD->bIsPauseMenuActive = true;
	HUD->bDeathScreenMode = true;
	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;
	HUD->HoveredPauseMenuItem = -1;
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

void UCWHUDPauseOverlay::ClosePauseMenu(ACWHUD* HUD)
{
	if (!HUD || HUD->bDeathScreenMode)
	{
		return;
	}

	HUD->bIsPauseMenuActive = false;
	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;
	HUD->HoveredPauseMenuItem = -1;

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

void UCWHUDPauseOverlay::TogglePauseMenu(ACWHUD* HUD)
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

void UCWHUDPauseOverlay::OpenSaveGameBrowser(ACWHUD* HUD)
{
	if (!HUD || HUD->bDeathScreenMode)
	{
		return;
	}

	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::SaveGameBrowser;
	HUD->RefreshSaveSlotList();
}

void UCWHUDPauseOverlay::OpenLoadGameBrowser(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::LoadGameBrowser;
	HUD->RefreshSaveSlotList();
}

void UCWHUDPauseOverlay::BackToPauseMainMenu(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->PauseSubMenuMode = ECWPauseSubMenuMode::Main;
}

void UCWHUDPauseOverlay::RefreshSaveSlotList(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	if (UCWSaveManager* SaveMgr = UCWSaveManager::Get(HUD))
	{
		SaveMgr->EnumerateSaveSlots(HUD->CachedSaveSlots, true);
	}
}
