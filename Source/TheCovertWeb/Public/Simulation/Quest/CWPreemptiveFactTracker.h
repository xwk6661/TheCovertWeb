// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "GameplayTagContainer.h"
#include "Core/CWTypes.h"
#include "CWPreemptiveFactTracker.generated.h"

class UCWWorldSimulation;

/**
 * @class UCWPreemptiveFactTracker
 * @brief 前置既定事实追踪与生成器（统一收口至 UCWWorldSimulation 单写者 GlobalFacts）
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWPreemptiveFactTracker : public UObject
{
	GENERATED_BODY()

public:
	UCWPreemptiveFactTracker();

	UFUNCTION(BlueprintCallable, Category = "CW|PreemptiveFacts")
	static FCWSemanticEntry SynthesizeFact(
		FName FactID,
		const FText& DisplayName,
		const FGameplayTag& CategoryTag,
		FName SubjectID,
		const FGameplayTag& ActionTag,
		FName ObjectID,
		const FGameplayTag& StateOrAuthTag,
		int32 LeveragePower = 25);

	/** 捕获盗窃事实并原子写入单写者 GlobalFacts */
	UFUNCTION(BlueprintCallable, Category = "CW|PreemptiveFacts")
	static FCWSemanticEntry CaptureTheftFact(
		UCWWorldSimulation* WorldSimulation,
		FName ItemID,
		FName OriginalOwnerID);

	/** 预览当前位置盗窃该原主物品是否会被目击并触发通缉（与 CaptureTheftFact 共享规则） */
	static void PreviewTheftWitnessRisk(
		const UWorld* World,
		FName OriginalOwnerID,
		bool& bOutWitnessed,
		int32& OutEstimatedBounty,
		FString& OutOwnerDisplayName,
		TArray<class ACWNPCCharacter*>* OutWitnesses = nullptr);

	/** 捕获消灭事实并原子写入单写者 GlobalFacts */
	UFUNCTION(BlueprintCallable, Category = "CW|PreemptiveFacts")
	static FCWSemanticEntry CaptureEliminationFact(
		UCWWorldSimulation* WorldSimulation,
		FName TargetEntityID,
		const FText& TargetName);

	/** 捕获潜入破解事实并原子写入单写者 GlobalFacts */
	UFUNCTION(BlueprintCallable, Category = "CW|PreemptiveFacts")
	static FCWSemanticEntry CaptureBreakInFact(
		UCWWorldSimulation* WorldSimulation,
		FName ContainerID,
		const FText& ContainerName);
};
