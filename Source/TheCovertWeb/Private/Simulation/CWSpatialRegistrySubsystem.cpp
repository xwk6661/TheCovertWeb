// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "AI/CWAIController.h"
#include "Character/CWNPCCharacter.h"
#include "Interaction/CWInteractableActor.h"
#include "Inventory/CWItemActor.h"
#include "Core/CWProfiling.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

void UCWSpatialRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	NPCByID.Reset();
	InteractableByID.Reset();
	NPCGrid.Reset();
	InteractableGrid.Reset();
	RegisteredNPCEntries.Reset();
	RegisteredInteractableEntries.Reset();
	ItemGrid.Reset();
	RegisteredItemEntries.Reset();
}

void UCWSpatialRegistrySubsystem::Deinitialize()
{
	NPCByID.Reset();
	InteractableByID.Reset();
	NPCGrid.Reset();
	InteractableGrid.Reset();
	RegisteredNPCEntries.Reset();
	RegisteredInteractableEntries.Reset();
	ItemGrid.Reset();
	RegisteredItemEntries.Reset();
	Super::Deinitialize();
}

UCWSpatialRegistrySubsystem* UCWSpatialRegistrySubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	if (UWorld* World = WorldContext->GetWorld())
	{
		return World->GetSubsystem<UCWSpatialRegistrySubsystem>();
	}
	return nullptr;
}

FIntPoint UCWSpatialRegistrySubsystem::LocationToCell(const FVector& Location)
{
	return FIntPoint(
		FMath::FloorToInt(Location.X / DefaultGridCellSize),
		FMath::FloorToInt(Location.Y / DefaultGridCellSize));
}

void UCWSpatialRegistrySubsystem::RegisterNPC(ACWNPCCharacter* NPC)
{
	CW_PROFILE_SCOPE(CW_Spatial_RegisterNPC);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_SpatialGridUpdate);
	if (!IsValid(NPC))
	{
		return;
	}

	const FIntPoint NewCell = LocationToCell(NPC->GetActorLocation());
	const TWeakObjectPtr<ACWNPCCharacter> WeakNPC(NPC);

	if (const FIntPoint* OldCell = RegisteredNPCEntries.Find(WeakNPC))
	{
		if (*OldCell != NewCell)
		{
			if (TArray<TWeakObjectPtr<ACWNPCCharacter>>* Bucket = NPCGrid.Find(*OldCell))
			{
				Bucket->RemoveAllSwap([&](const TWeakObjectPtr<ACWNPCCharacter>& Ptr)
				{
					return !Ptr.IsValid() || Ptr.Get() == NPC;
				});
				if (Bucket->Num() == 0)
				{
					NPCGrid.Remove(*OldCell);
				}
			}
			NPCGrid.FindOrAdd(NewCell).AddUnique(WeakNPC);
			RegisteredNPCEntries.Add(WeakNPC, NewCell);
		}
	}
	else
	{
		RegisteredNPCEntries.Add(WeakNPC, NewCell);
		NPCGrid.FindOrAdd(NewCell).AddUnique(WeakNPC);
	}

	if (!NPC->NPCID.IsNone())
	{
		NPCByID.Add(NPC->NPCID, WeakNPC);
	}
}

