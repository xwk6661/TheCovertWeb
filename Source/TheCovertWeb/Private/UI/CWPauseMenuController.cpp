#include "UI/CWPauseMenuController.h"

#include "Character/CWCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWSaveManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWUIKitMap.h"
#include "UI/CWUITheme.h"

namespace
{
	void FillSlotBadge(const FCWSaveSlotMetadata& Meta, FCWSaveSlotRowViewModel& Row)
	{
		Row.BadgeText = FText::FromString(TEXT("手动"));
		Row.BadgeColor = CWUITheme::VitalAP;
		if (Meta.SaveType == ECWSaveSlotType::Quick)
		{
			Row.BadgeText = FText::FromString(TEXT("快速"));
			Row.BadgeColor = FLinearColor(0.92f, 0.66f, 0.22f, 1.0f);
		}
		else if (Meta.SaveType == ECWSaveSlotType::Auto)
		{
			Row.BadgeText = FText::FromString(TEXT("自动"));
			Row.BadgeColor = CWUITheme::MutedTeal;
		}
	}
}

void UCWPauseMenuController::Initialize(UCWHUDRootWidget* InView)
{
	View = InView;
}

void UCWPauseMenuController::Refresh(ACWHUD* InHUD, bool bOpen)
{
	BoundHUD = InHUD;
	BuildViewModel(BoundHUD, bOpen, ViewModel);
}

void UCWPauseMenuController::BuildViewModel(
	ACWHUD* HUD,
	bool bOpen,
	FCWPauseMenuViewModel& OutModel) const
{
	OutModel = FCWPauseMenuViewModel();
	OutModel.bVisible = bOpen && HUD != nullptr;
	OutModel.SaveEmptyText = FText::FromString(TEXT("尚无存档记录。"));
	OutModel.LoadEmptyText = FText::FromString(TEXT("尚无可用存档。"));
	if (!OutModel.bVisible)
	{
		return;
	}

	switch (HUD->PauseSubMenuMode)
	{
	case ECWPauseSubMenuMode::SaveGameBrowser:
		OutModel.Page = ECWPauseMenuPage::Save;
		break;
	case ECWPauseSubMenuMode::LoadGameBrowser:
		OutModel.Page = ECWPauseMenuPage::Load;
		break;
	default:
		OutModel.Page = ECWPauseMenuPage::Main;
		break;
	}

	OutModel.bPlayerDead = HUD->bDeathScreenMode;
	OutModel.TitleText = OutModel.bPlayerDead
		? FText::FromString(TEXT("你 已 阵 亡"))
		: FText::FromString(TEXT("THE COVERT WEB // 暂停"));

	if (OutModel.Page == ECWPauseMenuPage::Main)
	{
		if (OutModel.bPlayerDead)
		{
			OutModel.SummaryText = FText::FromString(TEXT("生命值已耗尽 · 请读取存档或重新开始本关"));
			return;
		}
		float Health = 100.0f;
		float MaxHealth = 100.0f;
		float ActionPoints = 83.0f;
		float MaxActionPoints = 83.0f;
		float Stamina = 200.0f;
		float MaxStamina = 200.0f;
		float CarryWeight = 0.0f;
		float MaxCarryWeight = 150.0f;
		APlayerController* PC = HUD->GetOwningPlayerController();
		ACWCharacter* PlayerCharacter = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
		if (PlayerCharacter && PlayerCharacter->SpecialStats)
		{
			Health = PlayerCharacter->SpecialStats->CurrentHealth;
			MaxHealth = PlayerCharacter->SpecialStats->GetMaxHealth();
			ActionPoints = PlayerCharacter->SpecialStats->CurrentActionPoints;
			MaxActionPoints = PlayerCharacter->SpecialStats->GetMaxActionPoints();
			if (const UWorld* W = HUD->GetWorld())
			{
				if (const ACWGameModeBase* GM = W->GetAuthGameMode<ACWGameModeBase>())
				{
					if (const UCWWorldState* WS = GM->WorldState)
					{
						if (const FCWItemStackContainer* Inv = WS->FindContainer(FName(TEXT("Player_Inventory"))))
						{
							PlayerCharacter->SpecialStats->RecalculateCarryWeight(Inv->Stacks);
						}
					}
				}
			}
			CarryWeight = PlayerCharacter->SpecialStats->CurrentCarryWeight;
			MaxCarryWeight = PlayerCharacter->SpecialStats->GetMaxCarryWeight();
		}
		if (PlayerCharacter && PlayerCharacter->CombatComponent)
		{
			Stamina = PlayerCharacter->CombatComponent->CurrentStamina;
			MaxStamina = PlayerCharacter->CombatComponent->MaxStamina;
		}
		OutModel.SummaryText = FText::FromString(FString::Printf(
			TEXT("生命 %.0f/%.0f  ·  精力 %.0f/%.0f  ·  耐力 %.0f/%.0f  ·  负重 %.1f/%.1f kg"),
			Health, MaxHealth, ActionPoints, MaxActionPoints, Stamina, MaxStamina, CarryWeight, MaxCarryWeight));
		return;
	}

	const bool bLoadPage = OutModel.Page == ECWPauseMenuPage::Load;
	OutModel.SaveSlotCount = bLoadPage ? 0 : HUD->GetCachedSaveSlots().Num();
	OutModel.LoadSlotCount = bLoadPage ? HUD->GetCachedSaveSlots().Num() : 0;
	BuildSaveRows(HUD, bLoadPage, bLoadPage ? OutModel.LoadRows : OutModel.SaveRows);
}

