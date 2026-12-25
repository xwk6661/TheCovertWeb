// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWNPCVisualProfileDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"

const UDataTable* UCWNPCVisualProfileDataAsset::GetTable() const
{
	if (CachedTable)
	{
		return CachedTable;
	}
	if (ProfileTable.IsNull())
	{
		return nullptr;
	}
	UDataTable* Loaded = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(ProfileTable, TEXT("DataAsset.NPCVisualProfiles"));
	if (Loaded)
	{
		const_cast<UCWNPCVisualProfileDataAsset*>(this)->CachedTable = Loaded;
	}
	return Loaded;
}

bool UCWNPCVisualProfileDataAsset::IsTableReady() const
{
	const UDataTable* Table = GetTable();
	return Table && Table->GetRowMap().Num() > 0;
}

int32 UCWNPCVisualProfileDataAsset::GetRowCount() const
{
	const UDataTable* Table = GetTable();
	return Table ? Table->GetRowMap().Num() : 0;
}

const FCWNPCVisualProfileRow* UCWNPCVisualProfileDataAsset::FindProfile(FName Archetype) const
{
	const UDataTable* Table = GetTable();
	if (!Table)
	{
		return nullptr;
	}
	if (!Archetype.IsNone())
	{
		if (const FCWNPCVisualProfileRow* Row = Table->FindRow<FCWNPCVisualProfileRow>(Archetype, TEXT("CWNPCMesh.Archetype"), false))
		{
			return Row;
		}
	}
	return Table->FindRow<FCWNPCVisualProfileRow>(FName(TEXT("Default")), TEXT("CWNPCMesh.Default"), false);
}
