// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "CWHUDCharacterSheetController.generated.h"

class ACWHUD;

UCLASS()
class THECOVERTWEB_API UCWHUDCharacterSheetController : public UObject
{
	GENERATED_BODY()

public:
	void Refresh(ACWHUD* InHUD);
	const FCWCharacterSheetViewModel& GetViewModel() const { return ViewModel; }

	bool RequestAllocateStat(FName StatName);
	bool RequestAllocateSkill(FName SkillName);
	void RequestSwitchToInventory();
	void RequestOpenQuestLog();
	void RequestOpenMap();
	void RequestClose();

private:
	void BuildViewModel(ACWHUD* HUD, FCWCharacterSheetViewModel& OutModel) const;

	UPROPERTY(Transient)
	TObjectPtr<ACWHUD> BoundHUD = nullptr;

	FCWCharacterSheetViewModel ViewModel;
};