void UCWSpatialRegistrySubsystem::UnregisterNPC(ACWNPCCharacter* NPC)
{
	if (!NPC)
	{
		return;
	}
	const TWeakObjectPtr<ACWNPCCharacter> WeakNPC(NPC);
	FIntPoint OldCell;
	if (RegisteredNPCEntries.RemoveAndCopyValue(WeakNPC, OldCell))
	{
		if (TArray<TWeakObjectPtr<ACWNPCCharacter>>* Bucket = NPCGrid.Find(OldCell))
		{
			Bucket->RemoveAll([&](const TWeakObjectPtr<ACWNPCCharacter>& Ptr)
			{
				return !Ptr.IsValid() || Ptr.Get() == NPC;
			});
			if (Bucket->Num() == 0)
			{
				NPCGrid.Remove(OldCell);
			}
		}
	}
	if (!NPC->NPCID.IsNone())
	{
		if (const TWeakObjectPtr<ACWNPCCharacter>* Found = NPCByID.Find(NPC->NPCID))
		{
			if (!Found->IsValid() || Found->Get() == NPC)
			{
				NPCByID.Remove(NPC->NPCID);
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::UpdateNPCLocation(ACWNPCCharacter* NPC)
{
	RegisterNPC(NPC);
}

void UCWSpatialRegistrySubsystem::RegisterInteractable(ACWInteractableActor* Prop)
{
	if (!IsValid(Prop))
	{
		return;
	}
	const FIntPoint NewCell = LocationToCell(Prop->GetActorLocation());
	const TWeakObjectPtr<ACWInteractableActor> WeakProp(Prop);

	if (const FIntPoint* OldCell = RegisteredInteractableEntries.Find(WeakProp))
	{
		if (*OldCell != NewCell)
		{
			if (TArray<TWeakObjectPtr<ACWInteractableActor>>* Bucket = InteractableGrid.Find(*OldCell))
			{
				Bucket->RemoveAllSwap([&](const TWeakObjectPtr<ACWInteractableActor>& Ptr)
				{
					return !Ptr.IsValid() || Ptr.Get() == Prop;
				});
				if (Bucket->Num() == 0)
				{
					InteractableGrid.Remove(*OldCell);
				}
			}
			InteractableGrid.FindOrAdd(NewCell).AddUnique(WeakProp);
			RegisteredInteractableEntries.Add(WeakProp, NewCell);
		}
	}
	else
	{
		RegisteredInteractableEntries.Add(WeakProp, NewCell);
		InteractableGrid.FindOrAdd(NewCell).AddUnique(WeakProp);
	}

	if (!Prop->InteractableID.IsNone())
	{
		InteractableByID.Add(Prop->InteractableID, WeakProp);
	}
}

void UCWSpatialRegistrySubsystem::UnregisterInteractable(ACWInteractableActor* Prop)
{
	if (!Prop)
	{
		return;
	}
	const TWeakObjectPtr<ACWInteractableActor> WeakProp(Prop);
	FIntPoint OldCell;
	if (RegisteredInteractableEntries.RemoveAndCopyValue(WeakProp, OldCell))
	{
		if (TArray<TWeakObjectPtr<ACWInteractableActor>>* Bucket = InteractableGrid.Find(OldCell))
		{
			Bucket->RemoveAll([&](const TWeakObjectPtr<ACWInteractableActor>& Ptr)
			{
				return !Ptr.IsValid() || Ptr.Get() == Prop;
			});
			if (Bucket->Num() == 0)
			{
				InteractableGrid.Remove(OldCell);
			}
		}
	}
	if (!Prop->InteractableID.IsNone())
	{
		if (const TWeakObjectPtr<ACWInteractableActor>* Found = InteractableByID.Find(Prop->InteractableID))
		{
			if (!Found->IsValid() || Found->Get() == Prop)
			{
				InteractableByID.Remove(Prop->InteractableID);
			}
		}
	}
}

ACWNPCCharacter* UCWSpatialRegistrySubsystem::FindNPCByID(FName NPCID, bool bAliveOnly) const
{
	if (NPCID.IsNone())
	{
		return nullptr;
	}
	if (const TWeakObjectPtr<ACWNPCCharacter>* Found = NPCByID.Find(NPCID))
	{
		if (ACWNPCCharacter* NPC = Found->Get())
		{
			if (IsValid(NPC) && NPC->NPCID == NPCID)
			{
				return (!bAliveOnly || !NPC->IsDead()) ? NPC : nullptr;
			}
		}
	}

	// 若运行时改过 NPCID，直接遍历已注册键索引刷新缓存（不触发全图 TActorIterator）
	for (const TPair<TWeakObjectPtr<ACWNPCCharacter>, FIntPoint>& Entry : RegisteredNPCEntries)
	{
		if (ACWNPCCharacter* NPC = Entry.Key.Get())
		{
			if (IsValid(NPC) && NPC->NPCID == NPCID)
			{
				NPCByID.Add(NPCID, Entry.Key);
				return (!bAliveOnly || !NPC->IsDead()) ? NPC : nullptr;
			}
		}
	}
	return nullptr;
}

ACWInteractableActor* UCWSpatialRegistrySubsystem::FindInteractableByID(FName InteractableID) const
{
	if (InteractableID.IsNone())
	{
		return nullptr;
	}
	if (const TWeakObjectPtr<ACWInteractableActor>* Found = InteractableByID.Find(InteractableID))
	{
		if (ACWInteractableActor* Prop = Found->Get())
		{
			if (IsValid(Prop) && Prop->InteractableID == InteractableID)
			{
				return Prop;
			}
		}
	}
	for (const TPair<TWeakObjectPtr<ACWInteractableActor>, FIntPoint>& Entry : RegisteredInteractableEntries)
	{
		if (ACWInteractableActor* Prop = Entry.Key.Get())
		{
			if (IsValid(Prop) && Prop->InteractableID == InteractableID)
			{
				InteractableByID.Add(InteractableID, Entry.Key);
				return Prop;
			}
		}
	}
	return nullptr;
}

void UCWSpatialRegistrySubsystem::RegisterItem(ACWItemActor* Item)
{
	CW_PROFILE_SCOPE(CW_Spatial_RegisterItem);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_SpatialGridUpdate);
	if (!IsValid(Item))
	{
		return;
	}

	const FIntPoint NewCell = LocationToCell(Item->GetActorLocation());
	const TWeakObjectPtr<ACWItemActor> WeakItem(Item);
	if (const FIntPoint* OldCell = RegisteredItemEntries.Find(WeakItem))
	{
		if (*OldCell != NewCell)
		{
			if (TArray<TWeakObjectPtr<ACWItemActor>>* Bucket = ItemGrid.Find(*OldCell))
			{
				Bucket->RemoveAllSwap([&](const TWeakObjectPtr<ACWItemActor>& Ptr)
				{
					return !Ptr.IsValid() || Ptr.Get() == Item;
				});
				if (Bucket->Num() == 0)
				{
					ItemGrid.Remove(*OldCell);
				}
			}
			ItemGrid.FindOrAdd(NewCell).AddUnique(WeakItem);
			RegisteredItemEntries[WeakItem] = NewCell;
		}
	}
	else
	{
		RegisteredItemEntries.Add(WeakItem, NewCell);
		ItemGrid.FindOrAdd(NewCell).AddUnique(WeakItem);
	}
}

void UCWSpatialRegistrySubsystem::UnregisterItem(ACWItemActor* Item)
{
	if (!Item)
	{
		return;
	}
	const TWeakObjectPtr<ACWItemActor> WeakItem(Item);
	FIntPoint OldCell;
	if (RegisteredItemEntries.RemoveAndCopyValue(WeakItem, OldCell))
	{
		if (TArray<TWeakObjectPtr<ACWItemActor>>* Bucket = ItemGrid.Find(OldCell))
		{
			Bucket->RemoveAllSwap([&](const TWeakObjectPtr<ACWItemActor>& Ptr)
			{
				return !Ptr.IsValid() || Ptr.Get() == Item;
			});
			if (Bucket->Num() == 0)
			{
				ItemGrid.Remove(OldCell);
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::UpdateItemLocation(ACWItemActor* Item)
{
	RegisterItem(Item);
}

void UCWSpatialRegistrySubsystem::QueryItemsInRadius(
	const FVector& Origin,
	float Radius,
	TArray<ACWItemActor*>& OutItems) const
{
	CW_PROFILE_SCOPE(CW_Spatial_QueryItemsInRadius);
	CW_SCOPE_CYCLE_COUNTER(STAT_CW_SpatialRadiusQuery);
	OutItems.Reset();
	if (Radius <= 0.0f)
	{
		return;
	}
	const float ClampedRadius = Radius;
	const float RadiusSq = ClampedRadius * ClampedRadius;
	const FIntPoint MinCell = LocationToCell(Origin - FVector(ClampedRadius, ClampedRadius, 0.0f));
	const FIntPoint MaxCell = LocationToCell(Origin + FVector(ClampedRadius, ClampedRadius, 0.0f));

	const int64 GridSpan = static_cast<int64>(MaxCell.X - MinCell.X + 1) * static_cast<int64>(MaxCell.Y - MinCell.Y + 1);
	if (GridSpan > RegisteredItemEntries.Num())
	{
		for (const TPair<TWeakObjectPtr<ACWItemActor>, FIntPoint>& Entry : RegisteredItemEntries)
		{
			ACWItemActor* Item = Entry.Key.Get();
			if (IsValid(Item) && FVector::DistSquared2D(Origin, Item->GetActorLocation()) <= RadiusSq)
			{
				OutItems.Add(Item);
			}
		}
		return;
	}

	for (int32 CX = MinCell.X; CX <= MaxCell.X; ++CX)
	{
		for (int32 CY = MinCell.Y; CY <= MaxCell.Y; ++CY)
		{
			const TArray<TWeakObjectPtr<ACWItemActor>>* Bucket = ItemGrid.Find(FIntPoint(CX, CY));
			if (!Bucket)
			{
				continue;
			}
			for (const TWeakObjectPtr<ACWItemActor>& WeakItem : *Bucket)
			{
				ACWItemActor* Item = WeakItem.Get();
				if (!IsValid(Item))
				{
					continue;
				}
				if (FVector::DistSquared2D(Origin, Item->GetActorLocation()) <= RadiusSq)
				{
					OutItems.Add(Item);
				}
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::QueryNPCsInRadius(
	const FVector& Origin,
	float Radius,
	TArray<ACWNPCCharacter*>& OutNPCs,
	bool bAliveOnly) const
{
	OutNPCs.Reset();
	if (Radius <= 0.0f)
	{
		return;
	}

	const int32 MinX = FMath::FloorToInt((Origin.X - Radius) / DefaultGridCellSize);
	const int32 MaxX = FMath::FloorToInt((Origin.X + Radius) / DefaultGridCellSize);
	const int32 MinY = FMath::FloorToInt((Origin.Y - Radius) / DefaultGridCellSize);
	const int32 MaxY = FMath::FloorToInt((Origin.Y + Radius) / DefaultGridCellSize);
	const float RadiusSq = FMath::Square(Radius);

	const int64 GridSpan = static_cast<int64>(MaxX - MinX + 1) * static_cast<int64>(MaxY - MinY + 1);
	if (GridSpan > RegisteredNPCEntries.Num())
	{
		for (const TPair<TWeakObjectPtr<ACWNPCCharacter>, FIntPoint>& Entry : RegisteredNPCEntries)
		{
			ACWNPCCharacter* NPC = Entry.Key.Get();
			if (IsValid(NPC) && (!bAliveOnly || !NPC->IsDead()) && FVector::DistSquared2D(NPC->GetActorLocation(), Origin) <= RadiusSq)
			{
				OutNPCs.Add(NPC);
			}
		}
		return;
	}

	for (int32 CellX = MinX; CellX <= MaxX; ++CellX)
	{
		for (int32 CellY = MinY; CellY <= MaxY; ++CellY)
		{
			if (const TArray<TWeakObjectPtr<ACWNPCCharacter>>* Bucket = NPCGrid.Find(FIntPoint(CellX, CellY)))
			{
				for (const TWeakObjectPtr<ACWNPCCharacter>& WeakNPC : *Bucket)
				{
					ACWNPCCharacter* NPC = WeakNPC.Get();
					if (!IsValid(NPC))
					{
						continue;
					}
					if (bAliveOnly && NPC->IsDead())
					{
						continue;
					}
					if (FVector::DistSquared2D(NPC->GetActorLocation(), Origin) <= RadiusSq)
					{
						OutNPCs.Add(NPC);
					}
				}
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::QueryInteractablesInRadius(
	const FVector& Origin,
	float Radius,
	TArray<ACWInteractableActor*>& OutProps) const
{
	OutProps.Reset();
	if (Radius <= 0.0f)
	{
		return;
	}

	const int32 MinX = FMath::FloorToInt((Origin.X - Radius) / DefaultGridCellSize);
	const int32 MaxX = FMath::FloorToInt((Origin.X + Radius) / DefaultGridCellSize);
	const int32 MinY = FMath::FloorToInt((Origin.Y - Radius) / DefaultGridCellSize);
	const int32 MaxY = FMath::FloorToInt((Origin.Y + Radius) / DefaultGridCellSize);
	const float RadiusSq = FMath::Square(Radius);

	const int64 GridSpan = static_cast<int64>(MaxX - MinX + 1) * static_cast<int64>(MaxY - MinY + 1);
	if (GridSpan > RegisteredInteractableEntries.Num())
	{
		for (const TPair<TWeakObjectPtr<ACWInteractableActor>, FIntPoint>& Entry : RegisteredInteractableEntries)
		{
			ACWInteractableActor* Prop = Entry.Key.Get();
			if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), Origin) <= RadiusSq)
			{
				OutProps.Add(Prop);
			}
		}
		return;
	}

	for (int32 CellX = MinX; CellX <= MaxX; ++CellX)
	{
		for (int32 CellY = MinY; CellY <= MaxY; ++CellY)
		{
			if (const TArray<TWeakObjectPtr<ACWInteractableActor>>* Bucket = InteractableGrid.Find(FIntPoint(CellX, CellY)))
			{
				for (const TWeakObjectPtr<ACWInteractableActor>& WeakProp : *Bucket)
				{
					ACWInteractableActor* Prop = WeakProp.Get();
					if (!IsValid(Prop))
					{
						continue;
					}
					if (FVector::DistSquared2D(Prop->GetActorLocation(), Origin) <= RadiusSq)
					{
						OutProps.Add(Prop);
					}
				}
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::QueryNPCsInZone(
	FName ZoneID,
	TArray<ACWNPCCharacter*>& OutNPCs,
	bool bAliveOnly) const
{
	OutNPCs.Reset();
	if (ZoneID.IsNone())
	{
		return;
	}
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(GetWorld());
	const FCWContentZoneSpec* Zone = Registry ? Registry->FindZoneSpec(ZoneID) : nullptr;
	if (!Zone)
	{
		return;
	}

	const FVector MinPt = Zone->Center - Zone->Extent;
	const FVector MaxPt = Zone->Center + Zone->Extent;
	const int32 MinX = FMath::FloorToInt(MinPt.X / DefaultGridCellSize);
	const int32 MaxX = FMath::FloorToInt(MaxPt.X / DefaultGridCellSize);
	const int32 MinY = FMath::FloorToInt(MinPt.Y / DefaultGridCellSize);
	const int32 MaxY = FMath::FloorToInt(MaxPt.Y / DefaultGridCellSize);

	const int64 GridSpan = static_cast<int64>(MaxX - MinX + 1) * static_cast<int64>(MaxY - MinY + 1);
	if (GridSpan > RegisteredNPCEntries.Num())
	{
		for (const TPair<TWeakObjectPtr<ACWNPCCharacter>, FIntPoint>& Entry : RegisteredNPCEntries)
		{
			ACWNPCCharacter* NPC = Entry.Key.Get();
			if (!IsValid(NPC) || (bAliveOnly && NPC->IsDead()))
			{
				continue;
			}
			const FVector Loc = NPC->GetActorLocation();
			if (Loc.X >= MinPt.X && Loc.X <= MaxPt.X &&
				Loc.Y >= MinPt.Y && Loc.Y <= MaxPt.Y &&
				Loc.Z >= MinPt.Z && Loc.Z <= MaxPt.Z)
			{
				OutNPCs.Add(NPC);
			}
		}
		return;
	}

	for (int32 CellX = MinX; CellX <= MaxX; ++CellX)
	{
		for (int32 CellY = MinY; CellY <= MaxY; ++CellY)
		{
			if (const TArray<TWeakObjectPtr<ACWNPCCharacter>>* Bucket = NPCGrid.Find(FIntPoint(CellX, CellY)))
			{
				for (const TWeakObjectPtr<ACWNPCCharacter>& WeakNPC : *Bucket)
				{
					ACWNPCCharacter* NPC = WeakNPC.Get();
					if (!IsValid(NPC) || (bAliveOnly && NPC->IsDead()))
					{
						continue;
					}
					const FVector Loc = NPC->GetActorLocation();
					if (Loc.X >= MinPt.X && Loc.X <= MaxPt.X &&
						Loc.Y >= MinPt.Y && Loc.Y <= MaxPt.Y &&
						Loc.Z >= MinPt.Z && Loc.Z <= MaxPt.Z)
					{
						OutNPCs.Add(NPC);
					}
				}
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::GetAllRegisteredNPCs(TArray<ACWNPCCharacter*>& OutNPCs, bool bAliveOnly) const
{
	OutNPCs.Reset();
	PruneStaleEntriesIfNeeded();
	OutNPCs.Reserve(RegisteredNPCEntries.Num());
	for (const TPair<TWeakObjectPtr<ACWNPCCharacter>, FIntPoint>& Entry : RegisteredNPCEntries)
	{
		if (ACWNPCCharacter* NPC = Entry.Key.Get())
		{
			if (IsValid(NPC) && (!bAliveOnly || !NPC->IsDead()))
			{
				OutNPCs.Add(NPC);
			}
		}
	}
}

void UCWSpatialRegistrySubsystem::GetAllRegisteredInteractables(TArray<ACWInteractableActor*>& OutProps) const
{
	OutProps.Reset();
	for (const TPair<TWeakObjectPtr<ACWInteractableActor>, FIntPoint>& Entry : RegisteredInteractableEntries)
	{
		if (ACWInteractableActor* Prop = Entry.Key.Get())
		{
			if (IsValid(Prop))
			{
				OutProps.Add(Prop);
			}
		}
	}
}

float UCWSpatialRegistrySubsystem::ComputeRecommendedTickInterval(const ACWNPCCharacter* NPC) const
{
	if (!IsValid(NPC) || NPC->IsDead())
	{
		return 0.5f;
	}

	if (const ACWAIController* AI = NPC->GetCWAIController())
	{
		if (AI->GetAlertLevel() == ECWAlertLevel::Hostile ||
			AI->bTwoBeatActive ||
			AI->bIsContemplating ||
			AI->GetCurrentPackageType() == ECWAIPackageType::Dialogue)
		{
			return 0.0f;
		}
	}

	const UWorld* World = GetWorld();
	const APawn* PlayerPawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
	if (!PlayerPawn)
	{
		return 0.0f;
	}

	const float DistSq2D = FVector::DistSquared2D(NPC->GetActorLocation(), PlayerPawn->GetActorLocation());
	if (DistSq2D <= FMath::Square(NearFullTickDistance))
	{
		return 0.0f;
	}
	if (DistSq2D <= FMath::Square(MidThrottleDistance))
	{
		return 0.2f;
	}
	return 0.5f;
}

void UCWSpatialRegistrySubsystem::PruneStaleEntriesIfNeeded() const
{
	for (auto It = RegisteredNPCEntries.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = NPCByID.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = NPCGrid.CreateIterator(); It; ++It)
	{
		It.Value().RemoveAllSwap([](const TWeakObjectPtr<ACWNPCCharacter>& Ptr) { return !Ptr.IsValid(); });
		if (It.Value().Num() == 0) { It.RemoveCurrent(); }
	}
	for (auto It = RegisteredInteractableEntries.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = InteractableByID.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = InteractableGrid.CreateIterator(); It; ++It)
	{
		It.Value().RemoveAllSwap([](const TWeakObjectPtr<ACWInteractableActor>& Ptr) { return !Ptr.IsValid(); });
		if (It.Value().Num() == 0) { It.RemoveCurrent(); }
	}
	for (auto It = RegisteredItemEntries.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) { It.RemoveCurrent(); }
	}
	for (auto It = ItemGrid.CreateIterator(); It; ++It)
	{
		It.Value().RemoveAllSwap([](const TWeakObjectPtr<ACWItemActor>& Ptr) { return !Ptr.IsValid(); });
		if (It.Value().Num() == 0) { It.RemoveCurrent(); }
	}
}
