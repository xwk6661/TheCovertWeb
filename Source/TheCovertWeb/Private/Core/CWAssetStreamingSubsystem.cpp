// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWAssetStreamingSubsystem.h"
#include "Engine/Engine.h"
#include "Core/CWLog.h"
#include "Core/CWProfiling.h"
#include "Core/CWProjectSettings.h"
#include "Character/CWCharacterAnimSetDataAsset.h"
#include "Character/CWNPCVisualProfileDataAsset.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "UI/CWUIKitSubsystem.h"

#if !UE_BUILD_SHIPPING
namespace CWAssetStreamingDetail
{
	static FAutoConsoleCommandWithWorld CmdDumpStreamingStats(
		TEXT("cw.Streaming.DumpStats"),
		TEXT("输出 UCWAssetStreamingSubsystem 当前异步流式句柄、缓存命中与同步兜底计数"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCWAssetStreamingSubsystem* Sys = UCWAssetStreamingSubsystem::Get(World))
			{
				Sys->DumpStreamingStats();
			}
		}));
}
#endif

void UCWAssetStreamingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	GroupHandles.Reset();
	ActivePathHandles.Reset();
	AsyncRequestedAssetCount = 0;
	CacheHitCount = 0;
	SyncFallbackCount = 0;

	// 游戏实例子系统初始化早于关卡加载：此时即发起核心玩法资产异步预加载，
	// 让异步 IO 在关卡加载窗口内完成（InitGame 会再次调用，内部按路径去重）。
	PreloadCoreGameplayAssets();
}

void UCWAssetStreamingSubsystem::Deinitialize()
{
	ReleaseAllGroups();
	ActivePathHandles.Reset();
	Super::Deinitialize();
}

UCWAssetStreamingSubsystem* UCWAssetStreamingSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	if (const UWorld* World = WorldContext->GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			return GI->GetSubsystem<UCWAssetStreamingSubsystem>();
		}
	}
	return nullptr;
}

FStreamableManager& UCWAssetStreamingSubsystem::GetStreamableManager()
{
	if (UAssetManager::IsInitialized())
	{
		return UAssetManager::GetStreamableManager();
	}
	return FallbackStreamableManager;
}

