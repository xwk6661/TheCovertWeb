// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWTwoBeatExecutionService.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Interaction/CWWorldActionService.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Dialogue/CWTextAssembler.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCStrategyService.h"
#include "Core/CWGameModeBase.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Core/CWLog.h"

namespace
{
	ACWNPCCharacter* FindTwoBeatNPCByID(UWorld* World, FName NPCID)
	{
		if (!World || NPCID.IsNone())
		{
			return nullptr;
		}
		if (const UCWSpatialRegistrySubsystem* Spatial = World->GetSubsystem<UCWSpatialRegistrySubsystem>())
		{
			return Spatial->FindNPCByID(NPCID, false);
		}
		return nullptr;
	}
}

bool UCWTwoBeatExecutionService::StartTwoBeatActionForNPC(
	UWorld* World,
	ACWNPCCharacter* ActingNPC,
	ECWTwoBeatActionType ActionType,
	FName TargetID,
	FString& OutBeat1Dialogue)
{
	OutBeat1Dialogue.Empty();
	if (!World || !ActingNPC || ActingNPC->IsDead())
	{
		return false;
	}
	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldState || !GM->WorldSimulation)
	{
		return false;
	}
	if (ActingNPC->ActionRuleSet && !ActingNPC->ActionRuleSet->IsVerbAllowed(ActionType))
	{
		return false;
	}

	FVector DestLoc = ActingNPC->GetActorLocation();
	if (ACWNPCCharacter* TargetNPC = FindTwoBeatNPCByID(World, TargetID))
	{
		DestLoc = TargetNPC->GetActorLocation();
	}
	else if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World))
	{
		if (const FCWContentZoneSpec* Zone = Registry->FindZoneSpec(TargetID))
		{
			DestLoc = Zone->Center;
		}
	}

	ACWAIController* AI = ActingNPC->GetCWAIController();
	if (!AI)
	{
		return false;
	}
	{
		if (ActionType == ECWTwoBeatActionType::EvadeFlee)
		{
			AI->ReleaseActiveSmartObjectSlot();
			FCWAIPackage FleePkg;
			FleePkg.PackageName = FName(*FString::Printf(TEXT("Cog_EvadeFlee_%s"), *ActingNPC->NPCID.ToString()));
			FleePkg.PackageType = ECWAIPackageType::Flee;
			FleePkg.Priority = 90;
			FleePkg.TargetEntityID = TargetID;
			FleePkg.AnchorLocation = ActingNPC->GetActorLocation();
			AI->EnqueueDynamicPackage(FleePkg);
			OutBeat1Dialogue = TEXT("别过来……我不想惹麻烦！");
			return true;
		}
		AI->StartTwoBeatAction(ActionType, TargetID, DestLoc, ActionType == ECWTwoBeatActionType::EngageSocial ? 1.0f : 1.5f);
	}

	if (GM->TextAssembler)
	{
		const int32 Rel = GM->WorldState->GetRelation(ActingNPC->NPCID, FName(TEXT("Player")), 0);
		// 仅当内容包显式配置了 Beat1_Inspect 规则时采用，禁止回落 R40 兜底台词短路下方默认指证台词
		OutBeat1Dialogue = GM->TextAssembler->QueryContextualRuleLine(
			ActingNPC->NPCID, TEXT("Beat1_Inspect"), Rel, ActingNPC->DialogueState, false);
	}
	if (OutBeat1Dialogue.IsEmpty())
	{
		const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
		const FString TargetDisplay = Registry ? Registry->ResolveEntityDisplayName(TargetID) : TargetID.ToString();
		OutBeat1Dialogue = FString::Printf(TEXT("站着别动！既有疑点指向【%s】，我这便过去当面查验！"), *TargetDisplay);
	}
	return true;
}

