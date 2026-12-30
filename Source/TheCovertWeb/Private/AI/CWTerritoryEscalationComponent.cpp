// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWTerritoryEscalationComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWAIPackageTypes.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/CWInteractableActor.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"

namespace
{
	static const FName TerritoryEscortPackageName(TEXT("Dynamic_TerritoryEscort"));
}

UCWTerritoryEscalationComponent::UCWTerritoryEscalationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = 0.2f;
}

ACWNPCCharacter* UCWTerritoryEscalationComponent::GetOwnerNPC() const
{
	return Cast<ACWNPCCharacter>(GetOwner());
}

void UCWTerritoryEscalationComponent::ConfigureTerritoryRule(const FCWTerritoryZoneRule& InRule)
{
	TerritoryRule = InRule;
	bHasRestrictedTerritory = !InRule.ZoneID.IsNone() && InRule.ZoneRadius > 10.0f;
	CurrentStage = ECWTerritoryEscalationStage::None;
	TrespassElapsedSeconds = 0.0f;
	SetComponentTickEnabled(bHasRestrictedTerritory);
}

void UCWTerritoryEscalationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bHasRestrictedTerritory)
	{
		EvaluateTerritory(DeltaTime);
	}
}

bool UCWTerritoryEscalationComponent::DoesIntruderHoldValidPass(const ACWCharacter* PlayerChar) const
{
	if (!PlayerChar)
	{
		return true;
	}
	const UWorld* World = GetWorld();
	const ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* State = GM ? GM->WorldState : nullptr;
	if (!State)
	{
		return false;
	}

	if (!TerritoryRule.RequiredInventoryPassItemID.IsNone() &&
		State->HasItem(FName(TEXT("Player_Inventory")), TerritoryRule.RequiredInventoryPassItemID, 1))
	{
		return true;
	}

	for (const FName& ExtraPassID : TerritoryRule.AdditionalPassItemIDs)
	{
		if (!ExtraPassID.IsNone() && State->HasItem(FName(TEXT("Player_Inventory")), ExtraPassID, 1))
		{
			return true;
		}
	}

	if (!TerritoryRule.RequiredTruthOrBeliefKey.IsNone())
	{
		const FString TruthVal = State->GetWorldTruth(TerritoryRule.RequiredTruthOrBeliefKey);
		FString BeliefVal;
		const ACWNPCCharacter* OwnerNPC = GetOwnerNPC();
		const bool bHasBelief = OwnerNPC && State->GetNPCBelief(OwnerNPC->NPCID, TerritoryRule.RequiredTruthOrBeliefKey, BeliefVal);
		if (TruthVal.Equals(TEXT("true"), ESearchCase::IgnoreCase) ||
			(bHasBelief && BeliefVal.Equals(TEXT("true"), ESearchCase::IgnoreCase)))
		{
			return true;
		}
	}

	if (TerritoryRule.RequiredPassFactTag.IsValid())
	{
		for (const auto& Pair : State->GetGlobalFacts())
		{
			if (Pair.Value.AtomicTuple.ActionOrEffectTag == TerritoryRule.RequiredPassFactTag ||
				Pair.Value.NativeFuncTags.HasTag(TerritoryRule.RequiredPassFactTag))
			{
				return true;
			}
		}
	}

	// 若该禁区关联的门禁（吊桥铁闸 / 暗渡水门等）已被合法打开，则放行（避免凭证被消耗后在同一道已开门内重复触发缉拿）
	if (World && TerritoryRule.ZoneRadius > 10.0f)
	{
		const float GateCheckRadiusSq = FMath::Square(TerritoryRule.ZoneRadius + 750.0f);
		for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
		{
			ACWInteractableActor* Prop = *It;
			if (Prop && Prop->IsGateLikeType() && Prop->bIsOpened &&
				FVector::DistSquared2D(Prop->GetActorLocation(), TerritoryRule.ZoneCenter) <= GateCheckRadiusSq)
			{
				return true;
			}
		}
	}
	return false;
}

