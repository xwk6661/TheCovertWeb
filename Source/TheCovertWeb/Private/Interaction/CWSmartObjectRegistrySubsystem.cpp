// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWSmartObjectRegistrySubsystem.h"
#include "Core/CWLog.h"
#include "Engine/World.h"

void UCWSmartObjectRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RegisteredObjects.Reset();
}

void UCWSmartObjectRegistrySubsystem::Deinitialize()
{
	RegisteredObjects.Reset();
	Super::Deinitialize();
}

void UCWSmartObjectRegistrySubsystem::RegisterSmartObject(UCWSmartObjectComponent* Component)
{
	if (!Component)
	{
		return;
	}
	for (const TWeakObjectPtr<UCWSmartObjectComponent>& Existing : RegisteredObjects)
	{
		if (Existing.Get() == Component)
		{
			return;
		}
	}
	RegisteredObjects.Add(Component);
}

void UCWSmartObjectRegistrySubsystem::UnregisterSmartObject(UCWSmartObjectComponent* Component)
{
	if (!Component)
	{
		return;
	}
	RegisteredObjects.RemoveAll([Component](const TWeakObjectPtr<UCWSmartObjectComponent>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Component;
	});
}

void UCWSmartObjectRegistrySubsystem::PruneInvalidEntries(float CurrentWorldTime)
{
	RegisteredObjects.RemoveAll([CurrentWorldTime](const TWeakObjectPtr<UCWSmartObjectComponent>& Ptr)
	{
		if (!Ptr.IsValid())
		{
			return true;
		}
		Ptr->ExpireStaleSlotReservations(CurrentWorldTime);
		return false;
	});
}

bool UCWSmartObjectRegistrySubsystem::TryAcquireBestSlot(
	FName NPCID,
	const FVector& SearchOrigin,
	float MaxRadius,
	const FGameplayTagQuery& SlotQuery,
	FGameplayTag FallbackActionTag,
	FCWSmartObjectReservation& OutReservation,
	float LeaseSeconds)
{
	OutReservation.Reset();
	if (NPCID.IsNone())
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const float Now = World ? World->GetTimeSeconds() : 0.0f;
	PruneInvalidEntries(Now);

	UCWSmartObjectComponent* BestComp = nullptr;
	int32 BestSlotIdx = INDEX_NONE;
	float BestScore = -FLT_MAX;
	const float RadiusSq = (MaxRadius > 0.0f) ? (MaxRadius * MaxRadius) : FLT_MAX;

	for (const TWeakObjectPtr<UCWSmartObjectComponent>& Ptr : RegisteredObjects)
	{
		UCWSmartObjectComponent* Comp = Ptr.Get();
		if (!Comp || !Comp->bIsSmartObjectEnabled || Comp->WorkSlots.Num() == 0)
		{
			continue;
		}

		for (int32 SlotIdx = 0; SlotIdx < Comp->WorkSlots.Num(); ++SlotIdx)
		{
			const FCWSmartObjectSlot& Slot = Comp->WorkSlots[SlotIdx];
			if (!Slot.bEnabled)
			{
				continue;
			}
			// 已被他人占用且仍在租约内
			if (!Slot.ClaimedByNPCID.IsNone() && Slot.ClaimedByNPCID != NPCID && Slot.ReservationExpiryWorldTime > Now)
			{
				continue;
			}

			// 匹配查询条件（优先 FGameplayTagQuery，其次 FallbackActionTag）
			FGameplayTagContainer SlotTags = Comp->SupportedActionTags;
			if (Slot.ActionTag.IsValid())
			{
				SlotTags.AddTag(Slot.ActionTag);
			}

			bool bMatches = true;
			if (!SlotQuery.IsEmpty())
			{
				bMatches = SlotQuery.Matches(SlotTags);
			}
			else if (FallbackActionTag.IsValid())
			{
				bMatches = SlotTags.HasTag(FallbackActionTag);
			}
			if (!bMatches)
			{
				continue;
			}

			FVector SlotLoc;
			FRotator SlotRot;
			if (!Comp->GetSlotWorldTransform(SlotIdx, SlotLoc, SlotRot))
			{
				continue;
			}

			const float DistSq = FVector::DistSquared2D(SearchOrigin, SlotLoc);
			if (DistSq > RadiusSq)
			{
				continue;
			}

			// 偏好自己已持有的槽位、更高权重槽位与更近工位
			const float SameClaimerBonus = (Slot.ClaimedByNPCID == NPCID) ? 500.0f : 0.0f;
			const float Score = SameClaimerBonus + Slot.UtilityWeight * 25.0f - FMath::Sqrt(DistSq) * 0.05f;
			if (Score > BestScore)
			{
				BestScore = Score;
				BestComp = Comp;
				BestSlotIdx = SlotIdx;
			}
		}
	}

	if (!BestComp || BestSlotIdx == INDEX_NONE)
	{
		return false;
	}

	if (!BestComp->TryReserveSlot(BestSlotIdx, NPCID, LeaseSeconds, Now))
	{
		return false;
	}

	const FCWSmartObjectSlot& Chosen = BestComp->WorkSlots[BestSlotIdx];
	OutReservation.Component = BestComp;
	OutReservation.SlotIndex = BestSlotIdx;
	OutReservation.ClaimerNPCID = NPCID;
	OutReservation.SlotID = Chosen.SlotID;
	OutReservation.ActionTag = Chosen.ActionTag;
	OutReservation.GestureName = Chosen.GestureName;
	OutReservation.bUseUpperBodySlot = Chosen.bUseUpperBodySlot;

	UE_LOG(LogCW, Verbose, TEXT("[SmartObjectRegistry] %s 预约工位 %s[%s] (Tag=%s, Gesture=%s)"),
		*NPCID.ToString(),
		*BestComp->SmartObjectID.ToString(),
		*Chosen.SlotID.ToString(),
		*Chosen.ActionTag.ToString(),
		*Chosen.GestureName.ToString());
	return true;
}

bool UCWSmartObjectRegistrySubsystem::RenewReservation(const FCWSmartObjectReservation& Reservation, float LeaseSeconds)
{
	if (!Reservation.IsValid())
	{
		return false;
	}
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	return Reservation.Component->TryReserveSlot(Reservation.SlotIndex, Reservation.ClaimerNPCID, LeaseSeconds, Now);
}

void UCWSmartObjectRegistrySubsystem::ReleaseReservation(FCWSmartObjectReservation& Reservation)
{
	if (Reservation.Component.IsValid() && Reservation.SlotIndex != INDEX_NONE)
	{
		Reservation.Component->ReleaseSlot(Reservation.SlotIndex, Reservation.ClaimerNPCID);
	}
	Reservation.Reset();
}

void UCWSmartObjectRegistrySubsystem::ReleaseAllSlotsForNPC(FName NPCID)
{
	if (NPCID.IsNone())
	{
		return;
	}
	for (const TWeakObjectPtr<UCWSmartObjectComponent>& Ptr : RegisteredObjects)
	{
		if (UCWSmartObjectComponent* Comp = Ptr.Get())
		{
			Comp->ReleaseAllSlotsByClaimer(NPCID);
		}
	}
}

bool UCWSmartObjectRegistrySubsystem::GetReservationWorldTransform(
	const FCWSmartObjectReservation& Reservation,
	FVector& OutLocation,
	FRotator& OutRotation) const
{
	if (!Reservation.IsValid())
	{
		return false;
	}
	return Reservation.Component->GetSlotWorldTransform(Reservation.SlotIndex, OutLocation, OutRotation);
}
