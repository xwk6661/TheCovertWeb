// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWInteractableActor.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Character/CWGestureLibraryDataAsset.h"
#include "Interaction/CWInteractableVisualLibrary.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Core/CWGameModeBase.h"
#include "EngineUtils.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"


ACWInteractableActor::ACWInteractableActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(RootComponent);

	// 白盒原型网格由 ApplyVisualStyling() / BeginPlay 从 UCWProjectSettings（Data|Whitebox）注入

	MeshComponent->SetCollisionObjectType(ECC_WorldDynamic);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	MeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	MeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	MeshComponent->SetSimulatePhysics(false);
	MeshComponent->CanCharacterStepUpOn = ECB_No;

	GateDoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GateDoorMesh"));
	GateDoorMesh->SetupAttachment(RootComponent);
	GateDoorMesh->SetCollisionObjectType(ECC_WorldDynamic);
	GateDoorMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	GateDoorMesh->SetCollisionResponseToAllChannels(ECR_Block);
	GateDoorMesh->SetVisibility(false);


	VisualLidOrRoofMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualLidOrRoofMesh"));
	VisualLidOrRoofMesh->SetupAttachment(RootComponent);
	VisualLidOrRoofMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);


	VisualLeftPostOrPillar = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualLeftPostOrPillar"));
	VisualLeftPostOrPillar->SetupAttachment(RootComponent);
	VisualLeftPostOrPillar->SetCollisionEnabled(ECollisionEnabled::NoCollision);


	VisualRightPostOrPillar = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualRightPostOrPillar"));
	VisualRightPostOrPillar->SetupAttachment(RootComponent);
	VisualRightPostOrPillar->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	VisualTrimOrLock = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualTrimOrLock"));
	VisualTrimOrLock->SetupAttachment(RootComponent);
	VisualTrimOrLock->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	VisualDetailPlacard = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualDetailPlacard"));
	VisualDetailPlacard->SetupAttachment(RootComponent);
	VisualDetailPlacard->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	SmartObjectComponent = CreateDefaultSubobject<UCWSmartObjectComponent>(TEXT("SmartObjectComponent"));

	// [P0-2] 构造期只设 locale 中性兜底；具体实体文案由场景装配器从内容包注入
	//（CWTownSceneBuilder / CWSceneSetupSubsystem 读取 InteractionRules / EntityDisplayNames / MetadataStrings）
	DisplayName = FText::FromString(UCWContentRegistrySubsystem::ResolveMetadataString(
		this, FName(TEXT("Interact.Default.DisplayName")), TEXT("Interactable")));
	InteractVerb = FText::FromString(UCWContentRegistrySubsystem::ResolveMetadataString(
		this, FName(TEXT("Interact.Default.Verb")), TEXT("Interact")));
	ContainedItemDisplayName = FText::GetEmpty();
	DocumentContent = FText::GetEmpty();
}


void ACWInteractableActor::SetInteractableType(ECWInteractableType NewType)
{
	const bool bWasGate = IsGateLikeType();
	InteractableType = NewType;
	const bool bIsGateNow = IsGateLikeType();

	if (bWasGate && !bIsGateNow)
	{
		if (UCWWorldSimulation* Sim = ResolveWorldSimulation())
		{
			Sim->OnWorldEventEmitted.RemoveDynamic(this, &ACWInteractableActor::OnWorldEventReceived);
		}
	}
	else if (!bWasGate && bIsGateNow)
	{
		if (UCWWorldSimulation* Sim = ResolveWorldSimulation())
		{
			Sim->OnWorldEventEmitted.AddUniqueDynamic(this, &ACWInteractableActor::OnWorldEventReceived);
		}
	}

	ApplyVisualStyling();
}

void ACWInteractableActor::BeginPlay()
{
	Super::BeginPlay();

	// 构造期不再同步加载网格：按原默认形状意图，从配置层白盒几何补齐空缺槽位
	if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
	{
		if (UStaticMesh* Cube = Cfg->ResolveWhiteboxMesh(ECWWhiteboxShape::Cube))
		{
			for (UStaticMeshComponent* Comp : { MeshComponent, GateDoorMesh, VisualLidOrRoofMesh })
			{
				if (Comp && !Comp->GetStaticMesh())
				{
					Comp->SetStaticMesh(Cube);
				}
			}
		}
		if (UStaticMesh* Cyl = Cfg->ResolveWhiteboxMesh(ECWWhiteboxShape::Cylinder))
		{
			for (UStaticMeshComponent* Comp : { VisualLeftPostOrPillar, VisualRightPostOrPillar, VisualTrimOrLock, VisualDetailPlacard })
			{
				if (Comp && !Comp->GetStaticMesh())
				{
					Comp->SetStaticMesh(Cyl);
				}
			}
		}
	}

	// 依据类别配置初始化外观与文字
	switch (InteractableType)
	{
	case ECWInteractableType::Chest:
		if (DisplayName.IsEmpty() || DisplayName.ToString() == TEXT("交互实体"))
		{
			DisplayName = FText::FromString(TEXT("储物箱"));
		}
		if (InteractVerb.IsEmpty() || InteractVerb.ToString() == TEXT("交互"))
		{
			InteractVerb = FText::FromString(TEXT("开启"));
		}
		break;

	case ECWInteractableType::Corpse:
		if (DisplayName.IsEmpty() || DisplayName.ToString() == TEXT("交互实体"))
		{
			DisplayName = FText::FromString(TEXT("暴毙信使的尸体"));
		}
		if (InteractVerb.IsEmpty() || InteractVerb.ToString() == TEXT("交互"))
		{
			InteractVerb = FText::FromString(TEXT("勘验"));
		}
		break;

	case ECWInteractableType::NoticeBoard:
		if (DisplayName.IsEmpty() || DisplayName.ToString() == TEXT("交互实体"))
		{
			DisplayName = FText::FromString(TEXT("公告栏"));
		}
		if (InteractVerb.IsEmpty() || InteractVerb.ToString() == TEXT("交互"))
		{
			InteractVerb = FText::FromString(TEXT("阅读"));
		}
		break;

	case ECWInteractableType::Gate:
	case ECWInteractableType::WoodDoor:
	case ECWInteractableType::VentHatch:
		if (DisplayName.IsEmpty() || DisplayName.ToString() == TEXT("交互实体"))
		{
			DisplayName = FText::FromString(TEXT("通行门禁"));
		}
		if (InteractVerb.IsEmpty() || InteractVerb.ToString() == TEXT("交互"))
		{
			InteractVerb = FText::FromString(TEXT("开启"));
		}
		break;

	default:
		break;
	}

	ApplyVisualStyling();

	if (SmartObjectComponent && SmartObjectComponent->SmartObjectID.IsNone())
	{
		SmartObjectComponent->SmartObjectID = InteractableID;
	}

	// 仅门禁类交互物需要监听单写者全局世界事件广播
	if (IsGateLikeType())
	{
		if (UCWWorldSimulation* Sim = ResolveWorldSimulation())
		{
			Sim->OnWorldEventEmitted.AddUniqueDynamic(this, &ACWInteractableActor::OnWorldEventReceived);
		}
	}

	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->RegisterInteractable(this);
	}
}

void ACWInteractableActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		Spatial->UnregisterInteractable(this);
	}
	// 彻底解绑单写者世界全局事件广播，防止被销毁的残留 Actor 引发广播断言与卡死
	if (UCWWorldSimulation* Sim = ResolveWorldSimulation())
	{
		Sim->OnWorldEventEmitted.RemoveDynamic(this, &ACWInteractableActor::OnWorldEventReceived);
	}

	Super::EndPlay(EndPlayReason);
}

void ACWInteractableActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 大门开启平滑偏航旋转插值 (左右双扇对称绕要塞石柱铰链向外旋转展开)
	if (bIsOpeningGateAnimation && GateDoorMesh)
	{
		CurrentGateYaw = FMath::FInterpTo(CurrentGateYaw, GateOpenTargetYaw, DeltaSeconds, GateOpenInterpSpeed);
		const float Rad = FMath::DegreesToRadians(CurrentGateYaw);

		if (InteractableType == ECWInteractableType::WoodDoor)
		{
			// 室内单扇门：围绕左侧铰链 Y=-72 旋转 90°
			const FVector LeafLoc(72.f * FMath::Sin(Rad), -72.f + 72.f * FMath::Cos(Rad), 118.f);
			GateDoorMesh->SetRelativeLocationAndRotation(LeafLoc, FRotator(0.f, -CurrentGateYaw, 0.f));
		}
		else if (InteractableType == ECWInteractableType::VentHatch)
		{
			// 潜行铁栅栏：围绕左侧边轴向外掀开 90°
			const FVector GrateLoc(58.f * FMath::Sin(Rad), -58.f + 58.f * FMath::Cos(Rad), 54.f);
			GateDoorMesh->SetRelativeLocationAndRotation(GrateLoc, FRotator(0.f, -CurrentGateYaw, 0.f));
		}
		else
		{
			// 大型北门双扇对称展开
			FVector RightLoc(90.f * FMath::Sin(Rad), 180.f - 90.f * FMath::Cos(Rad), 180.f);
			GateDoorMesh->SetRelativeLocationAndRotation(RightLoc, FRotator(0.f, CurrentGateYaw, 0.f));
			if (VisualDetailPlacard)
			{
				FVector LeftLoc(90.f * FMath::Sin(Rad), -180.f + 90.f * FMath::Cos(Rad), 180.f);
				VisualDetailPlacard->SetRelativeLocationAndRotation(LeftLoc, FRotator(0.f, -CurrentGateYaw, 0.f));
			}
		}

		if (VisualTrimOrLock)
		{
			VisualTrimOrLock->SetVisibility(false);
		}

		// 达到开启角度后，解除门体碰撞通道以供通行
		if (FMath::Abs(CurrentGateYaw - GateOpenTargetYaw) < 1.0f)
		{
			bIsOpeningGateAnimation = false;
			SetActorTickEnabled(false);
			GateDoorMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
			if (VisualDetailPlacard)
			{
				VisualDetailPlacard->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
			}
			MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		}
	}
}

UCWWorldSimulation* ACWInteractableActor::ResolveWorldSimulation() const
{
	if (WorldSimulationOverride)
	{
		return WorldSimulationOverride;
	}
	if (UWorld* World = GetWorld())
	{
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			return GM->WorldSimulation;
		}
	}
	return nullptr;
}

bool ACWInteractableActor::HasRequiredFact(const UCWWorldSimulation* Sim) const
{
	if (!RequiredFactTag.IsValid() || !Sim || !Sim->AuthoritativeState)
	{
		return false;
	}

	for (const auto& Kvp : Sim->AuthoritativeState->GetGlobalFacts())
	{
		if (Kvp.Value.AtomicTuple.ActionOrEffectTag == RequiredFactTag ||
			Kvp.Value.NativeFuncTags.HasTag(RequiredFactTag))
		{
			return true;
		}
	}
	return false;
}

static bool HasPlayerLockpickTool(const UCWWorldState* State)
{
	if (!State) { return false; }
	if (const FCWItemStackContainer* Bag = State->FindContainer(FName(TEXT("Player_Inventory"))))
	{
		for (const FCWItemStack& Stack : Bag->Stacks)
		{
			if (Stack.Count > 0 && UCWCausalOntologyLibrary::HasCausalProperty(Stack.ItemID, ECWCausalProperty::LockpickTool))
			{
				return true;
			}
		}
	}
	return false;
}

