// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWWorldActionService.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Interaction/CWTwoBeatExecutionService.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/CWTagMatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Dialogue/CWTextAssembler.h"
#include "AI/CWCognitiveTypes.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Interaction/CWInteractableActor.h"
#include "AI/CWAIController.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWHUD.h"
#include "Character/CWCharacter.h"
#include "Character/CWNPCCharacter.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Core/CWLog.h"



// 背包消耗/阅读、单向扒窃、DSL 世界因果事件分发、北门拒马收起与 5-Slot 规则路由

void UCWWorldActionService::RefreshPlayerInventoryStats(UCWWorldState* WorldState, APawn* PlayerPawn)
{
	if (!WorldState || !PlayerPawn)
	{
		return;
	}

	UCWSpecialStatsComponent* Stats = PlayerPawn->FindComponentByClass<UCWSpecialStatsComponent>();
	if (!Stats)
	{
		return;
	}

	if (const FCWItemStackContainer* UpdatedInv = WorldState->FindContainer(FName(TEXT("Player_Inventory"))))
	{
		Stats->RecalculateCarryWeight(UpdatedInv->Stacks);
	}
	if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(PlayerPawn))
	{
		PlayerChar->UpdateMovementConstraints();
	}
	Stats->OnSpecialStatsChanged.Broadcast();
}

