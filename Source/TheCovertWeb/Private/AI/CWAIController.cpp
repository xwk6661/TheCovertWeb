// Copyright TheCovertWeb Project. All Rights Reserved.

#include "AI/CWAIController.h"
#include "Core/CWProjectSettings.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "AI/CWAIPackageExecutor.h"
#include "AI/CWAICombatTactics.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AI/CWNPCAIDataAsset.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Core/CWLog.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "EngineUtils.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Kismet/GameplayStatics.h"

ACWAIController::ACWAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	bWantsPlayerState = false;

	BehaviorTreeComponent = CreateDefaultSubobject<UBehaviorTreeComponent>(TEXT("BehaviorTreeComponent"));
	BlackboardComponent = CreateDefaultSubobject<UBlackboardComponent>(TEXT("BlackboardComponent"));
}

void ACWAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	ACWNPCCharacter* NPC = Cast<ACWNPCCharacter>(InPawn);
	if (!NPC)
	{
		return;
	}

	// 1. 若 NPC 指定了 DataAsset，载入行为包与感知参数
	if (NPC->AIDataAsset)
	{
		AIDataAsset = NPC->AIDataAsset;
		RegisteredPackages = AIDataAsset->AIPackages;
	}

	// 2. 若 NPC 具有实例级内联配置 (InlineAIPackages)，合并至可用行为包堆栈
	if (NPC->InlineAIPackages.Num() > 0)
	{
		RegisteredPackages.Append(NPC->InlineAIPackages);
	}

	// 3. 若未配置任何行为包，生成保底行为包（默认漫步）
	if (RegisteredPackages.Num() == 0)
	{
		FCWAIPackage DefaultPkg;
		DefaultPkg.PackageName = FName(TEXT("Default_Wander"));
		DefaultPkg.PackageType = ECWAIPackageType::Wander;
		DefaultPkg.Priority = 10;
		DefaultPkg.AnchorLocation = NPC->GetActorLocation();
		DefaultPkg.WanderRadius = 400.0f;
		DefaultPkg.MovementSpeed = 150.0f;
		DefaultPkg.DwellTimeMin = 2.0f;
		DefaultPkg.DwellTimeMax = 4.0f;
		RegisteredPackages.Add(DefaultPkg);
	}

	// 4. 初次评估并启动最高优先级行为包
	EvaluateActivePackage();
}

void ACWAIController::OnUnPossess()
{
	ReleaseActiveSmartObjectSlot();
	Super::OnUnPossess();
	bHasActivePackage = false;
	ThreatActor.Reset();
	CurrentDialoguePartner.Reset();
}

void ACWAIController::ReleaseActiveSmartObjectSlot()
{
	if (UWorld* World = GetWorld())
	{
		if (UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>())
		{
			if (ActiveSmartObjectReservation.IsValid())
			{
				Registry->ReleaseReservation(ActiveSmartObjectReservation);
			}
			else if (ACWNPCCharacter* NPC = GetControlledNPC())
			{
				Registry->ReleaseAllSlotsForNPC(NPC->NPCID);
			}
		}
	}
	ActiveSmartObjectReservation.Reset();
	bHasDesiredStationRotation = false;
}

void ACWAIController::RegisterPackages(const TArray<FCWAIPackage>& InPackages)
{
	RegisteredPackages = InPackages;
	EvaluateActivePackage();
}

void ACWAIController::EnqueueDynamicPackage(const FCWAIPackage& DynamicPackage)
{
	RemoveRegisteredPackageByName(DynamicPackage.PackageName);
	RegisteredPackages.Add(DynamicPackage);
	EvaluateActivePackage();
}

void ACWAIController::RemoveRegisteredPackageByName(FName PackageName)
{
	if (PackageName.IsNone())
	{
		return;
	}
	RegisteredPackages.RemoveAll([PackageName](const FCWAIPackage& Pkg)
	{
		return Pkg.PackageName == PackageName;
	});
}