TSharedPtr<FStreamableHandle> UCWAssetStreamingSubsystem::PreloadPathsAsync(
	FName GroupTag,
	const TArray<FSoftObjectPath>& AssetPaths,
	FStreamableDelegate OnComplete,
	TAsyncLoadPriority Priority)
{
	CW_PROFILE_SCOPE(CW_AssetStreaming_PreloadPathsAsync);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_AssetStreaming);

	const FName EffectiveGroup = GroupTag.IsNone() ? FName(TEXT("Default")) : GroupTag;
	TArray<FSoftObjectPath> ValidPaths;
	TArray<TSharedPtr<FStreamableHandle>> PendingExistingHandles;
	ValidPaths.Reserve(AssetPaths.Num());
	for (const FSoftObjectPath& Path : AssetPaths)
	{
		if (Path.IsNull())
		{
			continue;
		}
		if (Path.ResolveObject() != nullptr)
		{
			++CacheHitCount;
			continue;
		}
		if (const TWeakPtr<FStreamableHandle>* ExistingWeak = ActivePathHandles.Find(Path))
		{
			if (TSharedPtr<FStreamableHandle> Existing = ExistingWeak->Pin())
			{
				if (Existing->IsLoadingInProgress())
				{
					PendingExistingHandles.AddUnique(Existing);
					continue;
				}
				if (Existing->HasLoadCompleted() && Existing->IsActive())
				{
					++CacheHitCount;
					continue;
				}
			}
			ActivePathHandles.Remove(Path);
		}
		ValidPaths.AddUnique(Path);
	}

	if (ValidPaths.Num() == 0)
	{
		if (PendingExistingHandles.Num() > 0)
		{
			TSharedPtr<FStreamableHandle> Combined = GetStreamableManager().CreateCombinedHandle(PendingExistingHandles);
			if (Combined.IsValid())
			{
				// 必须由 GroupHandles 强持有，防止调用方丢弃返回值导致 Combined 立即析构而丢失 OnComplete
				GroupHandles.FindOrAdd(EffectiveGroup).Add(Combined);
				if (OnComplete.IsBound())
				{
					Combined->BindCompleteDelegate(MoveTemp(OnComplete));
				}
			}
			return Combined;
		}
		if (OnComplete.IsBound())
		{
			OnComplete.Execute();
		}
		return nullptr;
	}

	const bool bNeedsCombined = PendingExistingHandles.Num() > 0;
	TSharedPtr<FStreamableHandle> Handle = GetStreamableManager().RequestAsyncLoad(
		ValidPaths,
		bNeedsCombined ? FStreamableDelegate() : MoveTemp(OnComplete),
		Priority,
		/*bManageActiveHandle*/ false,
		/*bStartStalled*/ false,
		EffectiveGroup.ToString());

	if (Handle.IsValid())
	{
		AsyncRequestedAssetCount += ValidPaths.Num();
		GroupHandles.FindOrAdd(EffectiveGroup).Add(Handle);
		for (const FSoftObjectPath& Path : ValidPaths)
		{
			ActivePathHandles.Add(Path, Handle);
		}
		if (bNeedsCombined)
		{
			PendingExistingHandles.AddUnique(Handle);
			TSharedPtr<FStreamableHandle> Combined = GetStreamableManager().CreateCombinedHandle(PendingExistingHandles);
			if (Combined.IsValid())
			{
				GroupHandles.FindOrAdd(EffectiveGroup).Add(Combined);
				if (OnComplete.IsBound())
				{
					Combined->BindCompleteDelegate(MoveTemp(OnComplete));
				}
			}
			return Combined;
		}
	}
	else if (bNeedsCombined)
	{
		UE_LOG(LogCW, Warning, TEXT("[AssetStreaming] RequestAsyncLoad 返回无效句柄，组=%s 新路径数=%d"),
			*EffectiveGroup.ToString(), ValidPaths.Num());
		TSharedPtr<FStreamableHandle> Combined = GetStreamableManager().CreateCombinedHandle(PendingExistingHandles);
		if (Combined.IsValid())
		{
			GroupHandles.FindOrAdd(EffectiveGroup).Add(Combined);
			if (OnComplete.IsBound())
			{
				Combined->BindCompleteDelegate(MoveTemp(OnComplete));
			}
		}
		return Combined;
	}

	UE_LOG(LogCW, Verbose, TEXT("[AssetStreaming] 排队异步预加载组=%s 数量=%d (累计=%d)"),
		*EffectiveGroup.ToString(), ValidPaths.Num(), AsyncRequestedAssetCount);
	return Handle;
}

TSharedPtr<FStreamableHandle> UCWAssetStreamingSubsystem::RequestSingleAssetAsync(
	FName GroupTag,
	const FSoftObjectPath& AssetPath,
	FStreamableDelegate OnComplete,
	TAsyncLoadPriority Priority)
{
	if (AssetPath.IsNull())
	{
		if (OnComplete.IsBound())
		{
			OnComplete.Execute();
		}
		return nullptr;
	}
	TArray<FSoftObjectPath> Single;
	Single.Add(AssetPath);
	return PreloadPathsAsync(GroupTag, Single, MoveTemp(OnComplete), Priority);
}

