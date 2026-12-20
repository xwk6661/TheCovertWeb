// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UI/CWQuestLogViewModel.h"
#include "CWQuestLogController.generated.h"

class ACWHUD;
class UCWHUDRootWidget;

UCLASS()
class THECOVERTWEB_API UCWQuestLogController : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(UCWHUDRootWidget* InView);
	void Refresh(ACWHUD* InHUD, bool bOpen);
	void RequestAction(ECWQuestLogAction Action);
	const FCWQuestLogViewModel& GetViewModel() const { return ViewModel; }

private:
	void BuildViewModel(ACWHUD* HUD, bool bOpen, FCWQuestLogViewModel& OutModel) const;

	UPROPERTY(Transient)
	TObjectPtr<UCWHUDRootWidget> View = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<ACWHUD> BoundHUD = nullptr;

	FCWQuestLogViewModel ViewModel;
};
