// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWHUDStatusController.h"

#include "Camera/PlayerCameraManager.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWCombatTypes.h"
#include "Combat/CWTargetingComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWInteractionComponent.h"
#include "Inventory/CWItemActor.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "UI/CWHUDRootWidgetInternal.h"
#include "UI/CWUITheme.h"

namespace
{
	APlayerController* GetHUDPlayerController(const ACWHUD* HUD)
	{
		return HUD ? HUD->GetOwningPlayerController() : nullptr;
	}

	ACWCharacter* GetPlayerCharacter(const ACWHUD* HUD)
	{
		APlayerController* PC = GetHUDPlayerController(HUD);
		return PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	}

	FString FormatLifecycleLabel(ECWQuestLifecycle Lifecycle)
	{
		switch (Lifecycle)
		{
		case ECWQuestLifecycle::Resolved: return TEXT("已解决");
		case ECWQuestLifecycle::Failed: return TEXT("已失败");
		case ECWQuestLifecycle::Latent: return TEXT("未激活");
		default: return TEXT("进行中");
		}
	}

	FString FormatObjectiveState(ECWQuestObjectiveState State)
	{
		switch (State)
		{
		case ECWQuestObjectiveState::Invalidated: return TEXT("失效");
		case ECWQuestObjectiveState::Completed: return TEXT("完成");
		case ECWQuestObjectiveState::SkippedResolved: return TEXT("完成");
		default: return TEXT("进行中");
		}
	}
}

void UCWHUDStatusController::Refresh(
	ACWHUD* InHUD,
	float ViewW,
	float ViewH,
	float UIScale,
	bool bAdvanceLife)
{
	BoundHUD = InHUD;
	ViewModel = FCWHUDStatusViewModel();
	if (!BoundHUD)
	{
		return;
	}

	if (BoundHUD->Canvas)
	{
		ViewModel.FallbackViewSize = FVector2D(
			FMath::Max(1.0f, BoundHUD->Canvas->ClipX),
			FMath::Max(1.0f, BoundHUD->Canvas->ClipY));
	}

	const float DeltaSeconds = (BoundHUD->GetWorld()
		&& BoundHUD->GetWorld()->GetDeltaSeconds() > 0.0f)
		? BoundHUD->GetWorld()->GetDeltaSeconds()
		: 0.016f;

	BuildCompass(BoundHUD, ViewModel.Compass);
	ViewModel.Crosshair.bVisible = true;
	ViewModel.Crosshair.bUseTexture =
		BoundHUD->HasUIKitTexture(TEXT("UI_Crosshair_Reticle"));
	ViewModel.Crosshair.HitMarkerAlpha =
		FMath::Clamp(BoundHUD->GetHitMarkerTimer() / 0.25f, 0.0f, 1.0f);
	BoundHUD->TickCombatTarget(DeltaSeconds);
	BuildStealth(BoundHUD, ViewModel.Stealth);
	BuildPrompt(BoundHUD, ViewW, ViewH, UIScale, ViewModel.Prompt);
	BuildSituation(BoundHUD, ViewModel.Situation);
	BuildCombat(BoundHUD, DeltaSeconds, ViewModel.Combat);
	BuildEnemyBar(BoundHUD, ViewModel.EnemyBar);
	BuildLockOn(BoundHUD, ViewModel.LockOn);
	BuildFloatingDamages(
		BoundHUD, UIScale, DeltaSeconds, bAdvanceLife, ViewModel.FloatingDamages);
	BuildBarks(
		BoundHUD, ViewW, ViewH, UIScale, DeltaSeconds, bAdvanceLife, ViewModel.Barks);
	BuildNotifications(BoundHUD, DeltaSeconds, ViewModel.Notifications);
	ViewModel.bShowControlsHelp = BoundHUD->bShowControlsHelp;
}

