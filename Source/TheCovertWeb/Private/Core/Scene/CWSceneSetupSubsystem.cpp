// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Scene/CWSceneSetupSubsystem.h"
#include "Core/CWProjectSettings.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/Scene/CWTownSceneBuilder.h"
#include "Core/Scene/CWArenaSceneBuilder.h"
#include "Core/Scene/CWSceneDefinitionDataAsset.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCStrategyService.h"
#include "AI/CWQuestArbiterService.h"
#include "AI/CWTerritoryEscalationComponent.h"
#include "AI/CWNPCPlannerComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "EngineUtils.h"

namespace CWSceneSetupHelper
{
	static ECWAIPackageType ParsePackageType(FName TypeName)
	{
		if (const UEnum* PkgEnum = StaticEnum<ECWAIPackageType>())
		{
			const int64 Val = PkgEnum->GetValueByNameString(TypeName.ToString());
			if (Val != INDEX_NONE)
			{
				return static_cast<ECWAIPackageType>(Val);
			}
		}
		return ECWAIPackageType::Sentry;
	}

	static void ApplyNPCStatsAndTraits(ACWNPCCharacter* NPC, const FCWSceneNPCSpec& Spec)
	{
		if (!NPC || !NPC->SpecialStats)
		{
			return;
		}
		NPC->SpecialStats->RoleName = Spec.FactionTag;
		if (!Spec.FactionTag.IsNone())
		{
			NPC->SpecialStats->FactionTag = FGameplayTag::RequestGameplayTag(Spec.FactionTag, false);
		}
		for (const FName& TagName : Spec.RoleTags)
		{
			const FString TagStr = TagName.ToString();
			if (TagStr.StartsWith(TEXT("Trait.")))
			{
				NPC->SpecialStats->Traits.AddTag(FGameplayTag::RequestGameplayTag(TagName, false));
			}
		}
		for (const TPair<FName, int32>& Pair : Spec.SpecialStats)
		{
			const FString Key = Pair.Key.ToString();
			if (Key.Equals(TEXT("Strength"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Strength = Pair.Value; }
			else if (Key.Equals(TEXT("Perception"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Perception = Pair.Value; }
			else if (Key.Equals(TEXT("Endurance"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Endurance = Pair.Value; }
			else if (Key.Equals(TEXT("Charisma"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Charisma = Pair.Value; }
			else if (Key.Equals(TEXT("Intelligence"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Intelligence = Pair.Value; }
			else if (Key.Equals(TEXT("Agility"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Agility = Pair.Value; }
			else if (Key.Equals(TEXT("Luck"), ESearchCase::IgnoreCase)) { NPC->SpecialStats->Luck = Pair.Value; }
		}
		NPC->SpecialStats->CurrentHealth = NPC->SpecialStats->GetMaxHealth();
	}

	static void ApplyNPCTerritoryAndPackages(ACWNPCCharacter* NPC, const FCWSceneNPCSpec& Spec)
	{
		if (!NPC)
		{
			return;
		}
		if (Spec.TerritoryRule.bEnabled && NPC->TerritoryEscalation)
		{
			FCWTerritoryZoneRule Rule;
			Rule.ZoneID = Spec.TerritoryRule.ZoneID;
			Rule.ZoneCenter = Spec.TerritoryRule.ZoneCenter;
			Rule.ZoneRadius = Spec.TerritoryRule.ZoneRadius;
			Rule.GuardHomeAnchor = Spec.TerritoryRule.GuardHomeAnchor.IsNearlyZero()
				? Spec.Location
				: Spec.TerritoryRule.GuardHomeAnchor;
			Rule.LeashDistance = Spec.TerritoryRule.LeashDistance;
			if (!Spec.TerritoryRule.RequiredPassFactTag.IsNone())
			{
				Rule.RequiredPassFactTag = FGameplayTag::RequestGameplayTag(Spec.TerritoryRule.RequiredPassFactTag, false);
			}
			Rule.RequiredTruthOrBeliefKey = Spec.TerritoryRule.RequiredTruthOrBeliefKey;
			Rule.RequiredInventoryPassItemID = Spec.TerritoryRule.RequiredInventoryPassItemID;
			Rule.WarningGraceSeconds = Spec.TerritoryRule.WarningGraceSeconds;
			NPC->TerritoryEscalation->ConfigureTerritoryRule(Rule);
		}

		ACWAIController* AI = NPC->GetCWAIController();
		if (!AI)
		{
			return;
		}

		if (Spec.DefaultPackages.Num() == 0)
		{
			FCWAIPackage SentryPkg;
			SentryPkg.PackageName = FName(*FString::Printf(TEXT("Sentry_%s"), *Spec.NPCID.ToString()));
			SentryPkg.PackageType = ECWAIPackageType::Sentry;
			SentryPkg.Priority = 10;
			SentryPkg.AnchorLocation = Spec.Location;
			SentryPkg.AcceptanceRadius = 90.0f;
			AI->RegisterPackages({ SentryPkg });
			return;
		}

		TArray<FCWAIPackage> BasePackages;
		TArray<FCWAIPackage> ExtraDynamicPackages;
		for (const FCWContentAIPackageSpec& PkgSpec : Spec.DefaultPackages)
		{
			FCWAIPackage Pkg;
			Pkg.PackageName = PkgSpec.PackageName.IsNone()
				? FName(*FString::Printf(TEXT("%s_%s"), *PkgSpec.PackageType.ToString(), *Spec.NPCID.ToString()))
				: PkgSpec.PackageName;
			Pkg.PackageType = ParsePackageType(PkgSpec.PackageType);
			Pkg.Priority = PkgSpec.Priority;
			Pkg.AnchorLocation = PkgSpec.AnchorLocation.IsNearlyZero() ? Spec.Location : PkgSpec.AnchorLocation;
			Pkg.WanderRadius = PkgSpec.WanderRadius;
			Pkg.AcceptanceRadius = PkgSpec.AcceptanceRadius;
			Pkg.PatrolWaypoints = PkgSpec.PatrolWaypoints;
			Pkg.bUseScheduleWindow = PkgSpec.bUseScheduleWindow;
			Pkg.ScheduleStartHour = PkgSpec.ScheduleStartHour;
			Pkg.ScheduleEndHour = PkgSpec.ScheduleEndHour;
			Pkg.SmartObjectSearchRadius = PkgSpec.SmartObjectSearchRadius;
			Pkg.DwellTimeMin = PkgSpec.DwellTimeMin;
			Pkg.DwellTimeMax = PkgSpec.DwellTimeMax;
			Pkg.WorkGestureOverride = PkgSpec.WorkGestureOverride;
			Pkg.bLoopWorkGesture = PkgSpec.bLoopWorkGesture;
			if (!PkgSpec.DesiredSlotActionTag.IsNone())
			{
				Pkg.DesiredSlotActionTag = FGameplayTag::RequestGameplayTag(PkgSpec.DesiredSlotActionTag, false);
			}
			for (const TPair<FName, int32>& Mod : PkgSpec.TraitUtilityModifiers)
			{
				Pkg.TraitUtilityModifiers.Add(FGameplayTag::RequestGameplayTag(Mod.Key, false), Mod.Value);
			}
			for (const FString& BarkStr : PkgSpec.IdleBarks)
			{
				if (!BarkStr.IsEmpty())
				{
					Pkg.IdleBarks.Add(FText::FromString(BarkStr));
				}
			}
			if (BasePackages.Num() == 0) { BasePackages.Add(Pkg); }
			else { ExtraDynamicPackages.Add(Pkg); }
		}
		if (BasePackages.Num() > 0) { AI->RegisterPackages(BasePackages); }
		for (const FCWAIPackage& DynPkg : ExtraDynamicPackages) { AI->EnqueueDynamicPackage(DynPkg); }
	}
}

void UCWSceneSetupSubsystem::SetupTownSandbox(ACWGameModeBase* GM)
{
	// [P0-2] 遗留程序化城镇场景：先叠加内容包文案/派系/地标，再构建场景，
	// 使 HUD / 存档 / 交互文案同样来自「场景资产唯一来源」。
	if (GM)
	{
		if (UWorld* World = GetWorld())
		{
			if (UCWContentRegistrySubsystem* Registry = World->GetSubsystem<UCWContentRegistrySubsystem>())
			{
				FString OverlayError;
				if (UCWSceneDefinitionDataAsset* Overlay =
					UCWSceneDefinitionDataAsset::LoadFromJsonFile(GM, TEXT("Data/ContentPacks/TownSandbox.json"), OverlayError))
				{
					Registry->ApplyContentOverlay(Overlay);
				}
				else
				{
					UE_LOG(LogCW, Warning, TEXT("[SceneSetup] 城镇文案叠加包加载失败: %s"), *OverlayError);
				}
			}
		}
	}
	UCWTownSceneBuilder::BuildTownScene(GM);
}
void UCWSceneSetupSubsystem::SetupCombatArena(ACWGameModeBase* GM) { UCWArenaSceneBuilder::BuildArenaScene(GM); }

bool UCWSceneSetupSubsystem::SetupContentPackScene(ACWGameModeBase* GM, const FString& PackRelativePath)
{
	if (!GM || PackRelativePath.IsEmpty())
	{
		return false;
	}
	FString LoadError;
	UCWSceneDefinitionDataAsset* Definition = UCWSceneDefinitionDataAsset::LoadFromJsonFile(GM, PackRelativePath, LoadError);
	if (!Definition)
	{
		UE_LOG(LogCW, Error, TEXT("[SceneSetup] 内容包加载失败 (%s): %s"), *PackRelativePath, *LoadError);
		return false;
	}
	return SetupFromDefinition(GM, Definition);
}

bool UCWSceneSetupSubsystem::SetupFromDefinition(ACWGameModeBase* GM, const UCWSceneDefinitionDataAsset* Definition)
{
	if (!GM || !Definition)
	{
		return false;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	// 同一进程内切换内容包（如 step2 基准从黑河切到修道院）时，
	// 必须先清理上一包生成的 NPC / 交互物，否则旧 Actor 会残留在新场景中参与感知与任务结算。
	const FName NewPackID = Definition->PackID.IsNone() ? FName(*Definition->SceneName) : Definition->PackID;
	if (NewPackID != ActiveContentPackID)
	{
		ClearSpawnedContentPackActors();
		ActiveContentPackID = NewPackID;
	}

	// ---------------- 0. 登记内容包至运行期数据注册表 ----------------
	if (UCWContentRegistrySubsystem* Registry = World->GetSubsystem<UCWContentRegistrySubsystem>())
	{
		Registry->RegisterContentPack(Definition);
	}

	// 场景装配播种期暂停 StrategyService 事件响应：避免 QuestWeb 尚未初始化时
	// 因初始关系/信念写入而提前触发大批 RelatedQuests=[] 的 LLM 预烘焙与策略重规划。
	struct FScopedStrategySuppress
	{
		TWeakObjectPtr<UCWNPCStrategyService> Service;
		explicit FScopedStrategySuppress(UWorld* InWorld)
			: Service(InWorld ? InWorld->GetSubsystem<UCWNPCStrategyService>() : nullptr)
		{
			if (Service.IsValid())
			{
				Service->PushEventSuppression();
				Service->ClearAllDialogueCaches();
			}
			if (UCWQuestArbiterService* Arbiter = InWorld ? InWorld->GetSubsystem<UCWQuestArbiterService>() : nullptr)
			{
				Arbiter->ClearReplayCacheForNewSession();
			}
		}
		~FScopedStrategySuppress()
		{
			if (Service.IsValid()) { Service->PopEventSuppression(); }
		}
	};
	FScopedStrategySuppress ScopedStrategySuppress(World);

	// ---------------- 1. 世界状态复位与初始播种（全部经由单写者） ----------------
	if (GM->WorldSimulation)
	{
		GM->WorldSimulation->ResetWorldState();

		if (Definition->StartingCoins > 0)
		{
			FCWItemStack Coins(FName(TEXT("Item_PlayerCoins")), Definition->StartingCoins, false, FName(TEXT("Player")), 0.01f, 1);
			GM->WorldSimulation->AddItemStack(FName(TEXT("Player_Inventory")), Coins);
		}

		for (const TPair<FName, FString>& Truth : Definition->WorldTruthSeeds)
		{
			GM->WorldSimulation->SetWorldTruth(Truth.Key, Truth.Value);
		}

		for (const FCWContentFactionSpec& F : Definition->Factions)
		{
			if (!F.FactionID.IsNone() && F.InitialPlayerReputation != 0)
			{
				GM->WorldSimulation->ModifyFactionReputation(F.FactionID, F.InitialPlayerReputation);
			}
		}

		for (const FCWContentFactionRelationSeed& S : Definition->FactionMatrixSeeds)
		{
			if (!S.FactionA.IsNone() && !S.FactionB.IsNone() && S.Relation != 0)
			{
				GM->WorldSimulation->ModifyFactionRelation(S.FactionA, S.FactionB, S.Relation);
			}
		}

		for (const FCWContentZoneSpec& Z : Definition->Zones)
		{
			if (Z.ZoneID.IsNone()) { continue; }
			if (!Z.ControllingFactionID.IsNone()) { GM->WorldSimulation->SetZoneControl(Z.ZoneID, Z.ControllingFactionID); }
			if (!Z.AlertStateTag.IsNone()) { GM->WorldSimulation->SetZoneAlertState(Z.ZoneID, Z.AlertStateTag); }
			for (const TPair<FName, FString>& FlagPair : Z.ZoneFlags)
			{
				GM->WorldSimulation->SetZoneFlag(Z.ZoneID, FlagPair.Key, FlagPair.Value);
			}
		}
	}

	if (Definition->CrisisSeconds > 0.0f)
	{
		if (UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
		{
			Clock->StartCrisisCountdown(Definition->CrisisSeconds);
		}
	}

	// ---------------- 2. 兜底地面（关卡已有静态地面时不重复生成，避免 Z-Fighting） ----------------
	bool bHasFloor = false;
	// 注：本文件内的 TActorIterator 均为「构建/装配期一次性扫描（非运行时热路径）」，
	// 按 WP-09 分批迁移策略保留（批3），不在每帧 Tick 中执行。
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		AStaticMeshActor* SMA = *It;
		if (!SMA) { continue; }
		bool bMatchFloor = SMA->ActorHasTag(FName(TEXT("MinimalFloor")))
			|| SMA->ActorHasTag(FName(TEXT("ContentFloor")))
			|| SMA->GetName().Contains(TEXT("Floor"));
#if WITH_EDITOR
		if (!bMatchFloor)
		{
			bMatchFloor = SMA->GetActorLabel().Contains(TEXT("Floor"));
		}
#endif
		if (!bMatchFloor)
		{
			FVector BoundsOrigin, BoundsExtent;
			SMA->GetActorBounds(false, BoundsOrigin, BoundsExtent);
			if (BoundsOrigin.Z <= 10.0f && BoundsExtent.Z <= 60.0f && (BoundsExtent.X >= 400.0f || BoundsExtent.Y >= 400.0f))
			{
				bMatchFloor = true;
			}
		}
		if (bMatchFloor) { bHasFloor = true; break; }
	}
	if (!bHasFloor)
	{
		const UCWProjectSettings* MeshCfg = UCWProjectSettings::Get();
		if (UStaticMesh* CubeMesh = MeshCfg ? MeshCfg->ResolveWhiteboxMesh(ECWWhiteboxShape::Cube) : nullptr)
		{
			AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(Definition->GroundCenter, FRotator::ZeroRotator);
			if (Floor && Floor->GetStaticMeshComponent())
			{
				Floor->Tags.Add(FName(TEXT("ContentFloor")));
				Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				Floor->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
				Floor->GetStaticMeshComponent()->SetWorldScale3D(FVector(
					Definition->GroundExtent.X * 2.0f / 100.0f,
					Definition->GroundExtent.Y * 2.0f / 100.0f,
					0.5f));
				if (!Definition->FloorMaterialPath.IsEmpty())
				{
					const FSoftObjectPath FloorMatPath(Definition->FloorMaterialPath);
					UCWAssetStreamingSubsystem* Streaming = UCWAssetStreamingSubsystem::Get(World);
					UMaterialInterface* Mat = Cast<UMaterialInterface>(Streaming ? Streaming->ResolvePathWithTrackedFallback(FloorMatPath, TEXT("SceneSetup.FloorMat")) : FloorMatPath.TryLoad());
					if (Mat)
					{
						Floor->GetStaticMeshComponent()->SetMaterial(0, Mat);
					}
				}
			}
			if (Floor)
			{
				SpawnedContentPackActors.Add(Floor);
			}
		}
	}

	// ---------------- 3. 玩家落位 ----------------
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			Pawn->SetActorLocation(Definition->PlayerStartLocation, false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation(FRotator(0.0f, Definition->PlayerStartYaw, 0.0f));
		}
	}

	// ---------------- 4. NPC 装配（Find-Or-Spawn） ----------------
	auto BuildRuleSet = [](ACWNPCCharacter* NPC, const FCWSceneNPCSpec& Spec) -> UCWActionRuleSetDataAsset*
	{
		UCWActionRuleSetDataAsset* RuleSet = NewObject<UCWActionRuleSetDataAsset>(NPC);
		RuleSet->NPCID = Spec.NPCID;
		RuleSet->AllowedVerbs.Add(ECWTwoBeatActionType::None);
		if (const UEnum* VerbEnum = StaticEnum<ECWTwoBeatActionType>())
		{
			for (const FName& VerbName : Spec.AllowedVerbs)
			{
				const int64 EnumValue = VerbEnum->GetValueByNameString(VerbName.ToString());
				if (EnumValue != INDEX_NONE)
				{
					RuleSet->AllowedVerbs.AddUnique(static_cast<ECWTwoBeatActionType>(EnumValue));
				}
			}
		}
		RuleSet->ValidTargets = Spec.ValidTargets;
		RuleSet->AllowedIntents = Spec.AllowedIntents;
		RuleSet->AcceptableChipTags = Spec.AcceptableChipTags;
		RuleSet->ItemOrServiceCoinCost = Spec.ItemOrServiceCoinCost;
		return RuleSet;
	};

	for (const FCWSceneNPCSpec& Spec : Definition->NPCs)
	{
		if (Spec.NPCID.IsNone()) { continue; }

		ACWNPCCharacter* NPC = nullptr;
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if ((*It)->NPCID == Spec.NPCID) { NPC = *It; break; }
		}
		if (!NPC)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			NPC = World->SpawnActor<ACWNPCCharacter>(ACWNPCCharacter::StaticClass(), Spec.Location, FRotator(0.0f, Spec.Yaw, 0.0f), Params);
			if (NPC)
			{
				SpawnedContentPackActors.Add(NPC);
			}
		}
		if (!NPC)
		{
			UE_LOG(LogCW, Warning, TEXT("[SceneDef] NPC 生成失败: %s"), *Spec.NPCID.ToString());
			continue;
		}

		NPC->NPCID = Spec.NPCID;
		NPC->DisplayName = Spec.DisplayName;
		if (UCWSpatialRegistrySubsystem* Spatial = World->GetSubsystem<UCWSpatialRegistrySubsystem>())
		{
			Spatial->RegisterNPC(NPC);
		}
		NPC->RoleTags = Spec.RoleTags;
		NPC->Capabilities = Spec.Capabilities;
		NPC->bPreferDynamicDialogueContext = Spec.bPreferDynamicDialogueContext;
		NPC->VisualRolePieces = Spec.VisualRolePieces;
		if (Spec.bHasAvatarColor)
		{
			NPC->AvatarBaseColor = Spec.AvatarColor;
		}
		NPC->ActionRuleSet = BuildRuleSet(NPC, Spec);
		NPC->InitializeDialogue();
		NPC->ApplyVisualRolePieces();
		CWSceneSetupHelper::ApplyNPCStatsAndTraits(NPC, Spec);

		NPC->InitializePocketContainer();
		if (Spec.PocketItems.Num() > 0 && GM->WorldSimulation)
		{
			TArray<FCWItemStack> Stacks;
			for (const FCWSceneItemSpec& Item : Spec.PocketItems)
			{
				FCWItemStack Stack(Item.ItemID, Item.Count, Item.bStolen, Spec.NPCID, Item.UnitWeight, Item.UnitValue);
				Stack.bCanPlant = Item.bCanPlant;
				Stacks.Add(Stack);
			}
			GM->WorldSimulation->SetContainerStacks(NPC->GetPocketContainerID(), Stacks);
		}

		if (GM->WorldSimulation)
		{
			for (const TPair<FName, FString>& Belief : Spec.InitialBeliefs)
			{
				GM->WorldSimulation->SetIsolatedNPCBelief(Spec.NPCID, Belief.Key, Belief.Value, 1.0f, ECWBeliefSource::InitialKnowledge);
			}
			for (const TPair<FName, int32>& RelPair : Spec.InitialRelations)
			{
				GM->WorldSimulation->ModifyRelation(Spec.NPCID, RelPair.Key, RelPair.Value, true);
			}
		}

		CWSceneSetupHelper::ApplyNPCTerritoryAndPackages(NPC, Spec);
		if (Spec.HTNMethods.Num() > 0)
		{
			if (UCWNPCPlannerComponent* Planner = NPC->GetPlannerComponent())
			{
				Planner->RegisterHTNMethods(Spec.HTNMethods);
			}
		}
	}

	// ---------------- 5. 交互实体装配 ----------------
	auto FillStackArray = [](const TArray<FCWSceneItemSpec>& Specs, FName OwnerID) -> TArray<FCWItemStack>
	{
		TArray<FCWItemStack> Stacks;
		for (const FCWSceneItemSpec& Item : Specs)
		{
			FCWItemStack Stack(Item.ItemID, Item.Count, Item.bStolen, OwnerID, Item.UnitWeight, Item.UnitValue);
			Stack.bCanPlant = Item.bCanPlant;
			Stacks.Add(Stack);
		}
		return Stacks;
	};

	for (const FCWScenePropSpec& Spec : Definition->Props)
	{
		if (Spec.PropID.IsNone()) { continue; }

		ACWInteractableActor* Prop = nullptr;
		for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
		{
			if ((*It)->InteractableID == Spec.PropID) { Prop = *It; break; }
		}
		if (!Prop)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Prop = World->SpawnActor<ACWInteractableActor>(ACWInteractableActor::StaticClass(), Spec.Location, FRotator(0.0f, Spec.Yaw, 0.0f), Params);
			if (Prop)
			{
				SpawnedContentPackActors.Add(Prop);
			}
		}
		if (!Prop)
		{
			UE_LOG(LogCW, Warning, TEXT("[SceneDef] 交互物生成失败: %s"), *Spec.PropID.ToString());
			continue;
		}

		Prop->InteractableID = Spec.PropID;
		Prop->SetInteractableType(Spec.Type);
		if (UCWSpatialRegistrySubsystem* Spatial = World->GetSubsystem<UCWSpatialRegistrySubsystem>())
		{
			Spatial->RegisterInteractable(Prop);
		}
		Prop->DisplayName = Spec.DisplayName;
		if (!Spec.InteractVerb.IsEmpty()) { Prop->InteractVerb = Spec.InteractVerb; }
		Prop->bIsLocked = Spec.bIsLocked;
		Prop->RequiredKeyID = Spec.RequiredKeyID;
		Prop->bAllowLockpickItem = Spec.bAllowLockpickItem;
		Prop->bRequireStealthCrouch = Spec.bRequireStealthCrouch;

		if (!Spec.PrimaryItem.ItemID.IsNone())
		{
			Prop->ContainedItemID = Spec.PrimaryItem.ItemID;
			Prop->ContainedItemDisplayName = Spec.PrimaryItemDisplayName;
			Prop->ContainedItemCount = Spec.PrimaryItem.Count;
			Prop->ContainedItemWeight = Spec.PrimaryItem.UnitWeight;
			Prop->bContainedItemStolen = Spec.PrimaryItem.bStolen;
			Prop->ContainedItemOwnerID = Spec.OwnerID;
		}
		Prop->ExtraContainedItems = FillStackArray(Spec.ExtraItems, Spec.OwnerID);
		Prop->InspectionLeadText = Spec.InspectionLead;
		Prop->InvestigationPromptText = Spec.InvestigationPrompt;
		Prop->InvestigationResultText = Spec.InvestigationResult;
		Prop->InvestigationFactID = Spec.InvestigationFactID;
		Prop->InvestigationTruthKey = Spec.InvestigationTruthKey;
		Prop->PropTags = Spec.PropTags;
		Prop->MilestoneFactID = Spec.MilestoneFactID;
		Prop->MilestoneFactText = Spec.MilestoneFactText;
		Prop->OnOpenTruthKey = Spec.OnOpenTruthKey;
		Prop->OnDestroyTruthTemplate = Spec.OnDestroyTruthTemplate;
		Prop->BurnableItems = Spec.BurnableItems;
		Prop->DocumentTitle = Spec.DocumentTitle;
		Prop->DocumentFactID = Spec.DocumentFactID;
		if (!Spec.DocumentBody.IsEmpty())
		{
			Prop->DocumentContent = FText::FromString(Spec.DocumentBody);
		}

		if (Prop->SmartObjectComponent && Spec.SmartObjectSlots.Num() > 0 && Prop->SmartObjectComponent->WorkSlots.Num() == 0)
		{
			for (const FCWContentSmartObjectSlotSpec& Slot : Spec.SmartObjectSlots)
			{
				Prop->SmartObjectComponent->AddWorkSlot(
					Slot.SlotID,
					FGameplayTag::RequestGameplayTag(Slot.ActionTag, false),
					Slot.LocalOffset,
					Slot.LocalRotation,
					Slot.GestureName,
					Slot.bUseUpperBodySlot);
			}
		}
	}

	// ---------------- 6. 第三层动态任务网络中枢装配（取代旧 DeclarativeQuestSubsystem） ----------------
	if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
	{
		if (const UCWContentRegistrySubsystem* ContentReg = World->GetSubsystem<UCWContentRegistrySubsystem>())
		{
			QuestWeb->InitializeFromContentRegistry(ContentReg, GM->WorldSimulation);
		}
	}

	// ---------------- 7. 罗盘 POI 与开场提示 ----------------
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			HUD->ClearPOIs();
			if (Definition->CompassPOIs.Num() > 0)
			{
				for (const FCWContentCompassPOI& POI : Definition->CompassPOIs)
				{
					const FName POILabel = POI.DisplayName.IsEmpty() ? POI.POIID : FName(*POI.DisplayName);
					HUD->RegisterPOI(POILabel, POI.Location, POI.Color);
				}
			}
			else
			{
				for (const FCWSceneNPCSpec& Spec : Definition->NPCs)
				{
					HUD->RegisterPOI(FName(*Spec.DisplayName.ToString()), Spec.Location + FVector(0.f, 0.f, 50.f), FLinearColor(0.45f, 0.85f, 1.0f));
				}
			}
			HUD->ShowNotification(
				FString::Printf(TEXT("抵达 · %s"), *Definition->SceneName),
				FLinearColor(0.95f, 0.84f, 0.45f),
				3.5f);
		}
	}

	UE_LOG(LogCW, Display, TEXT("[SceneDef] 《%s》内容包装配完毕：NPC=%d，交互物=%d，起始银币=%d。"),
		*Definition->SceneName, Definition->NPCs.Num(), Definition->Props.Num(), Definition->StartingCoins);
	return true;
}

void UCWSceneSetupSubsystem::ClearSpawnedContentPackActors()
{
	for (const TWeakObjectPtr<AActor>& WeakActor : SpawnedContentPackActors)
	{
		AActor* Actor = WeakActor.Get();
		if (IsValid(Actor))
		{
			Actor->Destroy();
		}
	}
	SpawnedContentPackActors.Reset();
}
