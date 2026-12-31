// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWUIProbeSubsystem.h"
// Split from CWUIManagerSubsystem.cpp: runtime UI/Input probe & console commands.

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
#include "TheCovertWebDevModule.h"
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

#if !UE_BUILD_SHIPPING

static void RunDialogueProbe(UWorld* World, bool bPreferScene, const TCHAR* ProbeFileName)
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

	const bool bWasDialogueOpen = HUD->IsDialogueOpen();
	bool bOpenedForProbe = false;
	if (!bWasDialogueOpen)
	{
		auto OpenSceneProbe = [&]() -> bool
		{
			for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					HUD->OpenInteractableDialogue(*It);
					return HUD->IsDialogueOpen();
				}
			}
			return false;
		};

		auto OpenNPCProbe = [&]() -> bool
		{
			for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && !It->IsDead())
				{
					HUD->OpenDialogue(*It);
					return HUD->IsDialogueOpen();
				}
			}
			return false;
		};

		if (bPreferScene)
		{
			bOpenedForProbe = OpenSceneProbe() || OpenNPCProbe();
		}
		else
		{
			bOpenedForProbe = OpenNPCProbe() || OpenSceneProbe();
		}
	}

	if (!HUD->IsDialogueOpen())
	{
		UE_LOG(LogCWDev, Warning, TEXT("[CWUMG] Dialogue probe found no NPC or interactable in the current world."));
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);
	if (bOpenedForProbe)
	{
		HUD->CloseDialogue();
		Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	}
}

static FAutoConsoleCommandWithWorld GCmdProbeDialogue(
	TEXT("cw.UI.ProbeDialogue"),
	TEXT("打开最近可用的 NPC 对话，把 UMG 面板状态写入 Saved/umg_dialogue_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunDialogueProbe(World, false, TEXT("umg_dialogue_probe.json"));
	}));

static FAutoConsoleCommandWithWorld GCmdProbeDialogueScene(
	TEXT("cw.UI.ProbeDialogueScene"),
	TEXT("打开最近可用的场景交互对话，把 UMG 面板状态写入 Saved/umg_dialogue_scene_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunDialogueProbe(World, true, TEXT("umg_dialogue_scene_probe.json"));
	}));

static void RunLootingProbe(UWorld* World, const TCHAR* ProbeFileName)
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

	const bool bWasOpen = HUD->IsLootingOpen();
	bool bOpenedForProbe = false;
	if (!bWasOpen)
	{
		for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
		{
			if (IsValid(*It) &&
				(It->InteractableType == ECWInteractableType::Chest || It->InteractableType == ECWInteractableType::Corpse))
			{
				HUD->OpenInteractableLooting(*It);
				bOpenedForProbe = HUD->IsLootingOpen();
				break;
			}
		}
		if (!bOpenedForProbe)
		{
			for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && It->IsDead())
				{
					HUD->OpenLooting(*It);
					bOpenedForProbe = HUD->IsLootingOpen();
					break;
				}
			}
		}
	}

	if (!HUD->IsLootingOpen())
	{
		UE_LOG(LogCWDev, Warning, TEXT("[CWUMG] Looting probe found no container or dead NPC in the current world."));
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);
	if (bOpenedForProbe)
	{
		HUD->CloseLooting();
		Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	}
}

static void RunPickpocketProbe(UWorld* World, const TCHAR* ProbeFileName, bool bPlantMode)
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

	const bool bWasOpen = HUD->IsPickpocketOpen();
	bool bOpenedForProbe = false;
	if (!bWasOpen)
	{
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsDead())
			{
				HUD->OpenPickpocketing(*It);
				bOpenedForProbe = HUD->IsPickpocketOpen();
				break;
			}
		}
	}

	if (!HUD->IsPickpocketOpen())
	{
		UE_LOG(LogCWDev, Warning, TEXT("[CWUMG] Pickpocket probe found no living NPC in the current world."));
	}
	else
	{
		HUD->SetPickpocketPlantMode(bPlantMode);
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);
	if (bOpenedForProbe)
	{
		HUD->ClosePickpocketing();
		Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	}
}