FCWInventoryUseResult UCWWorldActionService::ExecuteUseInventoryItem(UWorld* World, int32 ItemIndex)
{
	FCWInventoryUseResult OutResult;
	if (!World)
	{
		return OutResult;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	if (!GM || !GM->WorldState || !GM->WorldSimulation)
	{
		return OutResult;
	}

	const FName PlayerInvID(TEXT("Player_Inventory"));
	const FCWItemStackContainer* Inv = GM->WorldState->FindContainer(PlayerInvID);
	if (!Inv || !Inv->Stacks.IsValidIndex(ItemIndex))
	{
		return OutResult;
	}

	const FName ItemID = Inv->Stacks[ItemIndex].ItemID;
	APlayerController* PC = World->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	UCWSpecialStatsComponent* Stats = Pawn ? Pawn->FindComponentByClass<UCWSpecialStatsComponent>() : nullptr;
	if (!Pawn || !Stats)
	{
		return OutResult;
	}

	const ACWCharacter* PlayerChar = Cast<ACWCharacter>(Pawn);
	const FName PlayerID(TEXT("Player"));
	if ((PlayerChar && PlayerChar->IsDead()) || GM->WorldState->IsEntityDead(PlayerID))
	{
		OutResult.bHandled = false;
		OutResult.bConsumed = false;
		OutResult.bOpenDocument = false;
		OutResult.NotificationMsg = TEXT("【阵亡状态】生命值已耗尽，无法使用或查阅随身物品。");
		OutResult.NotificationColor = FLinearColor(1.0f, 0.35f, 0.28f);
		OutResult.NotificationDuration = 3.0f;
		return OutResult;
	}

	OutResult.bHandled = true;

	// 数据驱动物品使用/阅览分流：优先从 UCWContentRegistrySubsystem 读取内容包元数据与因果属性
	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (const FCWContentItemSpec* ItemSpec = Registry ? Registry->FindItemSpec(ItemID) : nullptr)
	{
		if (ItemSpec->APAmount > 0.0f)
		{
			const float MaxAP = Stats->GetMaxActionPoints();
			if (Stats->CurrentActionPoints >= MaxAP && ItemSpec->HealAmount <= 0.0f)
			{
				OutResult.NotificationMsg = TEXT("【使用提示】行动力处于充沛状态，无需食用。");
				OutResult.NotificationColor = FLinearColor(1.0f, 0.85f, 0.3f);
				OutResult.NotificationDuration = 3.0f;
				return OutResult;
			}
			Stats->CurrentActionPoints = FMath::Clamp(Stats->CurrentActionPoints + ItemSpec->APAmount, 0.0f, MaxAP);
			OutResult.bConsumed = true;
			OutResult.NotificationMsg = FString::Printf(TEXT("【补给使用】使用【%s】，恢复 %.0f 点行动力！(AP: %.0f/%.0f)"),
				*ItemSpec->DisplayName, ItemSpec->APAmount, Stats->CurrentActionPoints, MaxAP);
			OutResult.NotificationColor = FLinearColor(0.25f, 1.0f, 0.45f);
			OutResult.NotificationDuration = 4.5f;
			GM->WorldSimulation->RemoveItemStack(PlayerInvID, ItemID, 1);
			RefreshPlayerInventoryStats(GM->WorldState, Pawn);
			Stats->OnSpecialStatsChanged.Broadcast();
			UE_LOG(LogCW, Log, TEXT("[Inventory] Player consumed 1x %s. %s"), *ItemID.ToString(), *OutResult.NotificationMsg);
			return OutResult;
		}
		if (ItemSpec->HealAmount > 0.0f)
		{
			const float MaxHP = Stats->GetMaxHealth();
			if (!GM->WorldState->HasEntityHealth(PlayerID)) { GM->WorldSimulation->SyncEntityHealth(PlayerID, Stats->CurrentHealth); }
			const float AuthHP = GM->WorldState->GetEntityHealth(PlayerID, Stats->CurrentHealth);
			if (AuthHP >= MaxHP)
			{
				Stats->CurrentHealth = AuthHP;
				OutResult.NotificationMsg = TEXT("【使用提示】生命值已处于满值状态，无需饮用药水。");
				OutResult.NotificationColor = FLinearColor(1.0f, 0.85f, 0.3f);
				OutResult.NotificationDuration = 3.0f;
				return OutResult;
			}
			float NewHP = AuthHP;
			if (GM->WorldSimulation->HealEntity(PlayerID, ItemSpec->HealAmount, MaxHP, NewHP))
			{
				Stats->CurrentHealth = NewHP;
				OutResult.bConsumed = true;
				OutResult.bShowFloatingHeal = true;
				OutResult.HealAmount = ItemSpec->HealAmount;
				OutResult.FloatingLocation = Pawn->GetActorLocation() + FVector(0.f, 0.f, 40.f);
				OutResult.NotificationMsg = FString::Printf(TEXT("【药剂使用】使用【%s】，恢复了 %.0f 点生命值！(HP: %.0f/%.0f)"),
					*ItemSpec->DisplayName, ItemSpec->HealAmount, NewHP, MaxHP);
				OutResult.NotificationColor = FLinearColor(0.25f, 1.0f, 0.45f);
				OutResult.NotificationDuration = 4.5f;
				GM->WorldSimulation->RemoveItemStack(PlayerInvID, ItemID, 1);
				RefreshPlayerInventoryStats(GM->WorldState, Pawn);
				Stats->OnSpecialStatsChanged.Broadcast();
				UE_LOG(LogCW, Log, TEXT("[Inventory] Player consumed 1x %s. %s"), *ItemID.ToString(), *OutResult.NotificationMsg);
			}
			else
			{
				OutResult.bHandled = false;
				OutResult.NotificationMsg = TEXT("【无法使用】当前状态无法通过该药剂恢复生命值。");
				OutResult.NotificationColor = FLinearColor(1.0f, 0.45f, 0.25f);
				OutResult.NotificationDuration = 3.0f;
			}
			return OutResult;
		}
		if (!ItemSpec->DocumentBody.IsEmpty())
		{
			OutResult.bOpenDocument = true;
			OutResult.DocumentTitle = FText::FromString(ItemSpec->DocumentTitle.IsEmpty() ? ItemSpec->DisplayName : ItemSpec->DocumentTitle);
			OutResult.DocumentContent = FText::FromString(ItemSpec->DocumentBody);
			if (!ItemSpec->DocumentFactID.IsNone())
			{
				GM->WorldSimulation->AddGlobalFact(FCWSemanticEntry::MakeClue(
					ItemSpec->DocumentFactID, OutResult.DocumentTitle,
					FGameplayTag::RequestGameplayTag(TEXT("Cat.Clue"), false),
					PlayerID, FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Inspected"), false),
					ItemID, FGameplayTag::RequestGameplayTag(TEXT("Mod.Verified"), false), 20));
			}
			return OutResult;
		}
		if (UCWCausalOntologyLibrary::HasCausalProperty(ItemID, ECWCausalProperty::UnknownSubstance))
		{
			const int32 CurInt = Stats->Intelligence;
			const int32 CurObs = Stats->GetObservation();
			const int32 CurLvl = Stats->CharacterLevel;
			const FString ConfiguredKey = Registry ? Registry->GetMetadataString(TEXT("AnalyzedPoisonPlayerBeliefKey")) : FString();
			const FName SubstanceBeliefKey = ConfiguredKey.IsEmpty()
				? FName(*FString::Printf(TEXT("Belief.Player.Analyzed_%s"), *ItemID.ToString()))
				: FName(*ConfiguredKey);
			const bool bAlreadyKnown = GM->WorldState->IsNPCBeliefTrue(PlayerID, SubstanceBeliefKey);
			if (bAlreadyKnown || CurInt >= 7 || CurObs >= 45 || CurLvl >= 2)
			{
				if (!bAlreadyKnown)
				{
					GM->WorldSimulation->SetIsolatedNPCBelief(PlayerID, SubstanceBeliefKey, TEXT("true"),
						1.0f, ECWBeliefSource::PhysicalInspection, PlayerID);
					FCWSemanticEntry SubstanceFact;
					SubstanceFact.EntryID = SubstanceBeliefKey;
					SubstanceFact.PayloadType = ECWPayloadType::Clue;
					SubstanceFact.DisplayName = FText::FromString(FString::Printf(TEXT("检验结论：已查明【%s】异常成分"), *ItemSpec->DisplayName));
					SubstanceFact.AtomicTuple.CategoryTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Cat.Clue")), false);
					SubstanceFact.AtomicTuple.SubjectEntityID = PlayerID;
					SubstanceFact.AtomicTuple.ActionOrEffectTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Service.Performed")), false);
					SubstanceFact.AtomicTuple.ObjectEntityID = ItemID;
					GM->WorldSimulation->AddGlobalFact(SubstanceFact);
					Stats->AddXP(35);
					Stats->OnSpecialStatsChanged.Broadcast();
				}
				OutResult.bOpenDocument = true;
				OutResult.DocumentTitle = FText::FromString(FString::Printf(TEXT("【随身检验记录：%s】"), *ItemSpec->DisplayName));
				OutResult.DocumentContent = FText::FromString(FString::Printf(
					TEXT("【自主检验成功】（智力 %d / 观察 %d / 等级 %d）\n\n经细察样本残留特征并比对辨识，已确认其中含有异常违禁成分。"),
					CurInt, CurObs, CurLvl));
				OutResult.NotificationMsg = bAlreadyKnown
					? TEXT("【复检物证】已确认样本内异常成分。")
					: TEXT("【检验成功】自主查明样本异常成分！获得关键线索与 35 XP！");
				OutResult.NotificationColor = FLinearColor(0.28f, 0.96f, 0.65f);
				OutResult.NotificationDuration = 4.5f;
			}
			else
			{
				OutResult.NotificationMsg = FString::Printf(
					TEXT("【检验受限】样本特征可疑（当前智力 %d / 观察 %d / 等级 %d，需 智力≥7 或 观察≥45 或 等级≥2，亦可委托专精人物鉴定）。"),
					CurInt, CurObs, CurLvl);
				OutResult.NotificationColor = FLinearColor(1.0f, 0.78f, 0.25f);
				OutResult.NotificationDuration = 5.0f;
			}
			return OutResult;
		}
		if (UCWCausalOntologyLibrary::HasCausalProperty(ItemID, ECWCausalProperty::Toxic) &&
			UCWCausalOntologyLibrary::HasCausalProperty(ItemID, ECWCausalProperty::IncriminatingEvidence))
		{
			if (Stats->Intelligence >= 6 || Stats->GetObservation() >= 40 || Stats->CharacterLevel >= 2)
			{
				const FName ExaminedTruth(*FString::Printf(TEXT("Truth.Player.Examined_%s"), *ItemID.ToString()));
				const bool bFirstInspect = !GM->WorldState->IsWorldTruthTrue(ExaminedTruth);
				if (bFirstInspect)
				{
					GM->WorldSimulation->SetWorldTruth(ExaminedTruth, TEXT("true"));
					Stats->AddXP(25);
					Stats->OnSpecialStatsChanged.Broadcast();
				}
				OutResult.bOpenDocument = true;
				OutResult.DocumentTitle = FText::FromString(FString::Printf(TEXT("【物证勘察：%s】"), *ItemSpec->DisplayName));
				OutResult.DocumentContent = FText::FromString(FString::Printf(
					TEXT("【物证细查】（智力 %d / 观察 %d）\n\n仔细辨认残余结晶形态与来源批次，这是一条极具定罪指向性的核心物证。"),
					Stats->Intelligence, Stats->GetObservation()));
				OutResult.NotificationMsg = bFirstInspect
					? TEXT("【物证勘察】获取关键比对细节！获得 25 XP！")
					: TEXT("【物证勘察】已掌握该物证的细部来源。");
				OutResult.NotificationColor = FLinearColor(0.35f, 0.92f, 0.75f);
				OutResult.NotificationDuration = 4.5f;
			}
			else
			{
				OutResult.NotificationMsg = FString::Printf(
					TEXT("【勘察受限】这件物证气味与形态可疑（需 智力≥6 或 观察≥40 或 等级≥2 才可辨明细节，当前 智力 %d / 观察 %d）。"),
					Stats->Intelligence, Stats->GetObservation());
				OutResult.NotificationColor = FLinearColor(1.0f, 0.78f, 0.25f);
				OutResult.NotificationDuration = 4.5f;
			}
			return OutResult;
		}
		if (UCWCausalOntologyLibrary::HasCausalProperty(ItemID, ECWCausalProperty::HighValue) &&
			UCWCausalOntologyLibrary::HasCausalProperty(ItemID, ECWCausalProperty::OfficialSeal))
		{
			bool bHasLockpick = false;
			if (const FCWItemStackContainer* Bag = GM->WorldState->FindContainer(PlayerInvID))
			{
				for (const FCWItemStack& Stk : Bag->Stacks)
				{
					if (Stk.Count > 0 && UCWCausalOntologyLibrary::HasCausalProperty(Stk.ItemID, ECWCausalProperty::LockpickTool))
					{
						bHasLockpick = true;
						break;
					}
				}
			}
			if (bHasLockpick && (Stats->Agility >= 6 || Stats->GetLockpick() >= 40 || Stats->GetSleight() >= 40))
			{
				const FName PeekTruth(*FString::Printf(TEXT("Truth.Player.Peeked_%s"), *ItemID.ToString()));
				const bool bFirstPeek = !GM->WorldState->IsWorldTruthTrue(PeekTruth);
				if (bFirstPeek)
				{
					GM->WorldSimulation->SetWorldTruth(PeekTruth, TEXT("true"));
					Stats->AddXP(30);
					Stats->OnSpecialStatsChanged.Broadcast();
				}
				OutResult.bOpenDocument = true;
				OutResult.DocumentTitle = FText::FromString(FString::Printf(TEXT("【%s · 夹层暗窥记录】"), *ItemSpec->DisplayName));
				OutResult.DocumentContent = FText::FromString(TEXT("你利用精工工具探查暗簧，在不惊动官印火漆的前提下看清了内夹秘单，掌握了核心密情。"));
				OutResult.NotificationMsg = bFirstPeek
					? TEXT("【暗簧探秘】不毁火漆看清秘物内文！获得 30 XP！")
					: TEXT("【暗簧探秘】你已掌握该密物内的加密机密。");
				OutResult.NotificationColor = FLinearColor(0.32f, 0.90f, 1.0f);
				OutResult.NotificationDuration = 4.5f;
			}
			else
			{
				OutResult.bOpenDocument = true;
				OutResult.DocumentTitle = FText::FromString(ItemSpec->DisplayName);
				OutResult.DocumentContent = FText::FromString(ItemSpec->Description);
			}
			return OutResult;
		}
		if (UCWCausalOntologyLibrary::HasCausalProperty(ItemID, ECWCausalProperty::Key))
		{
			const bool bIsTokenOrPass = ItemID.ToString().Contains(TEXT("Token")) || ItemID.ToString().Contains(TEXT("Charter")) || ItemID.ToString().Contains(TEXT("Pass")) || ItemID.ToString().Contains(TEXT("Accord"));
			OutResult.NotificationMsg = bIsTokenOrPass
				? FString::Printf(TEXT("【通行信物】%s，走近对应的门禁按 [E] 即可验明放行。"), *ItemSpec->DisplayName)
				: FString::Printf(TEXT("【随身钥匙】%s 齿纹规整，走近对应的锁闭房门按 [E] 即可直接开启。"), *ItemSpec->DisplayName);
			OutResult.NotificationColor = FLinearColor(0.95f, 0.82f, 0.35f);
			OutResult.NotificationDuration = 3.5f;
			return OutResult;
		}
	}

	if (ItemID == FName(TEXT("Item_Potion_Health")) || ItemID == FName(TEXT("item_potion_health")))
	{
		const float MaxHP = Stats->GetMaxHealth();
		if (!GM->WorldState->HasEntityHealth(PlayerID))
		{
			GM->WorldSimulation->SyncEntityHealth(PlayerID, Stats->CurrentHealth);
		}
		const float AuthHP = GM->WorldState->GetEntityHealth(PlayerID, Stats->CurrentHealth);
		if (AuthHP >= MaxHP)
		{
			Stats->CurrentHealth = AuthHP;
			OutResult.NotificationMsg = TEXT("【使用提示】生命值已处于满值状态，无需饮用药水。");
			OutResult.NotificationColor = FLinearColor(1.0f, 0.85f, 0.3f);
			OutResult.NotificationDuration = 3.0f;
			return OutResult;
		}

		const float HealAmount = 50.0f;
		float NewHP = AuthHP;
		if (GM->WorldSimulation->HealEntity(PlayerID, HealAmount, MaxHP, NewHP))
		{
			Stats->CurrentHealth = NewHP;
			OutResult.bConsumed = true;
			OutResult.bShowFloatingHeal = true;
			OutResult.HealAmount = HealAmount;
			OutResult.FloatingLocation = Pawn->GetActorLocation() + FVector(0.f, 0.f, 40.f);
			OutResult.NotificationMsg = FString::Printf(TEXT("【药剂使用】饮用了金创药水，恢复了 %.0f 点生命值！(当前 HP: %.0f/%.0f)"), HealAmount, NewHP, MaxHP);
			OutResult.NotificationColor = FLinearColor(0.25f, 1.0f, 0.45f);
			OutResult.NotificationDuration = 4.5f;
		}
		else
		{
			OutResult.bHandled = false;
			OutResult.NotificationMsg = TEXT("【无法使用】当前状态无法通过该药剂恢复生命值。");
			OutResult.NotificationColor = FLinearColor(1.0f, 0.45f, 0.25f);
			OutResult.NotificationDuration = 3.0f;
		}
	}
	else if (ItemID == FName(TEXT("Item_Ration")) || ItemID == FName(TEXT("item_ration")))
	{
		const float MaxAP = Stats->GetMaxActionPoints();
		if (Stats->CurrentActionPoints >= MaxAP)
		{
			OutResult.NotificationMsg = TEXT("【使用提示】行动力处于充沛状态，无需进食。");
			OutResult.NotificationColor = FLinearColor(1.0f, 0.85f, 0.3f);
			OutResult.NotificationDuration = 3.0f;
			return OutResult;
		}

		const float RestoreAmount = 40.0f;
		Stats->CurrentActionPoints = FMath::Clamp(Stats->CurrentActionPoints + RestoreAmount, 0.0f, MaxAP);
		OutResult.bConsumed = true;
		OutResult.NotificationMsg = FString::Printf(TEXT("【补给食用】食用了干粮便当，补充了 %.0f 点行动力！(当前 AP: %.0f/%.0f)"), RestoreAmount, Stats->CurrentActionPoints, MaxAP);
		OutResult.NotificationColor = FLinearColor(0.25f, 1.0f, 0.45f);
		OutResult.NotificationDuration = 4.5f;
	}
	else if (ItemID == FName(TEXT("Clue_Secret_Ledger")) || ItemID == FName(TEXT("Item_DebtContract")))
	{
		const FCWContentItemSpec* DocSpec = Registry ? Registry->FindItemSpec(ItemID) : nullptr;
		const FString RawDisplayName = (DocSpec && !DocSpec->DisplayName.IsEmpty())
			? DocSpec->DisplayName
			: TEXT("隐秘欠据账本");
		const FString DocTitleStr = FString::Printf(TEXT("【%s】"), *RawDisplayName);
		const FString DocDescStr = (DocSpec && !DocSpec->Description.IsEmpty())
			? DocSpec->Description
			: TEXT("字迹潦草且摁有指印的押契单据，详载债务违约与抵押细节，可在交涉中充当把柄。");
		OutResult.bOpenDocument = true;
		OutResult.DocumentTitle = FText::FromString(DocTitleStr);
		OutResult.DocumentContent = FText::FromString(DocDescStr);
		GM->WorldSimulation->AddGlobalFact(FCWSemanticEntry::MakeClue(
			ItemID, FText::FromString(RawDisplayName),
			FGameplayTag::RequestGameplayTag(TEXT("Clue.Theft"), false),
			PlayerID, FGameplayTag::RequestGameplayTag(TEXT("Act.Debt.Overdue"), false),
			ItemID, FGameplayTag::RequestGameplayTag(TEXT("Mod.Confidential"), false), 25));
		Stats->OnSpecialStatsChanged.Broadcast();

		OutResult.NotificationMsg = TEXT("【阅读线索】你研读了秘密账本，获得了因果把柄！");
		OutResult.NotificationColor = FLinearColor(0.2f, 0.9f, 0.4f);
		OutResult.NotificationDuration = 3.5f;
		return OutResult;
	}
	else if (ItemID == FName(TEXT("Item_TownClearance")) || ItemID == FName(TEXT("Item_PassagePermit")))
	{
		OutResult.bOpenDocument = true;
		OutResult.DocumentTitle = FText::FromString(TEXT("【特别通行手谕】"));
		OutResult.DocumentContent = FText::FromString(TEXT("治安官亲笔签署并加盖公堂火漆印的通行令，凡遇执此手谕者应予立即放行。"));
		GM->WorldSimulation->AddGlobalFact(FCWSemanticEntry::MakeItem(
			FName(TEXT("Item_PassagePermit")), FText::FromString(TEXT("公堂通行手谕")),
			FGameplayTag::RequestGameplayTag(TEXT("Item.Official"), false),
			PlayerID, FGameplayTag::RequestGameplayTag(TEXT("Act.Permit.Issued"), false),
			FName(TEXT("Item_PassagePermit")), FGameplayTag::RequestGameplayTag(TEXT("Mod.Official"), false), 30));
		Stats->OnSpecialStatsChanged.Broadcast();

		OutResult.NotificationMsg = TEXT("【阅读手谕】你阅读了公堂通行手谕，确信凭借此物可合法通行！");
		OutResult.NotificationColor = FLinearColor(0.2f, 0.85f, 1.0f);
		OutResult.NotificationDuration = 3.5f;
		return OutResult;
	}
	else if (ItemID.ToString().Contains(TEXT("Key")))
	{
		OutResult.NotificationMsg = FString::Printf(TEXT("【随身钥匙】%s 齿纹规整，走近对应的锁闭房门按 [E] 即可直接开启。"), *FCWItemUtils::GetItemDisplayName(ItemID).ToString());
		OutResult.NotificationColor = FLinearColor(0.95f, 0.82f, 0.35f);
		OutResult.NotificationDuration = 3.5f;
		return OutResult;
	}
	else if (ItemID == FName(TEXT("Item_PlayerCoins")) || ItemID == FName(TEXT("Item_GoldCoin")))
	{
		OutResult.NotificationMsg = FString::Printf(TEXT("【行囊钱币】共计 %d 枚，可用于与各方交易、打点关口或购买补给。"), Inv->Stacks[ItemIndex].Count);
		OutResult.NotificationColor = FLinearColor(1.0f, 0.85f, 0.25f);
		OutResult.NotificationDuration = 3.5f;
		return OutResult;
	}
	else
	{
		OutResult.NotificationMsg = FString::Printf(TEXT("【物品端详】你仔细查看了【%s】，暂未发现可独立开启或服用的机关，可随身携带以作凭证或线索。"), *FCWItemUtils::GetItemDisplayName(ItemID).ToString());
		OutResult.NotificationColor = FLinearColor(0.8f, 0.8f, 0.8f);
		OutResult.NotificationDuration = 3.0f;
		return OutResult;
	}

	if (OutResult.bConsumed)
	{
		GM->WorldSimulation->RemoveItemStack(PlayerInvID, ItemID, 1);
		RefreshPlayerInventoryStats(GM->WorldState, Pawn);
		UE_LOG(LogCW, Log, TEXT("[Inventory] Player consumed 1x %s. %s"), *ItemID.ToString(), *OutResult.NotificationMsg);
	}

	return OutResult;
}

FCWPickpocketAttemptResult UCWWorldActionService::ExecutePickpocketAttempt(UWorld* World, ACWNPCCharacter* TargetNPC, int32 ItemIndex)
{
	FCWPickpocketAttemptResult OutResult;
	if (!World || !TargetNPC || TargetNPC->IsDead())
	{
		return OutResult;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	APlayerController* PC = World->GetFirstPlayerController();
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState || !PlayerChar)
	{
		return OutResult;
	}

	const FName PocketID = TargetNPC->GetPocketContainerID();
	const FCWItemStackContainer* PocketCont = GM->WorldState->FindContainer(PocketID);
	if (!PocketCont || !PocketCont->Stacks.IsValidIndex(ItemIndex))
	{
		return OutResult;
	}

	const FCWItemStack TargetStack = PocketCont->Stacks[ItemIndex];
	if (TargetStack.Count <= 0)
	{
		return OutResult;
	}

	OutResult.bValidAttempt = true;

	const int32 PlayerAGI = PlayerChar->SpecialStats ? PlayerChar->SpecialStats->Agility : 5;
	const int32 PlayerSleight = PlayerChar->SpecialStats ? PlayerChar->SpecialStats->GetSleight() : 15;
	const int32 TargetPER = TargetNPC->SpecialStats ? TargetNPC->SpecialStats->Perception : 5;
	const int32 TargetOBS = TargetNPC->SpecialStats ? TargetNPC->SpecialStats->GetObservation() : 10;
	const float ItemWeight = TargetStack.UnitWeight * TargetStack.Count;
	const int32 ItemValue = TargetStack.UnitValue * TargetStack.Count;

	const float SuccessChance = UCWSpecialStatsComponent::EvaluatePickpocketSuccessChance(
		PlayerSleight, PlayerAGI, TargetPER, TargetOBS, ItemWeight, ItemValue
	);

	const float Roll = FMath::FRandRange(0.0f, 100.0f);
	OutResult.bSuccess = (Roll <= SuccessChance);

	const FString ItemName = FCWItemUtils::GetItemDisplayName(TargetStack.ItemID).ToString();

	if (OutResult.bSuccess)
	{
		const bool bOk = GM->WorldSimulation->MoveItem(
			PocketID,
			FName(TEXT("Player_Inventory")),
			TargetStack.ItemID,
			TargetStack.Count,
			false,
			FName(TEXT("Player"))
		);

		if (bOk)
		{
			if (PlayerChar->SpecialStats)
			{
				PlayerChar->SpecialStats->AddXP(25);
			}
			UCWPreemptiveFactTracker::CaptureTheftFact(GM->WorldSimulation, TargetStack.ItemID, TargetNPC->NPCID);
			RefreshPlayerInventoryStats(GM->WorldState, PlayerChar);

			OutResult.NotificationMsg = FString::Printf(
				TEXT("【顺手牵羊成功】神不知鬼不觉窃取 %s x%d！(成功率: %.0f%% | +25 潜行经验)"),
				*ItemName, TargetStack.Count, SuccessChance);
			OutResult.NotificationColor = FLinearColor(0.25f, 1.0f, 0.45f);

			int32 RemainingCount = 0;
			if (const FCWItemStackContainer* UpdatedPocket = GM->WorldState->FindContainer(PocketID))
			{
				for (const FCWItemStack& Stk : UpdatedPocket->Stacks)
				{
					if (Stk.Count > 0) RemainingCount++;
				}
			}
			if (RemainingCount == 0)
			{
				OutResult.bShouldCloseModal = true;
				OutResult.SecondaryNotificationMsg = TEXT("【搜扒一空】目标衣兜与随身口袋已空！");
				OutResult.SecondaryNotificationColor = FLinearColor(0.35f, 0.95f, 1.0f);
			}
		}
	}
	else
	{
		OutResult.bShouldCloseModal = true;
		PlayerChar->SetStealthMode(false);

		FVector Dir = PlayerChar->GetActorLocation() - TargetNPC->GetActorLocation();
		Dir.Z = 0.0f;
		if (!Dir.IsNearlyZero())
		{
			TargetNPC->SetActorRotation(Dir.Rotation());
		}

		GM->WorldSimulation->AddBounty(FName(TEXT("Player")), 100);
		GM->WorldSimulation->EmitEvent(
			FGameplayTag::RequestGameplayTag(TEXT("Act.Crime.Pickpocket"), false),
			FName(TEXT("Player")),
			TargetNPC->NPCID
		);

		TargetNPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Combat_Melee);
		TargetNPC->CombatTarget = PlayerChar;
		if (TargetNPC->SpecialStats)
		{
			TargetNPC->SpecialStats->Traits.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Emotion.Rage"), false));
		}
		TargetNPC->NotifyNearbyAlliesOfAttack(PlayerChar);

		OutResult.NotificationMsg = FString::Printf(
			TEXT("【扒窃失败 · 当场抓获】%s 察觉了你的偷窃企图！(悬赏 +100)"),
			*TargetNPC->DisplayName.ToString());
		OutResult.NotificationColor = FLinearColor(1.0f, 0.2f, 0.2f);
	}

	return OutResult;
}