bool ACWInteractableActor::HasRequiredKey(const UCWWorldSimulation* Sim) const
{
	if (RequiredKeyID.IsNone() || !Sim || !Sim->AuthoritativeState)
	{
		return false;
	}

	if (const FCWItemStackContainer* PlayerInv = Sim->AuthoritativeState->FindContainer(FName(TEXT("Player_Inventory"))))
	{
		for (const FCWItemStack& Stack : PlayerInv->Stacks)
		{
			if (Stack.Count > 0 && Stack.ItemID == RequiredKeyID)
			{
				return true;
			}
		}
	}
	return false;
}

bool ACWInteractableActor::CanStealthBypass(const ACWCharacter* Interactor, const UCWWorldSimulation* Sim) const
{
	if (!IsGateLikeType() || !bIsLocked || !Interactor || !Interactor->IsInStealthMode())
	{
		return false;
	}

	const bool bHasLockpickItem = bAllowLockpickItem && Sim && HasPlayerLockpickTool(Sim->AuthoritativeState);
	if (!bHasLockpickItem)
	{
		return false;
	}

	// 必须避开所有存活守卫视线才可悄然潜行撬锁（空间网格邻域裁剪）
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		TArray<ACWNPCCharacter*> NearbyNPCs;
		Spatial->QueryNPCsInRadius(GetActorLocation(), 1200.0f, NearbyNPCs, true);
		for (const ACWNPCCharacter* NPC : NearbyNPCs)
		{
			if (NPC && !NPC->IsDead() &&
				UCWContentRegistrySubsystem::IsAuthorityNPC(NPC) &&
				NPC->CanSeeActor(Interactor))
			{
				return false;
			}
		}
	}

	return true;
}

bool ACWInteractableActor::CanLockpickContainer(const ACWCharacter* Interactor, const UCWWorldSimulation* Sim, FString& OutFailReason) const
{
	if (!bAllowLockpickItem || !Sim || !HasPlayerLockpickTool(Sim->AuthoritativeState))
	{
		OutFailReason = FString::Printf(TEXT("宝箱上锁，需要【%s】或开锁工具！"),
			*FCWItemUtils::GetItemDisplayName(RequiredKeyID).ToString());
		return false;
	}
	if (!Interactor)
	{
		return true;
	}
	if (Interactor->IsDead())
	{
		OutFailReason = TEXT("阵亡状态下无法撬锁。");
		return false;
	}
	const float Dist2D = FVector::Dist2D(Interactor->GetActorLocation(), GetActorLocation());
	if (Dist2D > MaxLockpickDistanceCm)
	{
		OutFailReason = FString::Printf(TEXT("距离过远（%.0fcm > %.0fcm），请先靠近再撬锁。"), Dist2D, MaxLockpickDistanceCm);
		return false;
	}
	if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(this);
		const FCWContentFactionSpec* OwnerFaction = (Reg && !ContainedItemOwnerID.IsNone())
			? Reg->FindFactionOfEntity(ContainedItemOwnerID)
			: nullptr;
		TArray<ACWNPCCharacter*> NearbyNPCs;
		Spatial->QueryNPCsInRadius(GetActorLocation(), 1200.0f, NearbyNPCs, true);
		for (const ACWNPCCharacter* NPC : NearbyNPCs)
		{
			if (!NPC || NPC->IsDead()) { continue; }
			if (NPC->IsCombatActive())
			{
				OutFailReason = TEXT("正处于交战状态，无法撬锁！");
				return false;
			}
			const bool bIsOwner = (!ContainedItemOwnerID.IsNone() && NPC->NPCID == ContainedItemOwnerID);
			const bool bSameFaction = (OwnerFaction && Reg && Reg->FindFactionOfEntity(NPC->NPCID) == OwnerFaction);
			const bool bIsAuth = UCWContentRegistrySubsystem::IsAuthorityNPC(NPC);
			if ((bIsOwner || bSameFaction || bIsAuth) && NPC->CanSeeActor(Interactor))
			{
				OutFailReason = TEXT("对方正盯着你（已暴露），无法当众撬锁！请潜行避开视线或引开守卫。");
				return false;
			}
		}
	}
	return true;
}

bool ACWInteractableActor::CanInteract(ACWCharacter* Interactor, FString& OutFailReason) const
{
	if (!bIsActive)
	{
		OutFailReason = TEXT("当前对象不可交互");
		return false;
	}
	if (Interactor && Interactor->IsDead())
	{
		OutFailReason = TEXT("阵亡状态下无法交互");
		return false;
	}
	if (Interactor)
	{
		const float Dist2D = FVector::Dist2D(Interactor->GetActorLocation(), GetActorLocation());
		const float MaxDist = GetMaxInteractDistanceCm();
		if (Dist2D > MaxDist)
		{
			OutFailReason = FString::Printf(TEXT("距离过远（%.0fcm > %.0fcm），请先靠近。"), Dist2D, MaxDist);
			return false;
		}
	}

	if (IsContainerLikeType())
	{
		const UCWWorldSimulation* Sim = ResolveWorldSimulation();
		const int32 RemainingItems = GetRemainingContainerItemCount(Sim ? Sim->AuthoritativeState : nullptr);
		const bool bHasPendingInvestigation = (!bHasBeenInvestigated && !InvestigationResultText.IsEmpty());
		if (bIsOpened && RemainingItems <= 0 && !bHasPendingInvestigation)
		{
			OutFailReason = (InteractableType == ECWInteractableType::Corpse) ? TEXT("遗体已被勘验搜查完毕") : TEXT("容器已被搜刮一空");
			return false;
		}
	}

	if (IsGateLikeType() && bIsLocked)
	{
		const FName GateTruthKey(*FString::Printf(TEXT("Truth.GateUnlocked.%s"), *InteractableID.ToString()));
		if (bRequireStealthCrouch && Interactor && !Interactor->IsInStealthMode())
		{
			if (const UCWWorldSimulation* Sim = ResolveWorldSimulation())
			{
				if (!Sim->AuthoritativeState || !Sim->AuthoritativeState->IsWorldTruthTrue(GateTruthKey))
				{
					OutFailReason = TEXT("通道狭小隐蔽，需潜行蹲伏 [Ctrl/C] 或先解锁通道！");
					return false;
				}
			}
		}

		if (const UCWWorldSimulation* Sim = ResolveWorldSimulation())
		{
			const bool bGateTruthUnlocked = Sim->AuthoritativeState && Sim->AuthoritativeState->IsWorldTruthTrue(GateTruthKey);
			if (bGateTruthUnlocked || HasRequiredFact(Sim) || HasRequiredKey(Sim) || CanStealthBypass(Interactor, Sim))
			{
				return true;
			}
		}

		OutFailReason = bAllowLockpickItem
			? TEXT("门禁紧闭，需持有对应钥匙、授权放行，或潜行持开锁工具避开视线撬锁！")
			: TEXT("门锁严密加封无法撬开，需持有对应钥匙、通行凭证或由相关人物授权放行！");
		return false;
	}

	if (InteractableType == ECWInteractableType::Chest && bIsLocked)
	{
		if (const UCWWorldSimulation* Sim = ResolveWorldSimulation())
		{
			const bool bKeyIsLockpickTool = (bAllowLockpickItem && RequiredKeyID == FName(TEXT("Item_LockpickSet")));
			if (!bKeyIsLockpickTool && HasRequiredKey(Sim))
			{
				return true;
			}
			return CanLockpickContainer(Interactor, Sim, OutFailReason);
		}
	}

	return true;
}

