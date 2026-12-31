// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CWDialogueInteractionService.generated.h"

class ACWHUD;
class ACWNPCCharacter;
class ACWInteractableActor;
class UCWDialogueSession;

/**
 * @class UCWDialogueInteractionService
 * @brief 对白模态与场景交互选项业务服务（从旧 HUD Overlay 彻底剥离，零 friend class 依赖）
 */
UCLASS()
class THECOVERTWEB_API UCWDialogueInteractionService : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void OpenDialogue(ACWHUD* HUD, ACWNPCCharacter* InNPC);
	static void OpenInteractableDialogue(ACWHUD* HUD, ACWInteractableActor* InInteractable);
	static void CloseDialogue(ACWHUD* HUD);
	static void ScrollDialogueOptions(ACWHUD* HUD, int32 Delta);
	static void ExecuteChannelOption(ACWHUD* HUD, int32 OptionIndex);

	/** @brief 供 UMG 渲染层复用的统一选项排序 */
	static void GetOrderedExecutableChoices(
		UCWDialogueSession* Session,
		TArray<FCWDialogueChoice>& OutChoices,
		TArray<int32>& OutSessionIndices,
		TArray<int32>& OutTiers,
		TArray<bool>& OutVisitedTopics);

	/** @brief 重算场景交互实体的动态动作列表 */
	static void RefreshSceneDialogueOptions(ACWHUD* HUD);

private:
	static void RebuildSceneInteractableOptions(ACWHUD* HUD);
	static void ExecuteSceneInteractableOption(ACWHUD* HUD, int32 OptionIndex);
};
