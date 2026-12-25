// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Scene/CWArenaSceneBuilder.h"
#include "Core/CWAssetStreamingSubsystem.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWBenchmarkRunner.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Combat/CWTargetingComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWTagMatcher.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWTextAssembler.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"
#include "Core/CWSaveManager.h"
#include "Core/CWHUD.h"
#include "Inventory/CWItemActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMeshActor.h"
#include "Camera/CameraActor.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "Core/CWLog.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"

#include "Core/CWProjectSettings.h"
#include "Character/CWCharacterAnimSetDataAsset.h"

void UCWArenaSceneBuilder::BuildArenaScene(ACWGameModeBase* GM)
{
	if (!GM) { return; }

	UWorld* World = GM->GetWorld();
	if (!World)
	{
		return;
	}

	UE_LOG(LogCW, Log, TEXT("[CombatArena] 初始化纯净独立战斗角斗场场景..."));

	// L1 配置层（NPC 类 / 备用武器 / 默认招式）
	const UCWProjectSettings* Cfg = UCWProjectSettings::Get();

	// 1. 获取玩家角色
	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(GM, 0);

	// 2. 寻找或动态初始化唯一的角斗场敌人
	ACWNPCCharacter* ArenaEnemy = nullptr;
	// 注：本文件内的 TActorIterator 均为「构建/装配期一次性扫描（非运行时热路径）」，
	// 按 WP-09 分批迁移策略保留（批3），不在每帧 Tick 中执行。
	for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
	{
		ArenaEnemy = *It;
		break;
	}

	// 3. 如果关卡中没有预置 NPC，则在玩家正前方 600cm 处动态生成一个
	if (!ArenaEnemy)
	{
		FVector SpawnLocation(0.f, 400.f, 108.f);
		FRotator SpawnRotation(0.f, -90.f, 0.f);
		if (PlayerPawn)
		{
			SpawnLocation = PlayerPawn->GetActorLocation() + PlayerPawn->GetActorForwardVector() * 600.0f;
			SpawnRotation = (-PlayerPawn->GetActorForwardVector()).Rotation();
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

		UClass* EnemyClass = ACWNPCCharacter::StaticClass();
		UClass* BPEnemyClass = Cfg
			? Cfg->ResolveDefaultNPCClass(ACWNPCCharacter::StaticClass()).Get()
			: ACWNPCCharacter::StaticClass();
		if (BPEnemyClass)
		{
			EnemyClass = BPEnemyClass;
		}

		ArenaEnemy = World->SpawnActor<ACWNPCCharacter>(EnemyClass, SpawnLocation, SpawnRotation, SpawnParams);
	}


	if (ArenaEnemy)
	{
		ArenaEnemy->NPCID = FName(TEXT("Arena_Enemy"));
		ArenaEnemy->DisplayName = FText::FromString(TEXT("角斗试炼傀儡"));

		// 恢复活跃行为AI：配置为具备类魂真实战斗逻辑的试炼对手，并赋予暗绯战甲基色与玩家珍珠白清晰区分
		ArenaEnemy->bIsTrainingDummy = false;
		ArenaEnemy->DisplayName = FText::FromString(TEXT("角斗试炼武士"));
		ArenaEnemy->AvatarBaseColor = FLinearColor(0.28f, 0.10f, 0.11f);
		if (USkeletalMeshComponent* EnemyMesh = ArenaEnemy->GetMesh())
		{
			for (int32 MatIdx = 0; MatIdx < EnemyMesh->GetNumMaterials(); ++MatIdx)
			{
				if (UMaterialInstanceDynamic* EnemyMID = EnemyMesh->CreateAndSetMaterialInstanceDynamic(MatIdx))
				{
					EnemyMID->SetVectorParameterValue(TEXT("Paint Tint"), ArenaEnemy->AvatarBaseColor);
					EnemyMID->SetVectorParameterValue(TEXT("LogoTint"), FLinearColor(1.0f, 0.28f, 0.16f));
					EnemyMID->SetScalarParameterValue(TEXT("EmissivePower"), 5.5f);
				}
			}
			ArenaEnemy->bBodyFlashMatsInitialized = false;
		}

		// 优先装配骑士单手剑招式；若未配置备用武器再回落到角色动作集默认招式（避免无意义的重复同步加载）
		UCWWeaponDataAsset* SwordWeapon = Cfg ? Cfg->ResolveSecondaryWeaponAsset() : nullptr;
		if (SwordWeapon)
		{
			ArenaEnemy->EquipWeapon(SwordWeapon);
		}
		else if (UCWCombatComponent* CombatComp = ArenaEnemy->GetCombatComponent())
		{
			if (!CombatComp->DefaultWeapon && Cfg)
			{
				if (const UCWCharacterAnimSetDataAsset* AnimSet = Cfg->ResolveCharacterAnimSet())
				{
					if (UCWWeaponDataAsset* DefaultWeaponDA = UCWAssetStreamingSubsystem::ResolveSoftObjectStatic(AnimSet->DefaultMoveset, TEXT("Arena.DefaultMoveset"), World))
					{
						CombatComp->DefaultWeapon = DefaultWeaponDA;
						CombatComp->EquipWeapon(DefaultWeaponDA);
					}
				}
			}
		}

		// 充沛血量与更有张力的决斗节奏（移速 85%、更紧凑的攻防节拍）
		if (ArenaEnemy->SpecialStats)
		{
			ArenaEnemy->SpecialStats->Endurance = 46; // 80 + 46 * 20 = 1000 HP 充沛血量，支持多轮充分测试
			ArenaEnemy->SpecialStats->CurrentHealth = ArenaEnemy->SpecialStats->GetMaxHealth();
			ArenaEnemy->SpecialStats->CustomSpeedMultiplier = 0.85f;
		}
		if (GM->WorldSimulation)
		{
			GM->WorldSimulation->SyncEntityHealth(ArenaEnemy->NPCID, ArenaEnemy->SpecialStats ? ArenaEnemy->SpecialStats->GetMaxHealth() : 1000.0f);
		}

		if (ACWAIController* AICon = ArenaEnemy->GetCWAIController())
		{
			FCWAIPackage CombatPkg;
			CombatPkg.PackageName = FName(TEXT("Combat_ArenaDuel"));
			CombatPkg.PackageType = ECWAIPackageType::Combat;
			CombatPkg.CombatMode = ECWCombatMode::Melee;
			CombatPkg.CombatEngagementDistance = 240.0f;
			CombatPkg.AttackCooldownDuration = 1.6f;
			CombatPkg.MovementSpeed = 165.0f;
			CombatPkg.AcceptanceRadius = 155.0f;
			CombatPkg.Priority = 100;
			CombatPkg.IdleBarks = {
				FText::FromString(TEXT("来吧，展示你的身手！")),
				FText::FromString(TEXT("拔剑吧！不要分心！")),
				FText::FromString(TEXT("看招！")),
				FText::FromString(TEXT("破绽太明显了！"))
			};

			AICon->RegisterPackages({ CombatPkg });

			if (PlayerPawn)
			{
				ArenaEnemy->CombatTarget = PlayerPawn;
				AICon->TriggerHostileCombat(PlayerPawn);
			}
		}

		ArenaEnemy->UpdateMovementConstraints();

		UE_LOG(LogCW, Log, TEXT("[CombatArena] 角斗场类魂高阶战斗对手就绪: %s (战术环绕、连招与即时防御反制激活)"), 
			*ArenaEnemy->GetName());
	}

	UE_LOG(LogCW, Log, TEXT("[CombatArena] 纯净战斗场景装配完毕 (1 地面, 1 玩家, 1 敌人)！"));
}