void ACWInteractableActor::EnsureContainerInitialized(UCWWorldSimulation* Sim)
{
	if (!Sim || !Sim->AuthoritativeState)
	{
		return;
	}

	const FName SourceChestID = InteractableID.IsNone() ? FName(TEXT("Container_AlleyChest")) : InteractableID;
	if (!Sim->AuthoritativeState->HasContainer(SourceChestID))
	{
		if (!ContainedItemID.IsNone() && ContainedItemCount > 0)
		{
			FCWItemStack PrimaryStack;
			PrimaryStack.ItemID = ContainedItemID;
			PrimaryStack.Count = ContainedItemCount;
			PrimaryStack.UnitWeight = ContainedItemWeight;
			const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this);
			const FCWContentItemSpec* ItemSpec = Registry ? Registry->FindItemSpec(ContainedItemID) : nullptr;
			PrimaryStack.UnitValue = ItemSpec ? ItemSpec->UnitValue : 25;
			PrimaryStack.bIsStolen = bContainedItemStolen;
			PrimaryStack.OriginalOwnerID = ContainedItemOwnerID;
			PrimaryStack.bCanPlant = Registry ? Registry->CanPlantItem(ContainedItemID) : false;
			Sim->AddItemStack(SourceChestID, PrimaryStack);
		}
		for (const FCWItemStack& Extra : ExtraContainedItems)
		{
			if (!Extra.ItemID.IsNone() && Extra.Count > 0)
			{
				Sim->AddItemStack(SourceChestID, Extra);
			}
		}
	}
}

int32 ACWInteractableActor::GetRemainingContainerItemCount(const UCWWorldState* State) const
{
	if (!IsContainerLikeType())
	{
		return 0;
	}

	const FName SourceChestID = InteractableID.IsNone() ? FName(TEXT("Container_AlleyChest")) : InteractableID;
	if (State)
	{
		if (const FCWItemStackContainer* Cont = State->FindContainer(SourceChestID))
		{
			int32 Count = 0;
			for (const FCWItemStack& Stk : Cont->Stacks)
			{
				if (Stk.Count > 0)
				{
					++Count;
				}
			}
			return Count;
		}
	}

	if (bIsOpened)
	{
		return 0;
	}

	int32 Pending = (!ContainedItemID.IsNone() && ContainedItemCount > 0) ? 1 : 0;
	for (const FCWItemStack& Extra : ExtraContainedItems)
	{
		if (!Extra.ItemID.IsNone() && Extra.Count > 0)
		{
			++Pending;
		}
	}
	return Pending;
}