FCWPickpocketAttemptResult UCWTwoBeatExecutionService::ExecutePlantItemAttempt(
	UWorld* World,
	ACWNPCCharacter* TargetNPC,
	int32 PlayerInvIndex)
{
	FCWPickpocketAttemptResult Result;
	if (!World || !TargetNPC)
	{
		return Result;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	ACWCharacter* PlayerChar = Cast<ACWCharacter>(PlayerPawn);
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		return Result;
	}

	if (!PlayerChar || !PlayerChar->IsInStealthMode())
	{
		Result.bValidAttempt = true;
		Result.NotificationMsg = TEXT("【潜行塞入失败】必须处于潜行蹲伏 [Ctrl/C] 且避开视线盲区才能暗中塞入物品！");
		Result.NotificationColor = FLinearColor(1.0f, 0.35f, 0.25f);
		return Result;
	}

	const FName PlayerInv(TEXT("Player_Inventory"));
	const FCWItemStackContainer* PlayerCont = GM->WorldState->FindContainer(PlayerInv);
	if (!PlayerCont || !PlayerCont->Stacks.IsValidIndex(PlayerInvIndex))
	{
		Result.bValidAttempt = true;
		Result.NotificationMsg = TEXT("无效的背包道具槽位。");
		Result.NotificationColor = FLinearColor(1.0f, 0.4f, 0.2f);
		return Result;
	}

	const FCWItemStack SelectedStack = PlayerCont->Stacks[PlayerInvIndex];
	if (SelectedStack.Count <= 0 || !SelectedStack.bCanPlant)
	{
		Result.bValidAttempt = true;
		Result.NotificationMsg = TEXT("该物品体积或性质不允许暗中塞入他人随身口袋！");
		Result.NotificationColor = FLinearColor(1.0f, 0.4f, 0.2f);
		return Result;
	}

	bool bWitnessed = TargetNPC->CanSeeActor(PlayerChar);
	if (!bWitnessed)
	{
		if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
		{
			TArray<ACWNPCCharacter*> NearbyNPCs;
			Spatial->QueryNPCsInRadius(PlayerChar->GetActorLocation(), 1400.0f, NearbyNPCs, true);
			for (ACWNPCCharacter* Other : NearbyNPCs)
			{
				if (Other && Other != TargetNPC && !Other->IsDead() && Other->CanSeeActor(PlayerChar))
				{
					bWitnessed = true;
					break;
				}
			}
		}
	}

	Result.bValidAttempt = true;
	if (bWitnessed)
	{
		Result.bSuccess = false;
		Result.bShouldCloseModal = true;
		GM->WorldSimulation->AddBounty(FName(TEXT("Player")), 25);
		if (ACWAIController* AI = TargetNPC->GetCWAIController())
		{
			AI->EmitBark(FText::FromString(TEXT("喂！你的手往我兜里塞什么东西？！")));
			AI->TriggerHostileCombat(PlayerChar);
		}
		Result.NotificationMsg = TEXT("【潜行暴露！】你在众目睽睽之下试图往NPC口袋塞物被当场抓获！");
		Result.NotificationColor = FLinearColor(1.0f, 0.15f, 0.15f);
		return Result;
	}

	if (GM->WorldSimulation->PlantItem(PlayerInv, TargetNPC->NPCID, SelectedStack.ItemID, 1))
	{
		Result.bSuccess = true;
		const FText DisplayName = FCWItemUtils::GetItemDisplayName(SelectedStack.ItemID);
		UCWWorldActionService::RefreshPlayerInventoryStats(GM->WorldState, PlayerPawn);
		Result.NotificationMsg = FString::Printf(
			TEXT("【暗中栽赃成功】已将【%s】悄无声息塞入 %s 的随身口袋！"),
			*DisplayName.ToString(),
			*TargetNPC->DisplayName.ToString());
		Result.NotificationColor = FLinearColor(0.35f, 0.95f, 0.55f);
	}
	return Result;
}

