#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UI/CWCharacterSheetViewModel.h"
#include "CWCharacterSheetController.generated.h"

class UCWCharacterSheetWidget;
class UCWSpecialStatsComponent;

UCLASS()
class THECOVERTWEB_API UCWCharacterSheetController : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(UCWCharacterSheetWidget* InView);
	void Activate();
	void Deactivate();
	void Refresh();
	bool RequestAllocateStat(FName StatName);
	bool RequestAllocateSkill(FName SkillName);
	void RequestSwitchToInventory();
	void RequestOpenQuestLog();
	void RequestOpenMap();
	void RequestClose();

private:
	void BindToEvents();
	void UnbindFromEvents();
	void BuildViewModel(FCWCharacterSheetViewModel& OutModel) const;

	UFUNCTION()
	void HandleSpecialStatsChanged();

	UFUNCTION()
	void HandleCarryWeightChanged(float CurrentWeight, float MaxWeight);

	UPROPERTY(Transient)
	TObjectPtr<UCWCharacterSheetWidget> View = nullptr;

	TWeakObjectPtr<UCWSpecialStatsComponent> BoundStats;

	bool bIsEventsBound = false;
};