void UCWAssetStreamingSubsystem::PreloadCoreGameplayAssets(FStreamableDelegate OnComplete)
{
	CW_PROFILE_SCOPE(CW_AssetStreaming_PreloadCoreGameplayAssets);

	const UCWProjectSettings* Settings = UCWProjectSettings::Get();
	if (!Settings)
	{
		if (OnComplete.IsBound())
		{
			OnComplete.Execute();
		}
		return;
	}

	TArray<FSoftObjectPath> CorePaths;
	auto TryAddPath = [&CorePaths](const FSoftObjectPath& Path)
	{
		if (!Path.IsNull())
		{
			CorePaths.AddUnique(Path);
		}
	};

	TryAddPath(Settings->CharacterAnimSet.ToSoftObjectPath());
	TryAddPath(Settings->GestureLibrary.ToSoftObjectPath());
	TryAddPath(Settings->ActionPresentationLibrary.ToSoftObjectPath());
	TryAddPath(Settings->NPCVisualProfile.ToSoftObjectPath());
	TryAddPath(Settings->InteractableVisualRegistry.ToSoftObjectPath());
	TryAddPath(Settings->ItemVisualRegistry.ToSoftObjectPath());
	TryAddPath(Settings->UIKitRegistry.ToSoftObjectPath());
	TryAddPath(Settings->CognitiveActionCatalog.ToSoftObjectPath());
	TryAddPath(Settings->SecondaryWeaponAsset.ToSoftObjectPath());
	TryAddPath(Settings->HitCameraShakeClass.ToSoftObjectPath());
	TryAddPath(Settings->InputConfig.ToSoftObjectPath());

	// HUD 常驻控件（UCWHUDVitalsWidget）构建期即同步解析四维状态图标：提前把对应 UIKit 纹理纳入异步预加载。
	// 对象路径必须带对象名（<Package>.<AssetName>），与 UCWUIKitSubsystem::Resolve 的构造口径保持一致。
	static const TCHAR* const HUDVitalIconIds[] = {
		TEXT("UI_Vital_HP"),
		TEXT("UI_Vital_AP"),
		TEXT("UI_Vital_Stamina"),
		TEXT("UI_Vital_Poise")
	};
	for (const TCHAR* IconId : HUDVitalIconIds)
	{
		const FString IconPackagePath = UCWUIKitSubsystem::MakePackagePath(FName(IconId), FName(TEXT("Status")));
		TryAddPath(FSoftObjectPath(FString::Printf(TEXT("%s.%s"), *IconPackagePath, IconId)));
	}

	// 动作集/NPC 视觉档案的配置槽位在启动期一次性解析入内存（而非等待异步完成回调），
	// 以便同帧把其子资源（12 项动画/蒙太奇、视觉档案表与骨骼网格）加入异步预加载队列。
	if (const UCWCharacterAnimSetDataAsset* LoadedAnimSet = Settings->ResolveCharacterAnimSet())
	{
		PreloadCharacterAnimSetAsync(LoadedAnimSet, FName(TEXT("CoreAnimSet")));
	}
	if (const UCWNPCVisualProfileDataAsset* LoadedNPCVisual = Settings->ResolveNPCVisualProfile())
	{
		PreloadNPCVisualProfileAsync(LoadedNPCVisual, FName(TEXT("CoreNPCVisuals")));
	}

	TWeakObjectPtr<UCWAssetStreamingSubsystem> WeakThis(this);
	FStreamableDelegate ChainedComplete = FStreamableDelegate::CreateLambda([WeakThis, OnComplete]()
	{
		if (UCWAssetStreamingSubsystem* Self = WeakThis.Get())
		{
			if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
			{
				if (const UCWCharacterAnimSetDataAsset* AnimSet = Cfg->CharacterAnimSet.Get())
				{
					Self->PreloadCharacterAnimSetAsync(AnimSet, FName(TEXT("CoreAnimSet")));
				}
				if (const UCWNPCVisualProfileDataAsset* NPCVisual = Cfg->NPCVisualProfile.Get())
				{
					Self->PreloadNPCVisualProfileAsync(NPCVisual, FName(TEXT("CoreNPCVisuals")));
				}
			}
		}
		if (OnComplete.IsBound())
		{
			OnComplete.Execute();
		}
	});

	PreloadPathsAsync(
		FName(TEXT("CoreGameplay")),
		CorePaths,
		MoveTemp(ChainedComplete),
		FStreamableManager::AsyncLoadHighPriority);
}