void UCWTwoBeatExecutionService::SettleTwoBeatAction(
	UCWInteractionFlowDispatcher* Dispatcher,
	ACWNPCCharacter* ActingNPC,
	ECWTwoBeatActionType ActionType,
	FName TargetID)
{
	if (!Dispatcher || !ActingNPC || ActingNPC->IsDead())
	{
		return;
	}
	UWorld* World = ActingNPC->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		return;
	}
	if (!GM->TextAssembler)
	{
		GM->TextAssembler = NewObject<UCWTextAssembler>(GM);
	}

	if (ActionType == ECWTwoBeatActionType::EngageSocial)
	{
		// 独立社交交涉结算：优先播放动作目录驱动的语义演出，未配置时回落轻量社交手势
		bool bPresentationPlayed = false;
		if (const ACWAIController* AI = ActingNPC->GetCWAIController())
		{
			bPresentationPlayed = ActingNPC->PlayActionPresentation(AI->GetTwoBeatPresentationTag());
		}
		if (!bPresentationPlayed)
		{
			ActingNPC->PlayGesture(FName(TEXT("Talking")), 1.0f, true);
		}
		return;
	}
	else if (ActionType == ECWTwoBeatActionType::InspectTarget)
	{
		ACWNPCCharacter* TargetNPC = FindTwoBeatNPCByID(World, TargetID);
		ActingNPC->PlayGesture(FName(TEXT("Bow")), 1.35f);
		const FName TargetPocket = TargetNPC ? TargetNPC->GetPocketContainerID() : FName(*FString::Printf(TEXT("Pocket_%s"), *TargetID.ToString()));

		TArray<TPair<FName, int32>> ContrabandStacks;
		bool bFoundCipher = false;
		bool bFoundPoison = false;
		if (const FCWItemStackContainer* PocketCont = GM->WorldState->FindContainer(TargetPocket))
		{
			for (const FCWItemStack& Stk : PocketCont->Stacks)
			{
				if (Stk.Count > 0 && UCWCausalOntologyLibrary::IsContrabandOrIncriminating(Stk.ItemID, Stk.bIsPlanted))
				{
					ContrabandStacks.Emplace(Stk.ItemID, Stk.Count);
					if (UCWCausalOntologyLibrary::HasCausalProperty(Stk.ItemID, ECWCausalProperty::HighValue) &&
						UCWCausalOntologyLibrary::HasCausalProperty(Stk.ItemID, ECWCausalProperty::OfficialSeal))
					{
						bFoundCipher = true;
					}
					if (UCWCausalOntologyLibrary::HasCausalProperty(Stk.ItemID, ECWCausalProperty::Toxic))
					{
						bFoundPoison = true;
					}
				}
			}
		}

		if (ContrabandStacks.Num() > 0)
		{
			int32 MovedCount = 0;
			for (const TPair<FName, int32>& Pair : ContrabandStacks)
			{
				if (GM->WorldSimulation->MoveItem(TargetPocket, ActingNPC->GetPocketContainerID(), Pair.Key, Pair.Value))
				{
					++MovedCount;
				}
			}
			if (MovedCount == 0)
			{
				return;
			}
			const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
			const FString PoisonBeliefStr = Registry ? Registry->GetMetadataString(FName(TEXT("InspectPoisonBeliefKey"))) : FString();
			const FName PoisonBeliefKey = PoisonBeliefStr.IsEmpty()
				? FName(*FString::Printf(TEXT("Belief.%s.SuspectsPoison"), *ActingNPC->NPCID.ToString()))
				: FName(*PoisonBeliefStr);

			if (bFoundPoison)
			{
				GM->WorldSimulation->SetIsolatedNPCBelief(
					ActingNPC->NPCID, PoisonBeliefKey, TEXT("true"),
					1.0f, ECWBeliefSource::PhysicalInspection, TargetID);
			}
			if (bFoundPoison || bFoundCipher)
			{
				GM->WorldSimulation->SetWorldTruth(FName(TEXT("Truth.Player.Exonerated")), TEXT("true"));
			}
			GM->WorldSimulation->EmitEvent(
				FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Inspection.AnomalyFound")), false),
				ActingNPC->NPCID, TargetID, TEXT("{\"FoundContraband\":true}"));
			if (UCWNPCStrategyService* CogScheduler = World->GetSubsystem<UCWNPCStrategyService>())
			{
				CogScheduler->NotifyTwoBeatInspectionSettled(
					ActingNPC, TargetID, true,
					FString::Printf(TEXT("Inspection on %s found contraband"), *TargetID.ToString()));
			}
			if (TargetNPC && !TargetNPC->IsDead())
			{
				TargetNPC->PlayGesture(FName(TEXT("Pain")), 1.15f);
			}
			if (const FCWContentInteractionRule* ArrestRule = Registry
				? Registry->FindInteractionRule(FName(TEXT("Beat2_InspectFoundContraband")), ActingNPC->NPCID, TargetID)
				: nullptr)
			{
				for (const FCWContentInteractionEffect& Eff : ArrestRule->Effects)
				{
					if (Eff.EffectType == FName(TEXT("SetNPCBelief")))
					{
						GM->WorldSimulation->SetIsolatedNPCBelief(
							Eff.SubjectID.IsNone() ? ActingNPC->NPCID : Eff.SubjectID,
							Eff.KeyOrItemID, Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue,
							1.0f, ECWBeliefSource::PhysicalInspection, TargetID);
					}
					else if (Eff.EffectType == FName(TEXT("SetWorldTruth")))
					{
						GM->WorldSimulation->SetWorldTruth(Eff.KeyOrItemID, Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue);
					}
					else if (Eff.EffectType == FName(TEXT("AddGlobalFact")))
					{
						FCWSemanticEntry Fact;
						Fact.EntryID = Eff.KeyOrItemID;
						Fact.PayloadType = ECWPayloadType::WorldFact;
						Fact.DisplayName = FText::FromString(Eff.StringValue);
						GM->WorldSimulation->AddGlobalFact(Fact);
					}
				}
			}
			else
			{
				FCWSemanticEntry CaughtFact;
				CaughtFact.EntryID = FName(*FString::Printf(TEXT("Fact.%s.CaughtWithContraband"), *TargetID.ToString()));
				CaughtFact.PayloadType = ECWPayloadType::WorldFact;
				CaughtFact.DisplayName = FText::FromString(FString::Printf(TEXT("%s因口袋查获违禁赃物被当场拿获"),
					TargetNPC ? *TargetNPC->DisplayName.ToString() : *TargetID.ToString()));
				GM->WorldSimulation->AddGlobalFact(CaughtFact);
			}

			// 查获嫌疑物证后，若执行官名下授权分发官方通行凭据，自动向玩家签发放行凭据
			if (ActingNPC->ActionRuleSet)
			{
				for (const FName& VT : ActingNPC->ActionRuleSet->ValidTargets)
				{
					if (UCWCausalOntologyLibrary::HasCausalProperty(VT, ECWCausalProperty::OfficialSeal) &&
						!UCWCausalOntologyLibrary::HasCausalProperty(VT, ECWCausalProperty::Fake))
					{
						if (!GM->WorldState->HasItem(FName(TEXT("Player_Inventory")), VT, 1))
						{
							FCWItemStack PassStack(VT, 1, false, ActingNPC->NPCID, 0.1f, 150);
							GM->WorldSimulation->AddItemStack(FName(TEXT("Player_Inventory")), PassStack);
						}
						break;
					}
				}
			}
			UCWWorldActionService::RefreshPlayerInventoryStats(GM->WorldState, UGameplayStatics::GetPlayerPawn(World, 0));

			if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
			{
				QuestWeb->EvaluateAllActiveQuests();
			}

			FString ReceiptLine;
			if (bFoundCipher)
			{
				ReceiptLine = GM->TextAssembler->AssembleBeat2Receipt(
					ActingNPC->NPCID, FName(TEXT("Beat2_Inspect_FoundCipher")), TargetID, ActingNPC->DialogueState);
			}
			else
			{
				const FString TargetLabel = TargetNPC ? TargetNPC->DisplayName.ToString() : TargetID.ToString();
				ReceiptLine = bFoundPoison
					? FString::Printf(TEXT("停下，%s！你贴身口袋里搜出的剧毒与违禁物证作何解释？这位旅人嫌疑已清——卫兵，将人押下！"), *TargetLabel)
					: FString::Printf(TEXT("停下，%s！你贴身口袋里搜出的违禁物证作何解释？"), *TargetLabel);
			}
			if (ACWAIController* AI = ActingNPC->GetCWAIController())
			{
				AI->EmitBark(FText::FromString(ReceiptLine));
				if (bFoundPoison && TargetNPC && !TargetNPC->IsDead() &&
					UCWCausalOntologyLibrary::HasNPCCapability(TargetID, ECWNPCCapability::HostileRival))
				{
					AI->TriggerHostileCombat(TargetNPC);
					if (ACWAIController* SuspectAI = TargetNPC->GetCWAIController())
					{
						SuspectAI->TriggerHostileCombat(ActingNPC);
					}
				}
			}
		}
		else
		{
			const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
			FName ClearBeliefKey = FName(*FString::Printf(TEXT("Belief.%s.%sCleared"), *ActingNPC->NPCID.ToString(), *TargetID.ToString()));
			if (const FCWContentInteractionRule* CleanRule = Registry
				? Registry->FindInteractionRule(FName(TEXT("Beat2_InspectClean")), ActingNPC->NPCID, TargetID)
				: nullptr)
			{
				if (CleanRule->Effects.Num() > 0 && !CleanRule->Effects[0].KeyOrItemID.IsNone())
				{
					ClearBeliefKey = CleanRule->Effects[0].KeyOrItemID;
				}
			}
			GM->WorldSimulation->SetIsolatedNPCBelief(
				ActingNPC->NPCID, ClearBeliefKey, TEXT("true"),
				1.0f, ECWBeliefSource::PhysicalInspection, TargetID);
			GM->WorldSimulation->EmitEvent(
				FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Inspection.Completed")), false),
				ActingNPC->NPCID, TargetID, TEXT("{\"FoundContraband\":false}"));
			if (UCWNPCStrategyService* CogScheduler = World->GetSubsystem<UCWNPCStrategyService>())
			{
				CogScheduler->NotifyTwoBeatInspectionSettled(ActingNPC, TargetID, false, TEXT(""));
			}
			const FString ReceiptLine = GM->TextAssembler->AssembleBeat2Receipt(
				ActingNPC->NPCID, FName(TEXT("Beat2_Inspect_Clean")), TargetID, ActingNPC->DialogueState);
			if (ACWAIController* AI = ActingNPC->GetCWAIController())
			{
				AI->EmitBark(FText::FromString(ReceiptLine));
			}
		}
	}
	else if (ActionType == ECWTwoBeatActionType::DispatchMove)
	{
		const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
		const FString CellarZoneStr = Registry ? Registry->GetMetadataString(FName(TEXT("InspectCellarZoneID"))) : FString();
		const FString CellarTruthStr = Registry ? Registry->GetMetadataString(FName(TEXT("InspectCellarTruthKey"))) : FString();
		if (!CellarZoneStr.IsEmpty() && !CellarTruthStr.IsEmpty() && TargetID == FName(*CellarZoneStr))
		{
			GM->WorldSimulation->SetWorldTruth(FName(*CellarTruthStr), TEXT("true"));
		}
		const FName DispatchReceiptKey = (!CellarZoneStr.IsEmpty() && TargetID == FName(*CellarZoneStr))
			? FName(TEXT("Beat2_Dispatch_InCellar"))
			: FName(*FString::Printf(TEXT("Beat2_Dispatch_%s"), *TargetID.ToString()));
		const FString ReceiptLine = GM->TextAssembler->AssembleBeat2Receipt(
			ActingNPC->NPCID, DispatchReceiptKey, TargetID, ActingNPC->DialogueState);
		if (ACWAIController* AI = ActingNPC->GetCWAIController())
		{
			AI->EmitBark(FText::FromString(ReceiptLine));
		}
	}
	else if (ActionType == ECWTwoBeatActionType::EngageHostile)
	{
		ACWNPCCharacter* Culprit = FindTwoBeatNPCByID(World, TargetID);
		const FString ReceiptLine = GM->TextAssembler->AssembleBeat2Receipt(
			ActingNPC->NPCID, FName(TEXT("Beat2_Engage_Arrest")), TargetID, ActingNPC->DialogueState);
		if (ACWAIController* AI = ActingNPC->GetCWAIController())
		{
			AI->EmitBark(FText::FromString(ReceiptLine));
			if (Culprit && !Culprit->IsDead())
			{
				AI->TriggerHostileCombat(Culprit);
			}
		}
		if (Culprit && !Culprit->IsDead())
		{
			if (ACWAIController* CulpritAI = Culprit->GetCWAIController())
			{
				CulpritAI->TriggerHostileCombat(ActingNPC);
			}
		}
		if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
		{
			QuestWeb->EvaluateAllActiveQuests();
		}
	}
}

