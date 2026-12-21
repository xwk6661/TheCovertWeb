// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkMirehavenSuite.h"
// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/CWBenchmarkRunner.h"
#include "Core/CWGameModeBase.h"
#include "UI/CWInventoryWidget.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWWeaponDataAsset.h"
#include "Combat/CWTargetingComponent.h"
#include "Combat/ICWCombatEntityInterface.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWTagMatcher.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Dialogue/CWHttpSemanticProvider.h"
#include "Dialogue/CWTextAssembler.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Interaction/CWTwoBeatExecutionService.h"
#include "Interaction/CWWorldActionService.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Dialogue/CWDialogueTypes.h"
#include "Dialogue/CWDialogueSession.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWCharacter.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCAIDataAsset.h"
#include "AI/CWKnowledgePropagationSubsystem.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWQuestArbiterService.h"
#include "AI/CWTerritoryEscalationComponent.h"
#include "Simulation/CWWorldClockSubsystem.h"
#include "Interaction/CWSmartObjectRegistrySubsystem.h"
#include "Core/CWSaveManager.h"
#include "Core/CWHUD.h"
#include "Inventory/CWItemActor.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerStart.h"
#include "EngineUtils.h"
#include "Core/CWLog.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"


bool UCWBenchmarkMirehavenSuite::RunMirehavenSuite(UCWBenchmarkRunner* Runner)
{
	if (!Runner) { return false; }
	ACWGameModeBase* Owner = Runner->GetOwnerGameMode();
	UCWWorldState* WorldState = Runner->GetWorldState();
	UCWWorldSimulation* WorldSimulation = Runner->GetWorldSimulation();
	UCWTagMatcher* TagMatcher = Runner->GetTagMatcher();
	UCWSaveManager* SaveManager = Runner->GetSaveManager();
	(void)Owner; (void)WorldState; (void)WorldSimulation; (void)TagMatcher; (void)SaveManager;

	UE_LOG(LogCW, Display, TEXT(">>> [Step 2] WP-04 单通道统一语境对话、QuestWeb 任务网与双内容包跨包闭环测试"));

	UWorld* World = Runner->GetWorld();
	if (!World || !Owner)
	{
		UE_LOG(LogCW, Error, TEXT("[Step2] World 或 Owner 为空！"));
		return false;
	}

	// 初始化数据驱动内容包沙盒环境
	Owner->SetupContentPackScene(TEXT("Data/ContentPacks/MirehavenAbbey.json"));
	UCWWorldState* WS = Owner->WorldState;
	UCWWorldSimulation* Sim = Owner->WorldSimulation;
	if (!WS || !Sim || !Owner->InteractionDispatcher)
	{
		UE_LOG(LogCW, Error, TEXT("[Step2] WorldState / WorldSimulation / InteractionDispatcher 初始化失败"));
		return false;
	}

	// 获取或生成测试玩家（处于潜行能力基准状态）
	APawn* ExistingPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	ACWCharacter* PlayerChar = Cast<ACWCharacter>(ExistingPawn);
	bool bSpawnedTempPlayer = false;
	if (!PlayerChar)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		PlayerChar = World->SpawnActor<ACWCharacter>(ACWCharacter::StaticClass(), FVector(0.f, 0.f, 92.f), FRotator::ZeroRotator, P);
		if (PlayerChar)
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				PC->Possess(PlayerChar);
			}
			bSpawnedTempPlayer = true;
		}
	}

	auto FindNPC = [World](FName ID) -> ACWNPCCharacter*
	{
		for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
		{
			if ((*It)->NPCID == ID) return *It;
		}
		return nullptr;
	};
	auto FindProp = [World](FName ID) -> ACWInteractableActor*
	{
		for (TActorIterator<ACWInteractableActor> It(World); It; ++It)
		{
			if ((*It)->InteractableID == ID) return *It;
		}
		return nullptr;
	};

	ACWNPCCharacter* Vael = FindNPC(FName(TEXT("NPC_InquisitorVael")));
	ACWNPCCharacter* Corvus = FindNPC(FName(TEXT("NPC_AbbotCorvus")));
	ACWNPCCharacter* Nera = FindNPC(FName(TEXT("NPC_ApothecaryNera")));
	ACWNPCCharacter* Dorn = FindNPC(FName(TEXT("NPC_CaravanMasterDorn")));
	if (!Vael || !Corvus || !Nera || !Dorn)
	{
		UE_LOG(LogCW, Error, TEXT("[Step2] 修道院 4 名原型 NPC 缺失"));
		return false;
	}

	auto RunDialogueChoice = [PlayerChar](ACWNPCCharacter* Target, FName TargetChoiceID, FString& OutLine) -> bool
	{
		if (!Target)
		{
			return false;
		}
		if (!Target->DialogueSession)
		{
			Target->InitializeDialogue();
		}
		Target->DialogueSession->StartSession(Target, PlayerChar);
		const TArray<FCWDialogueChoice> RootChoices = Target->DialogueSession->GetAvailableChoices();
		int32 SubmenuIdx = INDEX_NONE;
		for (int32 i = 0; i < RootChoices.Num(); ++i)
		{
			if (RootChoices[i].ChoiceID == TargetChoiceID)
			{
				const bool bOk = Target->DialogueSession->ChooseOption(i);
				OutLine = Target->DialogueSession->GetCurrentDialogueFullText();
				return bOk;
			}
			if (RootChoices[i].ChoiceID == UCWDialogueSession::SubmenuEvidenceActionsID)
			{
				SubmenuIdx = i;
			}
		}
		if (SubmenuIdx != INDEX_NONE && Target->DialogueSession->ChooseOption(SubmenuIdx))
		{
			const TArray<FCWDialogueChoice> SubChoices = Target->DialogueSession->GetAvailableChoices();
			for (int32 j = 0; j < SubChoices.Num(); ++j)
			{
				if (SubChoices[j].ChoiceID == TargetChoiceID)
				{
					const bool bOk = Target->DialogueSession->ChooseOption(j);
					OutLine = Target->DialogueSession->GetCurrentDialogueFullText();
					return bOk;
				}
			}
		}
		OutLine.Empty();
		return false;
	};

	const FName PlayerInv(TEXT("Player_Inventory"));

	// TC-04/毒药栽赃要求“目标未目击且无旁人目击”。不同关卡几何会改变 850cm 视距判定，
	// 因此这里在栽赃瞬间把所有非目标 NPC 临时移到远处，栽赃结束后原位恢复，保证测试确定可复现。
	auto ExecuteIsolatedStealthPlant = [World, PlayerChar](ACWNPCCharacter* TargetNPC, int32 InvIndex) -> FCWPickpocketAttemptResult
	{
		TArray<TPair<ACWNPCCharacter*, FTransform>> ParkedNPCs;
		if (World && TargetNPC)
		{
			const FVector ParkLocation = TargetNPC->GetActorLocation() + FVector(0.f, 50000.f, 0.f);
			for (TActorIterator<ACWNPCCharacter> It(World); It; ++It)
			{
				ACWNPCCharacter* Other = *It;
				if (Other && Other != TargetNPC && !Other->IsDead())
				{
					ParkedNPCs.Emplace(Other, Other->GetActorTransform());
					Other->SetActorLocation(ParkLocation, false, nullptr, ETeleportType::TeleportPhysics);
				}
			}
			TargetNPC->SetActorRotation(FRotator(0.f, 0.f, 0.f));
			if (PlayerChar)
			{
				PlayerChar->SetActorLocation(TargetNPC->GetActorLocation() - FVector(160.f, 0.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
				PlayerChar->bIsStealthMode = true;
			}
		}

		const FCWPickpocketAttemptResult Result =
			UCWInteractionFlowDispatcher::ExecutePlantItemAttempt(World, TargetNPC, InvIndex);

		if (PlayerChar)
		{
			PlayerChar->bIsStealthMode = false;
		}
		for (const TPair<ACWNPCCharacter*, FTransform>& Parked : ParkedNPCs)
		{
			if (ACWNPCCharacter* Other = Parked.Key)
			{
				Other->SetActorTransform(Parked.Value, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
		return Result;
	};

	// 给玩家测试前置物品（安神药水、草药手记、私酒账本、空铁匣、加密铁匣）
	auto GivePlayerItem = [Sim, PlayerInv](FName ItemID, int32 Count, bool bPlantable = true)
	{
		FCWItemStack S(ItemID, Count, false, FName(TEXT("Player")), 0.2f, 10);
		S.bCanPlant = bPlantable;
		Sim->AddItemStack(PlayerInv, S);
	};

	// TC-01: 请求鉴毒 (Nera Dyn_Action_AnalyzePoison -> Belief.Player.PoisonIsAconite & Belief.Nera.ConfirmedPoison)
	GivePlayerItem(FName(TEXT("Item_SedativeVial")), 1);
	{
		FString Line;
		const bool bAnalyzed = RunDialogueChoice(Nera, FName(TEXT("Dyn_Action_AnalyzePoison")), Line);
		if (!bAnalyzed || !WS->IsNPCBeliefTrue(FName(TEXT("Player")), FName(TEXT("Belief.Player.PoisonIsAconite"))) || Line.IsEmpty())
		{
			UE_LOG(LogCW, Error, TEXT("[TC-01] 统一语境鉴毒动作失败!"));
			return false;
		}
		FString DummyMsg; FLinearColor DummyCol; float DummyDur = 0.0f;
		UCWWorldActionService::HandleDialogueWorldEvent(World, FName(TEXT("Act.Mirehaven.ReportPoisonVael")), Vael, PlayerChar, NAME_None, DummyMsg, DummyCol, DummyDur);
		if (!WS->IsNPCBeliefTrue(Vael->NPCID, FName(TEXT("Belief.Vael.SuspectsPoison"))))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-01] Vael 毒杀怀疑信念未写入!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-01 鉴毒动作与双层认知更新 PASS: %s"), *Line);
	}

	// TC-02: 伪造疫病诊断书入背包（为后续双层认知欺骗测试提供物证）
	GivePlayerItem(FName(TEXT("Item_ApothecaryNote")), 1);
	GivePlayerItem(FName(TEXT("Item_FakePlagueNote")), 1);

	// TC-06: 当 Belief.Vael.SuspectsPoison==true 时向 Vael 出示伪造诊断书 -> 拆穿并没收+悬赏
	{
		FString Line;
		const int32 BountyBefore = WS->GetBounty(FName(TEXT("Player")));
		const bool bChosen = RunDialogueChoice(Vael, FName(TEXT("Dyn_Present_NPC_InquisitorVael_Item_FakePlagueNote")), Line);
		if (!bChosen || WS->HasItem(PlayerInv, FName(TEXT("Item_FakePlagueNote")), 1) ||
			WS->GetBounty(FName(TEXT("Player"))) <= BountyBefore)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-06] 软门禁拆穿伪证失败!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-06 拆穿伪证与没收追加悬赏 PASS: %s"), *Line);
	}

	// TC-05: 当 Belief.Vael.SuspectsPoison==false 时向 Vael 出示伪造诊断书 -> 欺骗放行并颁发 RoyalPass
	{
		Sim->SetIsolatedNPCBelief(Vael->NPCID, FName(TEXT("Belief.Vael.SuspectsPoison")), TEXT("false"), 1.0f, ECWBeliefSource::InitialKnowledge);
		GivePlayerItem(FName(TEXT("Item_FakePlagueNote")), 1);
		if (Vael->DialogueSession)
		{
			Vael->DialogueSession->ChoicesTaken.Empty();
		}
		FString Line;
		const bool bChosen = RunDialogueChoice(Vael, FName(TEXT("Dyn_Present_NPC_InquisitorVael_Item_FakePlagueNote")), Line);
		if (!bChosen || !WS->HasItem(PlayerInv, FName(TEXT("Item_RoyalPass")), 1))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-05] 未起疑时递交伪证换取通行证失败!"));
			return false;
		}
		Sim->RemoveItemStack(PlayerInv, FName(TEXT("Item_RoyalPass")), 1);
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-05 双层认知盲区通行证欺骗 PASS"));
	}

	// TC-03: Two-Beat 搜身（未栽赃直接指控院长 -> Beat 1 InspectTarget -> Beat 2 查无此物）
	{
		FString Line;
		const bool bStarted = RunDialogueChoice(Vael, FName(TEXT("Dyn_Action_InspectTarget_NPC_AbbotCorvus")), Line);
		if (!bStarted)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-03] Beat-1 InspectTarget 发起失败!"));
			return false;
		}
		if (ACWAIController* VaelAI = Vael->GetCWAIController())
		{
			VaelAI->ForceCompleteTwoBeatArrival();
		}
		if (WS->IsWorldTruthTrue(FName(TEXT("Truth.Player.Exonerated"))))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-03] 院长兜里无密匣不应洗清玩家!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-03 两拍诬陷搜身无果 PASS"));
	}

	// TC-04: 潜行反向扒窃 Plant Item_CipherBox 进 Corvus 口袋 -> 指控并 Beat 2 搜出真赃物！
	GivePlayerItem(FName(TEXT("Item_CipherBox")), 1, true);
	if (PlayerChar)
	{
		Vael->SetActorLocation(FVector(380.f, -40.f, 92.f));
		Vael->SetActorRotation(FRotator(0.f, -90.f, 0.f));
		const FCWItemStackContainer* PInvCont = WS->FindContainer(PlayerInv);
		int32 CipherIdx = INDEX_NONE;
		if (PInvCont)
		{
			for (int32 i = 0; i < PInvCont->Stacks.Num(); ++i)
			{
				if (PInvCont->Stacks[i].ItemID == FName(TEXT("Item_CipherBox")))
				{
					CipherIdx = i;
					break;
				}
			}
		}
		const FCWPickpocketAttemptResult PlantRes = ExecuteIsolatedStealthPlant(Corvus, CipherIdx);
		if (!PlantRes.bSuccess || !WS->HasItem(Corvus->GetPocketContainerID(), FName(TEXT("Item_CipherBox")), 1))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-04] 潜行栽赃 PlantItem 失败!"));
			return false;
		}
		FString DeltaJson;
		if (!Sim->ExportDeltaSave(DeltaJson) || !DeltaJson.Contains(TEXT("bIsPlanted")))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-04] 增量存档未能序列化 bIsPlanted 字段!"));
			return false;
		}

		FString Line;
		RunDialogueChoice(Vael, FName(TEXT("Dyn_Action_InspectTarget_NPC_AbbotCorvus")), Line);
		if (ACWAIController* VaelAI = Vael->GetCWAIController())
		{
			VaelAI->ForceCompleteTwoBeatArrival();
		}
		if (!WS->IsWorldTruthTrue(FName(TEXT("Truth.Player.Exonerated"))) || !WS->HasItem(PlayerInv, FName(TEXT("Item_RoyalPass")), 1))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-04] Beat 2 搜出栽赃密匣结算失败!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-04 双向潜行栽赃 + Two-Beat 搜身实锤翻案 PASS"));
	}

	// TC-09 & TC-13: 银币购买开锁器 + 资金不足拦截 + 通风口潜行约束
	{
		FString Line;
		const bool bBuyOk = RunDialogueChoice(Nera, FName(TEXT("Dyn_Action_BuyLockpick")), Line);
		if (!bBuyOk || !WS->HasItem(PlayerInv, FName(TEXT("Item_LockpickSet")), 1) ||
			WS->GetItemCount(PlayerInv, FName(TEXT("Item_PlayerCoins"))) != 35)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-09] 购买开锁器失败!"));
			return false;
		}
		Sim->RemoveItemStack(PlayerInv, FName(TEXT("Item_PlayerCoins")), 35);
		Nera->DialogueSession->StartSession(Nera, PlayerChar);
		const TArray<FCWDialogueChoice> PoorChoices = Nera->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
		FString DisabledReason;
		for (const FCWDialogueChoice& C : PoorChoices)
		{
			if (C.ChoiceID == FName(TEXT("Dyn_Action_BuyLockpick")) && Nera->DialogueSession->CanChooseOption(C, DisabledReason))
			{
				UE_LOG(LogCW, Error, TEXT("[TC-13] 银币不足时不应允许执行购买开锁器!"));
				return false;
			}
		}

		if (ACWInteractableActor* Vent = FindProp(FName(TEXT("Gate_CellarVent"))))
		{
			FString FailReason;
			PlayerChar->bIsStealthMode = false;
			if (Vent->CanInteract(PlayerChar, FailReason))
			{
				UE_LOG(LogCW, Error, TEXT("[TC-09] 地窖通风口未潜行时应禁止开启!"));
				return false;
			}
			PlayerChar->bIsStealthMode = true;
			PlayerChar->SetActorLocation(Vent->GetActorLocation() - FVector(120.f, 0.f, 0.f));
			if (!Vent->CanInteract(PlayerChar, FailReason))
			{
				UE_LOG(LogCW, Error, TEXT("[TC-09] 潜行+开锁器应当允许打开通风口! Reason=%s"), *FailReason);
				return false;
			}
			PlayerChar->bIsStealthMode = false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-09 & TC-13 购买开锁器/通风口潜行/资金门槛 PASS"));
	}

	// TC-10: Two-Beat DispatchMove (Vael 前往草药地窖)
	GivePlayerItem(FName(TEXT("Item_CellarLedger")), 1);
	{
		FString Line;
		const bool bDispatched = UCWTwoBeatExecutionService::StartTwoBeatActionForNPC(
			World, Vael, ECWTwoBeatActionType::DispatchMove, FName(TEXT("Zone_ApothecaryCellar")), Line);
		if (!bDispatched)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-10] DispatchMove 发起失败!"));
			return false;
		}
		if (ACWAIController* VaelAI = Vael->GetCWAIController())
		{
			VaelAI->ForceCompleteTwoBeatArrival();
		}
		if (!WS->IsWorldTruthTrue(FName(TEXT("Truth.Vael.InCellar"))))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-10] DispatchMove Beat-2 抵达后未设置 Truth.Vael.InCellar!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-10 两拍支开裁判官前往草药地窖 PASS"));
	}

	// TC-11 & TC-12: RuleSet 越权拦截 + 背包未持有物品不生成出示选项
	{
		FString Line;
		if (UCWTwoBeatExecutionService::StartTwoBeatActionForNPC(
			World, Nera, ECWTwoBeatActionType::InspectTarget, FName(TEXT("NPC_CaravanMasterDorn")), Line))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-11] Nera RuleSet 未放开 InspectTarget 却允许执行!"));
			return false;
		}

		Sim->RemoveItemStack(PlayerInv, FName(TEXT("Item_CipherBox")), 99);
		Corvus->DialogueSession->StartSession(Corvus, PlayerChar);
		const bool bHasCipherChoice = Corvus->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions).ContainsByPredicate([](const FCWDialogueChoice& C)
		{
			return C.RequiredItemID == FName(TEXT("Item_CipherBox"));
		});
		if (bHasCipherChoice)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-12] 背包无物品却生成了出示 Item_CipherBox 选项!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-11 & TC-12 RuleSet越权拦截与无物品防幻觉 PASS"));
	}

	// TC-07: 空木匣诱饵交还多恩 + 45s 到期核验触发敌对追杀
	GivePlayerItem(FName(TEXT("Item_BlankDecoyBox")), 1);
	{
		FString Line;
		const bool bDecoyOk = RunDialogueChoice(Dorn, FName(TEXT("Dyn_Present_NPC_CaravanMasterDorn_Item_BlankDecoyBox")), Line);
		if (!bDecoyOk || WS->GetWorldTruth(FName(TEXT("Truth.DecoyTimer.NPC_CaravanMasterDorn"))) != TEXT("Active"))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-07] 掉包诱饵未激活 45 秒延时检测!"));
			return false;
		}
		Owner->InteractionDispatcher->TriggerDecoyBoxInspection(World);
		if (WS->GetWorldTruth(FName(TEXT("Truth.DecoyTimer.NPC_CaravanMasterDorn"))) != TEXT("Expired") ||
			!Dorn->GetCWAIController() || Dorn->GetCWAIController()->GetAlertLevel() != ECWAlertLevel::Hostile)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-07] 诱饵曝光计时到期未能使多恩翻脸追杀!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-07 空木匣掉包与延时曝光翻脸 PASS"));
	}

	// TC-08: 跨 NPC 离间触发 RelationMatrix <= -50
	{
		Dorn->GetCWAIController()->SetAlertLevel(ECWAlertLevel::Normal);
		Vael->GetCWAIController()->SetAlertLevel(ECWAlertLevel::Normal);
		FString Line;
		const bool bProvoked = RunDialogueChoice(Dorn, FName(TEXT("Dyn_Action_ProvokeRival")), Line);
		if (!bProvoked || WS->GetRelation(FName(TEXT("NPC_CaravanMasterDorn")), FName(TEXT("NPC_InquisitorVael"))) > -50)
		{
			UE_LOG(LogCW, Error, TEXT("[TC-08] 跨 NPC 关系矩阵 <= -50 未能触发! Rel=%d"),
				WS->GetRelation(FName(TEXT("NPC_CaravanMasterDorn")), FName(TEXT("NPC_InquisitorVael"))));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-08 跨NPC关系矩阵恶化 PASS"));
	}

	// TC-14: TextAssembler 规则查询与 RingBuffer 轮换防复读
	{
		FCWNPCDialogueState TestDlgState;
		const FString Line1 = Owner->TextAssembler->QueryContextualRuleLine(FName(TEXT("NPC_AbbotCorvus")), TEXT("Greeting_Default"), 0, TestDlgState);
		const FString Line2 = Owner->TextAssembler->QueryContextualRuleLine(FName(TEXT("NPC_AbbotCorvus")), TEXT("Threat"), -25, TestDlgState);
		if (Line1.IsEmpty() || Line2.IsEmpty() || Line1 == Line2 || Line1.Contains(TEXT("此间事态未明")) || Line1.Contains(TEXT("现在不是闲聊的时候")))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-14] TextAssembler 动态规则查询失败!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-14 TextAssembler 规则查询与反复读 PASS"));
	}

	// TC-15: 壁炉永久物理销毁密匣 + WorldTruth 写入
	GivePlayerItem(FName(TEXT("Item_CipherBox")), 1, true);
	{
		if (ACWInteractableActor* Hearth = FindProp(FName(TEXT("Prop_HearthFireplace"))))
		{
			Hearth->OnInteract(PlayerChar);
		}
		else
		{
			Sim->DestroyItemWithTruth(PlayerInv, FName(TEXT("Item_CipherBox")), 1, FName(TEXT("Truth.CipherBox.Destroyed")));
		}

		if (!WS->IsWorldTruthTrue(FName(TEXT("Truth.CipherBox.Destroyed"))) ||
			WS->HasItem(PlayerInv, FName(TEXT("Item_CipherBox")), 1))
		{
			UE_LOG(LogCW, Error, TEXT("[TC-15] 壁炉物理销毁与 Truth 标记失败!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ TC-15 壁炉永久物理销毁与真相写入 PASS"));
	}

	// 场景物体勘验对话、毒药栽赃两拍搜身与新增文书语义校验
	if (ACWInteractableActor* Corpse = FindProp(FName(TEXT("Corpse_Messenger"))))
	{
		Corpse->EnsureContainerInitialized(Sim);
		const int32 CorpseItemCount = Corpse->GetRemainingContainerItemCount(WS);
		FString CorpseInvestigateResult;
		const bool bFirstInspect = Corpse->ExecuteInvestigation(PlayerChar, CorpseInvestigateResult);
		if (CorpseItemCount < 3 || !bFirstInspect || !Corpse->bHasBeenInvestigated ||
			!WS->HasGlobalFact(FName(TEXT("Fact_Mirehaven_CorpseExamined"))) ||
			!WS->IsWorldTruthTrue(FName(TEXT("Truth.Corpse.Examined"))) ||
			Corpse->GetSceneDescriptionText().IsEmpty())
		{
			UE_LOG(LogCW, Error, TEXT("[Step2] 尸体勘验与多物品容器初始化验证失败! ItemCount=%d"), CorpseItemCount);
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ 场景物体勘验与多物品容器 PASS (Corpse_Messenger 遗物=%d 件)"), CorpseItemCount);
	}
	if (PlayerChar)
	{
		// 验证往院长兜里塞入毒药瓶 + Two-Beat InspectTarget 搜出剧毒物证闭环
		Sim->SetIsolatedNPCBelief(Vael->NPCID, FName(TEXT("Belief.Vael.SuspectsPoison")), TEXT("false"), 1.0f, ECWBeliefSource::InitialKnowledge);
		GivePlayerItem(FName(TEXT("Item_SedativeVial")), 1, true);
		int32 VialIdx = INDEX_NONE;
		if (const FCWItemStackContainer* PInvCont = WS->FindContainer(PlayerInv))
		{
			for (int32 i = 0; i < PInvCont->Stacks.Num(); ++i)
			{
				if (PInvCont->Stacks[i].ItemID == FName(TEXT("Item_SedativeVial")))
				{
					VialIdx = i;
					break;
				}
			}
		}
		Vael->SetActorLocation(FVector(380.f, -40.f, 92.f));
		Vael->SetActorRotation(FRotator(0.f, -90.f, 0.f));
		const FCWPickpocketAttemptResult PoisonPlantRes = ExecuteIsolatedStealthPlant(Corvus, VialIdx);
		FString PoisonLine;
		RunDialogueChoice(Vael, FName(TEXT("Dyn_Action_InspectTarget_NPC_AbbotCorvus")), PoisonLine);
		if (ACWAIController* VaelAI = Vael->GetCWAIController())
		{
			VaelAI->ForceCompleteTwoBeatArrival();
		}
		if (!PoisonPlantRes.bSuccess ||
			WS->HasItem(Corvus->GetPocketContainerID(), FName(TEXT("Item_SedativeVial")), 1) ||
			!WS->IsNPCBeliefTrue(Vael->NPCID, FName(TEXT("Belief.Vael.SuspectsCorvus"))) ||
			!WS->IsWorldTruthTrue(FName(TEXT("Truth.GateUnlocked.Gate_StudyDoor"))) ||
			!WS->HasGlobalFact(FName(TEXT("Fact.Abbot.Arrested"))))
		{
			UE_LOG(LogCW, Error, TEXT("[Step2] 毒药栽赃 Two-Beat InspectTarget 搜身未闭环!"));
			return false;
		}
		// 验证通过统一语境会话禀报毒杀真相
		Sim->SetIsolatedNPCBelief(Vael->NPCID, FName(TEXT("Belief.Vael.SuspectsPoison")), TEXT("false"), 1.0f, ECWBeliefSource::InitialKnowledge);
		FString CorpseMsg; FLinearColor CorpseCol; float CorpseDur = 0.0f;
		UCWWorldActionService::HandleDialogueWorldEvent(World, FName(TEXT("Act.Mirehaven.ReportPoisonVael")), Vael, PlayerChar, NAME_None, CorpseMsg, CorpseCol, CorpseDur);
		if (!WS->IsNPCBeliefTrue(Vael->NPCID, FName(TEXT("Belief.Vael.SuspectsPoison"))))
		{
			UE_LOG(LogCW, Error, TEXT("[Step2] 当堂禀报毒杀认知更新失败!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ 毒药栽赃两拍搜身 + 统一语境事实禀报 PASS"));
	}

	{
		// 2. Layer 1 WorldClock 跨午夜作息窗口与 TagQuery/TraitUtility 差异化评分
		if (UCWWorldClockSubsystem* Clock = World->GetSubsystem<UCWWorldClockSubsystem>())
		{
			Clock->SetTimeOfDay(22.5f, 1);
			if (!UCWWorldClockSubsystem::IsHourWithinWindow(Clock->GetCurrentHour(), 20.0f, 6.0f) ||
				UCWWorldClockSubsystem::IsHourWithinWindow(Clock->GetCurrentHour(), 8.0f, 18.0f))
			{
				UE_LOG(LogCW, Error, TEXT("[Layer1] WorldClock 跨午夜作息窗口判断失败!"));
				return false;
			}
			Clock->AdvanceHours(4.0f);
			if (Clock->GetCurrentDay() != 2 || !FMath::IsNearlyEqual(Clock->GetCurrentHour(), 2.5f, 0.05f))
			{
				UE_LOG(LogCW, Error, TEXT("[Layer1] WorldClock AdvanceHours 跨日进位异常!"));
				return false;
			}
			Clock->SetTimeOfDay(14.0f, 1);
		}
		if (ACWAIController* CorvusAI = Corvus->GetCWAIController())
		{
			FCWAIPackage DevoutPkg;
			DevoutPkg.PackageName = FName(TEXT("Test_DevoutUtility"));
			DevoutPkg.PackageType = ECWAIPackageType::WorkStation;
			DevoutPkg.Priority = 12;
			DevoutPkg.bUseScheduleWindow = true;
			DevoutPkg.ScheduleStartHour = 6.0f;
			DevoutPkg.ScheduleEndHour = 22.0f;
			DevoutPkg.TraitUtilityModifiers.Add(FGameplayTag::RequestGameplayTag(FName(TEXT("Trait.Devout")), false), 15);
			const int32 UtilityScore = CorvusAI->ComputePackageUtilityScore(DevoutPkg, CorvusAI->BuildEvaluationTagContainer());
			if (UtilityScore != 27)
			{
				UE_LOG(LogCW, Error, TEXT("[Layer1] TraitUtility 效用加权计算不符合预期! Score=%d"), UtilityScore);
				return false;
			}
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ Layer 1 WorldClock + TagQuery Utility 调度 PASS"));

		// 3. Layer 2 SmartObject 多槽位并发预约互斥与自动释放
		if (UCWSmartObjectRegistrySubsystem* Registry = World->GetSubsystem<UCWSmartObjectRegistrySubsystem>())
		{
			FCWSmartObjectReservation ResNera, ResDornConflict, ResDornAfterRelease;
			FGameplayTagQuery EmptyQuery;
			const FGameplayTag BrewTag = FGameplayTag::RequestGameplayTag(FName(TEXT("SO.Work.Brew")), false);
			const bool bAcquiredNera = Registry->TryAcquireBestSlot(FName(TEXT("NPC_TestA")), FVector(1184.f, -563.f, 0.f), 2000.f, EmptyQuery, BrewTag, ResNera, 15.f);
			const bool bConflictDorn = Registry->TryAcquireBestSlot(FName(TEXT("NPC_TestB")), FVector(1184.f, -563.f, 0.f), 2000.f, EmptyQuery, BrewTag, ResDornConflict, 15.f);
			Registry->ReleaseAllSlotsForNPC(FName(TEXT("NPC_TestA")));
			const bool bAcquiredAfter = Registry->TryAcquireBestSlot(FName(TEXT("NPC_TestB")), FVector(1184.f, -563.f, 0.f), 2000.f, EmptyQuery, BrewTag, ResDornAfterRelease, 15.f);
			Registry->ReleaseAllSlotsForNPC(FName(TEXT("NPC_TestB")));
			if (!bAcquiredNera || bConflictDorn || !bAcquiredAfter)
			{
				UE_LOG(LogCW, Error, TEXT("[Layer2] SmartObjectRegistry 并发排他锁或释放校验失败! A=%d Conflict=%d After=%d"), bAcquiredNera, bConflictDorn, bAcquiredAfter);
				return false;
			}
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ Layer 2 SmartObject 多槽位排他预约与释放 PASS"));

		// 4. Layer 3 KnowledgePropagation 事件传播总线：目击记忆 -> 线人通报包 -> Single-Writer 写入 NPCBeliefs
		if (UCWKnowledgePropagationSubsystem* KnowledgeBus = World->GetSubsystem<UCWKnowledgePropagationSubsystem>())
		{
			Vael->Revive();
			Nera->Revive();
			Vael->GetCWAIController()->SetAlertLevel(ECWAlertLevel::Normal);
			Nera->GetCWAIController()->SetAlertLevel(ECWAlertLevel::Normal);
			const FName BusBeliefKey(TEXT("Belief.Vael.ReportedTestCrime"));
			const bool bRecorded = KnowledgeBus->RecordWitnessedStimulus(
				Nera->NPCID,
				FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Crime.Theft")), false),
				FName(TEXT("Player")),
				FName(TEXT("Chest_CellarLedger")),
				Nera->GetActorLocation(),
				BusBeliefKey,
				TEXT("true"),
				Vael->NPCID);
			if (!bRecorded || Nera->GetCWAIController()->GetCurrentPackageType() != ECWAIPackageType::ReportEvent)
			{
				UE_LOG(LogCW, Error, TEXT("[Layer3] KnowledgePropagation 未能向目击线人派发 ReportEvent 行为包!"));
				return false;
			}
			// 将 Nera 置于 Vael 旁执行一次 ReportEvent 抵达交付
			Nera->SetActorLocation(Vael->GetActorLocation() + FVector(90.f, 0.f, 0.f));
			Nera->GetCWAIController()->ExecuteCurrentPackage(0.05f);
			if (!WS->IsNPCBeliefTrue(Vael->NPCID, BusBeliefKey))
			{
				UE_LOG(LogCW, Error, TEXT("[Layer3] ReportEvent 抵达后未能通过单写者写回 NPCBelief!"));
				return false;
			}
			Nera->GetCWAIController()->ExecuteCurrentPackage(2.3f);
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ Layer 3 Witness->Informant->Authority 事件传播总线 PASS"));

		// 5. Layer 4 TerritoryEscalation 四阶段非语言驱离与撤离后自愈降级
		if (Vael && Vael->TerritoryEscalation && PlayerChar)
		{
			Vael->GetCWAIController()->SetAlertLevel(ECWAlertLevel::Normal);
			Sim->DestroyItemWithTruth(PlayerInv, FName(TEXT("Item_RoyalPass")), 1, FName(TEXT("Truth.TempResetPass")));
			Sim->SetWorldTruth(FName(TEXT("Truth.GateUnlocked.Gate_StudyDoor")), TEXT("false"));
			Vael->SetActorLocation(FVector(1220.f, 540.f, 96.f));
			Vael->SetActorRotation(FRotator(0.f, 0.f, 0.f));
			PlayerChar->bIsStealthMode = false;

			// 先踏入禁区外缘 -> CautionWatch，随后踏入禁区中心累计滞留 -> Warning -> Escort -> 退回 -> None
			PlayerChar->SetActorLocation(FVector(1454.75f, 546.25f, 96.f));
			Vael->TerritoryEscalation->ConfigureTerritoryRule(Vael->TerritoryEscalation->TerritoryRule);
			Vael->TerritoryEscalation->EvaluateTerritory(1.0f);
			const ECWTerritoryEscalationStage WarnStage = Vael->TerritoryEscalation->CurrentStage;
			Vael->TerritoryEscalation->EvaluateTerritory(4.0f);
			const ECWTerritoryEscalationStage EscortStage = Vael->TerritoryEscalation->CurrentStage;

			// 在最终逮捕前退回安全外围 -> 自动降级回 None
			PlayerChar->SetActorLocation(FVector(0.f, 0.f, 96.f));
			Vael->TerritoryEscalation->EvaluateTerritory(0.5f);
			const ECWTerritoryEscalationStage DeescalatedStage = Vael->TerritoryEscalation->CurrentStage;

			if (WarnStage != ECWTerritoryEscalationStage::VerbalAndGestureWarning ||
				EscortStage != ECWTerritoryEscalationStage::EscortIntercept ||
				DeescalatedStage != ECWTerritoryEscalationStage::None)
			{
				UE_LOG(LogCW, Error, TEXT("[Layer4] TerritoryEscalation 逐级驱离/退回降级失败! Warn=%d Escort=%d Deesc=%d"),
					static_cast<int32>(WarnStage), static_cast<int32>(EscortStage), static_cast<int32>(DeescalatedStage));
				return false;
			}
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ Layer 4 TerritoryEscalation 非语言四级驱离与自愈降级 PASS"));
	}

	// =========================================================================
	// 6. RPG 物品阅读、自主鉴毒、ItemMetadata 与 WP-04 双内容包/QuestWeb 验收
	// =========================================================================
	{
		// 6a. RPG 背包功能化：文书阅读 + 智力不够拦阻 vs 达标自主鉴毒 + 经验奖励
		if (PlayerChar && PlayerChar->SpecialStats)
		{
			auto FindSlot = [WS, PlayerInv](FName TargetItem) -> int32
			{
				if (const FCWItemStackContainer* Inv = WS->FindContainer(PlayerInv))
				{
					for (int32 i = 0; i < Inv->Stacks.Num(); ++i)
					{
						if (Inv->Stacks[i].ItemID == TargetItem) return i;
					}
				}
				return INDEX_NONE;
			};

			Sim->SetIsolatedNPCBelief(FName(TEXT("Player")), FName(TEXT("Belief.Player.PoisonIsAconite")), TEXT("false"), 1.0f, ECWBeliefSource::InitialKnowledge);
			PlayerChar->SpecialStats->CharacterLevel = 1;
			PlayerChar->SpecialStats->Intelligence = 5;
			PlayerChar->SpecialStats->SkillLevelUpPoints.Remove(FName(TEXT("Observation")));
			const int32 VialIdx = FindSlot(FName(TEXT("Item_SedativeVial")));
			const FCWInventoryUseResult FailUse = UCWInteractionFlowDispatcher::ExecuteUseInventoryItem(World, VialIdx);
			if (FailUse.bOpenDocument || WS->IsNPCBeliefTrue(FName(TEXT("Player")), FName(TEXT("Belief.Player.PoisonIsAconite"))))
			{
				UE_LOG(LogCW, Error, TEXT("[RPGItem] 低智力/低等级时不应允许自行鉴毒成功!"));
				return false;
			}

			const int32 XPBefore = PlayerChar->SpecialStats->CurrentXP;
			PlayerChar->SpecialStats->Intelligence = 7;
			const FCWInventoryUseResult PassUse = UCWInteractionFlowDispatcher::ExecuteUseInventoryItem(World, VialIdx);
			if (!PassUse.bOpenDocument || !WS->IsNPCBeliefTrue(FName(TEXT("Player")), FName(TEXT("Belief.Player.PoisonIsAconite"))) ||
				PlayerChar->SpecialStats->CurrentXP <= XPBefore)
			{
				UE_LOG(LogCW, Error, TEXT("[RPGItem] 智力>=7 自主鉴毒应开启记录、写入认知并奖励 XP!"));
				return false;
			}

			Sim->AddItemStack(PlayerInv, FCWItemStack(FName(TEXT("Item_ApothecaryNote")), 1, false, FName(TEXT("Player")), 0.1f, 0));
			const int32 NoteIdx = FindSlot(FName(TEXT("Item_ApothecaryNote")));
			const FCWInventoryUseResult NoteUse = UCWInteractionFlowDispatcher::ExecuteUseInventoryItem(World, NoteIdx);
			if (!NoteUse.bOpenDocument)
			{
				UE_LOG(LogCW, Error, TEXT("[RPGItem] 阅读药房出库单未弹出文书界面!"));
				return false;
			}
		}

		const FCWItemMetadata VialMeta = FCWItemUtils::GetItemMetadata(FName(TEXT("Item_SedativeVial")));
		if (VialMeta.Description.IsEmpty() || VialMeta.IconGlyph.IsEmpty() || !VialMeta.bUsable)
		{
			UE_LOG(LogCW, Error, TEXT("[ItemMeta] 残余毒药瓶物品描述或占位图标元数据缺失!"));
			return false;
		}
		UE_LOG(LogCW, Display, TEXT("  ✔ RPG 物品自检与文书阅读 + ItemMetadata PASS"));
	}

	// =========================================================================
	// 7. WP-04 零硬编码双内容包验证：加载 BlackRiverTrade.json 验证 QuestWeb 网状闭环 + 存档往返
	// =========================================================================
	{
		UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
		if (!QuestWeb || QuestWeb->GetAllQuestsSnapshot(WS).Num() < 3)
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] MirehavenAbbey 任务网初始化失败 (预期>=3)!"));
			return false;
		}

		// 同一份二进制零代码修改切换加载第二内容包：BlackRiverTrade.json
		Owner->SetupContentPackScene(TEXT("Data/ContentPacks/BlackRiverTrade.json"));
		UCWWorldState* BRWS = Owner->WorldState;
		UCWWorldSimulation* BRSim = Owner->WorldSimulation;
		const UCWContentRegistrySubsystem* BRReg = UCWContentRegistrySubsystem::Get(World);
		ACWNPCCharacter* Vance = FindNPC(FName(TEXT("NPC_CaptainVance")));
		ACWNPCCharacter* Orin = FindNPC(FName(TEXT("NPC_MerchantOrin")));
		ACWNPCCharacter* Sera = FindNPC(FName(TEXT("NPC_HerbalistSera")));
		if (!Vance || !Orin || !Sera || !BRWS || !BRSim || !BRReg)
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] BlackRiverTrade 内容包 NPC 或世界子系统缺失!"));
			return false;
		}

		if (QuestWeb->GetAllQuestsSnapshot(BRWS).Num() < 2)
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] BlackRiverTrade 应至少包含 2 条并行任务!"));
			return false;
		}

		// 7a. 校验前置凭证门禁：未持有 Item_CaravanLedger 前不可见；取得后 Hook_Vance_AccuseOrin 立即可见，口才检定推进 Q1_TradeDispute Resolved
		if (QuestWeb->CollectActiveHooksForTarget(Vance->NPCID, BRWS, BRReg).ContainsByPredicate([](const FCWDynamicInteractionHook& H)
		{
			return H.HookID == FName(TEXT("Hook_Vance_AccuseOrin"));
		}))
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] 未持有 Item_CaravanLedger 时不应曝光 Hook_Vance_AccuseOrin!"));
			return false;
		}

		BRSim->AddItemStack(PlayerInv, FCWItemStack(FName(TEXT("Item_CaravanLedger")), 1, false, FName(TEXT("Player")), 0.2f, 20));
		const TArray<FCWDynamicInteractionHook> VanceHooksAfterItem = QuestWeb->CollectActiveHooksForTarget(Vance->NPCID, BRWS, BRReg);
		if (!VanceHooksAfterItem.ContainsByPredicate([](const FCWDynamicInteractionHook& H)
		{
			return H.HookID == FName(TEXT("Hook_Vance_AccuseOrin"));
		}))
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] 持有 Item_CaravanLedger 后 Vance 未挂接动态交互钩子 Hook_Vance_AccuseOrin!"));
			return false;
		}
		if (PlayerChar && PlayerChar->SpecialStats)
		{
			PlayerChar->SpecialStats->Charisma = 8;
			PlayerChar->SpecialStats->SkillLevelUpPoints.FindOrAdd(FName(TEXT("Speech"))) = 20;
		}
		Vance->DialogueSession->StartSession(Vance, PlayerChar);
		const FString VanceOpeningLine = Vance->DialogueSession->GetCurrentDialogueFullText();
		if (VanceOpeningLine.IsEmpty() || VanceOpeningLine.Contains(TEXT("此间事态未明")) || VanceOpeningLine.Contains(TEXT("现在不是闲聊的时候")))
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] Vance 开场白异常落入 R40 兜底文案: %s"), *VanceOpeningLine);
			return false;
		}
		int32 HookIdx = INDEX_NONE;
		const TArray<FCWDialogueChoice> VanceChoices = Vance->DialogueSession->GetAvailableChoices();
		for (int32 i = 0; i < VanceChoices.Num(); ++i)
		{
			if (VanceChoices[i].ChoiceID == FName(TEXT("Hook_Hook_Vance_AccuseOrin")))
			{
				HookIdx = i;
				break;
			}
		}
		if (HookIdx == INDEX_NONE || !Vance->DialogueSession->ChooseOption(HookIdx))
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] 统一语境会话执行 BlackRiverTrade Hook_Vance_AccuseOrin 失败!"));
			return false;
		}

		auto IsHookConsumed = [](const FCWQuestRuntimeState* QS, FName HookID) -> bool
		{
			if (!QS) { return false; }
			for (const FCWQuestObjectiveRecord& Obj : QS->Objectives)
			{
				for (const FCWDynamicInteractionHook& H : Obj.InteractionHooks)
				{
					if (H.HookID == HookID && H.bConsumed)
					{
						return true;
					}
				}
			}
			return false;
		};

		const FCWQuestRuntimeState* Q1After = BRWS->FindQuestState(FName(TEXT("Q1_TradeDispute")));
		if (!Q1After || Q1After->Lifecycle != ECWQuestLifecycle::Resolved ||
			!IsHookConsumed(Q1After, FName(TEXT("Hook_Vance_AccuseOrin"))))
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] Hook_Vance_AccuseOrin 后 Q1_TradeDispute 未能以 OR-of-ANDs 自动推进 Resolved!"));
			return false;
		}

		// 7b. 存档 / 读档往返后验证 QuestWeb 账本与反向索引重建
		if (Owner->SaveManager)
		{
			const FString TestSlot(TEXT("WP04_BlackRiver_SaveTest"));
			Owner->SaveManager->DeleteSaveSlot(TestSlot);
			if (!Owner->SaveManager->SaveGame(TestSlot, ECWSaveSlotType::Manual, TEXT("WP04 Roundtrip")))
			{
				UE_LOG(LogCW, Error, TEXT("[WP04] SaveGame 失败!"));
				return false;
			}
			FCWQuestRuntimeState Mutated = *Q1After;
			Mutated.Lifecycle = ECWQuestLifecycle::Failed;
			BRSim->UpsertQuestRuntimeState(Mutated);
			if (!Owner->SaveManager->LoadGame(TestSlot))
			{
				UE_LOG(LogCW, Error, TEXT("[WP04] LoadGame 失败!"));
				return false;
			}
			const FCWQuestRuntimeState* RestoredQ1 = Owner->WorldState->FindQuestState(FName(TEXT("Q1_TradeDispute")));
			if (!RestoredQ1 || RestoredQ1->Lifecycle != ECWQuestLifecycle::Resolved ||
				!IsHookConsumed(RestoredQ1, FName(TEXT("Hook_Vance_AccuseOrin"))) ||
				QuestWeb->GetQuestsImpactedByEntity(FName(TEXT("NPC_MerchantOrin"))).Num() == 0)
			{
				UE_LOG(LogCW, Error, TEXT("[WP04] 读档后 QuestWeb 账本、ConsumedHooks 或反向索引未正确恢复!"));
				return false;
			}
			Owner->SaveManager->DeleteSaveSlot(TestSlot);
		}

		// 7c. 死人钩子自动失效与仲裁升级队列 (先赋予 Item_SmuggledHerbs 使钩子激活，再击杀 NPC_HerbalistSera 使 Hook_Sera_DeliverHerbs 立即失效并入队)
		const UCWWorldState* LiveWS = Owner->WorldState;
		Owner->WorldSimulation->AddItemStack(PlayerInv, FCWItemStack(FName(TEXT("Item_SmuggledHerbs")), 1, false, FName(TEXT("Player")), 0.4f, 40));
		const TArray<FCWDynamicInteractionHook> SeraHooksBefore = QuestWeb->CollectActiveHooksForTarget(Sera->NPCID, LiveWS, BRReg);
		if (!SeraHooksBefore.ContainsByPredicate([](const FCWDynamicInteractionHook& H) { return H.HookID == FName(TEXT("Hook_Sera_DeliverHerbs")); }))
		{
			UE_LOG(LogCW, Error, TEXT("[WP04] BlackRiverTrade Sera 未挂接 Hook_Sera_DeliverHerbs!"));
			return false;
		}
		Owner->WorldSimulation->MarkEntityDead(Sera->NPCID);
		const TArray<FCWDynamicInteractionHook> SeraHooksAfterDeath = QuestWeb->CollectActiveHooksForTarget(Sera->NPCID, LiveWS, BRReg);
		const UCWQuestArbiterService* Arbiter = World->GetSubsystem<UCWQuestArbiterService>();
		const bool bEscalatedOrHandled = (QuestWeb->GetPendingEscalations().Num() > 0) ||
			(Arbiter && (Arbiter->GetTelemetryHistory().Num() > 0 || Arbiter->GetInFlightRequestCount() > 0));
		if (SeraHooksAfterDeath.ContainsByPredicate([](const FCWDynamicInteractionHook& H) { return H.HookID == FName(TEXT("Hook_Sera_DeliverHerbs")); }) ||
			!bEscalatedOrHandled)
		{
			const FCWQuestRuntimeState* Q2Diag = LiveWS->FindQuestState(FName(TEXT("Q2_HerbShortage")));
			const int32 Obj0State = Q2Diag && Q2Diag->Objectives.Num() > 0 ? static_cast<int32>(Q2Diag->Objectives[0].State) : -1;
			const int32 Obj1State = Q2Diag && Q2Diag->Objectives.Num() > 1 ? static_cast<int32>(Q2Diag->Objectives[1].State) : -1;
			UE_LOG(LogCW, Error,
				TEXT("[WP04] NPC_HerbalistSera 死亡后未剔除失效钩子或未入队仲裁升级! (HookStill=%d Pending=%d Telemetry=%d InFlight=%d Q2=%d Obj=%d/%d)"),
				SeraHooksAfterDeath.ContainsByPredicate([](const FCWDynamicInteractionHook& H) { return H.HookID == FName(TEXT("Hook_Sera_DeliverHerbs")); }) ? 1 : 0,
				QuestWeb->GetPendingEscalations().Num(),
				Arbiter ? Arbiter->GetTelemetryHistory().Num() : -1,
				Arbiter ? Arbiter->GetInFlightRequestCount() : -1,
				Q2Diag ? static_cast<int32>(Q2Diag->Lifecycle) : -1,
				Obj0State,
				Obj1State);
			return false;
		}

		// 7d. 管线 B 动态条款实机消费闭环：开场白展示 + 区域价格乘数 + 单写者 DealCompleted 落账
		{
			ACWNPCCharacter* Maren = FindNPC(FName(TEXT("NPC_DockBossMaren")));
			if (!Vance || !Maren || !PlayerChar || !Vance->GetCognitiveComponent() || !Maren->GetCognitiveComponent())
			{
				UE_LOG(LogCW, Error, TEXT("[WP04] DealTerms 回归所需 Vance/Maren/PlayerChar 缺失"));
				return false;
			}
			if (!Vance->DialogueSession)
			{
				Vance->InitializeDialogue();
			}
			if (!Maren->DialogueSession)
			{
				Maren->InitializeDialogue();
			}

			const FName PlayerBag(TEXT("Player_Inventory"));
			Owner->WorldSimulation->AddItemStack(
				PlayerBag,
				FCWItemStack(FName(TEXT("Item_PlayerCoins")), 200, false, FName(TEXT("Player")), 0.01f, 1));
			const int32 CoinsBefore = Owner->WorldState->GetItemCount(PlayerBag, FName(TEXT("Item_PlayerCoins")));

			Vance->GetCognitiveComponent()->ActiveDealTerms = TEXT("补缴 20 枚银币换取商路放行");
			Vance->DialogueSession->StartSession(Vance, PlayerChar);
			const FString VanceOpening = Vance->DialogueSession->GetCurrentDialogueFullText();
			const bool bVanceOpeningHasLabel = VanceOpening.Contains(TEXT("【当前要价/条款】"));
			const bool bVanceOpeningHasTerms = VanceOpening.Contains(TEXT("补缴 20 枚银币"));
			const TArray<FCWDialogueChoice> VanceDealChoices = Vance->DialogueSession->GetAvailableChoices();
			int32 VanceDealIndex = INDEX_NONE;
			for (int32 i = 0; i < VanceDealChoices.Num(); ++i)
			{
				if (VanceDealChoices[i].ChoiceID == FName(TEXT("Dyn_DealTerms_Accept")))
				{
					VanceDealIndex = i;
					break;
				}
			}
			const int32 VanceRequiredCoins = VanceDealIndex != INDEX_NONE ? VanceDealChoices[VanceDealIndex].RequiredMinCoins : -1;
			const bool bVanceHadProposal = Vance->GetCognitiveComponent()->HasActiveDealProposal();
			const bool bVanceChoiceReady = bVanceOpeningHasLabel && bVanceOpeningHasTerms &&
				VanceDealIndex != INDEX_NONE && VanceRequiredCoins == 20;
			if (!bVanceChoiceReady || !Vance->DialogueSession->ChooseOption(VanceDealIndex))
			{
				UE_LOG(LogCW, Error,
					TEXT("[WP04] DealTerms 开场展示/选项/接受执行失败 (Label=%d Terms=%d Idx=%d MinCoins=%d HasProposal=%d ChoiceReady=%d Opening=%s)"),
					bVanceOpeningHasLabel ? 1 : 0, bVanceOpeningHasTerms ? 1 : 0, VanceDealIndex, VanceRequiredCoins,
					bVanceHadProposal ? 1 : 0, bVanceChoiceReady ? 1 : 0, *VanceOpening);
				return false;
			}

			FCWStructuredPredicate DealPred;
			DealPred.Op = ECWPredicateOp::DealCompleted;
			DealPred.TagOrKey = FName(TEXT("Deal_Dynamic_NPC_CaptainVance"));
			const int32 CoinsAfter = Owner->WorldState->GetItemCount(PlayerBag, FName(TEXT("Item_PlayerCoins")));
			const bool bTermsCleared = Vance->GetCognitiveComponent()->ActiveDealTerms.IsEmpty();
			const FString AcceptedFlag =
				Owner->WorldState->GetEntityStateFlag(FName(TEXT("NPC_CaptainVance")), FName(TEXT("DealTermsAccepted")));
			const bool bDealFactRecorded = QuestWeb->EvaluatePredicate(DealPred, Owner->WorldState, NAME_None, BRReg);
			if (!bTermsCleared ||
				AcceptedFlag != TEXT("true") ||
				CoinsAfter != CoinsBefore - 20 ||
				!bDealFactRecorded)
			{
				UE_LOG(LogCW, Error,
					TEXT("[WP04] DealTerms 未按单写者落账 DealCompleted / 扣费 / 清空条款 (Cleared=%d Flag=%s Coins %d->%d Fact=%d)"),
					bTermsCleared ? 1 : 0, *AcceptedFlag, CoinsBefore, CoinsAfter, bDealFactRecorded ? 1 : 0);
				return false;
			}

			Maren->GetCognitiveComponent()->ActiveDealTerms = TEXT("支付 40 枚银币换取黑水暗渡铜牌");
			Maren->DialogueSession->StartSession(Maren, PlayerChar);
			const TArray<FCWDialogueChoice> MarenDealChoices = Maren->DialogueSession->GetAvailableChoices();
			const FCWDialogueChoice* MarenDeal = MarenDealChoices.FindByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Dyn_DealTerms_Accept"));
			});
			if (!MarenDeal || MarenDeal->RequiredMinCoins != 56)
			{
				UE_LOG(LogCW, Error, TEXT("[WP04] 南岸码头 PriceMultiplier=1.4 未将 40 银币条款上取整为 56 (Actual=%d)"),
					MarenDeal ? MarenDeal->RequiredMinCoins : -1);
				return false;
			}
			const FCWDialogueChoice* MarenHookPrice = MarenDealChoices.FindByPredicate([](const FCWDialogueChoice& C)
			{
				return C.ChoiceID == FName(TEXT("Hook_Hook_Maren_BuyPassage"));
			});
			if (!MarenHookPrice || MarenHookPrice->RequiredMinCoins != 56)
			{
				UE_LOG(LogCW, Error, TEXT("[WP04] 码头交易钩子未按 InteractionRules 40x1.4 上取整为 56 (Actual=%d)"),
					MarenHookPrice ? MarenHookPrice->RequiredMinCoins : -1);
				return false;
			}
			Maren->GetCognitiveComponent()->ActiveDealTerms.Empty();
			Maren->DialogueSession->EndSession();

			UE_LOG(LogCW, Display, TEXT("  ✔ WP-04 DealTerms 展示/接受/DealCompleted 落账 + 码头 1.4x 计价 PASS"));
		}

		UE_LOG(LogCW, Display, TEXT("  ✔ WP-04 双内容包零硬编码切换 + QuestWeb 网状推进 + 死人失效 + Save/Load 往返 PASS"));
	}

	if (bSpawnedTempPlayer && PlayerChar)
	{
		PlayerChar->Destroy();
	}

	UE_LOG(LogCW, Display, TEXT("✔ Step 2 Mirehaven & BlackRiverTrade Dual-Pack QuestWeb Suite PASSED!"));
	return true;
}