void UCWHUDStatusController::BuildCompass(
	ACWHUD* HUD, FCWCompassSurfaceViewModel& OutModel) const
{
	struct FHeadingDef
	{
		FText Label;
		float Angle = 0.0f;
		bool bMajor = false;
		bool bIsNorth = false;
	};
	static const TCHAR* HeadingKeys[] = {
		TEXT("HUD.Compass.Dir.N"),  TEXT("HUD.Compass.Dir.NE"),
		TEXT("HUD.Compass.Dir.E"),  TEXT("HUD.Compass.Dir.SE"),
		TEXT("HUD.Compass.Dir.S"),  TEXT("HUD.Compass.Dir.SW"),
		TEXT("HUD.Compass.Dir.W"),  TEXT("HUD.Compass.Dir.NW")
	};
	static const TCHAR* HeadingFallbacks[] = {
		TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW")
	};
	// World convention for L_BlackRiverTrade: +Y = North, -Y = South, +X = East, -X = West
	// (Note: UE left-handed frame mirrors E/W turns relative to +X=North; HeadingAngles use NorthYawDeg - Offset per D2 Option A.)
	static const float BaseHeadingOffsets[] = { 0.0f, 45.0f, 90.0f, 135.0f, 180.0f, -135.0f, -90.0f, -45.0f };
	static const bool HeadingMajor[] = { true, false, true, false, true, false, true, false };

	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(HUD);
	static TWeakObjectPtr<const UCWContentRegistrySubsystem> CachedRegistry;
	static FName CachedPackID = NAME_None;
	static TArray<FHeadingDef> CachedHeadings;
	const FName CurrentPackID = Registry ? Registry->GetActivePackID() : NAME_None;
	if (CachedHeadings.Num() != 8 || CachedRegistry.Get() != Registry || CachedPackID != CurrentPackID)
	{
		const float NorthYawDeg = FCString::Atof(*UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Compass.NorthYawDeg")), TEXT("0")));
		const bool bClockwiseMirror = !FMath::IsNearlyZero(NorthYawDeg);
		CachedHeadings.Reset(8);
		for (int32 Index = 0; Index < 8; ++Index)
		{
			FHeadingDef Def;
			Def.Label = FText::FromString(UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(HeadingKeys[Index]), HeadingFallbacks[Index]));
			Def.Angle = FRotator::NormalizeAxis(bClockwiseMirror
				? (NorthYawDeg - BaseHeadingOffsets[Index])
				: (NorthYawDeg + BaseHeadingOffsets[Index]));
			Def.bMajor = HeadingMajor[Index];
			Def.bIsNorth = Index == 0;
			CachedHeadings.Add(Def);
		}
		CachedRegistry = Registry;
		CachedPackID = CurrentPackID;
	}

	APlayerController* PC = GetHUDPlayerController(HUD);
	const float CameraYaw = (PC && PC->PlayerCameraManager)
		? PC->PlayerCameraManager->GetCameraRotation().Yaw
		: 0.0f;
	const FVector PawnLocation = (PC && PC->GetPawn())
		? PC->GetPawn()->GetActorLocation()
		: FVector::ZeroVector;
	OutModel.CameraYaw = CameraYaw;
	OutModel.HalfFOV = FMath::Max(1.0f, HUD->CompassHalfFOV);

	OutModel.Headings.Reserve(CachedHeadings.Num());
	for (const FHeadingDef& Heading : CachedHeadings)
	{
		FCWCompassHeadingViewModel Item;
		Item.Label = Heading.Label;
		Item.Angle = Heading.Angle;
		Item.bMajor = Heading.bMajor;
		Item.bIsNorth = Heading.bIsNorth;
		OutModel.Headings.Add(Item);
	}

	for (const FCWCompassPOI& POI : HUD->TrackedPOIs)
	{
		const FVector ToPOI = POI.WorldLocation - PawnLocation;
		const float POIYaw = FRotationMatrix::MakeFromX(ToPOI).Rotator().Yaw;
		const float DeltaYaw = FRotator::NormalizeAxis(POIYaw - CameraYaw);
		if (FMath::Abs(DeltaYaw) > OutModel.HalfFOV)
		{
			continue;
		}
		FCWCompassMarkerViewModel Marker;
		Marker.Label = FText::FromString(FString::Printf(
			TEXT("▼ %s (%.0fm)"), *POI.Name.ToString(), ToPOI.Size() * 0.01f));
		Marker.Color = POI.MarkerColor;
		Marker.RelativeYaw = DeltaYaw;
		OutModel.Markers.Add(Marker);
	}
	OutModel.Markers.Sort([](
		const FCWCompassMarkerViewModel& A, const FCWCompassMarkerViewModel& B)
	{
		return A.RelativeYaw < B.RelativeYaw;
	});
}

void UCWHUDStatusController::BuildStealth(
	ACWHUD* HUD, FCWStealthSurfaceViewModel& OutModel) const
{
	ACWCharacter* PlayerChar = GetPlayerCharacter(HUD);
	if (!PlayerChar || !PlayerChar->IsInStealthMode())
	{
		return;
	}

	OutModel.bVisible = true;
	OutModel.IconAssetId = FName(TEXT("UI_Stealth_Hidden"));
	OutModel.LabelText = FText::FromString(TEXT("完全隐蔽 (HIDDEN)"));
	OutModel.FallbackText = FText::FromString(TEXT("[ · ] 完全隐蔽 (HIDDEN)"));
	OutModel.Color = CWUITheme::VitalAP;
	switch (PlayerChar->GetStealthState())
	{
	case ECWStealthState::Caution:
		OutModel.IconAssetId = FName(TEXT("UI_Stealth_Caution"));
		OutModel.LabelText = FText::FromString(TEXT("警觉察知 (CAUTION)"));
		OutModel.FallbackText = FText::FromString(TEXT("[ (·) ] 警觉察知 (CAUTION)"));
		OutModel.Color = CWUITheme::GoldTitle;
		break;
	case ECWStealthState::Detected:
		OutModel.IconAssetId = FName(TEXT("UI_Stealth_Detected"));
		OutModel.LabelText = FText::FromString(TEXT("已暴露 (DETECTED)"));
		OutModel.FallbackText = FText::FromString(TEXT("[ <·> ] 已暴露 (DETECTED)"));
		OutModel.Color = CWUITheme::VitalDanger;
		break;
	default:
		break;
	}
	OutModel.bShowIcon = HUD->HasUIKitTexture(OutModel.IconAssetId);
}

