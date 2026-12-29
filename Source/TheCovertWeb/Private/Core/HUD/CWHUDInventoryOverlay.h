// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWHUDInventoryOverlay.generated.h"

class ACWHUD;
class ACWNPCCharacter;
struct FCWInventoryUseResult;

/** @brief HUD 角色属性/行囊面板与文书阅读模态 */
UCLASS()
class THECOVERTWEB_API UCWHUDInventoryOverlay : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void ToggleInventory(ACWHUD* HUD);
	static void OpenInventory(ACWHUD* HUD);
	static void DropInventoryItem(ACWHUD* HUD, int32 ItemIndex);
	static void UseInventoryItem(ACWHUD* HUD, int32 ItemIndex);
	static bool UseInventoryItemWithResult(ACWHUD* HUD, int32 ItemIndex, FCWInventoryUseResult& OutResult);
	static void CloseInventory(ACWHUD* HUD);
	static void OpenDocumentReader(ACWHUD* HUD, const FText& InTitle, const FText& InBody);
	static void CloseDocumentReader(ACWHUD* HUD);
};
