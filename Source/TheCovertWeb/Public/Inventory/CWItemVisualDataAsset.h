// Copyright TheCovertWeb Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "Core/CWVisualStylingTypes.h"
#include "CWItemVisualDataAsset.generated.h"

/**
 * @class UCWItemVisualDataAsset
 * @brief 道具外观注册表（L2 数据层）
 *
 * 以"视觉档案 ID"为行键，档案内声明 `MatchKeywords`（物品 ID 子串匹配）与多部件装配规格。
 * 取代 `ACWItemActor::ApplyStyle` 中按 `ItemIdStr.Contains("Candlestick"/"Dagger"/...)` 硬分支
 * 与 16 个部件的硬编码数值；新增物品外观 = 加表行，**0 行 C++ 改动**。
 *
 * 匹配规则：按 `Priority` 升序逐行扫描，物品 ID 包含任一关键词即命中；
 * 无关键词的行（如 `Default`）作为通用兜底，最后判定。
 */
UCLASS(BlueprintType)
class THECOVERTWEB_API UCWItemVisualDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** @brief 道具外观表（行结构 FCWItemVisualRow，行名 = 视觉档案 ID） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Visual")
	TSoftObjectPtr<UDataTable> VisualTable;

	/** @brief 按物品 ID 解析外观档案；未命中返回 nullptr */
	const FCWItemVisualRow* FindProfileForItemId(const FString& ItemId) const;

	/** @brief 通用兜底档案（无关键词的行）；无则 nullptr */
	const FCWItemVisualRow* FindDefaultProfile() const;

	/** @brief 按行名（视觉档案 ID）精确取行；无则 nullptr */
	const FCWItemVisualRow* FindProfileByName(FName RowName) const;

	bool IsTableReady() const;
	int32 GetRowCount() const;

private:
	const UDataTable* GetTable() const;
	void EnsureOrderedRowsCached() const;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> CachedTable = nullptr;

	mutable TArray<const FCWItemVisualRow*> CachedOrderedRows;
	mutable bool bOrderedRowsCached = false;
};