void UCWPauseMenuController::BuildSaveRows(
	ACWHUD* HUD,
	bool bLoadPage,
	TArray<FCWSaveSlotRowViewModel>& OutRows) const
{
	const int32 MaxRows = bLoadPage ? 6 : 5;
	const int32 Count = HUD ? FMath::Min(HUD->GetCachedSaveSlots().Num(), MaxRows) : 0;
	OutRows.SetNum(Count);
	for (int32 RowIndex = 0; RowIndex < Count; ++RowIndex)
	{
		const FCWSaveSlotMetadata& Meta = HUD->GetCachedSaveSlots()[RowIndex];
		FCWSaveSlotRowViewModel& Row = OutRows[RowIndex];
		Row.bVisible = true;
		Row.SourceIndex = RowIndex;
		FillSlotBadge(Meta, Row);
		Row.NameText = FText::FromString(Meta.DisplayName.IsEmpty()
			? Meta.SlotName : Meta.DisplayName);
		Row.DetailText = FText::FromString(FString::Printf(
			TEXT("区域: %s  ·  Lv.%d  ·  HP %.0f/%.0f"),
			*Meta.LocationName, Meta.CharacterLevel, Meta.Health, Meta.MaxHealth));
		const FString DateText = Meta.DateFormatted.StartsWith(TEXT("1970-"))
			? TEXT("早期记录") : Meta.DateFormatted;
		const FString PlayText = Meta.PlayTimeFormatted.IsEmpty()
			? TEXT("--:--:--") : Meta.PlayTimeFormatted;
		Row.TimeText = FText::FromString(FString::Printf(
			TEXT("%s  ·  游玩 %s"), *DateText, *PlayText));
		Row.IconAssetId = CWUIKitMap::LandmarkBadge(Meta.LocationName);
	}
}

