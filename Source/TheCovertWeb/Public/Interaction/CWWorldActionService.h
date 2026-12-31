// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Core/CWContentPackTypes.h"
#include "CWWorldActionService.generated.h"

class ACWNPCCharacter;
class APawn;
class UWorld;
class UCWWorldState;
struct FCWDealProposal;

/** @brief 背包使用、单向扒窃、DSL 世界因果事件与拒马收起服务 */
UCLASS()
class THECOVERTWEB_API UCWWorldActionService : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static void RefreshPlayerInventoryStats(UCWWorldState* WorldState, APawn* PlayerPawn);
	static FCWInventoryUseResult ExecuteUseInventoryItem(UWorld* World, int32 ItemIndex);
	static FCWPickpocketAttemptResult ExecutePickpocketAttempt(UWorld* World, ACWNPCCharacter* TargetNPC, int32 ItemIndex);
	static bool HandleDialogueWorldEvent(UWorld* World,
	FName EventTag,
	ACWNPCCharacter* SourceNPC,
	APawn* PlayerPawn,
	FName CurrentDialogueNode,
	FString& OutNotificationMsg,
	FLinearColor& OutNotificationColor,
	float& OutNotificationDuration,
	int32 CoinCostOverride = 0);
	/**
	 * @brief 通用单写者原子效果批执行器（供 InteractionRules / HTN OnCompleteEffects / 动态交易条款共用）
	 * 支持 $Self / $SelfFaction / $TargetEntity / $TargetZone 占位符替换，遇到 RemoveItem 不足时返回 false。
	 */
	static bool ExecuteInteractionEffects(
		UWorld* World,
		const TArray<FCWContentInteractionEffect>& Effects,
		ACWNPCCharacter* SourceNPC,
		FName DefaultTargetID,
		FName DefaultZoneID,
		FName DefaultFactionID,
		int32 CoinCostOverride,
		FString& OutFailReason);

	/** @brief 结构化双边交易原子交割：全量预检玩家付款与 NPC 库存/职权后，统一执行付款与交付 */
	static bool ExecuteDealProposal(
		UWorld* World,
		const FCWDealProposal& Proposal,
		ACWNPCCharacter* SourceNPC,
		FString& OutFailReason);

	static void RetractSceneBarriers(UWorld* World);
};
