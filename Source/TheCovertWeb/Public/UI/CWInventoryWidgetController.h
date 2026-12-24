// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Core/CWGameplayTypes.h"
#include "UI/CWInventoryWidgetViewModel.h"
#include "CWInventoryWidgetController.generated.h"

class ACWHUD;
class UWorld;
class UCWInventoryWidget;
class UCWSpecialStatsComponent;

UCLASS()
class THECOVERTWEB_API UCWInventoryWidgetController : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(UCWInventoryWidget* InView);
	void Activate();
	void Deactivate();
	void Refresh();

	bool RequestAllocateStat(FName StatName);
	bool RequestAllocateSkill(FName SkillName);
	bool RequestDropItem(int32 SlotIndex);
	bool RequestUseItem(int32 SlotIndex);
	void RequestClose();

private:
	void BindToEvents();
	void UnbindFromEvents();
	void BuildViewModel(FCWInventoryWidgetViewModel& OutModel) const;
	UCWSpecialStatsComponent* ResolveStats() const;
	ACWHUD* ResolveHUD() const;

	UFUNCTION()
	void HandleSpecialStatsChanged();

	UFUNCTION()
	void HandleCarryWeightChanged(float CurrentWeight, float MaxWeight);

	UFUNCTION()
	void HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent);

	UPROPERTY(Transient)
	TObjectPtr<UCWInventoryWidget> View = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UWorld> BoundWorld = nullptr;

	TWeakObjectPtr<UCWSpecialStatsComponent> BoundStats;

	bool bIsEventsBound = false;
};
