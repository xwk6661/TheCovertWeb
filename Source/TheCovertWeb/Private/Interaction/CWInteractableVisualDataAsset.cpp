// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWInteractableVisualDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"

const UDataTable* UCWInteractableVisualDataAsset::GetTable() const
{
	if (CachedTable)
	{
		return CachedTable;
	}
	if (VisualTable.IsNull())
	{
		return nullptr;
	}
	UDataTable* Loaded = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(VisualTable, TEXT("DataAsset.InteractableVisuals"));
	if (Loaded)
	{
		const_cast<UCWInteractableVisualDataAsset*>(this)->CachedTable = Loaded;
	}
	return Loaded;
}

bool UCWInteractableVisualDataAsset::IsTableReady() const
{
	const UDataTable* Table = GetTable();
	return Table && Table->GetRowMap().Num() > 0;
}

int32 UCWInteractableVisualDataAsset::GetRowCount() const
{
	const UDataTable* Table = GetTable();
	return Table ? Table->GetRowMap().Num() : 0;
}

const FCWInteractableVisualRow* UCWInteractableVisualDataAsset::FindRow(FName TypeName) const
{
	const UDataTable* Table = GetTable();
	if (!Table || TypeName.IsNone())
	{
		return nullptr;
	}
	if (const FCWInteractableVisualRow* Row = Table->FindRow<FCWInteractableVisualRow>(TypeName, TEXT("CWInteractableVisual"), false))
	{
		return Row;
	}
	return nullptr;
}