FGameplayTagContainer ACWAIController::BuildEvaluationTagContainer() const
{
	FGameplayTagContainer EvalTags;
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (NPC && NPC->SpecialStats)
	{
		EvalTags.AppendTags(NPC->SpecialStats->Traits);
		if (NPC->SpecialStats->FactionTag.IsValid())
		{
			EvalTags.AddTag(NPC->SpecialStats->FactionTag);
		}
		if (!NPC->SpecialStats->RoleName.IsNone())
		{
			const FGameplayTag RoleTag = FGameplayTag::RequestGameplayTag(NPC->SpecialStats->RoleName, false);
			if (RoleTag.IsValid())
			{
				EvalTags.AddTag(RoleTag);
			}
		}
	}
	if (const UWorld* World = GetWorld())
	{
		if (const UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
		{
			const FGameplayTag PhaseTag = Clock->GetTimePhaseTag();
			if (PhaseTag.IsValid())
			{
				EvalTags.AddTag(PhaseTag);
			}
		}
	}
	return EvalTags;
}

int32 ACWAIController::ComputePackageUtilityScore(const FCWAIPackage& CandidatePackage, const FGameplayTagContainer& ContextTags) const
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC)
	{
		return INDEX_NONE;
	}

	const UWorld* World = GetWorld();
	if (CandidatePackage.DirectiveExpiryWorldTime > 0.0f && World && World->GetTimeSeconds() > CandidatePackage.DirectiveExpiryWorldTime)
	{
		return INDEX_NONE;
	}

	const float CurrentHPPercent = NPC->SpecialStats ?
		(NPC->SpecialStats->CurrentHealth / FMath::Max(1.0f, NPC->SpecialStats->GetMaxHealth()) * 100.0f) : 100.0f;
	if (CurrentHPPercent > CandidatePackage.MaxHealthPercent)
	{
		return INDEX_NONE;
	}

	if (CandidatePackage.bUseScheduleWindow && World)
	{
		if (const UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
		{
			if (!UCWWorldClockSubsystem::IsHourWithinWindow(Clock->GetCurrentHour(), CandidatePackage.ScheduleStartHour, CandidatePackage.ScheduleEndHour))
			{
				return INDEX_NONE;
			}
		}
	}

	if (CandidatePackage.RequiredStateTag.IsValid())
	{
		if (!ContextTags.HasTag(CandidatePackage.RequiredStateTag))
		{
			return INDEX_NONE;
		}
	}

	if (!CandidatePackage.RequiredTraits.IsEmpty())
	{
		if (!ContextTags.HasAll(CandidatePackage.RequiredTraits))
		{
			return INDEX_NONE;
		}
	}

	if (!CandidatePackage.ActivationTagQuery.IsEmpty())
	{
		if (!CandidatePackage.ActivationTagQuery.Matches(ContextTags))
		{
			return INDEX_NONE;
		}
	}

	int32 Score = CandidatePackage.Priority;
	for (const TPair<FGameplayTag, int32>& Mod : CandidatePackage.TraitUtilityModifiers)
	{
		if (Mod.Key.IsValid() && ContextTags.HasTag(Mod.Key))
		{
			Score += Mod.Value;
		}
	}
	return Score;
}

ACWNPCCharacter* ACWAIController::GetControlledNPC() const
{
	return Cast<ACWNPCCharacter>(GetPawn());
}

void ACWAIController::SetActionState(ECWAIActionState NewState)
{
	if (CurrentActionState != NewState)
	{
		ECWAIActionState OldState = CurrentActionState;
		CurrentActionState = NewState;
		OnActionStateChanged.Broadcast(OldState, NewState);
	}
}

bool ACWAIController::ShouldFleeFromThreat(AActor* InThreatActor) const
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC || !NPC->SpecialStats)
	{
		return false;
	}

	// [P2-5] 守卫/权威判定统一走内容注册表单入口（结构化标签 + 派系能力位），不再按名称子串猜身份
	const bool bIsGuard = UCWContentRegistrySubsystem::IsAuthorityNPC(NPC);
	const bool bHasBrave = NPC->SpecialStats->Traits.HasTag(
		FGameplayTag::RequestGameplayTag(FName(TEXT("Trait.Brave")), false));
	const bool bHasCraven = NPC->SpecialStats->Traits.HasTag(
		FGameplayTag::RequestGameplayTag(FName(TEXT("Trait.Craven")), false));

	// 1. 守卫阵营 (Faction.Guard)：具有兵刃与守御职能，默认拔刀迎战！
	//    仅当生命值极低 (< 20%) 且具有胆怯特质时才会慌乱逃跑
	if (bIsGuard)
	{
		const float HPPercent = (NPC->SpecialStats->CurrentHealth / FMath::Max(1.0f, NPC->SpecialStats->GetMaxHealth())) * 100.0f;
		if (bHasCraven && HPPercent < 20.0f)
		{
			return true;
		}
		return false;
	}

	// 2. 具有勇敢特质 (Trait.Brave)：不退缩战斗
	if (bHasBrave)
	{
		return false;
	}

	// 3. 胆怯平民 (Trait.Craven) 或非武装平民/商人：遇袭恐慌狂奔
	//    [P2-5] 平民/商人判定同样走结构化派系标签，不再按 RoleName 子串匹配
	const bool bIsCivilianOrMerchant =
		(NPC->SpecialStats && NPC->SpecialStats->FactionTag.IsValid() &&
			(NPC->SpecialStats->FactionTag.ToString().Equals(TEXT("Faction.Civilian"), ESearchCase::CaseSensitive) ||
			 NPC->SpecialStats->FactionTag.ToString().Equals(TEXT("Faction.Merchant"), ESearchCase::CaseSensitive)));
	if (bHasCraven || bIsCivilianOrMerchant)
	{
		return true;
	}

	return false;
}