void UCWAssetStreamingSubsystem::PreloadCharacterAnimSetAsync(
	const UCWCharacterAnimSetDataAsset* AnimSet,
	FName GroupTag)
{
	if (!AnimSet)
	{
		return;
	}

	TArray<FSoftObjectPath> AnimPaths;
	auto TryAdd = [&AnimPaths](const FSoftObjectPath& Path)
	{
		if (!Path.IsNull())
		{
			AnimPaths.AddUnique(Path);
		}
	};

	TryAdd(AnimSet->UnarmedAnimBPClass.ToSoftObjectPath());
	TryAdd(AnimSet->CrouchAnimBPClass.ToSoftObjectPath());
	TryAdd(AnimSet->DefaultMoveset.ToSoftObjectPath());
	TryAdd(AnimSet->CrouchTransitionAnim.ToSoftObjectPath());
	TryAdd(AnimSet->PeacefulIdleAnim.ToSoftObjectPath());
	TryAdd(AnimSet->DodgeAnim.ToSoftObjectPath());
	TryAdd(AnimSet->BlockAnim.ToSoftObjectPath());
	TryAdd(AnimSet->HitReactLight.ToSoftObjectPath());
	TryAdd(AnimSet->HitReactHeavy.ToSoftObjectPath());
	TryAdd(AnimSet->DeathAnim.ToSoftObjectPath());
	TryAdd(AnimSet->ComboMontage.ToSoftObjectPath());
	TryAdd(AnimSet->ChargedMontage.ToSoftObjectPath());

	PreloadPathsAsync(GroupTag, AnimPaths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
}

void UCWAssetStreamingSubsystem::PreloadWeaponPresentationAsync(
	const UCWWeaponDataAsset* WeaponData,
	FName GroupTag)
{
	if (!WeaponData)
	{
		return;
	}

	TArray<FSoftObjectPath> CuePaths;
	auto TryAdd = [&CuePaths](const FSoftObjectPath& Path)
	{
		if (!Path.IsNull())
		{
			CuePaths.AddUnique(Path);
		}
	};

	TryAdd(WeaponData->SwingSFX.ToSoftObjectPath());
	TryAdd(WeaponData->HitSFX.ToSoftObjectPath());
	TryAdd(WeaponData->BlockSFX.ToSoftObjectPath());
	TryAdd(WeaponData->ParrySFX.ToSoftObjectPath());
	TryAdd(WeaponData->HitSparkVFX.ToSoftObjectPath());
	TryAdd(WeaponData->ParrySparkVFX.ToSoftObjectPath());

	PreloadPathsAsync(GroupTag, CuePaths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
}

void UCWAssetStreamingSubsystem::PreloadNPCVisualProfileAsync(
	const UCWNPCVisualProfileDataAsset* VisualProfile,
	FName GroupTag)
{
	if (!VisualProfile || VisualProfile->ProfileTable.IsNull())
	{
		return;
	}

	auto QueueMeshesFromTable = [this, GroupTag](const UDataTable* Table)
	{
		if (!Table)
		{
			return;
		}
		TArray<FSoftObjectPath> MeshPaths;
		TArray<FCWNPCVisualProfileRow*> Rows;
		Table->GetAllRows<FCWNPCVisualProfileRow>(TEXT("PreloadNPCVisualProfileAsync"), Rows);
		for (const FCWNPCVisualProfileRow* Row : Rows)
		{
			if (Row && Row->bUseSkeletalMesh && !Row->SkeletalMesh.IsNull())
			{
				MeshPaths.AddUnique(Row->SkeletalMesh.ToSoftObjectPath());
			}
		}
		if (MeshPaths.Num() > 0)
		{
			PreloadPathsAsync(GroupTag, MeshPaths, FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority);
		}
	};

	if (const UDataTable* LoadedTable = VisualProfile->ProfileTable.Get())
	{
		QueueMeshesFromTable(LoadedTable);
		return;
	}

	TWeakObjectPtr<UCWAssetStreamingSubsystem> WeakThis(this);
	const FSoftObjectPath TablePath = VisualProfile->ProfileTable.ToSoftObjectPath();
	RequestSingleAssetAsync(
		GroupTag,
		TablePath,
		FStreamableDelegate::CreateLambda([WeakThis, TablePath, GroupTag]()
		{
			if (UCWAssetStreamingSubsystem* Self = WeakThis.Get())
			{
				if (const UDataTable* AsyncTable = Cast<UDataTable>(TablePath.ResolveObject()))
				{
					TArray<FSoftObjectPath> MeshPaths;
					TArray<FCWNPCVisualProfileRow*> Rows;
					AsyncTable->GetAllRows<FCWNPCVisualProfileRow>(TEXT("PreloadNPCVisualProfileAsync"), Rows);
					for (const FCWNPCVisualProfileRow* Row : Rows)
					{
						if (Row && Row->bUseSkeletalMesh && !Row->SkeletalMesh.IsNull())
						{
							MeshPaths.AddUnique(Row->SkeletalMesh.ToSoftObjectPath());
						}
					}
					if (MeshPaths.Num() > 0)
					{
						Self->PreloadPathsAsync(GroupTag, MeshPaths, FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority);
					}
				}
			}
		}),
		FStreamableManager::AsyncLoadHighPriority);
}

static UObject* LoadPathViaSingleGatewayImpl(FStreamableManager& Mgr, const FSoftObjectPath& AssetPath);

UObject* UCWAssetStreamingSubsystem::ResolvePathWithTrackedFallback(
	const FSoftObjectPath& AssetPath,
	const TCHAR* ContextTag)
{
	if (AssetPath.IsNull())
	{
		return nullptr;
	}

	if (UObject* Existing = AssetPath.ResolveObject())
	{
		++CacheHitCount;
		return Existing;
	}

	++SyncFallbackCount;
	UE_LOG(LogCW, Warning,
		TEXT("[AssetStreaming] 受控同步兜底加载 #%d (%s): %s —— 请确认已纳入 PreloadCoreGameplayAssets"),
		SyncFallbackCount,
		ContextTag ? ContextTag : TEXT("Unknown"),
		*AssetPath.ToString());

	return LoadPathViaSingleGatewayImpl(GetStreamableManager(), AssetPath);
}

static UObject* LoadPathViaSingleGatewayImpl(FStreamableManager& Mgr, const FSoftObjectPath& AssetPath)
{
	return Mgr.LoadSynchronous(AssetPath, /*bManageActiveHandle*/ false);
}

UObject* UCWAssetStreamingSubsystem::ResolvePathStaticTracked(const FSoftObjectPath& AssetPath, const TCHAR* ContextTag, const UObject* WorldContext)
{
	if (AssetPath.IsNull())
	{
		return nullptr;
	}
	if (UObject* Existing = AssetPath.ResolveObject())
	{
		return Existing;
	}
	if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(WorldContext))
	{
		return Streaming->ResolvePathWithTrackedFallback(AssetPath, ContextTag);
	}
	if (GEngine)
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (const UWorld* W = Ctx.World())
			{
				if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(W))
				{
					return Streaming->ResolvePathWithTrackedFallback(AssetPath, ContextTag);
				}
			}
		}
	}
	static FStreamableManager* BootFallbackManager = new FStreamableManager();
	FStreamableManager& Mgr = UAssetManager::IsInitialized() ? UAssetManager::GetStreamableManager() : *BootFallbackManager;
	UE_LOG(LogCW, Verbose, TEXT("[AssetStreaming] 启动期受控兜底加载 (%s): %s"), ContextTag ? ContextTag : TEXT("Boot"), *AssetPath.ToString());
	return LoadPathViaSingleGatewayImpl(Mgr, AssetPath);
}