static FAutoConsoleCommandWithWorld GCmdProbeLooting(
	TEXT("cw.UI.ProbeLooting"),
	TEXT("打开最近可用的容器/遗体搜刮，把 UMG 面板状态写入 Saved/umg_looting_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunLootingProbe(World, TEXT("umg_looting_probe.json"));
	}));

static FAutoConsoleCommandWithWorld GCmdProbePickpocket(
	TEXT("cw.UI.ProbePickpocket"),
	TEXT("打开最近可用的活体扒窃，把 UMG 面板状态写入 Saved/umg_pickpocket_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunPickpocketProbe(World, TEXT("umg_pickpocket_probe.json"), false);
	}));

static FAutoConsoleCommandWithWorld GCmdProbePickpocketPlant(
	TEXT("cw.UI.ProbePickpocketPlant"),
	TEXT("打开活体扒窃并切到栽赃页，把 UMG 面板状态写入 Saved/umg_pickpocket_plant_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunPickpocketProbe(World, TEXT("umg_pickpocket_plant_probe.json"), true);
	}));

static void RunPauseProbe(UWorld* World, int32 Mode, const TCHAR* ProbeFileName)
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

	const bool bWasPauseOpen = HUD->IsPauseMenuOpen();
	const ECWPauseSubMenuMode PreviousMode = HUD->PauseSubMenuMode;
	if (!bWasPauseOpen)
	{
		HUD->OpenPauseMenu();
	}

	if (Mode == 1)
	{
		HUD->OpenSaveGameBrowser();
	}
	else if (Mode == 2)
	{
		HUD->OpenLoadGameBrowser();
	}
	else
	{
		HUD->BackToPauseMainMenu();
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);

	if (!bWasPauseOpen)
	{
		HUD->ClosePauseMenu();
	}
	else if (PreviousMode == ECWPauseSubMenuMode::SaveGameBrowser)
	{
		HUD->OpenSaveGameBrowser();
	}
	else if (PreviousMode == ECWPauseSubMenuMode::LoadGameBrowser)
	{
		HUD->OpenLoadGameBrowser();
	}
	else
	{
		HUD->BackToPauseMainMenu();
	}
	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
}

static FAutoConsoleCommandWithWorld GCmdProbePause(
	TEXT("cw.UI.ProbePause"),
	TEXT("打开暂停主菜单，把 UMG 面板状态写入 Saved/umg_pause_probe.json，然后恢复原状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunPauseProbe(World, 0, TEXT("umg_pause_probe.json"));
	}));

static FAutoConsoleCommandWithWorld GCmdProbeSaveBrowser(
	TEXT("cw.UI.ProbeSaveBrowser"),
	TEXT("打开暂停菜单的保存浏览器，把 UMG 面板状态写入 Saved/umg_save_browser_probe.json，然后恢复原状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunPauseProbe(World, 1, TEXT("umg_save_browser_probe.json"));
	}));

static FAutoConsoleCommandWithWorld GCmdProbeLoadBrowser(
	TEXT("cw.UI.ProbeLoadBrowser"),
	TEXT("打开暂停菜单的读取浏览器，把 UMG 面板状态写入 Saved/umg_load_browser_probe.json，然后恢复原状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunPauseProbe(World, 2, TEXT("umg_load_browser_probe.json"));
	}));

static void RunInventoryProbe(UWorld* World, const TCHAR* ProbeFileName)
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

	const bool bWasOpen = HUD->IsInventoryOpen();
	if (!bWasOpen)
	{
		HUD->OpenInventory();
	}

	if (!HUD->IsInventoryOpen())
	{
		UE_LOG(LogCWDev, Warning, TEXT("[CWUMG] Inventory probe failed to open the player inventory."));
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);

	if (!bWasOpen && HUD->IsInventoryOpen())
	{
		HUD->CloseInventory();
	}
	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
}

static FAutoConsoleCommandWithWorld GCmdProbeInventory(
	TEXT("cw.UI.ProbeInventory"),
	TEXT("打开背包，把 UMG 背包面板状态写入 Saved/umg_inventory_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunInventoryProbe(World, TEXT("umg_inventory_probe.json"));
	}));

