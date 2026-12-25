#include "UI/CWCharacterSheetController.h"

#include "CWCharacterSheetModelBuilder.h"
#include "Character/CWCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWWorldState.h"
#include "UI/CWCharacterSheetWidget.h"

namespace
{
	UCWSpecialStatsComponent* ResolveStats(const UCWCharacterSheetWidget* View)
	{
		APlayerController* PC = View ? View->GetOwningPlayer() : nullptr;
		ACWCharacter* Character = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
		return Character ? Character->FindComponentByClass<UCWSpecialStatsComponent>() : nullptr;
	}

	ACWHUD* ResolveHUD(const UCWCharacterSheetWidget* View)
	{
		APlayerController* PC = View ? View->GetOwningPlayer() : nullptr;
		return PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
	}
}

void UCWCharacterSheetController::Initialize(UCWCharacterSheetWidget* InView)
{
	if (bIsEventsBound)
	{
		UnbindFromEvents();
	}
	View = InView;
}

void UCWCharacterSheetController::Activate()
{
	BindToEvents();
	Refresh();
}

void UCWCharacterSheetController::Deactivate()
{
	UnbindFromEvents();
}

void UCWCharacterSheetController::Refresh()
{
	if (!View)
	{
		return;
	}
	FCWCharacterSheetViewModel Model;
	BuildViewModel(Model);
	View->ApplyViewModel(Model);
}

void UCWCharacterSheetController::BindToEvents()
{
	if (bIsEventsBound)
	{
		return;
	}
	if (UCWSpecialStatsComponent* Stats = ResolveStats(View))
	{
		Stats->OnSpecialStatsChanged.AddDynamic(
			this, &UCWCharacterSheetController::HandleSpecialStatsChanged);
		Stats->OnCarryWeightChanged.AddDynamic(
			this, &UCWCharacterSheetController::HandleCarryWeightChanged);
		BoundStats = Stats;
		bIsEventsBound = true;
	}
}

void UCWCharacterSheetController::UnbindFromEvents()
{
	if (!bIsEventsBound)
	{
		return;
	}
	if (UCWSpecialStatsComponent* Stats = BoundStats.Get())
	{
		Stats->OnSpecialStatsChanged.RemoveDynamic(
			this, &UCWCharacterSheetController::HandleSpecialStatsChanged);
		Stats->OnCarryWeightChanged.RemoveDynamic(
			this, &UCWCharacterSheetController::HandleCarryWeightChanged);
	}
	BoundStats.Reset();
	bIsEventsBound = false;
}

void UCWCharacterSheetController::HandleSpecialStatsChanged()
{
	Refresh();
}

void UCWCharacterSheetController::HandleCarryWeightChanged(float CurrentWeight, float MaxWeight)
{
	(void)CurrentWeight;
	(void)MaxWeight;
	Refresh();
}

void UCWCharacterSheetController::BuildViewModel(FCWCharacterSheetViewModel& OutModel) const
{
	UCWSpecialStatsComponent* Stats = ResolveStats(View);
	if (!Stats)
	{
		return;
	}
	int32 BountyAmount = 0;
	int32 CoinsAmount = 0;
	FString EvidenceLine;
	bool bHasConfirmedEvidence = false;
	bool bExonerated = false;
	if (APlayerController* PC = View ? View->GetOwningPlayer() : nullptr)
	{
		if (UWorld* World = PC->GetWorld())
		{
			if (const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
			{
				if (const UCWWorldState* WS = GM->WorldState)
				{
					BountyAmount = WS->GetBounty(FName(TEXT("Player")));
					CoinsAmount = WS->GetItemCount(
						FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
					if (const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World))
					{
						const FString EvKeyStr = Reg->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey"));
						if (!EvKeyStr.IsEmpty())
						{
							bHasConfirmedEvidence = WS->IsNPCBeliefTrue(FName(TEXT("Player")), FName(*EvKeyStr));
							EvidenceLine = bHasConfirmedEvidence
								? Reg->GetMetadataString(TEXT("HUD.Character.EvidenceConfirmed"), TEXT("✔ 已查明关键样本成分"))
								: Reg->GetMetadataString(TEXT("HUD.Character.EvidencePending"), TEXT("• 尚有可疑样本待查证"));
						}
					}
					bExonerated = WS->IsWorldTruthTrue(FName(TEXT("Truth.Player.Exonerated")));
				}
			}
		}
	}

	CWCharacterSheetModelBuilder::Fill(
		Stats, BountyAmount, CoinsAmount, EvidenceLine, bHasConfirmedEvidence, bExonerated, OutModel);
}

bool UCWCharacterSheetController::RequestAllocateStat(FName StatName)
{
	UCWSpecialStatsComponent* Stats = ResolveStats(View);
	if (!Stats)
	{
		return false;
	}
	const bool bOk = Stats->AllocateStatPoint(StatName);
	if (bOk)
	{
		Refresh();
	}
	return bOk;
}

bool UCWCharacterSheetController::RequestAllocateSkill(FName SkillName)
{
	UCWSpecialStatsComponent* Stats = ResolveStats(View);
	if (!Stats)
	{
		return false;
	}
	const bool bOk = Stats->AllocateSkillPoint(SkillName);
	if (bOk)
	{
		Refresh();
	}
	return bOk;
}

void UCWCharacterSheetController::RequestSwitchToInventory()
{
	if (ACWHUD* HUD = ResolveHUD(View))
	{
		HUD->OpenInventory();
	}
}

void UCWCharacterSheetController::RequestOpenQuestLog()
{
	if (ACWHUD* HUD = ResolveHUD(View))
	{
		HUD->CloseCharacterSheet();
		HUD->OpenQuestLog();
	}
}

void UCWCharacterSheetController::RequestOpenMap()
{
	if (ACWHUD* HUD = ResolveHUD(View))
	{
		HUD->CloseCharacterSheet();
		HUD->OpenMap();
	}
}

void UCWCharacterSheetController::RequestClose()
{
	if (ACWHUD* HUD = ResolveHUD(View))
	{
		HUD->CloseCharacterSheet();
	}
}
