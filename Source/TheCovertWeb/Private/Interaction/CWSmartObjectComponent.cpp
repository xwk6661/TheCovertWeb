// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWSmartObjectComponent.h"
#include "Interaction/CWSmartObjectRegistrySubsystem.h"
#include "Core/CWLog.h"
#include "Engine/World.h"

UCWSmartObjectComponent::UCWSmartObjectComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	AlertScore = 0.0f;
	AlertState = ECWAlertState::Hidden;
	bIsSmartObjectEnabled = true;
	bIsResolved = false;
}

void UCWSmartObjectComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 处于警觉 (Caution) 状态且未受持续刺激时，自动以每秒 10 点平滑衰减
	if (AlertState == ECWAlertState::Caution)
	{
		DecayAlert(DeltaTime, 10.0f);
	}
}

bool UCWSmartObjectComponent::TryExecuteNativeTagInteraction(FName InstigatorID, const FGameplayTag& ActionTag)
{
	if (!bIsSmartObjectEnabled)
	{
		UE_LOG(LogCW, Log, TEXT("[SmartObject] %s 当前处于非激活状态，驳回动作: %s"), *SmartObjectID.ToString(), *ActionTag.ToString());
		return false;
	}

	// 0 模型开销直接标签比对
	if (ActionTag.IsValid() && SupportedActionTags.HasTag(ActionTag))
	{
		bIsResolved = true;
		UE_LOG(LogCW, Log, TEXT("[SmartObject] %s 匹配成功原生动作 %s (发起者: %s, 0 AI 开销)"),
			*SmartObjectID.ToString(), *ActionTag.ToString(), *InstigatorID.ToString());

		OnSmartObjectInteracted.Broadcast(InstigatorID, ActionTag);
		return true;
	}

	UE_LOG(LogCW, Log, TEXT("[SmartObject] %s 不支持动作: %s"), *SmartObjectID.ToString(), *ActionTag.ToString());
	return false;
}

void UCWSmartObjectComponent::AddAlertImpulse(float Impulse)
{
	// 已经处于交战危险状态时不再处理低级脉冲
	if (AlertState == ECWAlertState::Danger)
	{
		return;
	}

	AlertScore = FMath::Clamp(AlertScore + Impulse, 0.0f, 100.0f);
	UpdateAlertStateFromScore();
}

void UCWSmartObjectComponent::DecayAlert(float DeltaTime, float DecayRate)
{
	if (AlertState == ECWAlertState::Danger)
	{
		return;
	}

	if (AlertScore > 0.0f)
	{
		AlertScore = FMath::Clamp(AlertScore - (DecayRate * DeltaTime), 0.0f, 100.0f);
		UpdateAlertStateFromScore();
	}
}

void UCWSmartObjectComponent::TriggerDanger()
{
	AlertScore = 100.0f;
	if (AlertState != ECWAlertState::Danger)
	{
		AlertState = ECWAlertState::Danger;
		SetComponentTickEnabled(false);
		UE_LOG(LogCW, Warning, TEXT("[SmartObject] %s 强制切入 DANGER 危险交战状态！"), *SmartObjectID.ToString());
		OnAlertStateChanged.Broadcast(AlertState, AlertScore);
	}
}

void UCWSmartObjectComponent::ResetAlert()
{
	AlertScore = 0.0f;
	AlertState = ECWAlertState::Hidden;
	SetComponentTickEnabled(false);
	OnAlertStateChanged.Broadcast(AlertState, AlertScore);
}

void UCWSmartObjectComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UWorld* World = GetWorld())
	{
		if (UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>())
		{
			Registry->RegisterSmartObject(this);
		}
	}
}

void UCWSmartObjectComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>())
		{
			Registry->UnregisterSmartObject(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UCWSmartObjectComponent::AddWorkSlot(
	FName InSlotID,
	FGameplayTag InActionTag,
	const FVector& InLocalOffset,
	const FRotator& InLocalRotation,
	FName InGestureName,
	bool bInUseUpperBodySlot)
{
	FCWSmartObjectSlot& Slot = WorkSlots.AddDefaulted_GetRef();
	Slot.SlotID = InSlotID.IsNone() ? FName(*FString::Printf(TEXT("Slot_%d"), WorkSlots.Num() - 1)) : InSlotID;
	Slot.ActionTag = InActionTag;
	Slot.LocalOffset = InLocalOffset;
	Slot.LocalRotation = InLocalRotation;
	Slot.GestureName = InGestureName;
	Slot.bUseUpperBodySlot = bInUseUpperBodySlot;
	Slot.bEnabled = true;

	if (InActionTag.IsValid())
	{
		SupportedActionTags.AddTag(InActionTag);
	}
	if (UWorld* World = GetWorld())
	{
		if (UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>())
		{
			Registry->RegisterSmartObject(this);
		}
	}
}

bool UCWSmartObjectComponent::GetSlotWorldTransform(int32 SlotIndex, FVector& OutLocation, FRotator& OutRotation) const
{
	if (!WorkSlots.IsValidIndex(SlotIndex) || !GetOwner())
	{
		return false;
	}
	const FCWSmartObjectSlot& Slot = WorkSlots[SlotIndex];
	const FTransform OwnerTransform = GetOwner()->GetActorTransform();
	OutLocation = OwnerTransform.TransformPosition(Slot.LocalOffset);
	OutRotation = (OwnerTransform.GetRotation() * Slot.LocalRotation.Quaternion()).Rotator();
	return true;
}

bool UCWSmartObjectComponent::TryReserveSlot(int32 SlotIndex, FName ClaimerNPCID, float LeaseSeconds, float CurrentWorldTime)
{
	if (!WorkSlots.IsValidIndex(SlotIndex) || ClaimerNPCID.IsNone())
	{
		return false;
	}
	FCWSmartObjectSlot& Slot = WorkSlots[SlotIndex];
	if (!Slot.bEnabled)
	{
		return false;
	}
	if (!Slot.ClaimedByNPCID.IsNone() && Slot.ClaimedByNPCID != ClaimerNPCID && Slot.ReservationExpiryWorldTime > CurrentWorldTime)
	{
		return false;
	}
	Slot.ClaimedByNPCID = ClaimerNPCID;
	Slot.ReservationExpiryWorldTime = CurrentWorldTime + FMath::Max(1.0f, LeaseSeconds);
	return true;
}

void UCWSmartObjectComponent::ReleaseSlot(int32 SlotIndex, FName ClaimerNPCID)
{
	if (!WorkSlots.IsValidIndex(SlotIndex))
	{
		return;
	}
	FCWSmartObjectSlot& Slot = WorkSlots[SlotIndex];
	if (ClaimerNPCID.IsNone() || Slot.ClaimedByNPCID == ClaimerNPCID)
	{
		Slot.ClaimedByNPCID = NAME_None;
		Slot.ReservationExpiryWorldTime = 0.0f;
	}
}

void UCWSmartObjectComponent::ReleaseAllSlotsByClaimer(FName ClaimerNPCID)
{
	if (ClaimerNPCID.IsNone())
	{
		return;
	}
	for (FCWSmartObjectSlot& Slot : WorkSlots)
	{
		if (Slot.ClaimedByNPCID == ClaimerNPCID)
		{
			Slot.ClaimedByNPCID = NAME_None;
			Slot.ReservationExpiryWorldTime = 0.0f;
		}
	}
}

void UCWSmartObjectComponent::ExpireStaleSlotReservations(float CurrentWorldTime)
{
	for (FCWSmartObjectSlot& Slot : WorkSlots)
	{
		if (!Slot.ClaimedByNPCID.IsNone() && Slot.ReservationExpiryWorldTime > 0.0f && CurrentWorldTime > Slot.ReservationExpiryWorldTime)
		{
			Slot.ClaimedByNPCID = NAME_None;
			Slot.ReservationExpiryWorldTime = 0.0f;
		}
	}
}

void UCWSmartObjectComponent::UpdateAlertStateFromScore()
{
	ECWAlertState OldState = AlertState;

	if (AlertScore >= 100.0f)
	{
		AlertState = ECWAlertState::Detected; // 满分 100: 察觉
	}
	else if (AlertScore >= 1.0f)
	{
		AlertState = ECWAlertState::Caution;  // 1-99: 警觉怀疑
	}
	else
	{
		AlertState = ECWAlertState::Hidden;   // 0: 完全隐蔽
	}

	if (OldState != AlertState)
	{
		SetComponentTickEnabled(AlertState == ECWAlertState::Caution);
		UE_LOG(LogCW, Log, TEXT("[SmartObject] %s 警戒状态切换: %d -> %d (积分: %.1f)"),
			*SmartObjectID.ToString(), (int32)OldState, (int32)AlertState, AlertScore);
		OnAlertStateChanged.Broadcast(AlertState, AlertScore);
	}
}