void UCWHUDStatusController::BuildPrompt(
	ACWHUD* HUD, float ViewW, float ViewH, float UIScale, FCWPromptSurfaceViewModel& OutModel)
{
	APlayerController* PC = GetHUDPlayerController(HUD);
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	UCWInteractionComponent* InteractComp = Pawn
		? Pawn->FindComponentByClass<UCWInteractionComponent>()
		: nullptr;
	const ACWCharacter* PlayerChar = Cast<ACWCharacter>(Pawn);
	if (!InteractComp || !PlayerChar || PlayerChar->IsDead())
	{
		return;
	}

	bool bShow = false;
	bool bShowSub = false;
	FVector Anchor = FVector::ZeroVector;
	float AnchorSize = 7.0f;
	FString Prompt;
	FLinearColor TextColor = CWUITheme::TextPrimary;
	FLinearColor BorderColor = CWUITheme::GoldTitle;
	FString SubText;
	FLinearColor SubColor = CWUITheme::VitalAP;

	if (InteractComp->FocusedNPC)
	{
		ACWNPCCharacter* NPC = InteractComp->FocusedNPC;
		const bool bDead = NPC->IsDead();
		int32 CorpseItemCount = 0;
		if (bDead)
		{
			if (UWorld* World = HUD->GetWorld())
			{
				if (ACWGameModeBase* GameMode = World->GetAuthGameMode<ACWGameModeBase>())
				{
					if (GameMode->WorldState)
					{
						const FName CorpseID = FName(*FString::Printf(
							TEXT("Corpse_%s"), *NPC->NPCID.ToString()));
						if (const FCWItemStackContainer* Container =
							GameMode->WorldState->FindContainer(CorpseID))
						{
							for (const FCWItemStack& Stack : Container->Stacks)
							{
								if (Stack.Count > 0)
								{
									++CorpseItemCount;
								}
							}
						}
					}
				}
			}
			if (CorpseItemCount > 0)
			{
				Prompt = FString::Printf(
					TEXT("[E] 搜刮 【%s】 (%d件)"), *NPC->DisplayName.ToString(), CorpseItemCount);
				TextColor = FLinearColor(1.0f, 0.88f, 0.35f, 1.0f);
				BorderColor = FLinearColor(1.0f, 0.82f, 0.2f, 0.88f);
			}
			else
			{
				Prompt = FString::Printf(TEXT("【%s】 [已搜刮一空]"), *NPC->DisplayName.ToString());
				TextColor = FLinearColor(0.65f, 0.65f, 0.65f, 0.9f);
				BorderColor = FLinearColor(0.4f, 0.4f, 0.4f, 0.6f);
			}
		}
		else
		{
			const bool bStealthBehind = PlayerChar->IsInStealthMode()
				&& InteractComp->IsBehindActor(NPC);
			if (bStealthBehind)
			{
				Prompt = FString::Printf(TEXT("[E] 潜行搜扒 / 栽赃 【%s】"), *NPC->DisplayName.ToString());
				TextColor = FLinearColor(1.0f, 0.75f, 0.2f, 1.0f);
				BorderColor = FLinearColor(1.0f, 0.65f, 0.1f, 0.92f);
				bool bWitnessed = false;
				if (UWorld* World = HUD->GetWorld())
				{
					if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
					{
						TArray<ACWNPCCharacter*> Watchers;
						Spatial->QueryNPCsInRadius(
							Pawn ? Pawn->GetActorLocation() : NPC->GetActorLocation(),
							1200.0f, Watchers, true);
						for (ACWNPCCharacter* Other : Watchers)
						{
							if (Other && Other != NPC && Other->CanSeeActor(Pawn))
							{
								bWitnessed = true;
								break;
							}
						}
					}
				}
				bShowSub = true;
				SubText = bWitnessed
					? TEXT("⚠ 旁人视线范围内 · 动手将被目击")
					: TEXT("✓ 视线盲区 · 可悄然窃取或塞物");
				SubColor = bWitnessed
					? FLinearColor(1.0f, 0.38f, 0.28f, 1.0f)
					: FLinearColor(0.38f, 0.95f, 0.56f, 1.0f);
			}
			else if (NPC->IsCombatActive() || NPC->CurrentBehaviorPackage == ECWNPCBehaviorPackage::Combat_Melee)
			{
				if (NPC->CombatComponent && NPC->CombatComponent->CurrentCombatState == ECWCombatActionState::PoiseBroken)
				{
					Prompt = TEXT("[X] 处决");
					TextColor = FLinearColor(1.0f, 0.86f, 0.16f, 1.0f);
					BorderColor = FLinearColor(1.0f, 0.78f, 0.12f, 0.95f);
				}
				else
				{
					return;
				}
			}
			else
			{
				Prompt = FString::Printf(TEXT("[E] 对话 【%s】"), *NPC->DisplayName.ToString());
				TextColor = FLinearColor(0.35f, 0.95f, 1.0f, 1.0f);
				BorderColor = FLinearColor(0.2f, 0.8f, 1.0f, 0.85f);
			}
		}
		bShow = true;
		Anchor = NPC->GetOverheadPromptLocation();
		AnchorSize = 7.0f;
	}
	else if (InteractComp->FocusedItem)
	{
		ACWItemActor* Item = InteractComp->FocusedItem;
		const FString Name = Item->DisplayName.IsEmpty()
			? Item->ItemUniqueId.ToString()
			: Item->DisplayName.ToString();
		Prompt = FString::Printf(TEXT("[E] 拾取 %s"), *Name);
		TextColor = FLinearColor(0.3f, 1.0f, 0.4f, 1.0f);
		BorderColor = TextColor;
		if (Item->bIsStolen)
		{
			Prompt += TEXT(" [盗窃]");
			TextColor = FLinearColor(1.0f, 0.30f, 0.30f, 1.0f);
			BorderColor = TextColor;
		}
		bShow = true;
		Anchor = Item->GetOverheadPromptLocation();
		AnchorSize = 6.0f;
	}
	else if (InteractComp->FocusedInteractable)
	{
		ACWInteractableActor* Interactable = InteractComp->FocusedInteractable;
		FLinearColor MainColor(0.35f, 0.95f, 1.0f, 1.0f);
		if (Interactable->InteractableType == ECWInteractableType::Chest
			|| Interactable->InteractableType == ECWInteractableType::Corpse)
		{
			MainColor = FLinearColor(1.0f, 0.85f, 0.25f, 1.0f);
		}
		else if (Interactable->IsGateLikeType())
		{
			MainColor = FLinearColor(0.35f, 1.0f, 0.55f, 1.0f);
		}
		Prompt = Interactable->GetFormattedPromptText();
		TextColor = MainColor;
		BorderColor = MainColor;
		bShow = true;
		Anchor = Interactable->GetOverheadPromptLocation();
		AnchorSize = 7.0f;
		if (Interactable->bContainedItemStolen && Interactable->IsContainerLikeType()
			&& !Interactable->bIsOpened)
		{
			bool bWitnessed = false;
			if (UWorld* World = HUD->GetWorld())
			{
				if (UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
				{
					TArray<ACWNPCCharacter*> Watchers;
					Spatial->QueryNPCsInRadius(
						Pawn ? Pawn->GetActorLocation() : Interactable->GetActorLocation(),
						1200.0f, Watchers, true);
					for (ACWNPCCharacter* Watcher : Watchers)
					{
						if (Watcher && Watcher->CanSeeActor(Pawn))
						{
							bWitnessed = true;
							break;
						}
					}
				}
			}
			bShowSub = true;
			SubText = bWitnessed
				? TEXT("⚠ 处于他人视线中 · 取物将触发窃案")
				: TEXT("✓ 视线盲区 · 可悄然查探取物");
			SubColor = bWitnessed
				? FLinearColor(1.0f, 0.38f, 0.28f, 1.0f)
				: FLinearColor(0.38f, 0.95f, 0.56f, 1.0f);
		}
	}

	if (!bShow)
	{
		return;
	}

	FVector2D ScreenPosition(ViewW * 0.5f, ViewH * 0.5f - 60.0f * UIScale);
	const bool bProjected = PC && CWHUDRootWidgetInternal::ProjectWorldToHUDCanvas(
		PC, Anchor, ScreenPosition);
	float X = bProjected ? ScreenPosition.X : ViewW * 0.5f;
	float Y = bProjected ? ScreenPosition.Y : ViewH * 0.5f - 40.0f * UIScale;
	X = FMath::Clamp(X, 200.0f * UIScale, ViewW - 200.0f * UIScale);
	Y = FMath::Clamp(Y, 80.0f * UIScale, ViewH - 30.0f * UIScale);

	OutModel.bVisible = true;
	OutModel.bProjected = bProjected;
	OutModel.AnchorSize = AnchorSize;
	OutModel.ScreenPosition = FVector2D(X, Y);
	OutModel.bKeycap = Prompt.StartsWith(TEXT("[E] "))
		&& HUD->HasUIKitTexture(TEXT("UI_Key_E"));
	OutModel.Text = FText::FromString(OutModel.bKeycap ? Prompt.Mid(4) : Prompt);
	OutModel.TextColor = TextColor;
	OutModel.BorderColor = BorderColor;
	OutModel.bShowSub = bShowSub;
	OutModel.SubText = FText::FromString(SubText);
	OutModel.SubTextColor = SubColor;
}

void UCWHUDStatusController::BuildSituation(
	ACWHUD* HUD, FCWHUDSituationViewModel& OutModel) const
{
	UWorld* World = HUD ? HUD->GetWorld() : nullptr;
	ACWGameModeBase* GameMode = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	FString MapName = World ? World->GetMapName() : TEXT("");
	if (World)
	{
		MapName.RemoveFromStart(World->StreamingLevelsPrefix);
	}
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	const bool bHasContentPack = Registry && Registry->HasLoadedContentPack();
	const bool bIsArena = MapName.Contains(TEXT("CombatArena"));
	const bool bIsMinimal = MapName.Contains(TEXT("MinimalSandbox"));
	UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);

	TArray<FCWHUDSituationLineViewModel> Lines;
	auto AddLine = [&Lines](const FString& Text, const FLinearColor& Color)
	{
		FCWHUDSituationLineViewModel Line;
		Line.Text = FText::FromString(Text);
		Line.Color = Color;
		Lines.Add(Line);
	};

	FString HeaderTitle;
	FString FooterHint = TEXT("[E] 交互 · [C] 潜行 · [K] 档案 · [I] 行囊");
	bool bUseQuestStrip = false;
	int32 QuestBlocks = 0;
	if (bHasContentPack && !bIsMinimal)
	{
		HeaderTitle = Registry->GetActiveSceneName();
		if (const UCWWorldClockSubsystem* Clock = World
			? World->GetSubsystem<UCWWorldClockSubsystem>() : nullptr)
		{
			if (Clock->IsCrisisActive() || Clock->IsCrisisExpired())
			{
				const int32 RemSec = FMath::CeilToInt(Clock->GetCrisisRemainingSeconds());
				HeaderTitle = Clock->IsCrisisExpired()
					? FString::Printf(TEXT("%s · 倒计时截止 (00:00)"), *Registry->GetActiveSceneName())
					: FString::Printf(TEXT("%s · 危机倒计时 %02d:%02d"),
						*Registry->GetActiveSceneName(), RemSec / 60, RemSec % 60);
			}
		}

		bool bEscaped = false;
		if (GameMode && GameMode->WorldState)
		{
			const FString ExitFact = Registry->GetMetadataString(FName(TEXT("ExitMilestoneFactID")));
			bEscaped = !ExitFact.IsEmpty()
				&& GameMode->WorldState->HasGlobalFact(FName(*ExitFact));
		}
		if (bEscaped)
		{
			AddLine(TEXT("★ 已突破封锁！达成核心撤离里程碑"), CWUITheme::VitalAP);
			AddLine(TEXT("可继续自由探索，或按 [Esc] 重新开始"), CWUITheme::TextSecondary);
			FooterHint = TEXT("[Esc] 重新开始 · [K] 档案 · [I] 行囊");
		}
		else if (QuestWeb && GameMode && GameMode->WorldState)
		{
			bUseQuestStrip = true;
			for (const FCWQuestRuntimeState& Quest : QuestWeb->GetAllQuestsSnapshot(GameMode->WorldState))
			{
				if (Quest.Lifecycle != ECWQuestLifecycle::Active && QuestBlocks > 0)
				{
					continue;
				}
				++QuestBlocks;
				if (QuestBlocks >= 2)
				{
					break;
				}
			}
		}
		else
		{
			AddLine(TEXT("当前局势：摸清各方线索并寻找突破手段"), CWUITheme::GoldTitle);
			AddLine(TEXT("记事：与在场人物交涉或勘验现场遗物"), CWUITheme::TextPrimary);
		}
	}
	else if (bIsArena)
	{
		HeaderTitle = TEXT("训练竞技场 · 类魂实战");
		AddLine(TEXT("纯净战斗测试场景：格挡 / 弹反 / 闪避 / 三段连招"), CWUITheme::TextPrimary);
		AddLine(TEXT("对手状态：敏捷环绕待战"), CWUITheme::CyanAccent);
		FooterHint = TEXT("[Q] 锁定对手 · [左键] 连击 · [F] 弹反");
	}
	else if (bIsMinimal)
	{
		HeaderTitle = TEXT("最小接入示例 · 数据驱动沙盒");
		AddLine(TEXT("装配来源：SceneDefs/MinimalSandbox.json"), CWUITheme::TextPrimary);
		FString GateStr = TEXT("库房门：需火漆印交涉，或取得库房钥匙");
		FLinearColor GateColor = CWUITheme::TextSecondary;
		if (GameMode && GameMode->WorldState)
		{
			const bool bGateOpened = GameMode->WorldState->IsWorldTruthTrue(
				FName(TEXT("Truth.GateUnlocked.Gate_Min_Storehouse")));
			const bool bHasKey = GameMode->WorldState->HasItem(
				FName(TEXT("Player_Inventory")), FName(TEXT("Item_Min_StoreKey")), 1);
			if (bGateOpened)
			{
				GateStr = TEXT("库房门：已放行");
				GateColor = CWUITheme::VitalAP;
			}
			else if (bHasKey)
			{
				GateStr = TEXT("库房门：已取得钥匙，可直接开启");
				GateColor = CWUITheme::CyanAccent;
			}
		}
		AddLine(GateStr, GateColor);
		FooterHint = TEXT("[E] 交互 / 交涉 · [C] 潜行 · [F8] 因果遥测");
	}
	else
	{
		HeaderTitle = UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Compass.TownTitle")), TEXT("Town Watch"));
		AddLine(UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Compass.Curfew")), TEXT("Movement restricted.")),
			CWUITheme::TextPrimary);
		FString HeldStr = UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Compass.NoPermit")), TEXT("Papers: no passage writ held"));
		FLinearColor HeldColor = CWUITheme::TextSecondary;
		if (GameMode && GameMode->WorldState)
		{
			if (const FCWItemStackContainer* Inventory =
				GameMode->WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
			{
				bool bHasPermit = false;
				bool bHasCandle = false;
				bool bHasDagger = false;
				for (const FCWItemStack& Stack : Inventory->Stacks)
				{
					if (Stack.ItemID == FName(TEXT("Item_PassagePermit"))) { bHasPermit = true; }
					if (Stack.ItemID == FName(TEXT("Item_Silver_Candlestick"))) { bHasCandle = true; }
					if (Stack.ItemID == FName(TEXT("Item_Bronze_Dagger"))) { bHasDagger = true; }
				}
				if (bHasPermit)
				{
					HeldStr = UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Compass.HeldPermit")), TEXT("Papers: magistrate writ"));
					HeldColor = CWUITheme::VitalAP;
				}
				else if (bHasCandle)
				{
					HeldStr = UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Compass.HeldCandle")), TEXT("Papers: lordship candlestick"));
					HeldColor = CWUITheme::GoldTitle;
				}
				else if (bHasDagger)
				{
					HeldStr = UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Compass.HeldDagger")), TEXT("Kit: bronze dagger"));
					HeldColor = CWUITheme::CyanAccent;
				}
			}
		}
		AddLine(HeldStr, HeldColor);
		FooterHint = TEXT("对准人物或物件按 [E] 交互 · [K] 档案 · [I] 行囊");
	}

	if (bUseQuestStrip && QuestWeb && GameMode && GameMode->WorldState)
	{
		const TArray<FCWQuestRuntimeState> AllQuests = QuestWeb->GetVisibleQuestsSnapshot(GameMode->WorldState);
		int32 ShownCount = 0;
		for (const FCWQuestRuntimeState& Quest : AllQuests)
		{
			if (Quest.Lifecycle != ECWQuestLifecycle::Active && ShownCount > 0)
			{
				continue;
			}
			const FString Title = QuestWeb->GetQuestTitle(Quest.QuestID);
			const FString LifeLabel = FormatLifecycleLabel(Quest.Lifecycle);
			const FLinearColor HeaderCol = Quest.Lifecycle == ECWQuestLifecycle::Resolved
				? CWUITheme::VitalAP : CWUITheme::GoldTitle;
			AddLine(FString::Printf(TEXT("◆ %s · %s"), *Title, *LifeLabel), HeaderCol);

			FString BestObj = QuestWeb->GetQuestCurrentObjectiveText(Quest);
			FString BestPrefix = Quest.Lifecycle == ECWQuestLifecycle::Resolved ? TEXT("✓ ") : TEXT("• ");
			FLinearColor ObjCol = Quest.Lifecycle == ECWQuestLifecycle::Resolved
				? CWUITheme::VitalAP : CWUITheme::CyanAccent;
			for (const FCWQuestObjectiveRecord& Obj : Quest.Objectives)
			{
				if (Obj.State == ECWQuestObjectiveState::Active
					|| Obj.State == ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
				{
					BestPrefix = Obj.bIsDynamic ? TEXT("★ [动态] ") : TEXT("• ");
					BestObj = Obj.LogSummary.ToString();
					ObjCol = Obj.bIsDynamic ? CWUITheme::GoldTitle : CWUITheme::CyanAccent;
					break;
				}
				if (Obj.State == ECWQuestObjectiveState::Invalidated)
				{
					BestPrefix = TEXT("! ");
					BestObj = FString::Printf(TEXT("%s (%s)"),
						*Obj.LogSummary.ToString(), *FormatObjectiveState(Obj.State));
					ObjCol = CWUITheme::VitalDanger;
				}
			}
			AddLine(BestPrefix + BestObj, ObjCol);
			++ShownCount;
			if (ShownCount >= 2)
			{
				break;
			}
		}
	}

	OutModel.Title = FText::FromString(HeaderTitle);
	OutModel.Footer = FText::FromString(FooterHint);
	OutModel.Lines = MoveTemp(Lines);
	OutModel.bShowPerceptionLegend = ACWNPCCharacter::IsGlobalPerceptionVisualizerEnabled();
}

void UCWHUDStatusController::BuildCombat(
	ACWHUD* HUD, float DeltaSeconds, FCWHUDCombatViewModel& OutModel) const
{
	ACWCharacter* PlayerChar = GetPlayerCharacter(HUD);
	if (!PlayerChar || !PlayerChar->SpecialStats)
	{
		return;
	}
	const UCWSpecialStatsComponent* Stats = PlayerChar->SpecialStats;
	float CurrentStamina = 100.0f;
	float MaxStamina = 100.0f;
	float CurrentPoise = 100.0f;
	float MaxPoise = 100.0f;
	ECWCombatActionState CombatState = ECWCombatActionState::Idle;
	if (PlayerChar->CombatComponent)
	{
		CurrentStamina = PlayerChar->CombatComponent->CurrentStamina;
		MaxStamina = PlayerChar->CombatComponent->MaxStamina;
		CurrentPoise = PlayerChar->CombatComponent->CurrentPoise;
		MaxPoise = PlayerChar->CombatComponent->MaxPoise;
		CombatState = PlayerChar->CombatComponent->CurrentCombatState;
	}
	const float Values[4] = {
		Stats->CurrentHealth, Stats->CurrentActionPoints, CurrentStamina, CurrentPoise
	};
	const float MaxValues[4] = {
		Stats->GetMaxHealth(), Stats->GetMaxActionPoints(), MaxStamina, MaxPoise
	};
	const FLinearColor Colors[4] = {
		CWUITheme::VitalHP, CWUITheme::VitalAP, CWUITheme::VitalStamina,
		(CurrentPoise <= 25.0f) ? CWUITheme::VitalDanger : CWUITheme::VitalCarry
	};
	const TCHAR* Labels[4] = { TEXT("生命"), TEXT("行动"), TEXT("精力"), TEXT("架势") };

	OutModel.bVisible = true;
	OutModel.Vitals.SetNum(4);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		FCWHUDCombatVitalViewModel& Vital = OutModel.Vitals[Index];
		Vital.Label = FText::FromString(Labels[Index]);
		Vital.Value = FText::FromString(FString::Printf(TEXT("%d / %d"),
			FMath::RoundToInt(Values[Index]), FMath::RoundToInt(MaxValues[Index])));
		Vital.Percent = FMath::Clamp(Values[Index] / FMath::Max(1.0f, MaxValues[Index]), 0.0f, 1.0f);
		Vital.bLow = Vital.Percent <= 0.25f;
		Vital.FillColor = Colors[Index];
	}

	FString StateBadge = TEXT("待命");
	FLinearColor StateColor(0.55f, 0.85f, 0.55f);
	switch (CombatState)
	{
	case ECWCombatActionState::Windup:
		StateBadge = TEXT("抬手蓄力"); StateColor = FLinearColor(1.0f, 0.78f, 0.22f); break;
	case ECWCombatActionState::ActiveDamage:
		StateBadge = TEXT("判定中"); StateColor = FLinearColor(1.0f, 0.28f, 0.24f); break;
	case ECWCombatActionState::Recovery:
		StateBadge = TEXT("收招"); StateColor = FLinearColor(0.76f, 0.76f, 0.45f); break;
	case ECWCombatActionState::Blocking:
		StateBadge = TEXT("格挡防御"); StateColor = FLinearColor(0.28f, 0.70f, 1.0f); break;
	case ECWCombatActionState::Parrying:
		StateBadge = TEXT("弹反窗口"); StateColor = FLinearColor(1.0f, 0.86f, 0.14f); break;
	case ECWCombatActionState::Dodge:
		StateBadge = TEXT("闪避无敌"); StateColor = FLinearColor(0.28f, 0.96f, 0.88f); break;
	case ECWCombatActionState::Staggered:
		StateBadge = TEXT("受击硬直"); StateColor = FLinearColor(0.95f, 0.45f, 0.45f); break;
	case ECWCombatActionState::PoiseBroken:
		StateBadge = TEXT("架势崩溃"); StateColor = FLinearColor(1.0f, 0.18f, 0.18f); break;
	case ECWCombatActionState::Deflected:
		StateBadge = TEXT("弹刀反冲"); StateColor = FLinearColor(1.0f, 0.52f, 0.18f); break;
	case ECWCombatActionState::Executing:
		StateBadge = TEXT("处决中"); StateColor = FLinearColor(1.0f, 0.84f, 0.18f); break;
	default:
		break;
	}
	OutModel.bShowState = CombatState != ECWCombatActionState::Idle;
	OutModel.StateText = FText::FromString(StateBadge);
	OutModel.StateColor = StateColor;
	if (HUD->HitMarkerTimer > 0.0f)
	{
		HUD->HitMarkerTimer -= DeltaSeconds;
	}
}

void UCWHUDStatusController::BuildEnemyBar(
	ACWHUD* HUD, FCWHUDEnemyBarViewModel& OutModel) const
{
	ACWCharacter* PlayerChar = GetPlayerCharacter(HUD);
	ACWNPCCharacter* TargetNPC = nullptr;
	if (PlayerChar && PlayerChar->TargetingComponent && PlayerChar->TargetingComponent->IsLockedOn())
	{
		TargetNPC = Cast<ACWNPCCharacter>(PlayerChar->TargetingComponent->GetLockedTarget());
	}
	if (!TargetNPC)
	{
		TargetNPC = HUD->GetLastCombatTarget();
	}
	if (!TargetNPC)
	{
		TargetNPC = HUD->CurrentDialogueNPC;
	}
	if (!TargetNPC && PlayerChar && PlayerChar->InteractionComponent)
	{
		TargetNPC = PlayerChar->InteractionComponent->FocusedNPC;
	}
	if (!TargetNPC || !TargetNPC->SpecialStats)
	{
		return;
	}
	const float HP = TargetNPC->SpecialStats->CurrentHealth;
	const float MaxHP = TargetNPC->SpecialStats->GetMaxHealth();
	OutModel.bVisible = true;
	OutModel.HealthPercent = FMath::Clamp(HP / FMath::Max(1.0f, MaxHP), 0.0f, 1.0f);
	OutModel.HealthColor = TargetNPC->IsDead()
		? FLinearColor(0.35f, 0.35f, 0.35f, 0.9f)
		: FLinearColor(0.9f, 0.25f, 0.2f, 0.9f);
	const FString Name = TargetNPC->DisplayName.IsEmpty()
		? TargetNPC->NPCID.ToString()
		: TargetNPC->DisplayName.ToString();
	OutModel.NameText = FText::FromString(FString::Printf(
		TEXT("%s [%d/%d]"), *Name, FMath::RoundToInt(HP), FMath::RoundToInt(MaxHP)));
	if (TargetNPC->CombatComponent)
	{
		OutModel.bHasPoise = true;
		OutModel.PoisePercent = FMath::Clamp(
			TargetNPC->CombatComponent->CurrentPoise
				/ FMath::Max(1.0f, TargetNPC->CombatComponent->MaxPoise),
			0.0f, 1.0f);
	}
}

void UCWHUDStatusController::BuildLockOn(
	ACWHUD* HUD, FCWHUDLockOnViewModel& OutModel) const
{
	APlayerController* PC = GetHUDPlayerController(HUD);
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!PlayerChar || !PlayerChar->TargetingComponent
		|| !PlayerChar->TargetingComponent->IsLockedOn())
	{
		return;
	}
	AActor* LockedActor = PlayerChar->TargetingComponent->GetLockedTarget();
	FVector2D ScreenPosition;
	if (!LockedActor || !CWHUDRootWidgetInternal::ProjectWorldToHUDCanvas(
		PC, LockedActor->GetActorLocation() + FVector(0.0f, 0.0f, 40.0f), ScreenPosition))
	{
		return;
	}
	OutModel.bVisible = true;
	OutModel.ScreenPosition = ScreenPosition;
}