bool ACWAIController::ShouldYieldFromThreat(AActor* InThreatActor) const
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC || !NPC->SpecialStats)
	{
		return false;
	}

	const float HPPercent = (NPC->SpecialStats->CurrentHealth / FMath::Max(1.0f, NPC->SpecialStats->GetMaxHealth())) * 100.0f;
	const bool bHasCraven = NPC->SpecialStats->Traits.HasTag(
		FGameplayTag::RequestGameplayTag(FName(TEXT("Trait.Craven")), false));

	if (bHasCraven && HPPercent <= CurrentPackage.SurrenderHealthPercent)
	{
		return true;
	}
	return false;
}

void ACWAIController::EvaluateActivePackage()
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		bHasActivePackage = false;
		return;
	}

	FCWAIPackage BestPackage;
	bool bFoundValidPackage = false;
	int32 HighestPriority = -99999;

	// ----------------------------------------------------
	// 1. 动态情境分支抢占 (Priority Preemption)
	// ----------------------------------------------------

	// 分支 A: 正在与玩家交涉对话中 (Dialogue, 优先级 200)
	if (CurrentDialoguePartner.IsValid())
	{
		bool bConfiguredDialogueFound = false;
		for (const FCWAIPackage& Pkg : RegisteredPackages)
		{
			if (Pkg.PackageType == ECWAIPackageType::Dialogue)
			{
				BestPackage = Pkg;
				bConfiguredDialogueFound = true;
				break;
			}
		}

		if (!bConfiguredDialogueFound)
		{
			BestPackage.PackageName = FName(TEXT("Dynamic_Dialogue"));
			BestPackage.PackageType = ECWAIPackageType::Dialogue;
			BestPackage.Priority = 200;
			BestPackage.AnchorLocation = NPC->GetActorLocation();
			BestPackage.MovementSpeed = 0.0f;
			BestPackage.AcceptanceRadius = 150.0f;
		}
		bFoundValidPackage = true;
		HighestPriority = BestPackage.Priority;
	}
	// 分支 B: 处于敌对战斗状态 (Hostile, 优先级 80-100)
	else if (AlertLevel == ECWAlertLevel::Hostile)
	{
		const bool bWantsFlee = ShouldFleeFromThreat(ThreatActor.Get());

		if (bWantsFlee)
		{
			// 胆怯特质：转入恐慌逃跑 (Flee)
			bool bConfiguredFleeFound = false;
			for (const FCWAIPackage& Pkg : RegisteredPackages)
			{
				if (Pkg.PackageType == ECWAIPackageType::Flee)
				{
					BestPackage = Pkg;
					bConfiguredFleeFound = true;
					break;
				}
			}
			if (!bConfiguredFleeFound)
			{
				BestPackage.PackageName = FName(TEXT("Dynamic_Flee"));
				BestPackage.PackageType = ECWAIPackageType::Flee;
				BestPackage.Priority = 80;
				BestPackage.MovementSpeed = 380.0f; // 疾步狂奔
				BestPackage.AcceptanceRadius = 100.0f;
				BestPackage.ActivationBark = AIDataAsset ? AIDataAsset->GetRandomFleeBark() : FText::FromString(TEXT("别杀我！救命啊！"));
			}
			bFoundValidPackage = true;
			HighestPriority = BestPackage.Priority;
		}
		else
		{
			// 守卫或勇敢特质：近战迎击 (Combat)
			bool bConfiguredCombatFound = false;
			for (const FCWAIPackage& Pkg : RegisteredPackages)
			{
				if (Pkg.PackageType == ECWAIPackageType::Combat)
				{
					BestPackage = Pkg;
					bConfiguredCombatFound = true;
					break;
				}
			}
			if (!bConfiguredCombatFound)
			{
				BestPackage.PackageName = FName(TEXT("Dynamic_Combat"));
				BestPackage.PackageType = ECWAIPackageType::Combat;
				BestPackage.Priority = 100;
				BestPackage.MovementSpeed = 260.0f;
				BestPackage.AcceptanceRadius = 130.0f;
				BestPackage.CombatEngagementDistance = 140.0f;
				BestPackage.AttackDamage = 12.0f;
				BestPackage.AttackCooldownDuration = 1.35f;
				const ACWNPCCharacter* ControlledNPC = GetControlledNPC();
				const bool bIsAuth = UCWContentRegistrySubsystem::IsAuthorityNPC(ControlledNPC);
				const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(this);
				const FCWSceneNPCSpec* NPCSpec = (Reg && ControlledNPC) ? Reg->FindNPCSpec(ControlledNPC->NPCID) : nullptr;
				bool bIsOutlaw = false;
				if (NPCSpec)
				{
					for (const FName& RoleTag : NPCSpec->RoleTags)
					{
						const FString TagStr = RoleTag.ToString();
						if (TagStr.Equals(TEXT("Role.Outlaw"), ESearchCase::IgnoreCase) ||
							TagStr.Equals(TEXT("Role.Smuggler"), ESearchCase::IgnoreCase) ||
							TagStr.Equals(TEXT("Role.Fence"), ESearchCase::IgnoreCase))
						{
							bIsOutlaw = true;
							break;
						}
					}
				}
				const FText FallbackCombatBark = bIsAuth
					? FText::FromString(TEXT("拔出兵刃！以法律之名！"))
					: (bIsOutlaw ? FText::FromString(TEXT("敢在这地盘撒野？找死！")) : FText::FromString(TEXT("来人啊！有人行凶！")));
				BestPackage.ActivationBark = AIDataAsset ? AIDataAsset->GetRandomCombatBark() : FallbackCombatBark;
			}
			bFoundValidPackage = true;
			HighestPriority = BestPackage.Priority;
		}
	}
	// 分支 C: 察觉可疑声响 (Suspicious Investigate, 优先级 50)
	else if (AlertLevel == ECWAlertLevel::Suspicious && !SuspiciousInvestigationLocation.IsNearlyZero())
	{
		bool bConfiguredInvestigateFound = false;
		for (const FCWAIPackage& Pkg : RegisteredPackages)
		{
			if (Pkg.PackageType == ECWAIPackageType::Investigate)
			{
				BestPackage = Pkg;
				bConfiguredInvestigateFound = true;
				break;
			}
		}
		if (!bConfiguredInvestigateFound)
		{
			BestPackage.PackageName = FName(TEXT("Dynamic_Investigate"));
			BestPackage.PackageType = ECWAIPackageType::Investigate;
			BestPackage.Priority = 50;
			BestPackage.AnchorLocation = SuspiciousInvestigationLocation;
			BestPackage.MovementSpeed = 180.0f;
			BestPackage.AcceptanceRadius = 90.0f;
			BestPackage.DwellTimeMin = 3.0f;
			BestPackage.DwellTimeMax = 5.0f;
			BestPackage.ActivationBark = AIDataAsset ? AIDataAsset->GetRandomSuspiciousBark() : FText::FromString(TEXT("什么声音……谁在那里？"));
		}
		bFoundValidPackage = true;
		HighestPriority = BestPackage.Priority;
	}
	// 分支 D: 常态日常作息、工位、情报通报与非语言驱离 (Wander / Patrol / Sentry / Yield / WorkStation / ReportEvent / TerritoryEscort)
	else
	{
		// 清理已过期的动态指令包，避免无效包长期占用列表
		if (const UWorld* World = GetWorld())
		{
			const float NowTime = World->GetTimeSeconds();
			RegisteredPackages.RemoveAll([NowTime](const FCWAIPackage& Pkg)
			{
				return Pkg.DirectiveExpiryWorldTime > 0.0f && NowTime > Pkg.DirectiveExpiryWorldTime;
			});
		}

		// 若当前包处于锁定期且并非被高优先级的战斗/对话抢占，保持执行直至完成或过期
		const bool bLockedInRoutine = bHasActivePackage &&
			(CurrentPackage.InterruptPolicy == ECWPackageInterruptPolicy::LockUntilComplete ||
			 CurrentPackage.InterruptPolicy == ECWPackageInterruptPolicy::CombatOrDialogueOnly) &&
			(CurrentPackage.DirectiveExpiryWorldTime <= 0.0f || (GetWorld() && GetWorld()->GetTimeSeconds() <= CurrentPackage.DirectiveExpiryWorldTime)) &&
			RegisteredPackages.ContainsByPredicate([this](const FCWAIPackage& Pkg) { return Pkg.PackageName == CurrentPackage.PackageName; });

		if (bLockedInRoutine)
		{
			BestPackage = CurrentPackage;
			bFoundValidPackage = true;
			HighestPriority = CurrentPackage.Priority;
		}
		else
		{
			const FGameplayTagContainer EvalTags = BuildEvaluationTagContainer();
			for (const FCWAIPackage& Pkg : RegisteredPackages)
			{
				if (Pkg.PackageType == ECWAIPackageType::Combat ||
					Pkg.PackageType == ECWAIPackageType::Flee ||
					Pkg.PackageType == ECWAIPackageType::Investigate ||
					Pkg.PackageType == ECWAIPackageType::Dialogue)
				{
					continue;
				}

				const int32 UtilityScore = ComputePackageUtilityScore(Pkg, EvalTags);
				if (UtilityScore == INDEX_NONE)
				{
					continue;
				}

				if (UtilityScore > HighestPriority)
				{
					HighestPriority = UtilityScore;
					BestPackage = Pkg;
					bFoundValidPackage = true;
				}
			}
		}
	}

	// ----------------------------------------------------
	// 2. 状态切换与目标更新
	// ----------------------------------------------------
	if (bFoundValidPackage)
	{
		const bool bPackageChanged = (!bHasActivePackage || CurrentPackage.PackageName != BestPackage.PackageName || CurrentPackage.PackageType != BestPackage.PackageType);
		FCWAIPackage OldPackage = CurrentPackage;
		CurrentPackage = BestPackage;
		bHasActivePackage = true;

		if (bPackageChanged)
		{
			if (OldPackage.PackageType == ECWAIPackageType::WorkStation && CurrentPackage.PackageType != ECWAIPackageType::WorkStation)
			{
				ReleaseActiveSmartObjectSlot();
			}
			bIsDwelling = false;
			CurrentDwellTimer = 0.0f;
			WorkGestureRepeatTimer = 0.0f;
			bReportDelivered = false;
			EscortGestureCooldownTimer = 0.0f;

			if (!CurrentPackage.ActivationBark.IsEmpty())
			{
				EmitBark(CurrentPackage.ActivationBark);
			}

			// 初始化该行为包的首个目标点
			switch (CurrentPackage.PackageType)
			{
			case ECWAIPackageType::Patrol:
			{
				if (const UCWProjectSettings* Settings = UCWProjectSettings::Get(); Settings && Settings->bEnableStationaryNPCIdle)
				{
					CurrentDestination = NPC->InitialSpawnLocation;
					break;
				}
				if (CurrentPackage.PatrolWaypoints.Num() > 0)
				{
					if (!CurrentPackage.PatrolWaypoints.IsValidIndex(CurrentWaypointIndex))
					{
						CurrentWaypointIndex = 0;
					}
					CurrentDestination = CurrentPackage.PatrolWaypoints[CurrentWaypointIndex];
				}
				else
				{
					CurrentDestination = NPC->GetActorLocation();
				}
				break;
			}
			case ECWAIPackageType::Wander:
			{
				if (const UCWProjectSettings* Settings = UCWProjectSettings::Get(); Settings && Settings->bEnableStationaryNPCIdle)
				{
					CurrentDestination = NPC->InitialSpawnLocation;
					break;
				}
				PickNextWanderDestination();
				break;
			}
			case ECWAIPackageType::Sentry:
			{
				CurrentDestination = CurrentPackage.AnchorLocation.IsNearlyZero() ?
					NPC->InitialSpawnLocation : CurrentPackage.AnchorLocation;
				break;
			}
			case ECWAIPackageType::Investigate:
			{
				CurrentDestination = SuspiciousInvestigationLocation;
				InvestigationTimer = CurrentPackage.GetRandomDwellTime();
				InvestigationScanTimer = 0.0f;
				break;
			}
			case ECWAIPackageType::Combat:
			{
				if (ThreatActor.IsValid())
				{
					CurrentDestination = ThreatActor->GetActorLocation();
				}
				break;
			}
			case ECWAIPackageType::Flee:
			{
				FleeTimer = 0.0f;
				FleeRepathCooldown = 1.0f;
				if (ThreatActor.IsValid())
				{
					FVector AwayDir = (NPC->GetActorLocation() - ThreatActor->GetActorLocation()).GetSafeNormal2D();
					if (AwayDir.IsNearlyZero())
					{
						AwayDir = -NPC->GetActorForwardVector();
					}
					CurrentDestination = NPC->GetActorLocation() + AwayDir * 900.0f;
				}
				else
				{
					CurrentDestination = NPC->GetActorLocation() + FVector(500.f, 0.f, 0.f);
				}
				break;
			}
			case ECWAIPackageType::Dialogue:
			{
				CurrentDestination = NPC->GetActorLocation();
				break;
			}
			case ECWAIPackageType::Yield:
			{
				CurrentDestination = NPC->InitialSpawnLocation + FVector(0.f, 220.f, 0.f);
				break;
			}
			case ECWAIPackageType::WorkStation:
			{
				ReleaseActiveSmartObjectSlot();
				CurrentDestination = CurrentPackage.AnchorLocation.IsNearlyZero() ? NPC->GetActorLocation() : CurrentPackage.AnchorLocation;
				break;
			}
			case ECWAIPackageType::ReportEvent:
			case ECWAIPackageType::TerritoryEscort:
			{
				CurrentDestination = CurrentPackage.AnchorLocation.IsNearlyZero() ? NPC->GetActorLocation() : CurrentPackage.AnchorLocation;
				break;
			}
			case ECWAIPackageType::GuardZone:
			{
				CurrentDestination = CurrentPackage.AnchorLocation.IsNearlyZero() ? NPC->InitialSpawnLocation : CurrentPackage.AnchorLocation;
				break;
			}
			default:
				CurrentDestination = NPC->GetActorLocation();
				break;
			}

			OnPackageChanged.Broadcast(OldPackage, CurrentPackage);

			UE_LOG(LogCW, Log, TEXT("[AIPackage] %s 切换激活行为包: %s (类型: %d, 优先级: %d) -> 目标: %s"),
				*NPC->NPCID.ToString(), *CurrentPackage.PackageName.ToString(),
				static_cast<int32>(CurrentPackage.PackageType), CurrentPackage.Priority,
				*CurrentDestination.ToString());
		}
	}
}

