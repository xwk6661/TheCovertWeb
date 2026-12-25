// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWUIKitRegistryDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/CWLog.h"

const UDataTable* UCWUIKitRegistryDataAsset::GetAliasTable() const
{
	if (CachedAliasTable)
	{
		return CachedAliasTable;
	}
	if (AliasTable.IsNull())
	{
		return nullptr;
	}
	UDataTable* Loaded = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(AliasTable, TEXT("DataAsset.UIKitAliases"));
	if (Loaded)
	{
		const_cast<UCWUIKitRegistryDataAsset*>(this)->CachedAliasTable = Loaded;
	}
	return Loaded;
}

bool UCWUIKitRegistryDataAsset::IsAliasTableReady() const
{
	const UDataTable* Table = GetAliasTable();
	return Table && Table->GetRowMap().Num() > 0;
}

int32 UCWUIKitRegistryDataAsset::GetAliasRowCount() const
{
	const UDataTable* Table = GetAliasTable();
	return Table ? Table->GetRowMap().Num() : 0;
}

FName UCWUIKitRegistryDataAsset::ResolveAlias(FName Domain, FName Key) const
{
	if (Domain.IsNone() || Key.IsNone())
	{
		return NAME_None;
	}
	const UDataTable* Table = GetAliasTable();
	if (!Table)
	{
		return NAME_None;
	}

	TArray<FCWUIKitAliasRow*> Rows;
	Table->GetAllRows<FCWUIKitAliasRow>(TEXT("CWUIKitRegistry.ResolveAlias"), Rows);
	for (const FCWUIKitAliasRow* Row : Rows)
	{
		if (Row && Row->Domain == Domain && Row->Key == Key && !Row->AssetId.IsNone())
		{
			return Row->AssetId;
		}
	}
	return NAME_None;
}

FName UCWUIKitRegistryDataAsset::ResolveKeyword(FName Domain, const FString& Text) const
{
	if (Domain.IsNone() || Text.IsEmpty())
	{
		return NAME_None;
	}
	const UDataTable* Table = GetAliasTable();
	if (!Table)
	{
		return NAME_None;
	}

	// 关键词表规模很小（十几行），逐次线性扫描 + Priority 排序足够；避免为 UI 查询额外建索引
	TArray<FCWUIKitAliasRow*> AllRows;
	Table->GetAllRows<FCWUIKitAliasRow>(TEXT("CWUIKitRegistry.ResolveKeyword"), AllRows);

	TArray<const FCWUIKitAliasRow*> Candidates;
	Candidates.Reserve(AllRows.Num());
	for (const FCWUIKitAliasRow* Row : AllRows)
	{
		if (Row && Row->Domain == Domain && !Row->Key.IsNone() && !Row->AssetId.IsNone())
		{
			Candidates.Add(Row);
		}
	}
	Candidates.StableSort([](const FCWUIKitAliasRow& A, const FCWUIKitAliasRow& B)
	{
		return A.Priority < B.Priority;
	});

	for (const FCWUIKitAliasRow* Row : Candidates)
	{
		if (Text.Contains(Row->Key.ToString()))
		{
			return Row->AssetId;
		}
	}
	return NAME_None;
}
