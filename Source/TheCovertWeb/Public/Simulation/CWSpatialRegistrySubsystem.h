// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWSpatialRegistrySubsystem.generated.h"

class ACWNPCCharacter;
class ACWInteractableActor;
class ACWItemActor;

/**
 * @class UCWSpatialRegistrySubsystem
 * @brief WP-09 空间分区与实体注册表 (UWorldSubsystem)
 *
 * 职责 (TheCovertWeb v4.1 R2):
 * 1. 按均匀 2D 网格 (CellSize=1000cm) 与内容包 Zone 边界维护在场 NPC 与 Interactable 空间索引；
 * 2. 提供 O(1) ID 查找与基于网格裁剪的半径/区域查询，彻底替代核心 AI/感知/事件广播/UI 路径上的全图 TActorIterator；
 * 3. 提供基于玩家距离与警戒交战态的 Tick 降频计算（近景 1x，中景 0.2s，远景 0.5s；不做抽象 LOD2 后台模拟器）。
 */
UCLASS()
class THECOVERTWEB_API UCWSpatialRegistrySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr float DefaultGridCellSize = 1000.0f;
	static constexpr float NearFullTickDistance = 2200.0f;
	static constexpr float MidThrottleDistance = 4800.0f;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** @brief 获取当前世界空间注册表实例 */
	static UCWSpatialRegistrySubsystem* Get(const UObject* WorldContext);

	/** @brief 注册或刷新 NPC 实体及其空间网格位置 */
	void RegisterNPC(ACWNPCCharacter* NPC);

	/** @brief 注销 NPC 实体 */
	void UnregisterNPC(ACWNPCCharacter* NPC);

	/** @brief 当 NPC 移动跨网格时增量更新所在 Cell */
	void UpdateNPCLocation(ACWNPCCharacter* NPC);

	/** @brief 注册或刷新交互物实体及其空间网格位置 */
	void RegisterInteractable(ACWInteractableActor* Prop);

	/** @brief 注销交互物实体 */
	void UnregisterInteractable(ACWInteractableActor* Prop);

	/** @brief 注册或刷新地面可拾取物品实体及其空间网格位置 */
	void RegisterItem(ACWItemActor* Item);

	/** @brief 注销地面可拾取物品实体 */
	void UnregisterItem(ACWItemActor* Item);

	/** @brief 当物理掉落物移动或休眠后更新所在 Cell */
	void UpdateItemLocation(ACWItemActor* Item);

	/** @brief O(1) 按 NPCID 查找已注册 NPC（不触及全图 TActorIterator） */
	UFUNCTION(BlueprintPure, Category = "CW|Spatial")
	ACWNPCCharacter* FindNPCByID(FName NPCID, bool bAliveOnly = false) const;

	/** @brief O(1) 按 InteractableID 查找已注册交互物 */
	UFUNCTION(BlueprintPure, Category = "CW|Spatial")
	ACWInteractableActor* FindInteractableByID(FName InteractableID) const;

	/** @brief 均匀网格裁剪的 2D 半径邻域 NPC 查询 */
	void QueryNPCsInRadius(
		const FVector& Origin,
		float Radius,
		TArray<ACWNPCCharacter*>& OutNPCs,
		bool bAliveOnly = true) const;

	/** @brief 均匀网格裁剪的 2D 半径邻域交互物查询（与 QueryNPCsInRadius 同构，走 InteractableGrid） */
	void QueryInteractablesInRadius(
		const FVector& Origin,
		float Radius,
		TArray<ACWInteractableActor*>& OutProps) const;

	/** @brief 均匀网格裁剪的 2D 半径邻域物品查询（彻底消除 CWInteractionComponent 的 TActorIterator） */
	void QueryItemsInRadius(
		const FVector& Origin,
		float Radius,
		TArray<ACWItemActor*>& OutItems) const;

	/** @brief 按 ContentPack Zone 边界查询当前落入该区域的在场 NPC */
	void QueryNPCsInZone(
		FName ZoneID,
		TArray<ACWNPCCharacter*>& OutNPCs,
		bool bAliveOnly = true) const;

	/** @brief 返回当前注册表内的全部活跃 NPC（清理悬空弱引用，不执行全图扫描） */
	void GetAllRegisteredNPCs(TArray<ACWNPCCharacter*>& OutNPCs, bool bAliveOnly = false) const;

	/** @brief 返回当前注册表内的全部交互物 */
	void GetAllRegisteredInteractables(TArray<ACWInteractableActor*>& OutProps) const;

	/** @brief 根据玩家距离与战斗/对话优先级计算推荐 AI/感知 Tick 间隔 (0.0f=1x, 0.2s, 0.5s) */
	UFUNCTION(BlueprintPure, Category = "CW|Spatial")
	float ComputeRecommendedTickInterval(const ACWNPCCharacter* NPC) const;

	UFUNCTION(BlueprintPure, Category = "CW|Spatial")
	int32 GetRegisteredNPCCount() const { return RegisteredNPCEntries.Num(); }

	UFUNCTION(BlueprintPure, Category = "CW|Spatial")
	int32 GetRegisteredInteractableCount() const { return RegisteredInteractableEntries.Num(); }

	UFUNCTION(BlueprintPure, Category = "CW|Spatial")
	int32 GetRegisteredItemCount() const { return RegisteredItemEntries.Num(); }

private:
	static FIntPoint LocationToCell(const FVector& Location);
	void PruneStaleEntriesIfNeeded() const;

	mutable TMap<FName, TWeakObjectPtr<ACWNPCCharacter>> NPCByID;
	mutable TMap<FName, TWeakObjectPtr<ACWInteractableActor>> InteractableByID;
	mutable TMap<FIntPoint, TArray<TWeakObjectPtr<ACWNPCCharacter>>> NPCGrid;
	mutable TMap<FIntPoint, TArray<TWeakObjectPtr<ACWInteractableActor>>> InteractableGrid;
	mutable TMap<TWeakObjectPtr<ACWNPCCharacter>, FIntPoint> RegisteredNPCEntries;
	mutable TMap<TWeakObjectPtr<ACWInteractableActor>, FIntPoint> RegisteredInteractableEntries;
	mutable TMap<FIntPoint, TArray<TWeakObjectPtr<ACWItemActor>>> ItemGrid;
	mutable TMap<TWeakObjectPtr<ACWItemActor>, FIntPoint> RegisteredItemEntries;
};