void UCWTerritoryEscalationComponent::EvaluateTerritory(float DeltaTime)
{
	ACWNPCCharacter* OwnerNPC = GetOwnerNPC();
	UWorld* World = GetWorld();
	if (!OwnerNPC || OwnerNPC->IsDead() || !World || !bHasRestrictedTerritory)
	{
		return;
	}

	ACWAIController* AI = OwnerNPC->GetCWAIController();
	if (!AI || AI->GetAlertLevel() == ECWAlertLevel::Hostile)
	{
		return;
	}

	ACWCharacter* PlayerChar = Cast<ACWCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
	if (!PlayerChar || PlayerChar->IsDead())
	{
		if (CurrentStage != ECWTerritoryEscalationStage::None)
		{
			TransitionStage(ECWTerritoryEscalationStage::None, nullptr);
		}
		return;
	}

	// 廉价 2D 平方距离早退：远在禁区外时直接跳过全表凭证查询与视线检测
	const float OuterRadius = TerritoryRule.ZoneRadius + 220.0f;
	const float DistSqToZone = FVector::DistSquared2D(PlayerChar->GetActorLocation(), TerritoryRule.ZoneCenter);
	const bool bInsideRestricted = (DistSqToZone <= FMath::Square(TerritoryRule.ZoneRadius));
	const bool bInOuterPerimeter = (DistSqToZone <= FMath::Square(OuterRadius));
	if (!bInsideRestricted && !bInOuterPerimeter)
	{
		if (CurrentStage != ECWTerritoryEscalationStage::None)
		{
			TransitionStage(ECWTerritoryEscalationStage::None, PlayerChar);
		}
		return;
	}

	if (DoesIntruderHoldValidPass(PlayerChar))
	{
		if (CurrentStage != ECWTerritoryEscalationStage::None)
		{
			TransitionStage(ECWTerritoryEscalationStage::None, PlayerChar);
		}
		return;
	}

	// 玩家处于对话、货箱查验、背包、日志等模态界面时暂停越界计时；若正与本守卫合法对话则重置警戒
	if (APlayerController* PC = Cast<APlayerController>(PlayerChar->GetController()))
	{
		if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
		{
			if (HUD->IsAnyModalOpen())
			{
				bWasModalPaused = true;
				if (HUD->CurrentDialogueNPC == OwnerNPC)
				{
					TrespassElapsedSeconds = 0.0f;
					if (CurrentStage != ECWTerritoryEscalationStage::None)
					{
						TransitionStage(ECWTerritoryEscalationStage::None, PlayerChar);
					}
				}
				return;
			}
			if (bWasModalPaused)
			{
				bWasModalPaused = false;
				PostModalGraceSeconds = 3.0f;
			}
		}
	}

	if (PostModalGraceSeconds > 0.0f)
	{
		PostModalGraceSeconds = FMath::Max(0.0f, PostModalGraceSeconds - DeltaTime);
		return;
	}

	// 合法玩家持有面向本守卫的活跃任务凭证/证物时，最高维持 CautionWatch 而不升级抓捕
	bool bHasQuestAudienceItem = false;
	if (!PlayerChar->IsInStealthMode())
	{
		const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
		const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
		const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
		const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
		if (WS && QuestWeb && Reg && WS->GetBounty(FName(TEXT("Player"))) <= 0)
		{
			const TArray<FCWDynamicInteractionHook> Hooks = QuestWeb->CollectActiveHooksForTarget(OwnerNPC->NPCID, WS, Reg);
			for (const FCWDynamicInteractionHook& Hook : Hooks)
			{
				if (!Hook.RequiredItemOrFactID.IsNone() &&
					WS->HasItem(FName(TEXT("Player_Inventory")), Hook.RequiredItemOrFactID, 1))
				{
					bHasQuestAudienceItem = true;
					break;
				}
			}
		}
	}

	// 玩家处于潜行未暴露状态下给予温和容错，直到直接被视线捕捉
	const bool bPerceivesPlayer = OwnerNPC->PerceptionComponent &&
		OwnerNPC->PerceptionComponent->CanSeeActor(PlayerChar, TerritoryRule.LeashDistance + 250.0f, 150.0f);

	if (!bInsideRestricted && bInOuterPerimeter)
	{
		if (bPerceivesPlayer && CurrentStage == ECWTerritoryEscalationStage::None)
		{
			TransitionStage(ECWTerritoryEscalationStage::CautionWatch, PlayerChar);
		}
		else if (!bPerceivesPlayer || CurrentStage != ECWTerritoryEscalationStage::CautionWatch)
		{
			// 玩家已退回外围缓冲带（非警戒注视阶段或已脱离视线），按滞回速率逐步消退
			TrespassElapsedSeconds = FMath::Max(0.0f, TrespassElapsedSeconds - DeltaTime);
			if (TrespassElapsedSeconds <= 0.01f && CurrentStage != ECWTerritoryEscalationStage::None)
			{
				TransitionStage(ECWTerritoryEscalationStage::None, PlayerChar);
			}
		}
		return;
	}

	// 已踏入内部禁区且被守卫看见
	if (!bPerceivesPlayer && PlayerChar->IsInStealthMode())
	{
		return;
	}

	if (bHasQuestAudienceItem)
	{
		if (bPerceivesPlayer && CurrentStage == ECWTerritoryEscalationStage::None)
		{
			TransitionStage(ECWTerritoryEscalationStage::CautionWatch, PlayerChar);
		}
		return;
	}

	TrespassElapsedSeconds += DeltaTime;
	const float HalfGrace = FMath::Max(4.0f, TerritoryRule.WarningGraceSeconds * 0.5f);

	if (TrespassElapsedSeconds >= TerritoryRule.WarningGraceSeconds)
	{
		TransitionStage(ECWTerritoryEscalationStage::HostileArrest, PlayerChar);
	}
	else if (TrespassElapsedSeconds >= HalfGrace)
	{
		if (CurrentStage != ECWTerritoryEscalationStage::EscortIntercept)
		{
			TransitionStage(ECWTerritoryEscalationStage::EscortIntercept, PlayerChar);
		}
	}
	else
	{
		if (CurrentStage != ECWTerritoryEscalationStage::VerbalAndGestureWarning)
		{
			TransitionStage(ECWTerritoryEscalationStage::VerbalAndGestureWarning, PlayerChar);
		}
	}
}