static void RunDocumentProbe(UWorld* World, const TCHAR* ProbeFileName)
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

	const bool bWasInventoryOpen = HUD->IsInventoryOpen();
	const bool bWasDocumentOpen = HUD->IsReadingDocumentOpen();
	bool bOpenedInventory = false;
	bool bOpenedDocument = false;

	if (!bWasDocumentOpen)
	{
		if (!bWasInventoryOpen)
		{
			HUD->OpenInventory();
			bOpenedInventory = HUD->IsInventoryOpen();
		}

		int32 ReadableIndex = INDEX_NONE;
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->WorldState)
			{
				const FCWItemStackContainer* Inv =
					GM->WorldState->FindContainer(FName(TEXT("Player_Inventory")));
				if (Inv)
				{
					for (int32 StackIndex = 0; StackIndex < Inv->Stacks.Num(); ++StackIndex)
					{
						if (Inv->Stacks[StackIndex].Count > 0 &&
							FCWItemUtils::GetItemMetadata(Inv->Stacks[StackIndex].ItemID).bReadable)
						{
							ReadableIndex = StackIndex;
							break;
						}
					}
				}
			}
		}

		if (ReadableIndex != INDEX_NONE)
		{
			HUD->UseInventoryItem(ReadableIndex);
			bOpenedDocument = HUD->IsReadingDocumentOpen();
		}

		if (!bOpenedDocument)
		{
			HUD->OpenDocumentReader(
				FText::FromString(TEXT("测试文书：黑盐河渡口通行记录")),
				FText::FromString(TEXT("此页为 UMG 文书阅读器探针回退样本。\n\n"
					"黑盐河渡口于霜降后第三日封闭北岸栈桥，往来商旅须持双印路条方可通行。"
					"文书边角留有潮湿盐渍与一枚模糊的火漆残印，可作为后续交涉与勘验的线索。")));
			bOpenedDocument = HUD->IsReadingDocumentOpen();
		}
	}
	else
	{
		bOpenedDocument = true;
	}

	if (!HUD->IsReadingDocumentOpen())
	{
		UE_LOG(LogCWDev, Warning, TEXT("[CWUMG] Document probe failed to open a readable document."));
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);

	if (!bWasDocumentOpen && bOpenedDocument)
	{
		HUD->CloseDocumentReader();
	}
	if (bOpenedInventory && HUD->IsInventoryOpen())
	{
		HUD->CloseInventory();
	}
	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
}

static FAutoConsoleCommandWithWorld GCmdProbeDocument(
	TEXT("cw.UI.ProbeDocument"),
	TEXT("打开一件可阅读背包文书（无可用物品时回退内置样本），把 UMG 文书面板状态写入 Saved/umg_document_probe.json，然后恢复原状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunDocumentProbe(World, TEXT("umg_document_probe.json"));
	}));

static void RunCharacterSheetProbe(UWorld* World, const TCHAR* ProbeFileName)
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

	const bool bWasOpen = HUD->IsCharacterSheetOpen();
	if (!bWasOpen)
	{
		HUD->OpenCharacterSheet();
	}

	if (!HUD->IsCharacterSheetOpen())
	{
		UE_LOG(LogCWDev, Warning, TEXT("[CWUMG] Character sheet probe failed to open the character sheet."));
	}

	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), ProbeFileName);
	Manager->DumpProbe(HUD, Path);

	if (!bWasOpen && HUD->IsCharacterSheetOpen())
	{
		HUD->CloseCharacterSheet();
	}
	Manager->RefreshHUD(HUD, HUD->IsAnyModalOpen());
}

static FAutoConsoleCommandWithWorld GCmdProbeCharacterSheet(
	TEXT("cw.UI.ProbeCharacterSheet"),
	TEXT("打开角色档案，把 UMG 角色面板状态写入 Saved/umg_character_sheet_probe.json，然后恢复关闭状态。"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		RunCharacterSheetProbe(World, TEXT("umg_character_sheet_probe.json"));
	}));

#endif // !UE_BUILD_SHIPPING
