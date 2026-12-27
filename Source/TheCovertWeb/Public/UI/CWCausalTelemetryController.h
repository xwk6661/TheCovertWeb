#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "AI/CWCognitiveTypes.h"
#include "Core/CWGameplayTypes.h"
#include "UI/CWCausalTelemetryViewModel.h"
#include "CWCausalTelemetryController.generated.h"

class UCWCausalTelemetryWidget;
class UWorld;

UCLASS()
class THECOVERTWEB_API UCWCausalTelemetryController : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(UCWCausalTelemetryWidget* InView);
	void Activate();
	void Deactivate();
	void Refresh();
	bool IsEventDrivenBound() const { return bIsEventsBound; }

private:
	void BindToEvents();
	void UnbindFromEvents();
	void BuildViewModel(FCWCausalTelemetryViewModel& OutModel) const;

	UFUNCTION()
	void HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent);

	UFUNCTION()
	void HandleCognitiveTelemetryUpdated(const FCWCognitiveTelemetryRecord& LatestRecord);

	UFUNCTION()
	void HandleQuestWebUpdated();

	UFUNCTION()
	void HandleClockOrCrisisChanged();

	UFUNCTION()
	void HandleHourChanged(int32 NewHour, int32 DayIndex);

	UPROPERTY(Transient)
	TObjectPtr<UCWCausalTelemetryWidget> View = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UWorld> BoundWorld = nullptr;

	bool bIsEventsBound = false;
};
