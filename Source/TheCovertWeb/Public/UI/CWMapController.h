// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UI/CWMapViewModel.h"
#include "CWMapController.generated.h"

class ACWHUD;
class UCWHUDRootWidget;

UCLASS()
class THECOVERTWEB_API UCWMapController : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(UCWHUDRootWidget* InView);
	void Refresh(ACWHUD* InHUD, bool bOpen);
	const FCWMapViewModel& GetViewModel() const { return ViewModel; }

private:
	void BuildViewModel(ACWHUD* HUD, bool bOpen, FCWMapViewModel& OutModel) const;

	UPROPERTY(Transient)
	TObjectPtr<UCWHUDRootWidget> View = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<ACWHUD> BoundHUD = nullptr;

	FCWMapViewModel ViewModel;
};
