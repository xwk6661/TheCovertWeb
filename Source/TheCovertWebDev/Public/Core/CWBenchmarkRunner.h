// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "CWBenchmarkRunner.generated.h"

class ACWGameModeBase;
class UCWWorldState;
class UCWWorldSimulation;
class UCWTagMatcher;
class UCWSaveManager;

/**
 * @class UCWBenchmarkRunner
 * @brief 无头自动化回归基准调度器（协调各独立测试套件执行并输出报告）
 */
UCLASS()
class THECOVERTWEBDEV_API UCWBenchmarkRunner : public UObject
{
	GENERATED_BODY()

public:
	/** @brief 绑定宿主 GameMode 并镜像其子系统指针 */
	void Initialize(ACWGameModeBase* InOwner);

	/** @brief 执行指定场景的自动化回归测试并写出 Summary/Cert 产物 */
	void RunHeadlessBenchmark(const FString& Scenario);

	virtual UWorld* GetWorld() const override;

	/** @brief UMG 测试委托回调 */
	UFUNCTION()
	void OnTestStatsChangedCallback() { bBenchStatsDelegateFired = true; }

	/** @brief UMG 负重委托回调 */
	UFUNCTION()
	void OnTestCarryWeightChangedCallback(float NewWeight, float MaxWeight) { bBenchWeightDelegateFired = true; }

	ACWGameModeBase* GetOwnerGameMode() const { return Owner; }
	UCWWorldState* GetWorldState() const { return WorldState; }
	UCWWorldSimulation* GetWorldSimulation() const { return WorldSimulation; }
	UCWTagMatcher* GetTagMatcher() const { return TagMatcher; }
	UCWSaveManager* GetSaveManager() const { return SaveManager; }

	void ResetDelegateFlags()
	{
		bBenchStatsDelegateFired = false;
		bBenchWeightDelegateFired = false;
	}
	bool HasStatsDelegateFired() const { return bBenchStatsDelegateFired; }
	bool HasWeightDelegateFired() const { return bBenchWeightDelegateFired; }

private:
	bool bBenchStatsDelegateFired = false;
	bool bBenchWeightDelegateFired = false;

	UPROPERTY(Transient)
	TObjectPtr<ACWGameModeBase> Owner;

	UPROPERTY(Transient)
	TObjectPtr<UCWWorldState> WorldState;

	UPROPERTY(Transient)
	TObjectPtr<UCWWorldSimulation> WorldSimulation;

	UPROPERTY(Transient)
	TObjectPtr<UCWTagMatcher> TagMatcher;

	UPROPERTY(Transient)
	TObjectPtr<UCWSaveManager> SaveManager;
};
