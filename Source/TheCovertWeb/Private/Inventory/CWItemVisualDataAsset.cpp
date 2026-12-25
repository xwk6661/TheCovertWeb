// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Inventory/CWItemVisualDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"

const UDataTable* UCWItemVisualDataAsset::GetTable() const
{
	if (CachedTable)
	{
		return CachedTable;
	}
	if (VisualTable.IsNull())
	{
		return nullptr;
	}
	UDataTable* Loaded = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(VisualTable, TEXT("DataAsset.ItemVisuals"));
	if (Loaded)
	{
		const_cast<UCWItemVisualDataAsset*>(this)->CachedTable = Loaded;
	}
	return Loaded;
}

bool UCWItemVisualDataAsset::IsTableReady() const
{
	const UDataTable* Table = GetTable();
	return Table && Table->GetRowMap().Num() > 0;
}

int32 UCWItemVisualDataAsset::GetRowCount() const
{
	const UDataTable* Table = GetTable();
	return Table ? Table->GetRowMap().Num() : 0;
}

void UCWItemVisualDataAsset::EnsureOrderedRowsCached() const
{
	const UDataTable* Table = GetTable();
	if (!Table)
	{
		CachedOrderedRows.Reset();
		bOrderedRowsCached = false;
		return;
	}
	if (bOrderedRowsCached)
	{
		return;
	}
	TArray<FCWItemVisualRow*> Rows;
	Table->GetAllRows<FCWItemVisualRow>(TEXT("CWItemVisual.LoadRows"), Rows);
	Rows.StableSort([](const FCWItemVisualRow& A, const FCWItemVisualRow& B)
	{
		return A.Priority < B.Priority;
	});
	CachedOrderedRows.Reset(Rows.Num());
	for (FCWItemVisualRow* Row : Rows)
	{
		CachedOrderedRows.Add(Row);
	}
	bOrderedRowsCached = true;
}

const FCWItemVisualRow* UCWItemVisualDataAsset::FindProfileForItemId(const FString& ItemId) const
{
	EnsureOrderedRowsCached();
	for (const FCWItemVisualRow* Row : CachedOrderedRows)
	{
		if (!Row)
		{
			continue;
		}
		for (const FString& Keyword : Row->MatchKeywords)
		{
			if (!Keyword.IsEmpty() && ItemId.Contains(Keyword))
			{
				return Row;
			}
		}
	}
	return nullptr;
}

const FCWItemVisualRow* UCWItemVisualDataAsset::FindDefaultProfile() const
{
	EnsureOrderedRowsCached();
	for (const FCWItemVisualRow* Row : CachedOrderedRows)
	{
		if (Row && Row->MatchKeywords.Num() == 0)
		{
			return Row;
		}
	}
	return nullptr;
}

const FCWItemVisualRow* UCWItemVisualDataAsset::FindProfileByName(FName RowName) const
{
	const UDataTable* Table = GetTable();
	if (!Table || RowName.IsNone())
	{
		return nullptr;
	}
	return Table->FindRow<FCWItemVisualRow>(RowName, TEXT("CWItemVisual.ByName"), false);
}
