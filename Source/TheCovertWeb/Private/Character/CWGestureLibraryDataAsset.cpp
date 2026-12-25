// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWGestureLibraryDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"

const UDataTable* UCWGestureLibraryDataAsset::GetTable() const
{
	if (CachedTable)
	{
		return CachedTable;
	}
	if (GestureTable.IsNull())
	{
		return nullptr;
	}
	UDataTable* Loaded = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(GestureTable, TEXT("DataAsset.Gestures"));
	if (Loaded)
	{
		const_cast<UCWGestureLibraryDataAsset*>(this)->CachedTable = Loaded;
	}
	return Loaded;
}

bool UCWGestureLibraryDataAsset::IsTableReady() const
{
	const UDataTable* Table = GetTable();
	return Table && Table->GetRowMap().Num() > 0;
}

int32 UCWGestureLibraryDataAsset::GetRowCount() const
{
	const UDataTable* Table = GetTable();
	return Table ? Table->GetRowMap().Num() : 0;
}

TArray<FCWGestureRow*> UCWGestureLibraryDataAsset::LoadRowsOrdered() const
{
	TArray<FCWGestureRow*> Rows;
	const UDataTable* Table = GetTable();
	if (!Table)
	{
		return Rows;
	}
	Table->GetAllRows<FCWGestureRow>(TEXT("CWGesture.LoadRows"), Rows);
	Rows.StableSort([](const FCWGestureRow& A, const FCWGestureRow& B)
	{
		return A.Priority < B.Priority;
	});
	return Rows;
}

const FCWGestureRow* UCWGestureLibraryDataAsset::FindForLegacyName(const FString& LowerName) const
{
	const TArray<FCWGestureRow*> Rows = LoadRowsOrdered();
	for (const FCWGestureRow* Row : Rows)
	{
		if (!Row)
		{
			continue;
		}
		for (const FString& Keyword : Row->MatchKeywords)
		{
			if (!Keyword.IsEmpty() && LowerName.Contains(Keyword))
			{
				return Row;
			}
		}
	}
	// 兜底行 = 无关键词的行（旧代码的 `else { ... MM_Talking }`）
	for (const FCWGestureRow* Row : Rows)
	{
		if (Row && Row->MatchKeywords.Num() == 0)
		{
			return Row;
		}
	}
	return nullptr;
}

const FCWGestureRow* UCWGestureLibraryDataAsset::FindByTag(FName Tag) const
{
	if (Tag.IsNone())
	{
		return nullptr;
	}
	const TArray<FCWGestureRow*> Rows = LoadRowsOrdered();
	for (const FCWGestureRow* Row : Rows)
	{
		if (Row && Row->GestureTag == Tag)
		{
			return Row;
		}
	}
	return nullptr;
}