bool ACWAIController::IsDrivenByBehaviorTree() const
{
	return bDrivePackagesFromBehaviorTree || (BehaviorTreeComponent && BehaviorTreeComponent->IsRunning());
}

void ACWAIController::DriveMovementTowards(const FVector& TargetLocation, float AcceptanceRadius, float InputScale, bool bAllowNavMeshPathfinding)
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		return;
	}

	// 原地待机模式：保留 Combat/Flee 交战与逃跑移动，阻断日常巡逻/游走/报信跑腿位移
	if (const UCWProjectSettings* Settings = UCWProjectSettings::Get(); Settings && Settings->bEnableStationaryNPCIdle)
	{
		const bool bIsCombatOrFlee =
			(CurrentPackage.PackageType == ECWAIPackageType::Combat ||
			 CurrentPackage.PackageType == ECWAIPackageType::Flee ||
			 NPC->IsCombatActive());
		if (!bIsCombatOrFlee)
		{
			if (UPathFollowingComponent* PFC = GetPathFollowingComponent(); PFC && PFC->GetStatus() == EPathFollowingStatus::Moving)
			{
				StopMovement();
			}
			return;
		}
	}

	const FVector MoveDir = (TargetLocation - NPC->GetActorLocation()).GetSafeNormal2D();
	if (MoveDir.IsNearlyZero())
	{
		return;
	}

	if (bAllowNavMeshPathfinding)
	{
		UPathFollowingComponent* PFC = GetPathFollowingComponent();
		if (PFC && PFC->GetStatus() == EPathFollowingStatus::Moving)
		{
			const FVector ActiveGoal = PFC->GetCurrentTargetLocation();
			if (FVector::Dist2D(ActiveGoal, TargetLocation) <= 60.0f)
			{
				return;
			}
		}

		const EPathFollowingRequestResult::Type MoveReq = MoveToLocation(TargetLocation, AcceptanceRadius, false, true, true, false);
		if (MoveReq == EPathFollowingRequestResult::RequestSuccessful ||
			MoveReq == EPathFollowingRequestResult::AlreadyAtGoal)
		{
			return;
		}
	}

	NPC->AddMovementInput(MoveDir, FMath::Clamp(InputScale, 0.0f, 1.0f));
}