bool ACWInteractableActor::ExecuteInvestigation(ACWCharacter* Interactor, FString& OutResultText)
{
	OutResultText = InvestigationResultText.ToString();
	if (OutResultText.IsEmpty())
	{
		OutResultText = GetSceneDescriptionText();
		return false;
	}

	if (bHasBeenInvestigated)
	{
		return true;
	}
	bHasBeenInvestigated = true;

	if (UCWWorldSimulation* Sim = ResolveWorldSimulation())
	{
		if (!InvestigationFactID.IsNone())
		{
			FCWSemanticEntry FactEntry;
			FactEntry.EntryID = InvestigationFactID;
			FactEntry.PayloadType = ECWPayloadType::WorldFact;
			FactEntry.DisplayName = FCWItemUtils::GetItemDisplayName(InvestigationFactID);
			FactEntry.AtomicTuple.CategoryTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Fact.WorldAction")), false);
			FactEntry.AtomicTuple.SubjectEntityID = FName(TEXT("Player"));
			FactEntry.AtomicTuple.ActionOrEffectTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Item.Inspected")), false);
			FactEntry.AtomicTuple.ObjectEntityID = InteractableID;
			FactEntry.AtomicTuple.StateOrAuthTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Mod.Verified")), false);
			Sim->AddGlobalFact(FactEntry);
		}
		if (!InvestigationTruthKey.IsNone())
		{
			Sim->SetWorldTruth(InvestigationTruthKey, TEXT("true"));
		}
	}

	if (Interactor && Interactor->SpecialStats)
	{
		Interactor->SpecialStats->AddXP(15);
		Interactor->SpecialStats->OnSpecialStatsChanged.Broadcast();
	}

	// 实机交互时播放主角短暂俯身/伸手勘验动作，告别站桩无动作交互
	if (Interactor && !Interactor->IsInStealthMode() && !FParse::Param(FCommandLine::Get(), TEXT("aiwbench")) && !FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
	{
		if (UAnimInstance* AnimInst = Interactor->GetMesh() ? Interactor->GetMesh()->GetAnimInstance() : nullptr)
		{
			// 勘验鞠躬动作改为查手势库（Anim.Gesture.Bow），与 NPC 手势共用一份数据
			if (const UCWProjectSettings* Cfg = UCWProjectSettings::Get())
			{
				const UCWGestureLibraryDataAsset* Lib = Cfg->ResolveGestureLibrary();
				const FCWGestureRow* BowRow = Lib ? Lib->FindByTag(FName(TEXT("Anim.Gesture.Bow"))) : nullptr;
				UAnimSequence* InspectSeq = BowRow ? BowRow->Anim.Get() : nullptr;
				if (!InspectSeq && BowRow && !BowRow->Anim.IsNull())
				{
					if (UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(this))
					{
						InspectSeq = Streaming->GetOrRequestAsync(BowRow->Anim, FName(TEXT("NPCGestures")));
					}
				}
				if (InspectSeq)
				{
					AnimInst->PlaySlotAnimationAsDynamicMontage(InspectSeq, FName(TEXT("DefaultSlot")), 0.12f, 0.18f, 1.65f);
				}
			}
		}
	}

	return true;
}

FString ACWInteractableActor::GetSceneDescriptionText() const
{
	if (!InspectionLeadText.IsEmpty())
	{
		return InspectionLeadText.ToString();
	}

	const FString NameStr = DisplayName.IsEmpty() ? InteractableID.ToString() : DisplayName.ToString();
	switch (InteractableType)
	{
	case ECWInteractableType::Corpse:
		return FString::Printf(TEXT("地上横卧着一具尚有余温的遗体（%s）。衣襟凌乱，随身行囊半敞着，似乎刚经历过一场猝不及防的变故。"), *NameStr);
	case ECWInteractableType::Chest:
		return FString::Printf(TEXT("一只结实的【%s】静静摆放在角落，盖板合拢，里面似乎还存放着几件物件。"), *NameStr);
	case ECWInteractableType::Fireplace:
		return FString::Printf(TEXT("【%s】内炭火正旺，橙红火舌舔舐着焦黑木柴，丢进去的文书或密匣很快就会化作灰烬。"), *NameStr);
	default:
		return FString::Printf(TEXT("你走近仔细打量着眼前的【%s】。"), *NameStr);
	}
}

void ACWInteractableActor::SyncOpenedStateFromContainer(const UCWWorldState* State)
{
	if (IsContainerLikeType() && GetRemainingContainerItemCount(State) <= 0)
	{
		bIsOpened = true;
	}
}

bool ACWInteractableActor::OnInteract(ACWCharacter* Interactor)
{
	if (!Interactor)
	{
		return false;
	}

	FString FailReason;
	if (!CanInteract(Interactor, FailReason))
	{
		if (APlayerController* PC = Cast<APlayerController>(Interactor->GetController()))
		{
			if (ACWHUD* AIHUD = Cast<ACWHUD>(PC->GetHUD()))
			{
				AIHUD->ShowNotification(FailReason, FLinearColor(1.0f, 0.4f, 0.4f), 2.5f);
			}
		}
		return false;
	}

	UCWWorldSimulation* Sim = ResolveWorldSimulation();
	APlayerController* PC = Cast<APlayerController>(Interactor->GetController());
	const bool bHeadlessBenchmark =
		FParse::Param(FCommandLine::Get(), TEXT("aiwbench")) ||
		FParse::Param(FCommandLine::Get(), TEXT("cwbench")) ||
		FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
	ACWHUD* AIHUD = (PC && !bHeadlessBenchmark) ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;

	switch (InteractableType)
	{
	case ECWInteractableType::Chest:
	case ECWInteractableType::Corpse:
	{
		// 若宝箱处于上锁状态，优先走可复用开锁工具撬锁（不把开锁工具当一次性钥匙吞掉），再走专用钥匙
		if (InteractableType == ECWInteractableType::Chest && bIsLocked && Sim)
		{
			const bool bKeyIsLockpickTool = (bAllowLockpickItem && RequiredKeyID == FName(TEXT("Item_LockpickSet")));
			if (!bKeyIsLockpickTool && HasRequiredKey(Sim) && Sim->RemoveItemStack(FName(TEXT("Player_Inventory")), RequiredKeyID, 1))
			{
				bIsLocked = false;
				if (AIHUD)
				{
					AIHUD->ShowNotification(
						FString::Printf(TEXT("【钥匙开锁】使用【%s】打开了【%s】的锁扣。"),
							*FCWItemUtils::GetItemDisplayName(RequiredKeyID).ToString(), *DisplayName.ToString()),
						FLinearColor(0.45f, 0.95f, 0.55f), 3.0f);
				}
			}
			else if (bAllowLockpickItem && HasPlayerLockpickTool(Sim->AuthoritativeState))
			{
				FString LockpickFailReason;
				if (!CanLockpickContainer(Interactor, Sim, LockpickFailReason))
				{
					if (AIHUD)
					{
						AIHUD->ShowNotification(LockpickFailReason, FLinearColor(1.0f, 0.45f, 0.25f), 3.2f);
					}
					return false;
				}
				bIsLocked = false;
				UCWPreemptiveFactTracker::CaptureBreakInFact(Sim, InteractableID, DisplayName);
				if (Interactor->SpecialStats)
				{
					Interactor->SpecialStats->AddXP(20);
				}
				if (AIHUD)
				{
					AIHUD->ShowNotification(
						FString::Printf(TEXT("【潜行撬锁】拨开了【%s】的锁簧！(+20 经验)"), *DisplayName.ToString()),
						FLinearColor(0.45f, 0.95f, 0.55f), 3.0f);
				}
			}
		}

		if (Sim)
		{
			EnsureContainerInitialized(Sim);
		}

		// 实机交互模式：先进入场景探索/勘验对话，再一键开启多物品容器面板
		if (AIHUD)
		{
			AIHUD->OpenInteractableDialogue(this);
			OnInteractableTriggered.Broadcast(this, Interactor);
			return true;
		}

		// 无头测试回退模式（无 HUD 视口）：直接原子转移容器全部物品至背包，保持 Suite 11.6 等单测兼容
		bIsOpened = true;
		if (Sim && Sim->AuthoritativeState)
		{
			const FName SourceChestID = InteractableID.IsNone() ? FName(TEXT("Container_AlleyChest")) : InteractableID;
			if (const FCWItemStackContainer* ChestCont = Sim->AuthoritativeState->FindContainer(SourceChestID))
			{
				TArray<FCWItemStack> CopyStacks = ChestCont->Stacks;
				for (const FCWItemStack& Stk : CopyStacks)
				{
					if (Stk.Count > 0)
					{
						if (Sim->MoveItem(SourceChestID, FName(TEXT("Player_Inventory")), Stk.ItemID, Stk.Count, false, FName(TEXT("Player"))))
						{
							if (Stk.bIsStolen || Stk.OriginalOwnerID != FName(TEXT("Player")))
							{
								UCWPreemptiveFactTracker::CaptureTheftFact(Sim, Stk.ItemID, Stk.OriginalOwnerID);
							}
						}
					}
				}
			}
			if (bIsLocked)
			{
				UCWPreemptiveFactTracker::CaptureBreakInFact(Sim, InteractableID, DisplayName);
			}
			if (Interactor->SpecialStats)
			{
				if (const FCWItemStackContainer* PlayerInv = Sim->AuthoritativeState->FindContainer(FName(TEXT("Player_Inventory"))))
				{
					Interactor->SpecialStats->RecalculateCarryWeight(PlayerInv->Stacks);
					Interactor->UpdateMovementConstraints();
				}
				Interactor->SpecialStats->OnSpecialStatsChanged.Broadcast();
			}
		}

		OnInteractableTriggered.Broadcast(this, Interactor);
		return true;
	}

	case ECWInteractableType::NoticeBoard:
	{
		if (Sim)
		{
			// 向世界事实库登记阅读事实 (保留 Step 1 Fact_Notice_Read 兼容，同时写入具体告示 ID 事实)
			const FName FactID = (InteractableID == FName(TEXT("Interactable_NoticeBoard")))
				? FName(TEXT("Fact_Notice_Read"))
				: FName(*FString::Printf(TEXT("Fact_%s_Read"), *InteractableID.ToString()));

			FCWSemanticEntry NoticeFact;
			NoticeFact.EntryID = FactID;
			NoticeFact.PayloadType = ECWPayloadType::WorldFact;
			NoticeFact.DisplayName = DisplayName.IsEmpty() ? FText::FromString(TEXT("已阅读通告文书")) : DisplayName;
			NoticeFact.AtomicTuple.CategoryTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Fact.WorldAction")), false);
			NoticeFact.AtomicTuple.SubjectEntityID = FName(TEXT("Player"));
			NoticeFact.AtomicTuple.ActionOrEffectTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Item.Inspected")), false);
			NoticeFact.AtomicTuple.ObjectEntityID = InteractableID;
			NoticeFact.AtomicTuple.StateOrAuthTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Mod.Verified")), false);
			Sim->AddGlobalFact(NoticeFact);
			Sim->SetWorldTruth(FactID, TEXT("true"));

			if (AIHUD)
			{
				AIHUD->ShowNotification(TEXT("【阅读告示】已记录公告与核心案情线索！"), FLinearColor(0.3f, 0.95f, 1.0f), 3.5f);
				AIHUD->OpenDocumentReader(DisplayName, DocumentContent);
			}
		}

		OnInteractableTriggered.Broadcast(this, Interactor);
		return true;
	}

	case ECWInteractableType::Fireplace:
	{
		if (AIHUD)
		{
			AIHUD->OpenInteractableDialogue(this);
			OnInteractableTriggered.Broadcast(this, Interactor);
			return true;
		}

		if (Sim && Sim->AuthoritativeState)
		{
			const FName PlayerInv(TEXT("Player_Inventory"));
			FName TargetItemToBurn = NAME_None;
			FName TruthKey = NAME_None;
			const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(this);
			TArray<FName> Candidates = BurnableItems;
			if (Candidates.Num() == 0)
			{
				if (const FCWItemStackContainer* InvCont = Sim->AuthoritativeState->FindContainer(PlayerInv))
				{
					for (const FCWItemStack& Stk : InvCont->Stacks)
					{
						if (Registry)
						{
							if (const FCWContentItemSpec* ItemSpec = Registry->FindItemSpec(Stk.ItemID))
							{
								if (!ItemSpec->OnDestroyTruthKey.IsNone())
								{
									Candidates.AddUnique(Stk.ItemID);
								}
							}
						}
					}
				}
			}

			for (const FName& CandItem : Candidates)
			{
				if (Sim->AuthoritativeState->HasItem(PlayerInv, CandItem, 1))
				{
					TargetItemToBurn = CandItem;
					if (Registry)
					{
						if (const FCWContentItemSpec* ItemSpec = Registry->FindItemSpec(CandItem))
						{
							TruthKey = ItemSpec->OnDestroyTruthKey;
						}
					}
					if (TruthKey.IsNone() && !OnDestroyTruthTemplate.IsEmpty())
					{
						FString KeyStr = OnDestroyTruthTemplate;
						KeyStr.ReplaceInline(TEXT("{ItemID}"), *CandItem.ToString());
						TruthKey = FName(*KeyStr);
					}
					if (TruthKey.IsNone())
					{
						TruthKey = FName(*FString::Printf(TEXT("Truth.Destroyed.%s"), *CandItem.ToString()));
					}
					break;
				}
			}

			if (!TargetItemToBurn.IsNone())
			{
				if (Sim->DestroyItemWithTruth(PlayerInv, TargetItemToBurn, 1, TruthKey))
				{
					if (const FCWItemStackContainer* PlayerCont = Sim->AuthoritativeState->FindContainer(PlayerInv))
					{
						if (Interactor->SpecialStats)
						{
							Interactor->SpecialStats->RecalculateCarryWeight(PlayerCont->Stacks);
						}
						Interactor->UpdateMovementConstraints();
					}
					if (AIHUD)
					{
						const FString BurnMsg = FString::Printf(
							TEXT("【物理销毁】已将【%s】投入火炉焚毁，世界真相已永久变更！"),
							*FCWItemUtils::GetItemDisplayName(TargetItemToBurn).ToString());
						AIHUD->ShowNotification(BurnMsg, FLinearColor(1.0f, 0.45f, 0.15f), 4.0f);
					}
				}
			}
			else
			{
				if (AIHUD)
				{
					AIHUD->ShowNotification(
						UCWContentRegistrySubsystem::ResolveMetadataString(
							this, FName(TEXT("Interact.Fireplace.Empty")),
							TEXT("The fire burns; nothing to burn.")),
						FLinearColor(0.85f, 0.75f, 0.55f), 2.5f);
				}
			}
		}

		OnInteractableTriggered.Broadcast(this, Interactor);
		return true;
	}

	case ECWInteractableType::Gate:
	case ECWInteractableType::WoodDoor:
	case ECWInteractableType::VentHatch:
	{
		// 通缉拦截：背负目击命案或高额赏金时，官方正门（Gate）拒绝礼貌放行，迫使玩家改走暗道（WoodDoor/VentHatch）或解决通缉
		if (InteractableType == ECWInteractableType::Gate && Sim && Sim->AuthoritativeState &&
			(Sim->AuthoritativeState->HasGlobalFact(FName(TEXT("Fact.Crime.MurderWitnessed"))) ||
			 Sim->AuthoritativeState->GetBounty(FName(TEXT("Player"))) >= 50))
		{
			if (AIHUD)
			{
				AIHUD->ShowNotification(
					UCWContentRegistrySubsystem::ResolveMetadataString(
						this, FName(TEXT("Interact.Gate.WantedBlocked")),
						TEXT("城防通缉生效中，正门哨卡已拒绝放行！请另寻暗道或解决通缉。")),
					FLinearColor(0.95f, 0.25f, 0.2f), 4.5f);
			}
			return false;
		}

		bool bUnlockedByKey = false;
		bool bUnlockedByStealth = false;
		if (bIsLocked && Sim && !HasRequiredFact(Sim))
		{
			if (HasRequiredKey(Sim) && Sim->RemoveItemStack(FName(TEXT("Player_Inventory")), RequiredKeyID, 1))
			{
				bUnlockedByKey = true;
				if (Sim->AuthoritativeState)
				{
					if (const FCWItemStackContainer* PlayerInv = Sim->AuthoritativeState->FindContainer(FName(TEXT("Player_Inventory"))))
					{
						if (Interactor->SpecialStats)
						{
							Interactor->SpecialStats->RecalculateCarryWeight(PlayerInv->Stacks);
						}
						Interactor->UpdateMovementConstraints();
					}
				}
			}
			else if (CanStealthBypass(Interactor, Sim))
			{
				bUnlockedByStealth = true;
				Sim->EmitEvent(
					FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Stealth.Unlocked")), false),
					FName(TEXT("Player")),
					InteractableID,
					TEXT("{\"Method\":\"StealthLockpick\"}"));
				UCWPreemptiveFactTracker::CaptureBreakInFact(Sim, InteractableID, DisplayName);
				if (Interactor->SpecialStats)
				{
					Interactor->SpecialStats->AddXP(30);
					Interactor->SpecialStats->OnSpecialStatsChanged.Broadcast();
				}
			}
		}

		TriggerOpenGate();

		// 属性标签驱动出口里程碑：带 Prop.ExitGate 或显式 MilestoneFactID 的出口开启时写入全局事实并由单写者广播
		if ((PropTags.Contains(FName(TEXT("Prop.ExitGate"))) || !MilestoneFactID.IsNone()) && Sim && Sim->AuthoritativeState)
		{
			const FName EffectiveFactID = MilestoneFactID.IsNone() ? FName(TEXT("Fact.Milestone.Escaped")) : MilestoneFactID;
			const bool bFirstEscapeMilestone = !Sim->AuthoritativeState->HasGlobalFact(EffectiveFactID);
			if (bFirstEscapeMilestone)
			{
				FCWSemanticEntry EscapedFact;
				EscapedFact.EntryID = EffectiveFactID;
				EscapedFact.PayloadType = ECWPayloadType::WorldFact;
				EscapedFact.DisplayName = FText::FromString(MilestoneFactText.IsEmpty() ? TEXT("成功开启撤离出口突破封锁") : MilestoneFactText);
				Sim->AddGlobalFact(EscapedFact);
			}
			if (!OnOpenTruthKey.IsNone())
			{
				Sim->SetWorldTruth(OnOpenTruthKey, TEXT("true"));
			}
			if (bFirstEscapeMilestone && AIHUD)
			{
				AIHUD->ShowNotification(TEXT("★★★【突破封锁】已开启撤离出口，成功脱离封锁区域！★★★"), FLinearColor(1.0f, 0.88f, 0.2f), 6.0f);
			}
		}

		if (AIHUD)
		{
			FString GateMsg = FString::Printf(TEXT("【通道开启】【%s】已打开，可以通行！"), *DisplayName.ToString());
			if (bUnlockedByKey)
			{
				GateMsg = FString::Printf(TEXT("【钥匙解锁】消耗【%s】，【%s】已解锁开启！"), *FCWItemUtils::GetItemDisplayName(RequiredKeyID).ToString(), *DisplayName.ToString());
			}
			else if (bUnlockedByStealth)
			{
				GateMsg = FString::Printf(TEXT("【潜行撬锁】趁视线盲区无声开启了【%s】！（+30 经验）"), *DisplayName.ToString());
			}
			AIHUD->ShowNotification(GateMsg, FLinearColor(0.4f, 1.0f, 0.5f), 3.0f);
		}

		OnInteractableTriggered.Broadcast(this, Interactor);
		return true;
	}

	default:
		if (AIHUD && (!InvestigationFactID.IsNone() || !InvestigationResultText.IsEmpty() || !DocumentContent.IsEmpty()))
		{
			if (!DocumentContent.IsEmpty())
			{
				AIHUD->OpenDocumentReader(DisplayName, DocumentContent);
			}
			else
			{
				AIHUD->OpenInteractableDialogue(this);
			}
		}
		OnInteractableTriggered.Broadcast(this, Interactor);
		return true;
	}
}

void ACWInteractableActor::TriggerOpenGate()
{
	if (IsGateLikeType() && !bIsOpened)
	{
		bIsOpened = true;
		bIsOpeningGateAnimation = true;
		SetActorTickEnabled(true);
		bIsLocked = false;
		if (GateDoorMesh)
		{
			GateDoorMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		}
		UCWInteractionFlowDispatcher::RetractSceneBarriers(GetWorld());
		UE_LOG(LogCW, Display, TEXT("[Interactable] 门禁触发开启: %s"), *InteractableID.ToString());
	}
}

void ACWInteractableActor::ApplySavedState(bool bInActive, bool bInOpened, bool bInLocked, bool bInInvestigated)
{
	bIsActive = bInActive;
	bIsOpened = bInOpened;
	bIsLocked = bInLocked;
	bHasBeenInvestigated = bInInvestigated;

	if (IsGateLikeType())
	{
		if (bIsOpened)
		{
			CurrentGateYaw = GateOpenTargetYaw;
			bIsOpeningGateAnimation = true;
			SetActorTickEnabled(true);
			if (GateDoorMesh)
			{
				GateDoorMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
			}
		}
		else
		{
			CurrentGateYaw = 0.0f;
			bIsOpeningGateAnimation = false;
			SetActorTickEnabled(false);
			if (GateDoorMesh)
			{
				GateDoorMesh->SetRelativeRotation(InitialGateRelativeRotation);
				GateDoorMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			}
		}
	}
}

void ACWInteractableActor::OnWorldEventReceived(const FCWWorldEvent& EmittedEvent)
{
	if (IsGateLikeType())
	{
		static const FGameplayTag GateOpenTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Gate.Open")), false);
		if (EmittedEvent.EventTag == GateOpenTag)
		{
			const bool bExactTargetMatch = (EmittedEvent.TargetID == InteractableID);
			const bool bBroadcastMatch = EmittedEvent.TargetID.IsNone();
			if (bExactTargetMatch || bBroadcastMatch)
			{
				TriggerOpenGate();
			}
		}
	}
}

FVector ACWInteractableActor::GetOverheadPromptLocation() const
{
	switch (InteractableType)
	{
	case ECWInteractableType::Chest:
		return GetActorLocation() + FVector(0.0f, 0.0f, 65.0f);
	case ECWInteractableType::Corpse:
		return GetActorLocation() + FVector(0.0f, 0.0f, 60.0f);
	case ECWInteractableType::Fireplace:
		return GetActorLocation() + FVector(0.0f, 0.0f, 150.0f);
	case ECWInteractableType::NoticeBoard:
		return GetActorLocation() + FVector(0.0f, 0.0f, 175.0f);
	case ECWInteractableType::VentHatch:
		return GetActorLocation() + FVector(0.0f, 0.0f, 105.0f);
	case ECWInteractableType::WoodDoor:
		return GetActorLocation() + FVector(0.0f, 0.0f, 165.0f);
	case ECWInteractableType::Gate:
		return GetActorLocation() + FVector(0.0f, 0.0f, 210.0f);
	default:
		return GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
	}
}

FString ACWInteractableActor::GetFormattedPromptText() const
{
	FString VerbStr = InteractVerb.IsEmpty() ? TEXT("交互") : InteractVerb.ToString();
	FString NameStr = DisplayName.IsEmpty() ? InteractableID.ToString() : DisplayName.ToString();

	if (IsContainerLikeType())
	{
		const UCWWorldSimulation* Sim = ResolveWorldSimulation();
		const int32 RemainingItems = GetRemainingContainerItemCount(Sim ? Sim->AuthoritativeState : nullptr);
		const bool bHasPendingInvestigation = (!bHasBeenInvestigated && !InvestigationResultText.IsEmpty());
		if (bIsOpened && RemainingItems <= 0 && !bHasPendingInvestigation)
		{
			return (InteractableType == ECWInteractableType::Corpse)
				? FString::Printf(TEXT("【%s】 [已勘验完毕]"), *NameStr)
				: FString::Printf(TEXT("【%s】 [已搜刮一空]"), *NameStr);
		}
		if (RemainingItems > 0 && InteractableType == ECWInteractableType::Chest && !bIsLocked)
		{
			return FString::Printf(TEXT("[E] %s 【%s】 (%d件)"), *VerbStr, *NameStr, RemainingItems);
		}
	}

	if (IsGateLikeType() && bIsLocked)
	{
		return FString::Printf(TEXT("[E] 调查 【%s】 (锁闭)"), *NameStr);
	}

	return FString::Printf(TEXT("[E] %s 【%s】"), *VerbStr, *NameStr);
}

void ACWInteractableActor::ApplyVisualStyling()
{
	UCWInteractableVisualLibrary::ApplyVisualStyling(this);
}
