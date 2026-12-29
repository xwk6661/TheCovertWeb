// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWHUDLootingOverlay.generated.h"

class ACWHUD;
class ACWNPCCharacter;
class ACWInteractableActor;
struct FCWItemStack;

/** @brief HUD 亡者遗体与宝箱多物品容器搜刮面板 */
UCLASS()
class THECOVERTWEB_API UCWHUDLootingOverlay : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void OpenLooting(ACWHUD* HUD, ACWNPCCharacter* InNPC);
	static void OpenInteractableLooting(ACWHUD* HUD, ACWInteractableActor* InInteractable);
	static void CloseLooting(ACWHUD* HUD);
	static void LootItem(ACWHUD* HUD, int32 ItemIndex);
	static void LootAllItems(ACWHUD* HUD);

	/** @brief 评估从当前容器取走物品是否构成窃取以及目击赏金风险 */
	static bool EvaluateStackTheftRisk(
		const UWorld* World,
		const FCWItemStack& Stack,
		bool bIsInteractable,
		bool& bOutWillMarkStolen,
		bool& bOutWitnessed,
		int32& OutEstimatedBounty,
		FString& OutOwnerDisplayName);

	/** @brief 供 UMG 渲染层复用的搜刮目标解析（标题/空态/容器 ID）。 */
	static bool GetLootingTargetInfo(ACWHUD* HUD, FName& OutContainerID, FString& OutHeaderTitle,
		FString& OutEmptyMsg, bool& bOutIsInteractable);

	/** @brief 活体双向顺手牵羊 / 潜行栽赃弹窗 */
	static void OpenPickpocketing(ACWHUD* HUD, ACWNPCCharacter* InNPC);
	static void ClosePickpocketing(ACWHUD* HUD);
	static void StealItem(ACWHUD* HUD, int32 ItemIndex);
	static void PlantItem(ACWHUD* HUD, int32 PlayerInvIndex);
};