void ACWAIController::DriveMovementAlongDirection(const FVector& WorldDirection, float InputScale)
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		return;
	}

	const FVector MoveDir = WorldDirection.GetSafeNormal2D();
	if (MoveDir.IsNearlyZero())
	{
		return;
	}

	if (GetMoveStatus() == EPathFollowingStatus::Moving)
	{
		StopMovement();
	}
	NPC->AddMovementInput(MoveDir, FMath::Clamp(InputScale, 0.0f, 1.0f));
}

void ACWAIController::UpdateDistanceTickThrottling()
{
	ACWNPCCharacter* NPC = GetControlledNPC();
	UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this);
	if (!NPC || !Spatial)
	{
		return;
	}
	Spatial->UpdateNPCLocation(NPC);
	const float Recommended = Spatial->ComputeRecommendedTickInterval(NPC);
	if (!FMath::IsNearlyEqual(GetActorTickInterval(), Recommended, 0.005f))
	{
		SetActorTickInterval(Recommended);
	}
}

void ACWAIController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	ACWNPCCharacter* NPC = GetControlledNPC();
	if (!NPC || NPC->IsDead())
	{
		return;
	}

	DistanceThrottleSyncTimer += DeltaTime;
	if (DistanceThrottleSyncTimer >= 0.35f || AlertLevel == ECWAlertLevel::Hostile || CurrentDialoguePartner.IsValid())
	{
		DistanceThrottleSyncTimer = 0.0f;
		UpdateDistanceTickThrottling();
	}

	// Beat 0 沉吟计时与 Two-Beat 物理抵达推进
	if (bIsContemplating)
	{
		ContemplationRemaining -= DeltaTime;
		StopMovement();
		if (ContemplationRemaining <= 0.0f)
		{
			bIsContemplating = false;
		}
	}

	const bool bTwoBeatMoving = (bTwoBeatActive && !bTwoBeatArrived &&
		AlertLevel != ECWAlertLevel::Hostile && !CurrentDialoguePartner.IsValid());

	if (bTwoBeatActive)
	{
		TickTwoBeatAction(DeltaTime);
	}

	const bool bBTDriven = IsDrivenByBehaviorTree();

	// 1. 仅在非 BehaviorTree 接管模式下由 Tick 评估感知，避免与 BTService_CWPerception 双重触发
	if (!bBTDriven)
	{
		TickPerceptionFeedback(DeltaTime);
	}

	// 2. Two-Beat 物理行动途中暂停 Sentry/WorkStation 抢占与归位拉扯，防止每帧打断 MoveToLocation
	//    已处于稳定 Hostile 战斗包时节流重新评估（每 0.25s 一次），避免多敌混战每帧重复扫描 RegisteredPackages
	if (!bTwoBeatMoving)
	{
		const bool bSteadyHostileCombat = (AlertLevel == ECWAlertLevel::Hostile && bHasActivePackage &&
			(CurrentPackage.PackageType == ECWAIPackageType::Combat || CurrentPackage.PackageType == ECWAIPackageType::Flee) &&
			ThreatActor.IsValid());
		if (bSteadyHostileCombat)
		{
			CombatPackageEvalCooldown -= DeltaTime;
			if (CombatPackageEvalCooldown <= 0.0f)
			{
				CombatPackageEvalCooldown = 0.25f;
				EvaluateActivePackage();
			}
		}
		else
		{
			CombatPackageEvalCooldown = 0.0f;
			EvaluateActivePackage();
		}
	}

	// 3. 仅在非 BehaviorTree 接管模式下由 Tick 步进行为包位移，避免与 BTTask_CWExecutePackage 或 Two-Beat 冲突
	if (!bBTDriven && bHasActivePackage && !bTwoBeatMoving)
	{
		ExecuteCurrentPackage(DeltaTime);
	}
}


