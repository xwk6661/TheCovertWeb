// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWHUDPauseOverlay.generated.h"

class ACWHUD;
class ACWNPCCharacter;

/** @brief HUD 系统暂停菜单与多槽位存/读档浏览器 */
UCLASS()
class THECOVERTWEB_API UCWHUDPauseOverlay : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void OpenPauseMenu(ACWHUD* HUD);
	static void OpenDeathMenu(ACWHUD* HUD);
	static void ClosePauseMenu(ACWHUD* HUD);
	static void TogglePauseMenu(ACWHUD* HUD);
	static void OpenSaveGameBrowser(ACWHUD* HUD);
	static void OpenLoadGameBrowser(ACWHUD* HUD);
	static void BackToPauseMainMenu(ACWHUD* HUD);
	static void RefreshSaveSlotList(ACWHUD* HUD);
};
