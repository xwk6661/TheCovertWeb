// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDCharacterSheetController.h"

#include "CWCharacterSheetModelBuilder.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldState.h"

namespace
{
	UCWSpecialStatsComponent* ResolvePlayerStats(ACWHUD* HUD)
	{
		APlayerController* PC = HUD ? HUD->GetOwningPlayerController() : nullptr;
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		return Pawn ? Pawn->FindComponentByClass<UCWSpecialStatsComponent>() : nullptr;
	}
}

void UCWHUDCharacterSheetController::Refresh(ACWHUD* InHUD)
{
	BoundHUD = InHUD;
	ViewModel = FCWCharacterSheetViewModel();
	if (BoundHUD)
	{
		BuildViewModel(BoundHUD, ViewModel);
	}
}

void UCWHUDCharacterSheetController::BuildViewModel(
	ACWHUD* HUD, FCWCharacterSheetViewModel& OutModel) const
{
	UCWSpecialStatsComponent* Stats = ResolvePlayerStats(HUD);
	UWorld* World = HUD ? HUD->GetWorld() : nullptr;
	ACWGameModeBase* GameMode = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WorldState = GameMode ? GameMode->WorldState : nullptr;
	if (Stats && WorldState)
	{
		if (const FCWItemStackContainer* Inventory =
			WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
		{
			Stats->RecalculateCarryWeight(Inventory->Stacks);
		}
	}

	const int32 BountyAmount = WorldState
		? WorldState->GetBounty(FName(TEXT("Player")))
		: 0;
	const int32 CoinsAmount = WorldState
		? WorldState->GetItemCount(
			FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")))
		: 0;
	FString EvidenceLine;
	bool bHasConfirmedEvidence = false;
	if (WorldState)
	{
		if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World))
		{
			const FString EvKeyStr = Reg->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey"));
			if (!EvKeyStr.IsEmpty())
			{
				bHasConfirmedEvidence = WorldState->IsNPCBeliefTrue(FName(TEXT("Player")), FName(*EvKeyStr));
				EvidenceLine = bHasConfirmedEvidence
					? Reg->GetMetadataString(TEXT("HUD.Character.EvidenceConfirmed"), TEXT("✔ 已查明关键样本成分"))
					: Reg->GetMetadataString(TEXT("HUD.Character.EvidencePending"), TEXT("• 尚有可疑样本待查证"));
			}
		}
	}
	const bool bExonerated = WorldState
		&& WorldState->IsWorldTruthTrue(FName(TEXT("Truth.Player.Exonerated")));
	CWCharacterSheetModelBuilder::Fill(
		Stats, BountyAmount, CoinsAmount, EvidenceLine, bHasConfirmedEvidence, bExonerated, OutModel);
}

bool UCWHUDCharacterSheetController::RequestAllocateStat(FName StatName)
{
	UCWSpecialStatsComponent* Stats = ResolvePlayerStats(BoundHUD);
	const bool bOk = Stats && Stats->AllocateStatPoint(StatName);
	if (bOk)
	{
		if (BoundHUD)
		{
			BoundHUD->ShowNotification(
				FString::Printf(TEXT("【属性提升】%s 属性已提升！剩余属性点: %d"),
					*StatName.ToString(), Stats->UnassignedStatPoints),
				FLinearColor(1.0f, 0.88f, 0.25f), 2.5f);
		}
		Refresh(BoundHUD);
	}
	return bOk;
}

bool UCWHUDCharacterSheetController::RequestAllocateSkill(FName SkillName)
{
	UCWSpecialStatsComponent* Stats = ResolvePlayerStats(BoundHUD);
	const bool bOk = Stats && Stats->AllocateSkillPoint(SkillName);
	if (bOk)
	{
		if (BoundHUD)
		{
			BoundHUD->ShowNotification(
				FString::Printf(TEXT("【技能强化】%s 技能已提升至 %d！剩余技能点: %d"),
					*SkillName.ToString(), Stats->GetDerivedSkill(SkillName),
					Stats->UnassignedSkillPoints),
				FLinearColor(0.2f, 0.9f, 0.45f), 2.5f);
		}
		Refresh(BoundHUD);
	}
	return bOk;
}

void UCWHUDCharacterSheetController::RequestSwitchToInventory()
{
	if (BoundHUD)
	{
		BoundHUD->CloseCharacterSheet();
		BoundHUD->OpenInventory();
	}
}

void UCWHUDCharacterSheetController::RequestClose()
{
	if (BoundHUD)
	{
		BoundHUD->CloseCharacterSheet();
	}
}

void UCWHUDCharacterSheetController::RequestOpenQuestLog()
{
	if (BoundHUD)
	{
		BoundHUD->CloseCharacterSheet();
		BoundHUD->OpenQuestLog();
	}
}

void UCWHUDCharacterSheetController::RequestOpenMap()
{
	if (BoundHUD)
	{
		BoundHUD->CloseCharacterSheet();
		BoundHUD->OpenMap();
	}
}