// 行为包与战术两拍薄转发

void ACWAIController::ExecuteCurrentPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteCurrentPackage(this, DeltaTime);
}

void ACWAIController::ExecutePatrolPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecutePatrolPackage(this, DeltaTime);
}

void ACWAIController::ExecuteWanderPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteWanderPackage(this, DeltaTime);
}

void ACWAIController::ExecuteSentryPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteSentryPackage(this, DeltaTime);
}

void ACWAIController::ExecuteInvestigatePackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteInvestigatePackage(this, DeltaTime);
}

void ACWAIController::ExecuteFleePackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteFleePackage(this, DeltaTime);
}

void ACWAIController::ExecuteDialoguePackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteDialoguePackage(this, DeltaTime);
}

void ACWAIController::ExecuteYieldPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteYieldPackage(this, DeltaTime);
}

void ACWAIController::ExecuteWorkStationPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteWorkStationPackage(this, DeltaTime);
}

void ACWAIController::ExecuteReportEventPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteReportEventPackage(this, DeltaTime);
}

void ACWAIController::ExecuteTerritoryEscortPackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteTerritoryEscortPackage(this, DeltaTime);
}

void ACWAIController::ExecuteGuardZonePackage(float DeltaTime)
{
	UCWAIPackageExecutor::ExecuteGuardZonePackage(this, DeltaTime);
}

