// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Character/CWActionPresentationDataAsset.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/CWProjectSettings.h"

const UDataTable* UCWActionPresentationDataAsset::GetTable() const
{
	if (CachedTable)
	{
		return CachedTable;
	}
	if (PresentationTable.IsNull())
	{
		return nullptr;
	}
	UCWActionPresentationDataAsset* MutableThis = const_cast<UCWActionPresentationDataAsset*>(this);
	MutableThis->CachedTable = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(PresentationTable, TEXT("DataAsset.ActionPresentations"));
	return CachedTable;
}

bool UCWActionPresentationDataAsset::FindPresentation(
	FName PresentationTag,
	const TArray<FName>& NPCTraitsOrArchetypes,
	FCWActionPresentationRow& OutRow) const
{
	if (PresentationTag.IsNone())
	{
		return false;
	}
	const UDataTable* Table = GetTable();
	if (!Table)
	{
		return false;
	}

	TArray<FCWActionPresentationRow*> Rows;
	Table->GetAllRows<FCWActionPresentationRow>(TEXT("UCWActionPresentationDataAsset"), Rows);

	const FCWActionPresentationRow* DefaultMatch = nullptr;
	for (const FCWActionPresentationRow* Row : Rows)
	{
		if (!Row || !Row->PresentationTag.IsEqual(PresentationTag, ENameCase::IgnoreCase))
		{
			continue;
		}
		if (Row->ArchetypeOrTraitFilter.IsNone())
		{
			if (!DefaultMatch)
			{
				DefaultMatch = Row;
			}
		}
		else
		{
			for (const FName Trait : NPCTraitsOrArchetypes)
			{
				if (Trait.IsEqual(Row->ArchetypeOrTraitFilter, ENameCase::IgnoreCase))
				{
					OutRow = *Row;
					return true;
				}
			}
		}
	}

	if (DefaultMatch)
	{
		OutRow = *DefaultMatch;
		return true;
	}
	return false;
}

bool UCWActionPresentationDataAsset::ResolvePresentation(
	FName PresentationTag,
	const TArray<FName>& NPCTraitsOrArchetypes,
	FCWActionPresentationRow& OutRow)
{
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get())
	{
		if (const UCWActionPresentationDataAsset* Lib = Settings->ResolveActionPresentationLibrary())
		{
			return Lib->FindPresentation(PresentationTag, NPCTraitsOrArchetypes, OutRow);
		}
	}
	return false;
}