void UCWTwoBeatExecutionService::TriggerDecoyBoxInspection(
	UCWInteractionFlowDispatcher* Dispatcher,
	UWorld* World)
{
	if (!Dispatcher || !World)
	{
		return;
	}
	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (!GM || !GM->WorldSimulation || !GM->WorldState || !Registry)
	{
		return;
	}

	const FString HolderStr = Registry->GetMetadataString(FName(TEXT("DecoyHolderNPCID")));
	const FString DecoyItemStr = Registry->GetMetadataString(FName(TEXT("DecoyItemID")));
	if (HolderStr.IsEmpty() || DecoyItemStr.IsEmpty())
	{
		return;
	}
	const FName HolderID(*HolderStr);
	const FName HolderPocket(*FString::Printf(TEXT("Pocket_%s"), *HolderStr));
	if (GM->WorldState->HasItem(HolderPocket, FName(*DecoyItemStr), 1))
	{
		const FString TimerTruthStr = Registry->GetMetadataString(FName(TEXT("DecoyTimerTruthKey")));
		const FString DiscoveredBeliefStr = Registry->GetMetadataString(FName(TEXT("DecoyDiscoveredBeliefKey")));
		if (!TimerTruthStr.IsEmpty())
		{
			GM->WorldSimulation->SetWorldTruth(FName(*TimerTruthStr), TEXT("Expired"));
		}
		if (!DiscoveredBeliefStr.IsEmpty())
		{
			GM->WorldSimulation->SetIsolatedNPCBelief(
				HolderID, FName(*DiscoveredBeliefStr), TEXT("true"),
				1.0f, ECWBeliefSource::PhysicalInspection, HolderID);
		}
		GM->WorldSimulation->AddBounty(FName(TEXT("Player")), 40);

		if (ACWNPCCharacter* HolderNPC = FindTwoBeatNPCByID(World, HolderID))
		{
			if (ACWAIController* AI = HolderNPC->GetCWAIController())
			{
				AI->EmitBark(FText::FromString(TEXT("该死的骗子！这只匣子里面全是空的！给我追杀那个小子！")));
				AI->TriggerHostileCombat(UGameplayStatics::GetPlayerPawn(World, 0));
			}
		}
	}
}
