// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWUIManagerSubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Character/CWCharacter.h"
#include "Character/CWInputConfigDataAsset.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWCombatTypes.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Core/CWProjectSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "InputCoreTypes.h"
#include "Interaction/CWInteractableActor.h"
#include "Json.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Simulation/CWWorldState.h"
#include "TimerManager.h"
#include "UI/CWHUDRootWidget.h"
#include "UnrealClient.h"

namespace CWUMGCVars
{
	/** @brief -1 = 跟随 Project Settings；0 = 隐藏 UMG（调试用）；1 = 强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMG(
		TEXT("cw.UI.UMG"),
		-1,
		TEXT("TheCovertWeb UMG 常驻 HUD 开关。-1=跟随 Project Settings（默认），0=隐藏 UMG（调试用，旧 Canvas 渲染已退场），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 任务日志强制 Canvas；1 = 任务日志强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGQuestLog(
		TEXT("cw.UI.UMG.QuestLog"),
		-1,
		TEXT("TheCovertWeb 任务日志 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 商路地图强制隐藏；1 = 商路地图强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGMap(
		TEXT("cw.UI.UMG.Map"),
		-1,
		TEXT("TheCovertWeb 商路地图 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 对话/交涉强制 Canvas；1 = 对话/交涉强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGDialogue(
		TEXT("cw.UI.UMG.Dialogue"),
		-1,
		TEXT("TheCovertWeb 对话/交涉 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 搜刮/扒窃强制 Canvas；1 = 强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGLooting(
		TEXT("cw.UI.UMG.Looting"),
		-1,
		TEXT("TheCovertWeb 搜刮/扒窃 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 暂停/存档/读档强制 Canvas；1 = 强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGPause(
		TEXT("cw.UI.UMG.Pause"),
		-1,
		TEXT("TheCovertWeb 暂停/存档/读档 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 背包/文书强制 Canvas；1 = 强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGInventory(
		TEXT("cw.UI.UMG.Inventory"),
		-1,
		TEXT("TheCovertWeb 背包/文书 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);

	/** @brief -1 = 跟随全局 UMG；0 = 角色档案强制 Canvas；1 = 强制 UMG */
	static TAutoConsoleVariable<int32> CVarUseUMGCharacterSheet(
		TEXT("cw.UI.UMG.CharacterSheet"),
		-1,
		TEXT("TheCovertWeb 角色档案 UMG 开关。-1=跟随全局（默认），0=隐藏该面板 UMG（调试用），1=强制 UMG。"),
		ECVF_Default);
}

bool UCWUIManagerSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UCWUIManagerSubsystem::Deinitialize()
{
	ReleaseHUDWidget();
	Super::Deinitialize();
}

UCWUIManagerSubsystem* UCWUIManagerSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	const UWorld* World = WorldContext->GetWorld();
	return World ? World->GetSubsystem<UCWUIManagerSubsystem>() : nullptr;
}

void UCWUIManagerSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	PendingDirtyFlags = ECWUIDirtyFlags::All;
	bHasSyncedOnce = false;
}

ACWHUD* UCWUIManagerSubsystem::GetActiveHUD(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	const UWorld* World = WorldContext->GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
}

bool UCWUIManagerSubsystem::ResolveUMGEnabledSetting()
{
	const int32 Override = CWUMGCVars::CVarUseUMG.GetValueOnAnyThread();
	if (Override == 0)
	{
		return false;
	}
	if (Override == 1)
	{
		return true;
	}
	return UCWProjectSettings::Get()->bUseUMGUI;
}

bool UCWUIManagerSubsystem::IsUMGEnabled() const
{
	return ResolveUMGEnabledSetting();
}

bool UCWUIManagerSubsystem::IsQuestLogUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGQuestLog.GetValueOnAnyThread();
	return Override != 0;
}

bool UCWUIManagerSubsystem::IsDialogueUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGDialogue.GetValueOnAnyThread();
	return Override != 0;
}

bool UCWUIManagerSubsystem::IsMapUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGMap.GetValueOnAnyThread();
	return Override != 0;
}

bool UCWUIManagerSubsystem::IsLootingUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGLooting.GetValueOnAnyThread();
	return Override != 0;
}

bool UCWUIManagerSubsystem::IsPauseUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGPause.GetValueOnAnyThread();
	return Override != 0;
}

bool UCWUIManagerSubsystem::IsInventoryUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGInventory.GetValueOnAnyThread();
	return Override != 0;
}

bool UCWUIManagerSubsystem::IsCharacterSheetUMGEnabled() const
{
	if (!IsUMGEnabled())
	{
		return false;
	}
	const int32 Override = CWUMGCVars::CVarUseUMGCharacterSheet.GetValueOnAnyThread();
	return Override != 0;
}