void UCWTerritoryEscalationComponent::TransitionStage(ECWTerritoryEscalationStage NewStage, ACWCharacter* PlayerChar)
{
	if (CurrentStage == NewStage)
	{
		return;
	}
	const ECWTerritoryEscalationStage OldStage = CurrentStage;
	CurrentStage = NewStage;

	ACWNPCCharacter* OwnerNPC = GetOwnerNPC();
	ACWAIController* AI = OwnerNPC ? OwnerNPC->GetCWAIController() : nullptr;

	if (NewStage == ECWTerritoryEscalationStage::None)
	{
		TrespassElapsedSeconds = 0.0f;
		if (PlayerChar && OldStage >= ECWTerritoryEscalationStage::VerbalAndGestureWarning && AI)
		{
			AI->EmitBark(FText::FromString(TEXT("算你识相，快回到外围去。")));
		}
		DisengageEscort();
	}
	else if (NewStage == ECWTerritoryEscalationStage::CautionWatch)
	{
		if (OwnerNPC && OwnerNPC->SmartObject)
		{
			OwnerNPC->SmartObject->AddAlertImpulse(25.0f);
		}
		if (AI)
		{
			AI->EmitBark(FText::FromString(TEXT("闲人止步——里面没有你的事。")));
		}
	}
	else if (NewStage == ECWTerritoryEscalationStage::VerbalAndGestureWarning)
	{
		if (OwnerNPC)
		{
			OwnerNPC->PlayGesture(FName(TEXT("Dismissing_Gesture")), 1.05f, true);
		}
		if (AI)
		{
			FCWAIPackage EscortPkg;
			EscortPkg.PackageName = TerritoryEscortPackageName;
			EscortPkg.PackageType = ECWAIPackageType::TerritoryEscort;
			EscortPkg.Priority = 68;
			EscortPkg.MovementSpeed = 195.0f;
			EscortPkg.AcceptanceRadius = 185.0f;
			EscortPkg.WanderRadius = TerritoryRule.LeashDistance;
			EscortPkg.AnchorLocation = TerritoryRule.GuardHomeAnchor.IsNearlyZero()
				? TerritoryRule.ZoneCenter
				: TerritoryRule.GuardHomeAnchor;
			EscortPkg.WorkGestureOverride = FName(TEXT("Dismissing_Gesture"));
			EscortPkg.ActivationBark = FText::FromString(TEXT("禁区重地！立刻退回去，最后警告！"));
			AI->EnqueueDynamicPackage(EscortPkg);
		}
		if (PlayerChar)
		{
			if (APlayerController* PC = Cast<APlayerController>(PlayerChar->GetController()))
			{
				if (ACWHUD* HUD = Cast<ACWHUD>(PC->GetHUD()))
				{
					HUD->ShowNotification(TEXT("【禁区警告】你已进入受限区域，请立刻退离！"), FLinearColor(1.0f, 0.78f, 0.2f), 3.5f);
				}
			}
		}
	}
	else if (NewStage == ECWTerritoryEscalationStage::EscortIntercept)
	{
		if (OwnerNPC)
		{
			OwnerNPC->PlayGesture(FName(TEXT("Standing_Arguing")), 1.10f, true);
		}
		if (AI)
		{
			FCWAIPackage EscortPkg;
			EscortPkg.PackageName = TerritoryEscortPackageName;
			EscortPkg.PackageType = ECWAIPackageType::TerritoryEscort;
			EscortPkg.Priority = 68;
			EscortPkg.MovementSpeed = 235.0f;
			EscortPkg.AcceptanceRadius = 135.0f;
			EscortPkg.WanderRadius = TerritoryRule.LeashDistance;
			EscortPkg.AnchorLocation = TerritoryRule.GuardHomeAnchor.IsNearlyZero()
				? TerritoryRule.ZoneCenter
				: TerritoryRule.GuardHomeAnchor;
			EscortPkg.WorkGestureOverride = FName(TEXT("Pointing_Gesture"));
			EscortPkg.ActivationBark = FText::FromString(TEXT("敬酒不吃？再前进一步我就当场拿人！"));
			AI->EnqueueDynamicPackage(EscortPkg);
		}
	}
	else if (NewStage == ECWTerritoryEscalationStage::HostileArrest)
	{
		DisengageEscort();
		bool bIsProtectedOfficialTurf = true;
		if (UWorld* World = GetWorld())
		{
			const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
			if (OwnerNPC && CReg)
			{
				const FCWContentFactionSpec* OwnerFaction = CReg->FindFactionOfEntity(OwnerNPC->NPCID);
				const bool bIsAuthority = CReg->IsAuthorityRole(FName(TEXT("Role.Authority"))) && OwnerNPC->RoleTags.Contains(FName(TEXT("Role.Authority")));
				bIsProtectedOfficialTurf = (OwnerFaction && OwnerFaction->bProtectedClass) || bIsAuthority;
			}
			if (bIsProtectedOfficialTurf)
			{
				if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
				{
					if (GM->WorldSimulation)
					{
						const double NowSec = World->GetTimeSeconds();
						static constexpr double TrespassBountyCooldownSec = 30.0;
						if (NowSec - LastTrespassBountyWorldTime >= TrespassBountyCooldownSec)
						{
							LastTrespassBountyWorldTime = NowSec;
							GM->WorldSimulation->AddBounty(FName(TEXT("Player")), 25);
							GM->WorldSimulation->EmitEvent(
								FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Crime.Trespass")), false),
								FName(TEXT("Player")),
								TerritoryRule.ZoneID,
								TEXT("{\"Reason\":\"TerritoryTrespassEscalation\"}"));
						}
					}
				}
			}
			else if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>(); GM && GM->WorldSimulation && OwnerNPC)
			{
				// 非保护帮派私地：绝不污染官府全局通缉，仅在本帮派内部降好感并警告驱离
				const double NowSec = World->GetTimeSeconds();
				static constexpr double GangWarnCooldownSec = 30.0;
				if (NowSec - LastTrespassBountyWorldTime >= GangWarnCooldownSec)
				{
					LastTrespassBountyWorldTime = NowSec;
					GM->WorldSimulation->ModifyRelation(OwnerNPC->NPCID, FName(TEXT("Player")), -10, false);
				}
			}
		}
		if (AI)
		{
			if (PlayerChar && !PlayerChar->IsDead())
			{
				APlayerController* PC = Cast<APlayerController>(PlayerChar->GetController());
				ACWHUD* HUD = PC ? Cast<ACWHUD>(PC->GetHUD()) : nullptr;
				const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
				static constexpr double TrespassBountyCooldownSec = 30.0;
				if (!bIsProtectedOfficialTurf)
				{
					// 非保护帮派领地：严禁弹出官府“禁区缉拿/缴罚自首”假提示，直接口头驱逐并在无视后转入帮派敌对
					AI->EmitBark(FText::FromString(TEXT("未经许可别在我们的地界瞎晃悠，再不走就别怪我不客气！")));
					if (HUD)
					{
						HUD->ShowNotification(TEXT("【帮派地界】你已擅闯对方私地（未惊动官方通缉），对方对你起戒心！"), FLinearColor(1.0f, 0.52f, 0.22f), 4.0f);
					}
					TrespassElapsedSeconds = 0.0f;
					if (NowSec - LastArrestOfferWorldTime >= TrespassBountyCooldownSec)
					{
						LastArrestOfferWorldTime = NowSec;
					}
					else
					{
						AI->TriggerHostileCombat(PlayerChar);
					}
				}
				else
				{
					const bool bCanOfferPeacefulArrest = HUD
						&& TerritoryRule.bAllowPeacefulArrestPrompt
						&& OwnerNPC && !OwnerNPC->IsCombatActive()
						&& (NowSec - LastArrestOfferWorldTime >= TrespassBountyCooldownSec);
					if (bCanOfferPeacefulArrest)
					{
						LastArrestOfferWorldTime = NowSec;
						TrespassElapsedSeconds = 0.0f;
						AI->EmitBark(FText::FromString(TEXT("站住！未经许可擅闯禁区，老实接受盘查！")));
						HUD->ShowNotification(TEXT("【禁区缉拿】守卫拦住了你！可选择退离、缴罚销案或自首。"), FLinearColor(1.0f, 0.55f, 0.20f), 4.5f);
						HUD->OpenDialogue(OwnerNPC);
					}
					else
					{
						AI->EmitBark(FText::FromString(TEXT("顽固分子竟敢强闯禁区！拿下了！")));
						if (HUD)
						{
							HUD->ShowNotification(TEXT("【强闯禁区】守卫已对你发起缉拿！"), FLinearColor(1.0f, 0.28f, 0.22f), 4.0f);
						}
						AI->TriggerHostileCombat(PlayerChar);
					}
				}
			}
		}
	}

	OnEscalationStageChanged.Broadcast(TerritoryRule.ZoneID, OldStage, NewStage);
	UE_LOG(LogCW, Log, TEXT("[Territory] %s 领地 %s 阶段切换: %d -> %d"),
		OwnerNPC ? *OwnerNPC->NPCID.ToString() : TEXT("NPC"),
		*TerritoryRule.ZoneID.ToString(),
		static_cast<int32>(OldStage),
		static_cast<int32>(NewStage));
}

void UCWTerritoryEscalationComponent::DisengageEscort()
{
	if (ACWNPCCharacter* OwnerNPC = GetOwnerNPC())
	{
		if (ACWAIController* AI = OwnerNPC->GetCWAIController())
		{
			AI->RemoveRegisteredPackageByName(TerritoryEscortPackageName);
			AI->EvaluateActivePackage();
		}
	}
}
