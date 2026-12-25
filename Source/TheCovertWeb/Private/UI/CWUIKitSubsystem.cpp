// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWUIKitSubsystem.h"
#include "Core/CWLog.h"

#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UI/CWUITheme.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"

namespace CWUIKitCVars
{
	/** @brief 2D 素材总开关：0 = 强制走程序绘制占位（用于回归对照 / 缺图兜底验证） */
	static TAutoConsoleVariable<int32> CVarUIKitEnabled(
		TEXT("cw.UI.Textures"),
		1,
		TEXT("TheCovertWeb 2D 素材接入总开关。1=启用切图素材绘制，0=回退纯 Canvas 程序绘制。"),
		ECVF_Default);

	/** @brief UI 整体缩放偏置：运行时微调所有 Canvas 界面的尺寸，无需重编译 */
	static TAutoConsoleVariable<float> CVarUIScaleBias(
		TEXT("cw.UI.ScaleBias"),
		1.0f,
		TEXT("TheCovertWeb UI 整体缩放偏置（默认 1.0）。0.90=整体缩小 10%，1.10=整体放大 10%；最终仍受 0.85~1.40 安全区间约束。"),
		ECVF_Default);
}

float CWUITheme::GetUIScaleBias()
{
	return CWUIKitCVars::CVarUIScaleBias.GetValueOnAnyThread();
}

// --------------------------------------------------------------------------------------
// 素材常量表（生成文件）
// --------------------------------------------------------------------------------------
#include "UI/CWUIKitTable.inl"

bool UCWUIKitSubsystem::IsUIKitEnabled()
{
	return CWUIKitCVars::CVarUIKitEnabled.GetValueOnAnyThread() != 0;
}

bool UCWUIKitSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// 仅游戏世界需要；编辑器预览世界不创建，避免和资产编辑器抢生命周期
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UCWUIKitSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	BuildIndex();
}

UCWUIKitSubsystem* UCWUIKitSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	const UWorld* World = WorldContext->GetWorld();
	return World ? World->GetSubsystem<UCWUIKitSubsystem>() : nullptr;
}

void UCWUIKitSubsystem::BuildIndex() const
{
	if (bIndexBuilt)
	{
		return;
	}
	RowIndex.Reserve(GCWUIAssetCount);
	for (int32 i = 0; i < GCWUIAssetCount; ++i)
	{
		RowIndex.Add(FName(GCWUIAssetTable[i].Id), &GCWUIAssetTable[i]);
	}
	bIndexBuilt = true;
}

namespace CWUIKitPrefixDetail
{
	static FName InferPackFolderByPrefix(FName AssetId)
	{
		const FString S = AssetId.ToString();
		if (S.StartsWith(TEXT("Portrait_")))   return FName(TEXT("Portraits"));
		if (S.StartsWith(TEXT("UI_Quest_")))   return FName(TEXT("Quests"));
		if (S.StartsWith(TEXT("Item_")))       return FName(TEXT("Items"));
		if (S.StartsWith(TEXT("UI_Fac_")))     return FName(TEXT("Factions"));
		if (S.StartsWith(TEXT("Doc_")))        return FName(TEXT("Documents"));
		if (S.StartsWith(TEXT("UI_Save_")))    return FName(TEXT("Landmarks"));
		if (S.StartsWith(TEXT("UI_Logo_")))    return FName(TEXT("Logo"));
		if (S.StartsWith(TEXT("POI_")))        return FName(TEXT("POI"));
		if (S.StartsWith(TEXT("UI_Map_")))     return FName(TEXT("Map"));
		return NAME_None;
	}
}

bool UCWUIKitSubsystem::Knows(FName AssetId) const
{
	if (!bIndexBuilt)
	{
		const_cast<UCWUIKitSubsystem*>(this)->BuildIndex();
	}
	return RowIndex.Contains(AssetId) || !CWUIKitPrefixDetail::InferPackFolderByPrefix(AssetId).IsNone();
}

FString UCWUIKitSubsystem::MakePackagePath(FName AssetId, FName Folder)
{
	// 素材包根路径由 UCWProjectSettings::UIKitRootPackagePath 提供（默认 /Game/UI/BlackRiver），
	// 迁包 / 多内容包并存时只改配置，不再改 C++。
	// UCWProjectSettings::Get() 返回 CDO，永远非空
	const FString Root = UCWProjectSettings::Get()->GetUIKitPackageRootForFolder(Folder);
	return FString::Printf(TEXT("%s/%s/%s"), *Root, *Folder.ToString(), *AssetId.ToString());
}

UTexture2D* UCWUIKitSubsystem::Resolve(FName AssetId)
{
	if (!IsUIKitEnabled() || AssetId.IsNone())
	{
		return nullptr;
	}

	if (const TObjectPtr<UTexture2D>* Found = TextureCache.Find(AssetId))
	{
		return Found->Get();
	}

	BuildIndex();
	FName ResolvedFolder = NAME_None;
	if (const FCWUIAssetRow* const* RowPtr = RowIndex.Find(AssetId))
	{
		ResolvedFolder = FName((*RowPtr)->Folder);
	}
	else
	{
		ResolvedFolder = CWUIKitPrefixDetail::InferPackFolderByPrefix(AssetId);
	}
	if (ResolvedFolder.IsNone())
	{
		// 未登记且不匹配内容包前缀的 ID 属于接入写错，记一次即可
		if (!WarnedMissing.Contains(AssetId))
		{
			WarnedMissing.Add(AssetId);
			UE_LOG(LogCW, Verbose, TEXT("[CWUIKit] 未登记素材 ID: %s"), *AssetId.ToString());
		}
		return nullptr;
	}

	const FString PackagePath = MakePackagePath(AssetId, ResolvedFolder);
	// FSoftObjectPath 从单个字符串构造时，仅包路径（无 '.'）会得到空 AssetName，ResolveObject/LoadSynchronous 恒失败；
	// 必须拼成 <Package>.<AssetName> 的对象路径（与 TSoftObjectPtr::ToSoftObjectPath 口径一致）。
	const FSoftObjectPath TexPath(FString::Printf(TEXT("%s.%s"), *PackagePath, *AssetId.ToString()));
	UTexture2D* Texture = Cast<UTexture2D>(UCWAssetStreamingSubsystem::ResolvePathStaticTracked(TexPath, TEXT("UIKit.Texture"), this));
	if (!Texture)
	{
		if (!WarnedMissing.Contains(AssetId))
		{
			WarnedMissing.Add(AssetId);
			UE_LOG(LogCW, Warning,
				TEXT("[CWUIKit] 素材纹理缺失：%s（请运行 Scripts/import_blackriver_ui.py 导入）"), *PackagePath);
		}
	}

	TextureCache.Add(AssetId, Texture);
	if (Texture)
	{
		++LoadedCount;
	}
	return Texture;
}

bool UCWUIKitSubsystem::GetNineSlice(FName AssetId, FVector4& OutMargins) const
{
	BuildIndex();
	const FCWUIAssetRow* const* RowPtr = RowIndex.Find(AssetId);
	if (!RowPtr)
	{
		return false;
	}
	const FCWUIAssetRow* Row = *RowPtr;
	if (Row->MarginL <= 0 && Row->MarginT <= 0 && Row->MarginR <= 0 && Row->MarginB <= 0)
	{
		return false;
	}
	OutMargins = FVector4(
		static_cast<float>(Row->MarginL),
		static_cast<float>(Row->MarginT),
		static_cast<float>(Row->MarginR),
		static_cast<float>(Row->MarginB));
	return true;
}
