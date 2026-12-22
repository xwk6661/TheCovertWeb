// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CWUIKitSubsystem.generated.h"

class UTexture2D;

/**
 * @struct FCWUIAssetRow
 * @brief 2D 素材常量表行（由 Scripts/gen_uikit_table.py 从切图清单生成）
 */
struct FCWUIAssetRow
{
	const TCHAR* Id;
	const TCHAR* Folder;
	int32 MarginL;
	int32 MarginT;
	int32 MarginR;
	int32 MarginB;
};

/**
 * @class UCWUIKitSubsystem
 * @brief 《黑河商路》2D 素材运行期解析器
 *
 * 全部素材由 `Scripts/slice_blackriver_ui.py` 切图 → `Scripts/import_blackriver_ui.py`
 * 导入到 `/Game/UI/BlackRiver/<Folder>/<ID>`。本子系统只做三件事：
 *   1. `Resolve(ID)` 懒加载并缓存 UTexture2D；
 *   2. `GetNineSlice(ID, Out)` 给出九宫格像素边距（供 Canvas 九宫格拉伸）；
 *   3. 提供全局开关 `cw.UI.Textures 0/1` 与缺图回退判定。
 *
 * 设计红线：**素材缺失必须无损回退**。HUD 侧所有接入点都写成
 * "先问 Has/Resolve，拿不到就走原有 DrawRect/DrawText 占位"，
 * 因此未导入素材的干净检出仍可正常游玩（与 v4.1 R2 的白盒口径一致）。
 */
UCLASS()
class THECOVERTWEB_API UCWUIKitSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** @brief 取当前世界的 UI 素材解析器 */
	static UCWUIKitSubsystem* Get(const UObject* WorldContext);

	/**
	 * @brief 解析素材 ID → 纹理（失败返回 nullptr 并只记一次日志，不刷屏）
	 * @param AssetId 形如 `UI_Panel_ModalGold` / `Portrait_NPC_CaptainVance`
	 */
	UTexture2D* Resolve(FName AssetId);

	/** @brief 是否在常量表里登记过该 ID */
	bool Knows(FName AssetId) const;

	/** @brief 取九宫格像素边距（左/上/右/下）；无九宫格配置时返回 false */
	bool GetNineSlice(FName AssetId, FVector4& OutMargins) const;

	/** @brief 已成功加载的纹理数量（诊断用） */
	int32 GetLoadedCount() const { return LoadedCount; }

	/** @brief 全局开关（`cw.UI.Textures 0` 可随时回退到纯程序绘制，便于 A/B 对照） */
	static bool IsUIKitEnabled();

	/** @brief 素材 ID → 包路径（供异步预加载等外部调用方复用同一路径口径） */
	static FString MakePackagePath(FName AssetId, FName Folder);

private:
	void BuildIndex() const;

	/** @brief 常量表索引：ID → 行指针（懒构建，故 mutable） */
	mutable TMap<FName, const FCWUIAssetRow*> RowIndex;

	/** @brief 纹理缓存（UPROPERTY 保证 GC 安全） */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UTexture2D>> TextureCache;

	/** @brief 已记录过缺失日志的 ID（避免每帧刷日志） */
	TSet<FName> WarnedMissing;

	int32 LoadedCount = 0;
	mutable bool bIndexBuilt = false;
};