void UCWHUDStatusController::BuildFloatingDamages(
	ACWHUD* HUD, float UIScale, float DeltaSeconds, bool bAdvanceLife,
	TArray<FCWHUDFloatingDamageViewModel>& OutModels)
{
	if (!bAdvanceLife)
	{
		return;
	}
	APlayerController* PC = GetHUDPlayerController(HUD);
	if (!PC)
	{
		return;
	}
	for (int32 Index = HUD->ActiveFloatingDamages.Num() - 1; Index >= 0; --Index)
	{
		FCWFloatingDamage& Damage = HUD->ActiveFloatingDamages[Index];
		Damage.RemainingLife -= DeltaSeconds;
		if (Damage.RemainingLife <= 0.0f)
		{
			HUD->ActiveFloatingDamages.RemoveAt(Index);
		}
	}
	for (int32 Index = HUD->ActiveFloatingDamages.Num() - 1;
		Index >= 0 && OutModels.Num() < 8; --Index)
	{
		const FCWFloatingDamage& Damage = HUD->ActiveFloatingDamages[Index];
		const float MaxLife = Damage.bHasCustomStyle && Damage.bCritical ? 1.15f : (Damage.bHasCustomStyle ? 0.95f : 0.9f);
		const float Elapsed = FMath::Max(0.0f, MaxLife - Damage.RemainingLife);
		FVector2D ScreenLoc;
		if (!CWHUDRootWidgetInternal::ProjectWorldToHUDCanvas(
			PC, Damage.WorldLocation + FVector(0.0f, 0.0f, Elapsed * 52.0f), ScreenLoc))
		{
			continue;
		}
		ScreenLoc.X += Damage.HorizontalOffset * UIScale;
		FCWHUDFloatingDamageViewModel Item;
		Item.bCritical = Damage.bCritical;
		if (Damage.bHasCustomStyle)
		{
			Item.Text = FText::FromString(Damage.CustomLabel);
			Item.Color = Damage.CustomColor;
		}
		else
		{
			Item.Text = FText::FromString(Damage.bCritical
				? FString::Printf(TEXT("-%d 暴击!"), FMath::RoundToInt(Damage.Damage))
				: FString::Printf(TEXT("-%d"), FMath::RoundToInt(Damage.Damage)));
			Item.Color = Damage.bCritical
				? FLinearColor(1.0f, 0.85f, 0.1f, 1.0f)
				: FLinearColor(1.0f, 0.25f, 0.25f, 1.0f);
		}
		Item.Opacity = FMath::Clamp(Damage.RemainingLife / 0.4f, 0.0f, 1.0f);
		Item.ScreenPosition = ScreenLoc;
		OutModels.Add(Item);
	}
}