void UCWAssetStreamingSubsystem::ReleaseGroup(FName GroupTag)
{
	TArray<TSharedPtr<FStreamableHandle>> HandlesToRelease;
	if (TArray<TSharedPtr<FStreamableHandle>>* Handles = GroupHandles.Find(GroupTag))
	{
		// 先移出容器再 ReleaseHandle，防止取消/完成回调重入导致迭代器失效
		HandlesToRelease = MoveTemp(*Handles);
		GroupHandles.Remove(GroupTag);
	}
	for (TSharedPtr<FStreamableHandle>& Handle : HandlesToRelease)
	{
		if (Handle.IsValid())
		{
			Handle->ReleaseHandle();
		}
	}
	for (auto It = ActivePathHandles.CreateIterator(); It; ++It)
	{
		const TSharedPtr<FStreamableHandle> Pinned = It.Value().Pin();
		if (!Pinned.IsValid() || !Pinned->IsActive())
		{
			It.RemoveCurrent();
		}
	}
}

void UCWAssetStreamingSubsystem::ReleaseAllGroups()
{
	TArray<TSharedPtr<FStreamableHandle>> HandlesToRelease;
	for (TPair<FName, TArray<TSharedPtr<FStreamableHandle>>>& Pair : GroupHandles)
	{
		HandlesToRelease.Append(MoveTemp(Pair.Value));
	}
	GroupHandles.Reset();
	ActivePathHandles.Reset();
	for (TSharedPtr<FStreamableHandle>& Handle : HandlesToRelease)
	{
		if (Handle.IsValid())
		{
			Handle->ReleaseHandle();
		}
	}
}

int32 UCWAssetStreamingSubsystem::GetActiveHandleCount() const
{
	int32 Total = 0;
	for (const TPair<FName, TArray<TSharedPtr<FStreamableHandle>>>& Pair : GroupHandles)
	{
		for (const TSharedPtr<FStreamableHandle>& Handle : Pair.Value)
		{
			if (Handle.IsValid() && Handle->IsActive())
			{
				++Total;
			}
		}
	}
	return Total;
}

void UCWAssetStreamingSubsystem::DumpStreamingStats() const
{
	UE_LOG(LogCW, Display,
		TEXT("[AssetStreaming] Groups=%d | ActiveHandles=%d | AsyncRequested=%d | CacheHits=%d | SyncFallbacks=%d"),
		GroupHandles.Num(),
		GetActiveHandleCount(),
		AsyncRequestedAssetCount,
		CacheHitCount,
		SyncFallbackCount);
}