void ACWAIController::NotifyPackageFinished(FName PackageName, ECWPackageCompletionStatus Status)
{
	bool bFoundPkg = false;
	FName FinishedPlanID = NAME_None;
	if (CurrentPackage.PackageName == PackageName)
	{
		bFoundPkg = true;
		FinishedPlanID = CurrentPackage.LinkedHTNPlanID;
	}
	else if (const FCWAIPackage* Registered = RegisteredPackages.FindByPredicate([PackageName](const FCWAIPackage& Pkg)
	{
		return Pkg.PackageName == PackageName;
	}))
	{
		bFoundPkg = true;
		FinishedPlanID = Registered->LinkedHTNPlanID;
	}

	RemoveRegisteredPackageByName(PackageName);
	// 仅在确属已注册/当前执行包时广播真实 LinkedHTNPlanID（非 HTN 包为 NAME_None，Planner 会严格忽略）
	if (bFoundPkg && OnPackageCompleted.IsBound())
	{
		OnPackageCompleted.Broadcast(PackageName, FinishedPlanID, Status);
	}
	EvaluateActivePackage();
}

void ACWAIController::TickPerceptionFeedback(float DeltaTime)
{
	UCWAIPackageExecutor::TickPerceptionFeedback(this, DeltaTime);
}

void ACWAIController::AdvancePatrolWaypoint()
{
	UCWAIPackageExecutor::AdvancePatrolWaypoint(this);
}

