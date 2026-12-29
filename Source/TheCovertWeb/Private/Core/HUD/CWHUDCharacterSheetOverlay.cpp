// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWHUDCharacterSheetOverlay.cpp
 * @brief 角色档案模态窗口（快捷键 K）的状态切换与输入模式控制器
 *
 * 职责边界：
 * - 管理角色档案开启/关闭状态互斥（调用 CloseAllModalStates）；
 * - 统一协调鼠标游标、GameAndUI/GameOnly 输入模式切换及角色关闭防穿透通知（NotifyUIClosed）；
 * - 若配置了独立蓝图子类 CharacterSheetWidgetClass，则同步维护其视口挂载生命周期。
 */

#include "Core/HUD/CWHUDCharacterSheetOverlay.h"

#include "Character/CWCharacter.h"
#include "Core/CWHUD.h"
#include "GameFramework/PlayerController.h"
#include "UI/CWCharacterSheetWidget.h"

void UCWHUDCharacterSheetOverlay::ToggleCharacterSheet(ACWHUD* HUD)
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

void UCWHUDCharacterSheetOverlay::OpenCharacterSheet(ACWHUD* HUD)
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
	HUD->bCloseButtonHovered = false;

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

void UCWHUDCharacterSheetOverlay::CloseCharacterSheet(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}

	HUD->bIsCharacterSheetActive = false;
	HUD->bCloseButtonHovered = false;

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
