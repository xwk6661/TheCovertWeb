// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "Templates/SubclassOf.h"
#include "CWAssetStreamingSubsystem.generated.h"

/**
 * @class UCWAssetStreamingSubsystem
 * @brief 客户端异步流式资源加载子系统（基于 FStreamableManager / UAssetManager）
 *
 * 职责：
 *   1. 在关卡/会话初始化期异步预加载核心角色动作集、战斗资产、UI Kit 与视觉配置，
 *      消除运行期热路径（动画通知、蹲伏切换、战斗出招、NPC 表现层）的 LoadSynchronous 卡顿；
 *   2. 按 GroupTag 管理 FStreamableHandle 生命周期，支持按场景/内容包释放引用；
 *   3. 提供非阻塞查询与受监控的兜底统计（SyncFallbackCount），配合控制台命令 cw.Streaming.DumpStats
 *      与 Unreal Insights 定位任何残留的同步阻塞点。
 */
UCLASS()
class THECOVERTWEB_API UCWAssetStreamingSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** @brief 从任意世界上下文获取资产流式子系统 */
	static UCWAssetStreamingSubsystem* Get(const UObject* WorldContext);

	/** @brief 异步预加载指定软路径集合并按 GroupTag 持有句柄 */
	TSharedPtr<FStreamableHandle> PreloadPathsAsync(
		FName GroupTag,
		const TArray<FSoftObjectPath>& AssetPaths,
		FStreamableDelegate OnComplete = FStreamableDelegate(),
		TAsyncLoadPriority Priority = FStreamableManager::DefaultAsyncLoadPriority);

	/** @brief 异步预加载单个软路径资产（若已驻留内存则立即触发回调） */
	TSharedPtr<FStreamableHandle> RequestSingleAssetAsync(
		FName GroupTag,
		const FSoftObjectPath& AssetPath,
		FStreamableDelegate OnComplete = FStreamableDelegate(),
		TAsyncLoadPriority Priority = FStreamableManager::AsyncLoadHighPriority);

	/** @brief 预加载核心玩法资产（角色动作集、手势库、表现库、UIKit、视觉注册表等） */
	void PreloadCoreGameplayAssets(FStreamableDelegate OnComplete = FStreamableDelegate());

	/** @brief 异步预加载指定 AnimSet 中的全部动画与蒙太奇资产 */
	void PreloadCharacterAnimSetAsync(const class UCWCharacterAnimSetDataAsset* AnimSet, FName GroupTag = FName(TEXT("CharacterAnimSet")));

	/** @brief 异步预加载指定武器数据资产的音效与粒子表现资源（装备武器时调用） */
	void PreloadWeaponPresentationAsync(const class UCWWeaponDataAsset* WeaponData, FName GroupTag = FName(TEXT("CombatPresentation")));

	/** @brief 异步预加载 NPC 视觉档案表及其 SkeletalMesh */
	void PreloadNPCVisualProfileAsync(const class UCWNPCVisualProfileDataAsset* VisualProfile, FName GroupTag = FName(TEXT("CoreNPCVisuals")));

	/** @brief 释放指定 GroupTag 持有的全部流式加载句柄（允许 GC 回收） */
	UFUNCTION(BlueprintCallable, Category = "CW|Streaming")
	void ReleaseGroup(FName GroupTag);

	/** @brief 释放全部流式加载句柄 */
	UFUNCTION(BlueprintCallable, Category = "CW|Streaming")
	void ReleaseAllGroups();

	/** @brief 非阻塞获取已驻留内存的资产；若尚未加载则自动排队异步加载并返回 nullptr */
	template <typename T>
	T* GetOrRequestAsync(const TSoftObjectPtr<T>& SoftPtr, FName GroupTag = FName(TEXT("OnDemand")))
	{
		if (SoftPtr.IsNull())
		{
			return nullptr;
		}
		if (T* Loaded = SoftPtr.Get())
		{
			++CacheHitCount;
			return Loaded;
		}
		RequestSingleAssetAsync(GroupTag, SoftPtr.ToSoftObjectPath());
		return nullptr;
	}

	/**
	 * @brief 获取已驻留内存的资产；仅当关键初始化路径必须立刻拿到指针时允许受控兜底加载，
	 *        并递增 SyncFallbackCount 与写入日志告警，便于压测阶段审计清零。
	 */
	template <typename T>
	T* ResolveWithTrackedFallback(const TSoftObjectPtr<T>& SoftPtr, const TCHAR* ContextTag)
	{
		if (SoftPtr.IsNull())
		{
			return nullptr;
		}
		if (T* Loaded = SoftPtr.Get())
		{
			++CacheHitCount;
			return Loaded;
		}
		return Cast<T>(ResolvePathWithTrackedFallback(SoftPtr.ToSoftObjectPath(), ContextTag));
	}

	/** @brief 获取已驻留内存的软类指针（TSoftClassPtr）；未驻留时受控兜底加载并纳入 SyncFallbackCount */
	template <typename T>
	TSubclassOf<T> ResolveClassWithTrackedFallback(const TSoftClassPtr<T>& SoftClassPtr, const TCHAR* ContextTag)
	{
		if (SoftClassPtr.IsNull())
		{
			return nullptr;
		}
		if (UClass* Loaded = SoftClassPtr.Get())
		{
			++CacheHitCount;
			return Loaded->IsChildOf<T>() ? TSubclassOf<T>(Loaded) : nullptr;
		}
		UClass* Resolved = Cast<UClass>(ResolvePathWithTrackedFallback(SoftClassPtr.ToSoftObjectPath(), ContextTag));
		return (Resolved && Resolved->IsChildOf<T>()) ? TSubclassOf<T>(Resolved) : nullptr;
	}

	/** @brief 按字符串包路径解析已驻留或受控兜底加载（替代裸 LoadObject） */
	UObject* ResolvePathWithTrackedFallback(const FSoftObjectPath& AssetPath, const TCHAR* ContextTag);

	/** @brief 静态统一受控入口：优先无锁内存命中，其次路由至活跃流式子系统计入统计，杜绝全仓散落裸 LoadSynchronous/TryLoad */
	static UObject* ResolvePathStaticTracked(const FSoftObjectPath& AssetPath, const TCHAR* ContextTag, const UObject* WorldContext = nullptr);

	template <typename T>
	static T* ResolveSoftObjectStatic(const TSoftObjectPtr<T>& SoftPtr, const TCHAR* ContextTag, const UObject* WorldContext = nullptr)
	{
		if (SoftPtr.IsNull())
		{
			return nullptr;
		}
		if (T* Loaded = SoftPtr.Get())
		{
			return Loaded;
		}
		return Cast<T>(ResolvePathStaticTracked(SoftPtr.ToSoftObjectPath(), ContextTag, WorldContext));
	}

	template <typename T>
	static TSubclassOf<T> ResolveSoftClassStatic(const TSoftClassPtr<T>& SoftClassPtr, const TCHAR* ContextTag, const UObject* WorldContext = nullptr)
	{
		if (SoftClassPtr.IsNull())
		{
			return nullptr;
		}
		if (UClass* Loaded = SoftClassPtr.Get())
		{
			return Loaded->IsChildOf<T>() ? TSubclassOf<T>(Loaded) : nullptr;
		}
		UClass* Resolved = Cast<UClass>(ResolvePathStaticTracked(SoftClassPtr.ToSoftObjectPath(), ContextTag, WorldContext));
		return (Resolved && Resolved->IsChildOf<T>()) ? TSubclassOf<T>(Resolved) : nullptr;
	}

	/** @brief 获取当前活跃流式句柄数 */
	UFUNCTION(BlueprintPure, Category = "CW|Streaming")
	int32 GetActiveHandleCount() const;

	/** @brief 获取累计已发起异步加载的资产路径数 */
	UFUNCTION(BlueprintPure, Category = "CW|Streaming")
	int32 GetAsyncRequestedAssetCount() const { return AsyncRequestedAssetCount; }

	/** @brief 获取非阻塞缓存命中次数 */
	UFUNCTION(BlueprintPure, Category = "CW|Streaming")
	int32 GetCacheHitCount() const { return CacheHitCount; }

	/** @brief 获取发生同步兜底加载的次数（理想运行期应为 0） */
	UFUNCTION(BlueprintPure, Category = "CW|Streaming")
	int32 GetSyncFallbackCount() const { return SyncFallbackCount; }

	/** @brief 输出流式加载统计摘要到日志 */
	UFUNCTION(BlueprintCallable, Category = "CW|Streaming")
	void DumpStreamingStats() const;

private:
	FStreamableManager& GetStreamableManager();

	/** 若 AssetManager 尚未初始化（如极简无头测试环境），使用本地 StreamableManager 实例 */
	FStreamableManager FallbackStreamableManager;

	/** 按逻辑分组管理的流式句柄，便于按场景/关卡生命周期卸载 */
	TMap<FName, TArray<TSharedPtr<FStreamableHandle>>> GroupHandles;

	/** 正在加载或已持有句柄的路径去重表，防止热路径重复发起 RequestAsyncLoad 造成句柄泄漏 */
	TMap<FSoftObjectPath, TWeakPtr<FStreamableHandle>> ActivePathHandles;

	int32 AsyncRequestedAssetCount = 0;
	int32 CacheHitCount = 0;
	int32 SyncFallbackCount = 0;
};