void UCWPauseMenuController::Dispatch(ECWPauseMenuAction Action, int32 Value)
{
	if (!BoundHUD)
	{
		return;
	}

	ACWHUD* HUD = BoundHUD;
	switch (Action)
	{
	case ECWPauseMenuAction::Resume:
		if (HUD->bDeathScreenMode) { return; }
		HUD->ClosePauseMenu();
		break;
	case ECWPauseMenuAction::OpenCharacterSheet:
		if (HUD->bDeathScreenMode) { return; }
		HUD->ClosePauseMenu();
		HUD->OpenCharacterSheet();
		break;
	case ECWPauseMenuAction::OpenInventory:
		if (HUD->bDeathScreenMode) { return; }
		HUD->ClosePauseMenu();
		HUD->OpenInventory();
		break;
	case ECWPauseMenuAction::OpenSaveBrowser:
		if (HUD->bDeathScreenMode) { return; }
		HUD->OpenSaveGameBrowser();
		break;
	case ECWPauseMenuAction::OpenLoadBrowser:
		HUD->OpenLoadGameBrowser();
		break;
	case ECWPauseMenuAction::QuickSave:
		if (HUD->bDeathScreenMode) { return; }
		if (UCWSaveManager* SaveManager = UCWSaveManager::Get(HUD))
		{
			SaveManager->QuickSave();
		}
		break;
	case ECWPauseMenuAction::QuickLoad:
		if (UCWSaveManager* SaveManager = UCWSaveManager::Get(HUD))
		{
			if (SaveManager->QuickLoad())
			{
				HUD->bDeathScreenMode = false;
				HUD->ClosePauseMenu();
			}
		}
		break;
	case ECWPauseMenuAction::RestartLevel:
		if (UWorld* World = HUD->GetWorld())
		{
			const FString LevelName = UGameplayStatics::GetCurrentLevelName(World, true);
			if (!LevelName.IsEmpty())
			{
				HUD->bDeathScreenMode = false;
				HUD->CloseAllModalStates();
				if (APlayerController* PC = HUD->GetOwningPlayerController())
				{
					PC->bShowMouseCursor = false;
					PC->SetInputMode(FInputModeGameOnly());
				}
				UGameplayStatics::OpenLevel(World, FName(*LevelName));
			}
		}
		break;
	case ECWPauseMenuAction::Quit:
		UKismetSystemLibrary::QuitGame(
			HUD, HUD->GetOwningPlayerController(), EQuitPreference::Quit, false);
		break;
	case ECWPauseMenuAction::BackToMain:
		HUD->BackToPauseMainMenu();
		break;
	case ECWPauseMenuAction::NewSave:
		if (HUD->bDeathScreenMode) { return; }
		if (UCWSaveManager* SaveManager = UCWSaveManager::Get(HUD))
		{
			const FString NewSlot = SaveManager->GenerateNewManualSlotName();
			SaveManager->SaveGame(NewSlot, ECWSaveSlotType::Manual);
			HUD->RefreshSaveSlotList();
		}
		break;
	case ECWPauseMenuAction::SaveSlot:
		if (HUD->bDeathScreenMode) { return; }
		if (UCWSaveManager* SaveManager = UCWSaveManager::Get(HUD);
			SaveManager && HUD->GetCachedSaveSlots().IsValidIndex(Value))
		{
			const FCWSaveSlotMetadata& Meta = HUD->GetCachedSaveSlots()[Value];
			SaveManager->SaveGame(Meta.SlotName, Meta.SaveType, Meta.DisplayName);
			HUD->RefreshSaveSlotList();
		}
		break;
	case ECWPauseMenuAction::LoadSlot:
		if (UCWSaveManager* SaveManager = UCWSaveManager::Get(HUD);
			SaveManager && HUD->GetCachedSaveSlots().IsValidIndex(Value))
		{
			const FString SlotName = HUD->GetCachedSaveSlots()[Value].SlotName;
			if (SaveManager->LoadGame(SlotName))
			{
				HUD->bDeathScreenMode = false;
				HUD->ClosePauseMenu();
			}
		}
		break;
	case ECWPauseMenuAction::DeleteSlot:
		if (UCWSaveManager* SaveManager = UCWSaveManager::Get(HUD);
			SaveManager && HUD->GetCachedSaveSlots().IsValidIndex(Value))
		{
			SaveManager->DeleteSaveSlot(HUD->GetCachedSaveSlots()[Value].SlotName);
			HUD->RefreshSaveSlotList();
		}
		break;
	default:
		break;
	}
}