bool UCWWorldActionService::HandleDialogueWorldEvent(UWorld* World,
	FName EventTag,
	ACWNPCCharacter* SourceNPC,
	APawn* PlayerPawn,
	FName CurrentDialogueNode,
	FString& OutNotificationMsg,
	FLinearColor& OutNotificationColor,
	float& OutNotificationDuration,
	int32 CoinCostOverride)
{
	OutNotificationMsg.Empty();
	OutNotificationColor = FLinearColor::White;
	OutNotificationDuration = 4.5f;

	if (!World || EventTag.IsNone())
	{
		return false;
	}

	ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
	const FName PlayerInvID(TEXT("Player_Inventory"));

	if (EventTag == FName(TEXT("Act.Gate.Open")) || EventTag == FName(TEXT("Act.Door.Unlock")))
	{
		if (SourceNPC)
		{
			SourceNPC->BaseNegotiationDifficulty = 0;
			SourceNPC->SetCurrentDialogueNode(FName(TEXT("GateAlreadyOpen")));
			SourceNPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Yield_OpenGate);
			UE_LOG(LogCW, Log, TEXT("[InteractionDispatcher] Act.Gate.Open 已派发，守卫妥协放行！"));
		}

		// [P1-4] 全城守卫联动：走注册表全集（不做全图 TActorIterator）
		TArray<ACWNPCCharacter*> AllNPCs;
		if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(World))
		{
			Spatial->GetAllRegisteredNPCs(AllNPCs, /*bAliveOnly*/ true);
		}
		for (ACWNPCCharacter* GuardNPC : AllNPCs)
		{
			if (GuardNPC && (GuardNPC->RoleTags.Contains(FName(TEXT("Role.Authority"))) ||
				(GuardNPC->SpecialStats && GuardNPC->SpecialStats->RoleName == FName(TEXT("Faction.Guard")))))
			{
				GuardNPC->BaseNegotiationDifficulty = 0;
				GuardNPC->SetCurrentDialogueNode(FName(TEXT("GateAlreadyOpen")));
				if (GuardNPC->CurrentBehaviorPackage != ECWNPCBehaviorPackage::Yield_OpenGate)
				{
					GuardNPC->DispatchBehaviorPackage(ECWNPCBehaviorPackage::Yield_OpenGate);
				}
			}
		}
		return true;
	}

	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		return false;
	}

	// 内容包数据驱动交互规则收口（直接落实 Effects 与任务中枢重估，告别 7-Slot 旁路）
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World))
	{
		if (const FCWContentInteractionRule* Rule = Registry->FindInteractionRule(EventTag))
		{
			if (!Rule->RequiredItemOrFactID.IsNone() &&
				!GM->WorldState->HasItem(PlayerInvID, Rule->RequiredItemOrFactID, 1) &&
				!GM->WorldState->HasGlobalFact(Rule->RequiredItemOrFactID) &&
				!GM->WorldState->IsWorldTruthTrue(Rule->RequiredItemOrFactID))
			{
				OutNotificationMsg = TEXT("当前条件尚不满足，无法敲定此事。");
				OutNotificationColor = FLinearColor(1.0f, 0.45f, 0.28f);
				OutNotificationDuration = 4.0f;
				return false;
			}

			FString EffectFailReason;
			if (!ExecuteInteractionEffects(
				World, Rule->Effects, SourceNPC, Rule->TargetID, NAME_None, NAME_None, CoinCostOverride, EffectFailReason))
			{
				OutNotificationMsg = EffectFailReason;
				OutNotificationColor = FLinearColor(1.0f, 0.4f, 0.2f);
				OutNotificationDuration = 4.0f;
				return false;
			}

			if (SourceNPC && (Rule->FeedbackRuleKey == FName(TEXT("ExposeOrAccuse"))))
			{
				FString IgnoredBeatLine;
				const ECWTwoBeatActionType TwoBeatType = Rule->TargetID.ToString().StartsWith(TEXT("Zone_"))
					? ECWTwoBeatActionType::DispatchMove
					: ECWTwoBeatActionType::InspectTarget;
				UCWTwoBeatExecutionService::StartTwoBeatActionForNPC(World, SourceNPC, TwoBeatType, Rule->TargetID, IgnoredBeatLine);
			}

			if (UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
			{
				QuestWeb->EvaluateAllActiveQuests();
			}

			OutNotificationMsg = Rule->NotificationMessage;
			OutNotificationColor = Rule->NotificationColor;
			OutNotificationDuration = 4.5f;
			return true;
		}
	}

	return false;
}

