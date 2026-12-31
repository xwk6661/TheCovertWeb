#include "UI/CWDocumentController.h"

#include "AI/CWAIController.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameplayTypes.h"
#include "Core/CWHUD.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "UI/CWUIKitMap.h"

void UCWDocumentController::Initialize(UCWHUDRootWidget* InView)
{
	View = InView;
}

void UCWDocumentController::Refresh(ACWHUD* InHUD, bool bOpen)
{
	BoundHUD = InHUD;
	ViewModel = FCWDocumentViewModel();
	if (!BoundHUD || !bOpen || !BoundHUD->IsReadingDocument())
	{
		return;
	}

	ViewModel.bVisible = true;
	ViewModel.TitleText = BoundHUD->GetActiveDocumentTitle();
	ViewModel.BodyText = BoundHUD->GetActiveDocumentBody();
	ViewModel.ParchmentAssetId = CWUIKitMap::ParchmentForTitle(
		BoundHUD->GetActiveDocumentTitle().ToString());
	ViewModel.CloseButtonText = FText::FromString(BoundHUD->bIsInventoryActive
		? TEXT("✕ 放回行囊 [Esc]") : TEXT("✕ 关闭阅读 [Esc]"));

	UWorld* World = BoundHUD->GetWorld();
	APlayerController* PC = BoundHUD->GetOwningPlayerController();
	APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;
	const FVector ThreatOrigin = PlayerPawn ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;
	if (World)
	{
		if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
		{
			TArray<ACWNPCCharacter*> NearbyNPCs;
			Spatial->QueryNPCsInRadius(ThreatOrigin, 3000.0f, NearbyNPCs, true);
			for (ACWNPCCharacter* NPC : NearbyNPCs)
			{
				if (NPC && NPC->GetCWAIController()
					&& NPC->GetCWAIController()->GetAlertLevel() == ECWAlertLevel::Hostile)
				{
					ViewModel.bShowThreat = true;
					break;
				}
			}
		}
	}
}

void UCWDocumentController::RequestClose()
{
	if (BoundHUD)
	{
		BoundHUD->CloseDocumentReader();
	}
}