void UCWHUDStatusController::BuildBarks(
	ACWHUD* HUD, float ViewW, float ViewH, float UIScale, float DeltaSeconds,
	bool bAdvanceLife, TArray<FCWHUDBarkPlacementViewModel>& OutModels)
{
	for (int32 Index = HUD->ActiveOverheadBarks.Num() - 1; Index >= 0; --Index)
	{
		FCWOverheadBark& Bark = HUD->ActiveOverheadBarks[Index];
		if (bAdvanceLife)
		{
			Bark.RemainingTime -= DeltaSeconds;
		}
		if (Bark.RemainingTime <= 0.0f || !Bark.SpeakerActor.IsValid())
		{
			HUD->ActiveOverheadBarks.RemoveAt(Index);
		}
	}
	if (!bAdvanceLife)
	{
		return;
	}
	APlayerController* PC = GetHUDPlayerController(HUD);
	if (!PC)
	{
		return;
	}
	const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn());
	const AActor* FocusedNPC = (PlayerChar && PlayerChar->InteractionComponent)
		? static_cast<const AActor*>(PlayerChar->InteractionComponent->FocusedNPC)
		: nullptr;
	const FVector ViewOrigin = PC->PlayerCameraManager
		? PC->PlayerCameraManager->GetCameraLocation()
		: (PlayerChar ? PlayerChar->GetActorLocation() : FVector::ZeroVector);

	TArray<FVector2D> PlacedPositions;
	const int32 PoolCapacity = 6;
	for (int32 Index = HUD->ActiveOverheadBarks.Num() - 1;
		Index >= 0 && OutModels.Num() < PoolCapacity; --Index)
	{
		const FCWOverheadBark& Bark = HUD->ActiveOverheadBarks[Index];
		AActor* Speaker = Bark.SpeakerActor.Get();
		if (!Speaker || FVector::DistSquared(ViewOrigin, Speaker->GetActorLocation())
			> FMath::Square(2600.0f))
		{
			continue;
		}
		FVector Anchor = Speaker->GetActorLocation() + FVector(0.0f, 0.0f, 108.0f);
		if (const ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(Speaker))
		{
			const USkeletalMeshComponent* SkelMesh = NPC->GetMesh();
			if (SkelMesh && SkelMesh->DoesSocketExist(TEXT("head")))
			{
				Anchor = SkelMesh->GetSocketLocation(TEXT("head")) + FVector(0.0f, 0.0f, 24.0f);
			}
			else if (const UCapsuleComponent* Capsule = NPC->GetCapsuleComponent())
			{
				Anchor = NPC->GetActorLocation()
					+ FVector(0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight() + 22.0f);
			}
			else
			{
				Anchor = NPC->GetOverheadPromptLocation();
			}
		}
		FVector2D ScreenPos = FVector2D::ZeroVector;
		if (!CWHUDRootWidgetInternal::ProjectWorldToHUDCanvas(PC, Anchor, ScreenPos)
			|| ScreenPos.X < -60.0f || ScreenPos.X > ViewW + 60.0f
			|| ScreenPos.Y < 40.0f || ScreenPos.Y > ViewH + 40.0f)
		{
			continue;
		}
		const float FocusAvoidY = FocusedNPC == Speaker ? 30.0f * UIScale : 0.0f;
		float X = FMath::Clamp(ScreenPos.X, 150.0f * UIScale, ViewW - 150.0f * UIScale);
		float Y = FMath::Clamp(
			ScreenPos.Y - FocusAvoidY, 90.0f * UIScale, ViewH - 60.0f * UIScale);
		for (const FVector2D& Prev : PlacedPositions)
		{
			if (FMath::Abs(X - Prev.X) < 220.0f * UIScale
				&& FMath::Abs(Y - Prev.Y) < 68.0f * UIScale)
			{
				Y = FMath::Max(85.0f * UIScale, Prev.Y - 72.0f * UIScale);
			}
		}
		PlacedPositions.Add(FVector2D(X, Y));

		const float Elapsed = FMath::Max(0.0f, Bark.TotalDuration - Bark.RemainingTime);
		const float FadeIn = FMath::Clamp(Elapsed / 0.18f, 0.0f, 1.0f);
		const float FadeOut = FMath::Clamp(Bark.RemainingTime / 0.45f, 0.0f, 1.0f);
		const float Alpha = FMath::Min(FadeIn, FadeOut);
		FCWHUDBarkPlacementViewModel Item;
		Item.Presentation.Speaker = FText::FromString(Bark.SpeakerName);
		Item.Presentation.Message = FText::FromString(Bark.Message);
		Item.Presentation.AccentColor = Bark.AccentColor;
		Item.Presentation.Opacity = Alpha;
		Item.Presentation.UIScale = UIScale;
		Item.Presentation.MaxWidth = FMath::Clamp(270.0f * UIScale, 200.0f, ViewW * 0.34f);
		Item.Position = FVector2D(X, Y - 10.0f * UIScale);
		OutModels.Add(Item);
	}
}

void UCWHUDStatusController::BuildNotifications(
	ACWHUD* HUD, float DeltaSeconds, TArray<FCWHUDNotificationViewModel>& OutModels)
{
	for (int32 Index = HUD->ActiveNotifications.Num() - 1; Index >= 0; --Index)
	{
		FCWHUDNotification& Notification = HUD->ActiveNotifications[Index];
		Notification.RemainingTime -= DeltaSeconds;
		if (Notification.RemainingTime <= 0.0f)
		{
			HUD->ActiveNotifications.RemoveAt(Index);
		}
	}
	for (int32 Index = HUD->ActiveNotifications.Num() - 1;
		Index >= 0 && OutModels.Num() < 4; --Index)
	{
		const FCWHUDNotification& Notification = HUD->ActiveNotifications[Index];
		FCWHUDNotificationViewModel Item;
		Item.Text = FText::FromString(Notification.Message);
		Item.Color = Notification.Color;
		Item.Opacity = FMath::Clamp(Notification.RemainingTime / 0.4f, 0.0f, 1.0f);
		OutModels.Add(Item);
	}
}