bool UCWWorldActionService::ExecuteInteractionEffects(
	UWorld* World,
	const TArray<FCWContentInteractionEffect>& Effects,
	ACWNPCCharacter* SourceNPC,
	FName DefaultTargetID,
	FName DefaultZoneID,
	FName DefaultFactionID,
	int32 CoinCostOverride,
	FString& OutFailReason)
{
	OutFailReason.Empty();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState)
	{
		OutFailReason = TEXT("世界模拟服务未就绪。");
		return false;
	}

	const FName PlayerInvID(TEXT("Player_Inventory"));
	const FName SelfID = SourceNPC ? SourceNPC->NPCID : NAME_None;
	auto ResolvePlaceholder = [&](FName Raw) -> FName
	{
		if (Raw == FName(TEXT("$Self"))) { return SelfID; }
		if (Raw == FName(TEXT("$SelfFaction"))) { return DefaultFactionID; }
		if (Raw == FName(TEXT("$TargetEntity"))) { return DefaultTargetID; }
		if (Raw == FName(TEXT("$TargetZone"))) { return DefaultZoneID; }
		return Raw;
	};

	TMap<FName, int32> PendingPlayerRemovals;
	int32 PendingNPCCoinPayout = 0;
	for (const FCWContentInteractionEffect& Eff : Effects)
	{
		const FName Target = ResolvePlaceholder(Eff.TargetID);
		const FName KeyOrItem = ResolvePlaceholder(Eff.KeyOrItemID);
		const FName EffectTarget = KeyOrItem.IsNone() ? Target : KeyOrItem;
		if (Eff.EffectType == FName(TEXT("RemoveItem")))
		{
			if (EffectTarget.IsNone())
			{
				OutFailReason = TEXT("交割失败：RemoveItem 缺少物品标识。");
				return false;
			}
			int32 Quantity = FMath::Max(1, Eff.IntValue);
			if (EffectTarget == FName(TEXT("Item_PlayerCoins")) && CoinCostOverride > 0)
			{
				Quantity = CoinCostOverride;
			}
			PendingPlayerRemovals.FindOrAdd(EffectTarget) += Quantity;
		}
		else if ((Eff.EffectType == FName(TEXT("GiveItem")) ||
			Eff.EffectType == FName(TEXT("AddItem")) ||
			Eff.EffectType == FName(TEXT("TransferItem"))) &&
			EffectTarget == FName(TEXT("Item_PlayerCoins")) && !SelfID.IsNone())
		{
			PendingNPCCoinPayout += FMath::Max(1, Eff.IntValue);
		}
	}
	for (const TPair<FName, int32>& Pending : PendingPlayerRemovals)
	{
		if (GM->WorldState->GetItemCount(PlayerInvID, Pending.Key) < Pending.Value)
		{
			OutFailReason = FString::Printf(TEXT("交割失败：随身物品不足以支付 %s。"), *Pending.Key.ToString());
			return false;
		}
	}
	if (PendingNPCCoinPayout > 0 && !SelfID.IsNone())
	{
		const FName SrcPocket(*FString::Printf(TEXT("Pocket_%s"), *SelfID.ToString()));
		if (GM->WorldState->GetItemCount(SrcPocket, FName(TEXT("Item_PlayerCoins"))) < PendingNPCCoinPayout)
		{
			OutFailReason = TEXT("对方手头银币不足，拿不出这笔钱。");
			return false;
		}
	}

	for (const FCWContentInteractionEffect& Eff : Effects)
	{
		const FName Subject = ResolvePlaceholder(Eff.SubjectID);
		const FName Target = ResolvePlaceholder(Eff.TargetID);
		const FName KeyOrItem = ResolvePlaceholder(Eff.KeyOrItemID);
		const FName EffectTarget = KeyOrItem.IsNone() ? Target : KeyOrItem;

		if (Eff.EffectType == FName(TEXT("SetNPCBelief")))
		{
			GM->WorldSimulation->SetIsolatedNPCBelief(
				Subject.IsNone() ? SelfID : Subject, KeyOrItem,
				Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue,
				1.0f, ECWBeliefSource::PlayerClaim, FName(TEXT("Player")));
		}
		else if (Eff.EffectType == FName(TEXT("SetWorldTruth")))
		{
			GM->WorldSimulation->SetWorldTruth(KeyOrItem, Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue);
		}
		else if (Eff.EffectType == FName(TEXT("AddGlobalFact")))
		{
			FString FactKeyStr = KeyOrItem.ToString();
			if (FactKeyStr.Contains(TEXT("{Self}")) && !SelfID.IsNone())
			{
				FactKeyStr.ReplaceInline(TEXT("{Self}"), *SelfID.ToString());
			}
			FCWSemanticEntry Fact;
			Fact.EntryID = FName(*FactKeyStr);
			Fact.PayloadType = ECWPayloadType::WorldFact;
			Fact.DisplayName = FText::FromString(Eff.StringValue);
			GM->WorldSimulation->AddGlobalFact(Fact);
		}
		else if (Eff.EffectType == FName(TEXT("RemoveItem")))
		{
			int32 Quantity = FMath::Max(1, Eff.IntValue);
			if (EffectTarget == FName(TEXT("Item_PlayerCoins")) && CoinCostOverride > 0)
			{
				Quantity = CoinCostOverride;
			}
			if (!GM->WorldSimulation->RemoveItemStack(PlayerInvID, EffectTarget, Quantity))
			{
				OutFailReason = FString::Printf(TEXT("交割失败：随身物品不足以支付 %s。"), *EffectTarget.ToString());
				return false;
			}
		}
		else if (Eff.EffectType == FName(TEXT("GiveItem")) ||
			Eff.EffectType == FName(TEXT("AddItem")) ||
			Eff.EffectType == FName(TEXT("TransferItem")))
		{
			const int32 Qty = FMath::Max(1, Eff.IntValue);
			const bool bIsCoins = (EffectTarget == FName(TEXT("Item_PlayerCoins")));
			if (bIsCoins && !SelfID.IsNone() && GM->WorldState)
			{
				const FName SrcPocket(*FString::Printf(TEXT("Pocket_%s"), *SelfID.ToString()));
				const int32 PocketCount = GM->WorldState->GetItemCount(SrcPocket, EffectTarget);
				const int32 DeliveredQty = FMath::Min(Qty, PocketCount);
				if (PocketCount < Qty ||
					!GM->WorldSimulation->MoveItem(SrcPocket, PlayerInvID, EffectTarget, DeliveredQty, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true))
				{
					OutFailReason = TEXT("对方手头银币不足，拿不出这笔钱。");
					return false;
				}
			}
			else
			{
				const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
				const FCWContentItemSpec* ItemSpec = Reg ? Reg->FindItemSpec(EffectTarget) : nullptr;
				const bool bUniqueKeyItem = ItemSpec
					&& !bIsCoins
					&& ItemSpec->Rarity == ECWItemRarity::KeyItem
					&& ItemSpec->Category != ECWItemCategory::Consumable;
				if (bUniqueKeyItem && GM->WorldState && GM->WorldState->HasItem(PlayerInvID, EffectTarget, 1))
				{
					UE_LOG(LogCW, Log, TEXT("[WorldActionService] 跳过重复唯一关键道具授予: %s"), *EffectTarget.ToString());
				}
				else
				{
					bool bMovedFromPocket = false;
					if (!SelfID.IsNone() && GM->WorldState)
					{
						const FName SrcPocket(*FString::Printf(TEXT("Pocket_%s"), *SelfID.ToString()));
						if (GM->WorldState->GetItemCount(SrcPocket, EffectTarget) >= Qty)
						{
							bMovedFromPocket = GM->WorldSimulation->MoveItem(
								SrcPocket, PlayerInvID, EffectTarget, Qty, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true);
						}
					}
					if (!bMovedFromPocket)
					{
						GM->WorldSimulation->AddItemStack(
							PlayerInvID, FCWItemStack(EffectTarget, Qty, false, FName(TEXT("Player")), 0.2f, 25));
					}
				}
			}
		}
		else if (Eff.EffectType == FName(TEXT("SetEntityStateFlag")))
		{
			const FName EntityID = Subject.IsNone() ? SelfID : Subject;
			if (!EntityID.IsNone())
			{
				GM->WorldSimulation->SetEntityStateFlag(
					EntityID, EffectTarget,
					Eff.StringValue.IsEmpty() ? TEXT("true") : Eff.StringValue);
			}
		}
		else if (Eff.EffectType == FName(TEXT("SetZoneControl")))
		{
			const FName ZoneID = Target.IsNone() ? DefaultZoneID : Target;
			const FName FactionID = KeyOrItem.IsNone() ? DefaultFactionID : KeyOrItem;
			if (!ZoneID.IsNone() && !FactionID.IsNone())
			{
				GM->WorldSimulation->SetZoneControl(ZoneID, FactionID);
			}
		}
		else if (Eff.EffectType == FName(TEXT("SetZoneFlag")))
		{
			const FName ZoneID = Target.IsNone() ? DefaultZoneID : Target;
			if (!ZoneID.IsNone() && !KeyOrItem.IsNone())
			{
				GM->WorldSimulation->SetZoneFlag(ZoneID, KeyOrItem, Eff.StringValue);
			}
		}
		else if (Eff.EffectType == FName(TEXT("SetZoneAlertState")))
		{
			const FName ZoneID = Target.IsNone() ? DefaultZoneID : Target;
			if (!ZoneID.IsNone() && !KeyOrItem.IsNone())
			{
				GM->WorldSimulation->SetZoneAlertState(ZoneID, KeyOrItem);
			}
		}
		else if (Eff.EffectType == FName(TEXT("ModifyRelation")))
		{
			const FName FromID = Subject.IsNone() ? SelfID : Subject;
			const FName ToID = Target.IsNone() ? FName(TEXT("Player")) : Target;
			if (!FromID.IsNone() && !ToID.IsNone())
			{
				GM->WorldSimulation->ModifyRelation(FromID, ToID, Eff.IntValue, false);
			}
		}
		else if (Eff.EffectType == FName(TEXT("ModifyFactionReputation")))
		{
			const FName FactionID = !KeyOrItem.IsNone() ? KeyOrItem : (!Target.IsNone() ? Target : DefaultFactionID);
			if (!FactionID.IsNone())
			{
				GM->WorldSimulation->ModifyFactionReputation(FactionID, Eff.IntValue);
			}
		}
		else if (Eff.EffectType == FName(TEXT("AddBounty")))
		{
			GM->WorldSimulation->AddBounty(
				Subject.IsNone() ? FName(TEXT("Player")) : Subject, Eff.IntValue);
		}
		else if (Eff.EffectType == FName(TEXT("OpenGate")))
		{
			const FName GateID = EffectTarget.IsNone() ? DefaultTargetID : EffectTarget;
			if (!GateID.IsNone())
			{
				GM->WorldSimulation->SetWorldTruth(
					FName(*FString::Printf(TEXT("Truth.GateUnlocked.%s"), *GateID.ToString())), TEXT("true"));
				GM->WorldSimulation->SetEntityStateFlag(GateID, FName(TEXT("Opened")), TEXT("true"));
				GM->WorldSimulation->EmitEvent(
					FGameplayTag::RequestGameplayTag(FName(TEXT("Act.Gate.Open")), false),
					SelfID.IsNone() ? FName(TEXT("Player")) : SelfID,
					GateID, TEXT("{\"Reason\":\"ContentEffect\"}"));
				FString IgnoredGateMsg;
				FLinearColor IgnoredGateColor;
				float IgnoredGateDur = 0.0f;
				HandleDialogueWorldEvent(World, FName(TEXT("Act.Gate.Open")), SourceNPC, nullptr, NAME_None, IgnoredGateMsg, IgnoredGateColor, IgnoredGateDur);
			}
		}
	}
	return true;
}

