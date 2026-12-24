// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWHUDCompassRenderer.generated.h"

class ACWHUD;
class ACWNPCCharacter;

/** @brief HUD 顶部罗盘、准星、情势简报、战斗条与浮动通知渲染器 */
UCLASS()
class THECOVERTWEB_API UCWHUDCompassRenderer : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void AddFloatingDamage(ACWHUD* HUD, float InDamage, bool bInCrit, const FVector& InWorldLoc);
	static void AddCombatCallout(ACWHUD* HUD, const FString& Label, FLinearColor Color, const FVector& InWorldLoc, bool bEmphasize);
	static void ShowNotification(ACWHUD* HUD, const FString& Message, FLinearColor Color, float Duration);
};