UCWHUDRootWidget* UCWUIManagerSubsystem::EnsureHUDWidget(ACWHUD* HUD)
{
	if (!IsUMGEnabled())
	{
		// 运行时 cw.UI.UMG 0 立即撤下已挂载的 UMG 层，用于调试隔离测试（旧 Canvas 绘制已退场）。
		ReleaseHUDWidget();
		return nullptr;
	}
	if (!HUD)
	{
		return nullptr;
	}

	if (HUDWidget)
	{
		if (HUDWidget->IsInViewport())
		{
			return HUDWidget;
		}
		HUDWidget->AddToViewport(0);
		return HUDWidget;
	}

	APlayerController* PC = HUD->GetOwningPlayerController();
	if (!PC)
	{
		return nullptr;
	}

	TSubclassOf<UCWHUDRootWidget> RootClass = UCWHUDRootWidget::StaticClass();
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		RootClass = Settings->ResolveHUDRootWidgetClass(RootClass);
	}
	HUDWidget = CreateWidget<UCWHUDRootWidget>(PC, RootClass);
	if (!HUDWidget)
	{
		UE_LOG(LogCW, Warning, TEXT("[CWUMG] HUD 根控件创建失败，回退 Canvas HUD。"));
		return nullptr;
	}

	HUDWidget->EnsureDesignerWidgetTree();
	if (!HUDWidget->IsTreeBuilt())
	{
		UE_LOG(LogCW, Warning, TEXT("[CWUMG] HUD WidgetTree 构建失败，回退 Canvas HUD。"));
		HUDWidget = nullptr;
		return nullptr;
	}

	HUDWidget->AddToViewport(0);
	HUDWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	UE_LOG(LogCW, Log, TEXT("[CWUMG] HUD 常驻层已启用（C++ WidgetTree，ZOrder=0，Widgets=%d）。"),
		HUDWidget->CountWidgets());
	return HUDWidget;
}

void UCWUIManagerSubsystem::RefreshHUD(ACWHUD* HUD, bool bModalOpen)
{
	if (UCWHUDRootWidget* Root = EnsureHUDWidget(HUD))
	{
		FCWUIModalVisibilityState State;
		State.bAnyModalOpen = bModalOpen;
		State.bQuestLogOpen = HUD && HUD->IsQuestLogOpen() && IsQuestLogUMGEnabled();
		State.bMapOpen = HUD && HUD->IsMapOpen() && IsMapUMGEnabled();
		State.bDialogueOpen = HUD && HUD->IsDialogueOpen() && IsDialogueUMGEnabled();
		State.bLootingOpen = HUD && HUD->IsLootingOpen() && IsLootingUMGEnabled();
		State.bPickpocketOpen = HUD && HUD->IsPickpocketOpen() && IsLootingUMGEnabled();
		State.bPauseOpen = HUD && HUD->IsPauseMenuOpen() && IsPauseUMGEnabled();
		State.bInventoryOpen = HUD && HUD->IsInventoryOpen() && IsInventoryUMGEnabled();
		State.bDocumentOpen = HUD && HUD->IsReadingDocumentOpen() && IsInventoryUMGEnabled();
		State.bCharacterSheetOpen = HUD && HUD->IsCharacterSheetOpen() && IsCharacterSheetUMGEnabled();
		State.bTradeOpen = HUD && HUD->IsTradeOpen();

		ECWUIDirtyFlags Dirty = PendingDirtyFlags | ECWUIDirtyFlags::LiveHUD;
		if (!bHasSyncedOnce)
		{
			Dirty |= ECWUIDirtyFlags::All;
			bHasSyncedOnce = true;
		}
		else
		{
			if (State.bQuestLogOpen != LastModalState.bQuestLogOpen) { Dirty |= ECWUIDirtyFlags::QuestLog; }
			if (State.bMapOpen != LastModalState.bMapOpen) { Dirty |= ECWUIDirtyFlags::Map; }
			if (State.bDialogueOpen != LastModalState.bDialogueOpen) { Dirty |= ECWUIDirtyFlags::Dialogue; }
			if (State.bLootingOpen != LastModalState.bLootingOpen) { Dirty |= ECWUIDirtyFlags::Looting; }
			if (State.bPickpocketOpen != LastModalState.bPickpocketOpen) { Dirty |= ECWUIDirtyFlags::Pickpocket; }
			if (State.bTradeOpen != LastModalState.bTradeOpen) { Dirty |= ECWUIDirtyFlags::Trade; }
			if (State.bPauseOpen != LastModalState.bPauseOpen) { Dirty |= ECWUIDirtyFlags::PauseMenu; }
			if (State.bInventoryOpen != LastModalState.bInventoryOpen) { Dirty |= ECWUIDirtyFlags::Inventory; }
			if (State.bDocumentOpen != LastModalState.bDocumentOpen) { Dirty |= ECWUIDirtyFlags::Document; }
			if (State.bCharacterSheetOpen != LastModalState.bCharacterSheetOpen) { Dirty |= ECWUIDirtyFlags::CharacterSheet; }
		}

		// 打开中的交互模态在数据可能被外部事件更新时亦保持刷新（关闭态彻底跳过，不空转）
		if (State.bDialogueOpen) { Dirty |= ECWUIDirtyFlags::Dialogue; }
		if (State.bLootingOpen) { Dirty |= ECWUIDirtyFlags::Looting; }
		if (State.bPickpocketOpen) { Dirty |= ECWUIDirtyFlags::Pickpocket; }
		if (State.bTradeOpen) { Dirty |= ECWUIDirtyFlags::Trade; }
		if (State.bInventoryOpen) { Dirty |= ECWUIDirtyFlags::Inventory; }
		if (State.bCharacterSheetOpen) { Dirty |= ECWUIDirtyFlags::CharacterSheet; }
		if (State.bPauseOpen) { Dirty |= ECWUIDirtyFlags::PauseMenu; }

		LastModalState = State;
		PendingDirtyFlags = ECWUIDirtyFlags::None;

		Root->SyncFromUIManager(HUD, State, Dirty);
	}
}