bool UCWWorldActionService::ExecuteDealProposal(
	UWorld* World,
	const FCWDealProposal& Proposal,
	ACWNPCCharacter* SourceNPC,
	FString& OutFailReason)
{
	OutFailReason.Empty();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState || !SourceNPC)
	{
		OutFailReason = TEXT("交易失败：世界模拟服务或交易对象未就绪。");
		return false;
	}
	if (!Proposal.IsValidProposal())
	{
		OutFailReason = TEXT("交易失败：交易提案为空或缺少说明。");
		return false;
	}
	if (Proposal.PlayerGives.Num() > 16 || Proposal.NPCOffers.Num() > 16)
	{
		OutFailReason = TEXT("交易失败：单次交易条款过多。");
		return false;
	}

	const FName PlayerInvID(TEXT("Player_Inventory"));
	const FName PocketID = SourceNPC->GetPocketContainerID();
	if (PocketID.IsNone())
	{
		OutFailReason = TEXT("交易失败：对方没有可核验的物品口袋。");
		return false;
	}

	TArray<FName> NegotiableGrants;
	if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World))
	{
		if (const FCWSceneNPCSpec* NPCSpec = Registry->FindNPCSpec(SourceNPC->NPCID))
		{
			NegotiableGrants = NPCSpec->NegotiableGrants;
		}
	}

	TMap<FName, int32> RequiredPlayerItems;
	for (const FCWContentInteractionEffect& Give : Proposal.PlayerGives)
	{
		const FName ItemID = Give.KeyOrItemID.IsNone() ? Give.TargetID : Give.KeyOrItemID;
		if (Give.EffectType != FName(TEXT("RemoveItem")) || ItemID.IsNone())
		{
			OutFailReason = TEXT("交易失败：玩家付款条款仅允许带物品标识的 RemoveItem。");
			return false;
		}
		RequiredPlayerItems.FindOrAdd(ItemID) += FMath::Max(1, Give.IntValue);
	}
	for (const TPair<FName, int32>& Required : RequiredPlayerItems)
	{
		if (GM->WorldState->GetItemCount(PlayerInvID, Required.Key) < Required.Value)
		{
			OutFailReason = FString::Printf(TEXT("交割失败：随身物品不足以支付 %s。"), *Required.Key.ToString());
			return false;
		}
	}

	TMap<FName, int32> RequiredPocketItems;
	for (const FCWContentInteractionEffect& Offer : Proposal.NPCOffers)
	{
		const bool bItemOffer =
			Offer.EffectType == FName(TEXT("GiveItem")) ||
			Offer.EffectType == FName(TEXT("AddItem")) ||
			Offer.EffectType == FName(TEXT("TransferItem"));
		const bool bPrivilegeOffer =
			Offer.EffectType == FName(TEXT("OpenGate")) ||
			Offer.EffectType == FName(TEXT("AddGlobalFact"));
		if (!bItemOffer && !bPrivilegeOffer)
		{
			OutFailReason = FString::Printf(TEXT("交易失败：对方交付条款含非法操作 %s。"), *Offer.EffectType.ToString());
			return false;
		}
		const FName GrantKey = Offer.KeyOrItemID.IsNone() ? Offer.TargetID : Offer.KeyOrItemID;
		if (GrantKey.IsNone())
		{
			OutFailReason = TEXT("交易失败：对方交付条款缺少标的标识。");
			return false;
		}
		if (NegotiableGrants.Contains(GrantKey))
		{
			continue;
		}
		if (!bItemOffer || !GM->WorldState->HasItem(PocketID, GrantKey, FMath::Max(1, Offer.IntValue)))
		{
			OutFailReason = FString::Printf(TEXT("交易失败：%s 无权许诺未持有且未授权的标的 %s。"),
				*SourceNPC->NPCID.ToString(), *GrantKey.ToString());
			return false;
		}
		RequiredPocketItems.FindOrAdd(GrantKey) += FMath::Max(1, Offer.IntValue);
	}
	for (const TPair<FName, int32>& Required : RequiredPocketItems)
	{
		if (GM->WorldState->GetItemCount(PocketID, Required.Key) < Required.Value)
		{
			OutFailReason = FString::Printf(TEXT("交易失败：%s 的实际库存不足以交付 %s。"),
				*SourceNPC->NPCID.ToString(), *Required.Key.ToString());
			return false;
		}
	}

	// 执行前快照玩家背包与 NPC 口袋，任一阶段失败时完整回滚，避免扣款未交付或道具凭空蒸发
	const FName DealPlayerInvID(TEXT("Player_Inventory"));
	const TArray<FCWItemStack> PocketBackup = GM->WorldState->FindContainer(PocketID)
		? GM->WorldState->FindContainer(PocketID)->Stacks
		: TArray<FCWItemStack>();
	const TArray<FCWItemStack> PlayerInvBackup = GM->WorldState->FindContainer(DealPlayerInvID)
		? GM->WorldState->FindContainer(DealPlayerInvID)->Stacks
		: TArray<FCWItemStack>();
	const bool bHadPocket = GM->WorldState->HasContainer(PocketID);
	const bool bHadPlayerInv = GM->WorldState->HasContainer(DealPlayerInvID);

	auto RollbackDeal = [&]()
	{
		if (bHadPocket)
		{
			GM->WorldSimulation->SetContainerStacks(PocketID, PocketBackup);
		}
		else
		{
			GM->WorldSimulation->ClearContainer(PocketID);
		}
		if (bHadPlayerInv)
		{
			GM->WorldSimulation->SetContainerStacks(DealPlayerInvID, PlayerInvBackup);
		}
	};

	for (const TPair<FName, int32>& Required : RequiredPocketItems)
	{
		if (!GM->WorldSimulation->RemoveItemStack(PocketID, Required.Key, Required.Value))
		{
			RollbackDeal();
			OutFailReason = FString::Printf(TEXT("交易失败：无法从 %s 的口袋扣除 %s。"),
				*SourceNPC->NPCID.ToString(), *Required.Key.ToString());
			return false;
		}
	}

	FString EffectFailReason;
	const bool bPlayerPaid = ExecuteInteractionEffects(
		World, Proposal.PlayerGives, SourceNPC, FName(TEXT("Player")), NAME_None, NAME_None, 0, EffectFailReason);
	if (!bPlayerPaid)
	{
		RollbackDeal();
		OutFailReason = EffectFailReason.IsEmpty() ? TEXT("交易失败：玩家付款未完成。") : EffectFailReason;
		return false;
	}
	const bool bOffersDelivered = ExecuteInteractionEffects(
		World, Proposal.NPCOffers, SourceNPC, FName(TEXT("Player")), NAME_None, NAME_None, 0, EffectFailReason);
	if (!bOffersDelivered)
	{
		RollbackDeal();
		OutFailReason = EffectFailReason.IsEmpty() ? TEXT("交易失败：对方交付未完成。") : EffectFailReason;
		return false;
	}
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		RefreshPlayerInventoryStats(GM->WorldState, PC->GetPawn());
	}
	return true;
}

void UCWWorldActionService::RetractSceneBarriers(UWorld* World)
{
	if (!World)
	{
		return;
	}

	int32 RetractedCount = 0;
	// 注：路障/关卡阻挡物是带标签的通用 AActor，未纳入 NPC/Interactable 空间注册表；
	// 本函数仅在「守卫妥协放行」事件时调用一次（非 Tick 热路径），故保留场景级一次性扫描。
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Act = *It;
		if (!Act)
		{
			continue;
		}

		const bool bTaggedBarrier = Act->ActorHasTag(FName(TEXT("SceneBarrier"))) || Act->ActorHasTag(FName(TEXT("RetractableBarrier")));
		const bool bBakedBarricade = Act->ActorHasTag(FName(TEXT("CWThematicProp"))) && Act->GetName().Contains(TEXT("Barricade"));
		if (bTaggedBarrier || bBakedBarricade)
		{
			Act->SetActorEnableCollision(false);
			Act->SetActorHiddenInGame(true);
			++RetractedCount;
		}
	}

	if (RetractedCount > 0)
	{
		UE_LOG(LogCW, Display, TEXT("[WorldGate] 已统一停用并收起 %d 处阻挡路障。"), RetractedCount);
	}
}