void ACWAIController::PickNextWanderDestination()
{
	UCWAIPackageExecutor::PickNextWanderDestination(this);
}

void ACWAIController::EmitBark(const FText& BarkText)
{
	UCWAIPackageExecutor::EmitBark(this, BarkText);
}

void ACWAIController::ExecuteCombatPackage(float DeltaTime)
{
	UCWAICombatTactics::ExecuteCombatPackage(this, DeltaTime);
}

void ACWAIController::TriggerSuspiciousInvestigation(const FVector& SuspiciousLocation, const FText& OptionalBark)
{
	UCWAICombatTactics::TriggerSuspiciousInvestigation(this, SuspiciousLocation, OptionalBark);
}

void ACWAIController::TriggerHostileCombat(AActor* InAttacker)
{
	UCWAICombatTactics::TriggerHostileCombat(this, InAttacker);
}

void ACWAIController::TriggerFlee(AActor* InThreatActor)
{
	UCWAICombatTactics::TriggerFlee(this, InThreatActor);
}

void ACWAIController::TriggerYield(AActor* InThreatActor)
{
	UCWAICombatTactics::TriggerYield(this, InThreatActor);
}

void ACWAIController::NotifyDialogueStarted(AActor* DialoguePartner)
{
	UCWAICombatTactics::NotifyDialogueStarted(this, DialoguePartner);
}

void ACWAIController::NotifyDialogueEnded()
{
	UCWAICombatTactics::NotifyDialogueEnded(this);
}

void ACWAIController::SetAlertLevel(ECWAlertLevel NewLevel)
{
	UCWAICombatTactics::SetAlertLevel(this, NewLevel);
}

void ACWAIController::StartContemplation(float DurationSeconds)
{
	UCWAICombatTactics::StartContemplation(this, DurationSeconds);
}

void ACWAIController::StopContemplation()
{
	UCWAICombatTactics::StopContemplation(this);
}

void ACWAIController::StartTwoBeatAction(
	ECWTwoBeatActionType InVerb,
	FName InTargetID,
	const FVector& InDestination,
	float InHoldDurationSeconds,
	FName InPresentationTag,
	float InPreferredDistance,
	bool bInFaceTarget)
{
	UCWAICombatTactics::StartTwoBeatAction(
		this, InVerb, InTargetID, InDestination, InHoldDurationSeconds, InPresentationTag,
		InPreferredDistance, bInFaceTarget);
}

void ACWAIController::ForceCompleteTwoBeatArrival()
{
	UCWAICombatTactics::ForceCompleteTwoBeatArrival(this);
}

void ACWAIController::TickTwoBeatAction(float DeltaTime)
{
	UCWAICombatTactics::TickTwoBeatAction(this, DeltaTime);
}