void UCWUIManagerSubsystem::ReleaseHUDWidget()
{
	if (HUDWidget)
	{
		if (HUDWidget->IsInViewport())
		{
			HUDWidget->RemoveFromParent();
		}
		HUDWidget = nullptr;
	}
}

void UCWUIManagerSubsystem::DumpProbe(ACWHUD* HUD, const FString& OptionalPath) const
{
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetBoolField(TEXT("umg_enabled"), IsUMGEnabled());
	Json->SetBoolField(TEXT("widget_created"), HUDWidget != nullptr);
	Json->SetBoolField(TEXT("quest_log_umg_enabled"), IsQuestLogUMGEnabled());
	Json->SetBoolField(TEXT("dialogue_umg_enabled"), IsDialogueUMGEnabled());
	Json->SetBoolField(TEXT("looting_umg_enabled"), IsLootingUMGEnabled());
	Json->SetBoolField(TEXT("pause_umg_enabled"), IsPauseUMGEnabled());
	Json->SetBoolField(TEXT("inventory_umg_enabled"), IsInventoryUMGEnabled());
	Json->SetBoolField(TEXT("character_sheet_umg_enabled"), IsCharacterSheetUMGEnabled());
	Json->SetStringField(TEXT("widget_class"),
		HUDWidget ? HUDWidget->GetClass()->GetName() : FString(TEXT("None")));

	if (HUDWidget)
	{
		HUDWidget->DumpProbeJson(Json);
	}

	FString Output;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	FJsonSerializer::Serialize(Json, Writer);

	const FString Path = OptionalPath.IsEmpty()
		? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("umg_hud_probe.json"))
		: OptionalPath;

	const bool bSaved = FFileHelper::SaveStringToFile(Output, *Path);
	UE_LOG(LogCW, Log, TEXT("[CWUMG] Probe %s → %s"), bSaved ? TEXT("PASS") : TEXT("WRITE-FAIL"), *Path);
	UE_LOG(LogCW, Log, TEXT("[CWUMG] %s"), *Output.Left(1200));
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorld GCmdProbeUMG(
	TEXT("cw.UI.ProbeUMG"),
	TEXT("把当前 UMG HUD 树与状态写入 Saved/umg_hud_probe.json。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (!World)
		{
			return;
		}
		if (UCWUIManagerSubsystem* Manager = World->GetSubsystem<UCWUIManagerSubsystem>())
		{
			ACWHUD* HUD = nullptr;
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				HUD = Cast<ACWHUD>(PC->GetHUD());
			}
			if (HUD)
			{
				Manager->EnsureHUDWidget(HUD);
				Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
			}
			Manager->DumpProbe(HUD);
		}
	}));
#endif

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorld GCmdProbeQuestLog(
	TEXT("cw.UI.ProbeQuestLog"),
	TEXT("打开任务日志，把 UMG 面板状态写入 Saved/umg_quest_log_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (!World)
		{
			return;
		}
		UCWUIManagerSubsystem* Manager = World->GetSubsystem<UCWUIManagerSubsystem>();
		if (!Manager)
		{
			return;
		}
		ACWHUD* HUD = nullptr;
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			HUD = Cast<ACWHUD>(PC->GetHUD());
		}
		if (!HUD)
		{
			return;
		}

		HUD->OpenQuestLog();
		Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
		const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("umg_quest_log_probe.json"));
		Manager->DumpProbe(HUD, Path);
		HUD->CloseQuestLog();
		Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	}));
#endif
