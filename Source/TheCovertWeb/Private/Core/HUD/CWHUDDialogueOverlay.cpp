// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWHUDDialogueOverlay.cpp
 * @brief NPC 对话会话与场景交互实体模态的业务状态控制器
 *
 * 架构说明：
 * - 管理对话会话启停、镜头衔接、选项分层排序（GetOrderedExecutableChoices）与选项执行落账；
 * - 视觉呈现与按钮点击已统一由 UCWHUDRootWidget_Dialogue 接管。
 */

#include "Core/HUD/CWHUDDialogueOverlay.h"

#include "Core/CWHUD.h"
#include "Dialogue/CWDialogueSession.h"
#include "Character/CWCharacter.h"
#include "GameFramework/SpringArmComponent.h"
#include "Combat/CWCombatComponent.h"
#include "Combat/CWTargetingComponent.h"
#include "Core/CWLog.h"
#include "Inventory/CWItemActor.h"
#include "Character/CWNPCCharacter.h"
#include "AI/CWAIController.h"
#include "Interaction/CWInteractionComponent.h"
#include "Interaction/CWInteractableActor.h"
#include "Core/CWGameModeBase.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Interaction/CWActionRuleSetDataAsset.h"
#include "Dialogue/CWTextAssembler.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "EngineUtils.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameplayTagContainer.h"

namespace
{
	struct FCWOrderedChoiceEntry
	{
		int32 SessionIndex = INDEX_NONE;
		FCWDialogueChoice Choice;
		int32 Tier = 1; // 0=新解锁行动/条件线索, 1=未问过的常规询问, 2=曾谈过但尚有下文, 3=自由议事入口, 4=折返主枢纽, 5=告别离开
		bool bVisitedTopic = false;
	};

	void BuildOrderedExecutableChoices(
		UCWDialogueSession* Session,
		TArray<FCWDialogueChoice>& OutChoices,
		TArray<int32>& OutSessionIndices,
		TArray<int32>& OutTiers,
		TArray<bool>& OutVisitedTopics)
	{
		OutChoices.Reset();
		OutSessionIndices.Reset();
		OutTiers.Reset();
		OutVisitedTopics.Reset();
		if (!Session || Session->bIsEnded)
		{
			return;
		}

		TArray<FCWDialogueChoice> RawChoices = Session->GetAvailableChoices();
		TArray<FCWOrderedChoiceEntry> Entries;
		FString UnusedReason;

		for (int32 i = 0; i < RawChoices.Num(); ++i)
		{
			const FCWDialogueChoice& C = RawChoices[i];
			// FNV 风格：银币不足或属性/技能门槛未达标时仍展示置灰选项与原因徽章；
			// 仅过滤一次性已办结或缺少硬前置（信物/事实/真值/认知）的选项。
			const bool bCanChoose = Session->CanChooseOption(C, UnusedReason);
			const FString ChoiceStr = C.ChoiceID.ToString();
			const bool bIsMicroPrechecked = ChoiceStr.StartsWith(TEXT("MicroCommit_")) || ChoiceStr.StartsWith(TEXT("MicroRec_"));
			if (!bCanChoose)
			{
				const bool bIsSoftLockedGate = (C.RequiredMinCoins > 0)
					|| (C.RequiredMinStatValue > 0 && !C.RequiredStatName.IsNone())
					|| !C.ExplicitDisabledReason.IsEmpty()
					|| bIsMicroPrechecked;
				const bool bAlreadyConsumed = C.bOneShot && Session->ChoicesTaken.Contains(C.ChoiceID);
				if (!bIsSoftLockedGate || bAlreadyConsumed)
				{
					continue;
				}
			}

			FCWOrderedChoiceEntry Entry;
			Entry.SessionIndex = i;
			Entry.Choice = C;

			const bool bIsExit = C.bIsExit;
			const bool bVisited = C.bIsVisited || Session->ChoicesTaken.Contains(C.ChoiceID);
			const bool bIsPriorityHook = ChoiceStr.StartsWith(TEXT("Hook_"))
				|| ChoiceStr.StartsWith(TEXT("Anchor_"))
				|| ChoiceStr.StartsWith(TEXT("MicroCommit_"))
				|| ChoiceStr.StartsWith(TEXT("MicroRec_"))
				|| (C.bIsSubmenuNavigation && ChoiceStr.StartsWith(TEXT("Topic_")))
				|| !C.RequiredStatName.IsNone()
				|| C.Channel == ECWInteractionChannel::Channel2_AttributeCheck
				|| C.Channel == ECWInteractionChannel::Channel3_EvidenceLeverage;

			Entry.bVisitedTopic = bVisited;
			if (bIsExit)
			{
				Entry.Tier = 5;
			}
			else if (C.ChoiceID == UCWDialogueSession::SubmenuBackID)
			{
				Entry.Tier = 4;
			}
			else if (C.ChoiceID == UCWDialogueSession::SubmenuEvidenceActionsID)
			{
				Entry.Tier = 3;
			}
			else if (bVisited)
			{
				Entry.Tier = 2;
			}
			else if (bIsPriorityHook)
			{
				Entry.Tier = 0;
			}
			else
			{
				Entry.Tier = 1;
			}

			Entries.Add(MoveTemp(Entry));
		}

		// 统一语境会话排序：高优先级钩子/锚点置前，二级菜单入口紧邻告别选项，返回/告别收拢至末位
		Entries.StableSort([](const FCWOrderedChoiceEntry& A, const FCWOrderedChoiceEntry& B)
		{
			auto GroupRank = [](int32 Tier) -> int32 { return (Tier >= 3) ? Tier : ((Tier == 0) ? 0 : 1); };
			return GroupRank(A.Tier) < GroupRank(B.Tier);
		});

		for (const FCWOrderedChoiceEntry& E : Entries)
		{
			OutChoices.Add(E.Choice);
			OutSessionIndices.Add(E.SessionIndex);
			OutTiers.Add(E.Tier);
			OutVisitedTopics.Add(E.bVisitedTopic);
		}
	}
}

namespace CWHUDDialogueOverlayDetail
{
	/**
	 * @brief [R4] 运行期模板填充：内容包文案含 %d / %s 占位，UE 5.6 的 FString::Printf
	 *        对运行期格式串启用格式串校验（要求编译期字面量），故改用显式替换。
	 */
	static FString FillTemplate(const FString& Template, const FString& Arg)
	{
		FString Out = Template;
		Out.ReplaceInline(TEXT("%d"), *Arg);
		Out.ReplaceInline(TEXT("%s"), *Arg);
		return Out;
	}
}

void UCWHUDDialogueOverlay::RebuildSceneInteractableOptions(ACWHUD* HUD)
{
	if (!HUD)
	{
		return;
	}
	HUD->SceneDialogueActionIDs.Empty();
	HUD->SceneDialogueActionLabels.Empty();
	HUD->SceneDialogueActionTags.Empty();

	ACWInteractableActor* Target = HUD->CurrentDialogueInteractable;
	if (!Target)
	{
		return;
	}

	UWorld* World = HUD->GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWWorldState* WS = GM ? GM->WorldState : nullptr;

	if (!Target->bHasBeenInvestigated && !Target->InvestigationResultText.IsEmpty())
	{
		HUD->SceneDialogueActionIDs.Add(FName(TEXT("Investigate")));
		// [R4] 动作标签/分类标签走内容包（HUD.Dialogue.Action.*）；宝箱已开锁后不再残留“撬开”提示文案
		FString PromptLabel = Target->InvestigationPromptText.IsEmpty()
			? UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.Action.Investigate")), TEXT("Inspect surroundings"))
			: Target->InvestigationPromptText.ToString();
		if (Target->InteractableType == ECWInteractableType::Chest && !Target->bIsLocked && PromptLabel.Contains(TEXT("撬开")))
		{
			PromptLabel = TEXT("翻检箱底与暗格");
		}
		HUD->SceneDialogueActionLabels.Add(PromptLabel);
		HUD->SceneDialogueActionTags.Add(UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Dialogue.Tag.Investigate")), TEXT("Investigation")));
	}

	if (Target->IsContainerLikeType())
	{
		const int32 RemCount = Target->GetRemainingContainerItemCount(WS);
		if (RemCount > 0)
		{
			HUD->SceneDialogueActionIDs.Add(FName(TEXT("OpenContainer")));
			if (Target->InteractableType == ECWInteractableType::Corpse)
			{
				HUD->SceneDialogueActionLabels.Add(CWHUDDialogueOverlayDetail::FillTemplate(
					UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Dialogue.Action.OpenContainer.Remain")),
						TEXT("Search remains and pack (%d left)")),
					FString::FromInt(RemCount)));
			}
			else if (Target->IsDeskOrTableInteractable())
			{
				HUD->SceneDialogueActionLabels.Add(CWHUDDialogueOverlayDetail::FillTemplate(
					UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Dialogue.Action.OpenContainer.Desk")),
						TEXT("翻查账台夹层与物件 (剩余 %d 件)")),
					FString::FromInt(RemCount)));
			}
			else
			{
				HUD->SceneDialogueActionLabels.Add(CWHUDDialogueOverlayDetail::FillTemplate(
					UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Dialogue.Action.OpenContainer.Box")),
						TEXT("Open the box (%d left)")),
					FString::FromInt(RemCount)));
			}
			HUD->SceneDialogueActionTags.Add(UCWContentRegistrySubsystem::ResolveMetadataString(
				HUD, FName(TEXT("HUD.Dialogue.Tag.OpenContainer")), TEXT("Container")));
		}
	}
	else if (Target->InteractableType == ECWInteractableType::Fireplace && WS)
	{
		const FName PlayerInv(TEXT("Player_Inventory"));
		const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(HUD);
		TArray<FName> Candidates = Target->BurnableItems;
		if (Candidates.Num() == 0 && Registry)
		{
			if (const FCWItemStackContainer* InvCont = WS->FindContainer(PlayerInv))
			{
				for (const FCWItemStack& Stk : InvCont->Stacks)
				{
					if (const FCWContentItemSpec* ItemSpec = Registry->FindItemSpec(Stk.ItemID))
					{
						if (!ItemSpec->OnDestroyTruthKey.IsNone()) { Candidates.AddUnique(Stk.ItemID); }
					}
				}
			}
		}
		for (const FName& BurnItemID : Candidates)
		{
			if (WS->HasItem(PlayerInv, BurnItemID, 1))
			{
				HUD->SceneDialogueActionIDs.Add(FName(*FString::Printf(TEXT("Burn_%s"), *BurnItemID.ToString())));
				HUD->SceneDialogueActionLabels.Add(CWHUDDialogueOverlayDetail::FillTemplate(
					UCWContentRegistrySubsystem::ResolveMetadataString(
						HUD, FName(TEXT("HUD.Dialogue.Action.Burn")),
						TEXT("Burn [%s] in the fire")),
					FCWItemUtils::GetItemDisplayName(BurnItemID).ToString()));
				HUD->SceneDialogueActionTags.Add(UCWContentRegistrySubsystem::ResolveMetadataString(
					HUD, FName(TEXT("HUD.Dialogue.Tag.Burn")), TEXT("DestroyEvidence")));
			}
		}
	}

	HUD->SceneDialogueActionIDs.Add(FName(TEXT("Leave")));
	HUD->SceneDialogueActionLabels.Add(UCWContentRegistrySubsystem::ResolveMetadataString(
		HUD, FName(TEXT("HUD.Dialogue.Action.Leave")), TEXT("Leave")));
	HUD->SceneDialogueActionTags.Add(TEXT(""));
}

void UCWHUDDialogueOverlay::ExecuteSceneInteractableOption(ACWHUD* HUD, int32 OptionIndex)
{
	if (!HUD || !HUD->CurrentDialogueInteractable)
	{
		return;
	}

	RebuildSceneInteractableOptions(HUD);
	const int32 VisibleIdx = HUD->DialogueScrollOffset + (OptionIndex - 1);
	if (!HUD->SceneDialogueActionIDs.IsValidIndex(VisibleIdx))
	{
		return;
	}

	const FName ActionID = HUD->SceneDialogueActionIDs[VisibleIdx];
	ACWInteractableActor* Target = HUD->CurrentDialogueInteractable;
	APlayerController* PC = HUD->GetOwningPlayerController();
	ACWCharacter* PlayerChar = PC ? Cast<ACWCharacter>(PC->GetPawn()) : nullptr;

		if (ActionID == FName(TEXT("Investigate")))
		{
			FString ResultText;
			const bool bFirstTime = Target->ExecuteInvestigation(PlayerChar, ResultText);
			HUD->SceneDialogueBodyText = ResultText;
			HUD->SceneDialogueCueText = (Target->InteractableType == ECWInteractableType::Corpse)
				? TEXT("你拨开衣襟与泥污，逐寸审视着死者留下的蛛丝马迹。")
				: TEXT("你俯身凑近仔细察看，捕捉到了此前容易忽略的细节。");
			HUD->FallbackDialogueHistory.Add({ TEXT("旁白"), ResultText, ECWEmotion::Calm, false });
			if (bFirstTime && !Target->InvestigationFactID.IsNone())
			{
				const FString ClueLabel = Target->DisplayName.IsEmpty()
					? TEXT("现场新线索")
					: FString::Printf(TEXT("%s的勘验发现"), *Target->DisplayName.ToString());
				HUD->ShowNotification(
					FString::Printf(TEXT("【现场勘验】记下新线索：%s！"), *ClueLabel),
					FLinearColor(0.35f, 0.95f, 1.0f), 3.5f);
			}
		HUD->DialogueScrollOffset = 0;
		HUD->HoveredOptionIndex = -1;
		RebuildSceneInteractableOptions(HUD);
		return;
	}

	if (ActionID == FName(TEXT("OpenContainer")))
	{
		HUD->OpenInteractableLooting(Target);
		return;
	}

	const FString ActionStr = ActionID.ToString();
	if (ActionStr.StartsWith(TEXT("Burn_")))
	{
		UWorld* World = HUD->GetWorld();
		ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
		if (GM && GM->WorldSimulation && GM->WorldState)
		{
			const FName PlayerInv(TEXT("Player_Inventory"));
			const FName ItemID(*ActionStr.RightChop(5));
			FName TruthKey = NAME_None;
			if (const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(HUD))
			{
				if (const FCWContentItemSpec* ItemSpec = Registry->FindItemSpec(ItemID))
				{
					TruthKey = ItemSpec->OnDestroyTruthKey;
				}
			}
			if (TruthKey.IsNone())
			{
				TruthKey = FName(*FString::Printf(TEXT("Truth.Destroyed.%s"), *ItemID.ToString()));
			}

			if (GM->WorldSimulation->DestroyItemWithTruth(PlayerInv, ItemID, 1, TruthKey))
			{
				if (PlayerChar && PlayerChar->SpecialStats)
				{
					if (const FCWItemStackContainer* InvCont = GM->WorldState->FindContainer(PlayerInv))
					{
						PlayerChar->SpecialStats->RecalculateCarryWeight(InvCont->Stacks);
						PlayerChar->UpdateMovementConstraints();
					}
					PlayerChar->SpecialStats->OnSpecialStatsChanged.Broadcast();
				}

				const FString ItemName = FCWItemUtils::GetItemDisplayName(ItemID).ToString();
				HUD->SceneDialogueCueText = TEXT("炽烈火舌瞬间吞没了投进去的物件，黑烟顺着烟道滚滚散去。");
				HUD->SceneDialogueBodyText = FString::Printf(
					TEXT("【%s】已在火炉中化为灰烬，再无复原可能。众人围绕这件证物的盘算恐怕要彻底改写了。"),
					*ItemName);
				HUD->ShowNotification(
					FString::Printf(TEXT("【物理销毁】已将【%s】投入火炉焚毁，世界真相已永久变更！"), *ItemName),
					FLinearColor(1.0f, 0.45f, 0.15f), 4.0f);
			}
		}
		HUD->DialogueScrollOffset = 0;
		HUD->HoveredOptionIndex = -1;
		RebuildSceneInteractableOptions(HUD);
		return;
	}

	HUD->CloseDialogue();
}

void UCWHUDDialogueOverlay::OpenDialogue(ACWHUD* HUD, ACWNPCCharacter* InNPC)
{
	if (!HUD) { return; }

	APlayerController* PrePC = HUD->GetOwningPlayerController();
	if (const ACWCharacter* PlayerChar = PrePC ? Cast<ACWCharacter>(PrePC->GetPawn()) : nullptr)
	{
		if (PlayerChar->IsDead())
		{
			return;
		}
	}
	if (InNPC && InNPC->IsCombatActive())
	{
		HUD->ShowNotification(TEXT("对方正在交战，无法对话！"), FLinearColor(1.0f, 0.45f, 0.25f), 2.5f);
		return;
	}

	HUD->CloseAllModalStates();
	HUD->bIsDialogueActive = true;
	HUD->CurrentDialogueNPC = InNPC;
	if (HUD->CurrentDialogueNPC)
	{
		if (ACWAIController* CWAI = HUD->CurrentDialogueNPC->GetCWAIController())
		{
			CWAI->NotifyDialogueStarted(HUD->GetOwningPlayerController() ? HUD->GetOwningPlayerController()->GetPawn() : nullptr);
		}
	}
	HUD->HoveredOptionIndex = -1;
	HUD->bCloseButtonHovered = false;
	HUD->DialogueScrollOffset = 0;

	HUD->DialogueTypewriterFullText.Empty();
	HUD->DialogueTypewriterVisibleCount = 0;
	HUD->DialogueTypewriterLastTickTime = FPlatformTime::Seconds();
	HUD->DialogueTypewriterCharBudget = 0.0f;
	HUD->DialogueTypewriterPauseTimer = 0.0f;
	HUD->bDialogueTypewriterComplete = true;
	HUD->bShowDialogueHistory = false;
	HUD->DialogueHistoryScrollOffset = 0;
	HUD->FallbackDialogueHistory.Reset();

	APlayerController* PC = HUD->GetOwningPlayerController();
	APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;

	if (HUD->CurrentDialogueNPC)
	{
		if (!HUD->CurrentDialogueNPC->DialogueSession)
		{
			HUD->CurrentDialogueNPC->InitializeDialogue();
		}

		if (HUD->CurrentDialogueNPC->DialogueSession)
		{
			HUD->CurrentDialogueNPC->DialogueSession->StartSession(
				HUD->CurrentDialogueNPC,
				PlayerPawn
			);
			HUD->CurrentDialogueNPC->PlayGesture(FName(TEXT("Talking")), 1.0f);
		}
	}

	// Seamless UI modal - world ticks smoothly without hard pause stutter

	// 过肩特写运镜：激活 NPC 专用 DialogueCameraComponent 并平滑切镜，避免玩家背部挡住说话人
	if (HUD->CurrentDialogueNPC && PlayerPawn)
	{
		HUD->CurrentDialogueNPC->SetupDialogueCameraForPlayer(PlayerPawn);
		if (PC)
		{
			PC->SetViewTargetWithBlend(HUD->CurrentDialogueNPC, 0.28f, EViewTargetBlendFunction::VTBlend_Cubic);
		}
	}

	// Show mouse cursor and enable UI inputs
	if (PC)
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}
}

void UCWHUDDialogueOverlay::OpenInteractableDialogue(ACWHUD* HUD, ACWInteractableActor* InInteractable)
{
	if (!HUD || !InInteractable)
	{
		return;
	}
	if (const APlayerController* PC = HUD->GetOwningPlayerController())
	{
		if (const ACWCharacter* PlayerChar = Cast<ACWCharacter>(PC->GetPawn()); PlayerChar && PlayerChar->IsDead())
		{
			return;
		}
	}

	HUD->CloseAllModalStates();
	HUD->bIsDialogueActive = true;
	HUD->CurrentDialogueInteractable = InInteractable;
	HUD->HoveredOptionIndex = -1;
	HUD->bCloseButtonHovered = false;
	HUD->DialogueScrollOffset = 0;
	HUD->DialogueTypewriterFullText.Empty();
	HUD->DialogueTypewriterVisibleCount = 0;
	HUD->DialogueTypewriterLastTickTime = FPlatformTime::Seconds();
	HUD->DialogueTypewriterCharBudget = 0.0f;
	HUD->DialogueTypewriterPauseTimer = 0.0f;
	HUD->bDialogueTypewriterComplete = true;
	HUD->bShowDialogueHistory = false;
	HUD->DialogueHistoryScrollOffset = 0;
	HUD->FallbackDialogueHistory.Reset();

	HUD->SceneDialogueBodyText = InInteractable->GetSceneDescriptionText();
	HUD->FallbackDialogueHistory.Add({ TEXT("旁白"), HUD->SceneDialogueBodyText, ECWEmotion::Calm, false });
	if (InInteractable->InteractableType == ECWInteractableType::Corpse)
	{
		HUD->SceneDialogueCueText = TEXT("你停步蹲在信使身旁，借着大堂微弱烛火审视现场。");
	}
	else if (InInteractable->InteractableType == ECWInteractableType::Fireplace)
	{
		HUD->SceneDialogueCueText = TEXT("炉膛内木炭噼啪作响，炽热火光映照着石壁。");
	}
	else if (InInteractable->IsDeskOrTableInteractable())
	{
		HUD->SceneDialogueCueText = UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Dialogue.Cue.Desk")), TEXT("你走近仔细打量着眼前的桌案与文卷。"));
	}
	else if (InInteractable->InteractableType == ECWInteractableType::NoticeBoard ||
		InInteractable->IsGateLikeType())
	{
		HUD->SceneDialogueCueText = TEXT("你驻足仔细端详着眼前的物件。");
	}
	else
	{
		HUD->SceneDialogueCueText = UCWContentRegistrySubsystem::ResolveMetadataString(
			HUD, FName(TEXT("HUD.Dialogue.Cue.Chest")), TEXT("你走近仔细打量着眼前的箱体与锁扣。"));
	}
	RebuildSceneInteractableOptions(HUD);

	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = true;
		PC->bEnableMouseOverEvents = true;

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}
}

void UCWHUDDialogueOverlay::CloseDialogue(ACWHUD* HUD)
{
	if (!HUD) { return; }

	const bool bHadNPCDialogue = (HUD->CurrentDialogueNPC != nullptr);

	HUD->bIsDialogueActive = false;
	HUD->bShowDialogueHistory = false;
	HUD->DialogueTypewriterFullText.Empty();
	HUD->DialogueTypewriterVisibleCount = 0;
	HUD->DialogueTypewriterCharBudget = 0.0f;
	HUD->DialogueTypewriterPauseTimer = 0.0f;
	HUD->bDialogueTypewriterComplete = true;
	if (HUD->CurrentDialogueNPC)
	{
		if (HUD->CurrentDialogueNPC->DialogueSession && !HUD->CurrentDialogueNPC->DialogueSession->bIsEnded)
		{
			HUD->CurrentDialogueNPC->DialogueSession->EndSession();
		}
		if (ACWAIController* CWAI = HUD->CurrentDialogueNPC->GetCWAIController())
		{
			CWAI->NotifyDialogueEnded();
		}
	}
	HUD->CurrentDialogueNPC = nullptr;
	HUD->CurrentDialogueInteractable = nullptr;
	HUD->SceneDialogueBodyText.Empty();
	HUD->SceneDialogueCueText.Empty();
	HUD->SceneDialogueActionIDs.Empty();
	HUD->SceneDialogueActionLabels.Empty();
	HUD->SceneDialogueActionTags.Empty();
	HUD->HoveredOptionIndex = -1;
	HUD->bCloseButtonHovered = false;
	HUD->DialogueScrollOffset = 0;

	HUD->DynamicOptionRects.Empty();
	HUD->DynamicOptionEnabled.Empty();
	HUD->DynamicOptionDisabledReasons.Empty();
	HUD->DialogueScrollUpRect = FBox2D();
	HUD->DialogueScrollDownRect = FBox2D();

	HUD->LastUIClosedTime = FPlatformTime::Seconds();
	if (APlayerController* MyPC = HUD->GetOwningPlayerController())
	{
		if (ACWCharacter* PlayerChar = Cast<ACWCharacter>(MyPC->GetPawn()))
		{
			if (USkeletalMeshComponent* PMesh = PlayerChar->GetMesh())
			{
				PMesh->SetOwnerNoSee(false);
			}
			PlayerChar->NotifyUIClosed();
			if (bHadNPCDialogue && PlayerChar->CameraBoom)
			{
				PlayerChar->CameraBoom->TargetArmLength = 350.0f;
				PlayerChar->CameraBoom->SocketOffset = FVector(0.f, 45.f, 55.f);
			}
		}
	}

	// Restore mouse lock for over-the-shoulder gameplay
	if (APlayerController* PC = HUD->GetOwningPlayerController())
	{
		// 仅 NPC 过肩特写对话才需平滑切回第三人称跟随视口
		if (bHadNPCDialogue)
		{
			if (APawn* PlayerPawn = PC->GetPawn())
			{
				PC->SetViewTargetWithBlend(PlayerPawn, 0.35f, EViewTargetBlendFunction::VTBlend_Cubic);
			}
		}

		PC->bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
	}
}

void UCWHUDDialogueOverlay::ScrollDialogueOptions(ACWHUD* HUD, int32 Delta)
{
	if (!HUD) { return; }

	if (!HUD->bIsDialogueActive || (!HUD->CurrentDialogueNPC && !HUD->CurrentDialogueInteractable))
	{
		return;
	}

	if (HUD->bShowDialogueHistory)
	{
		HUD->DialogueHistoryScrollOffset = FMath::Max(0, HUD->DialogueHistoryScrollOffset + Delta);
		return;
	}

	int32 TotalChoices = 0;
	if (HUD->CurrentDialogueInteractable)
	{
		RebuildSceneInteractableOptions(HUD);
		TotalChoices = HUD->SceneDialogueActionIDs.Num();
	}
	else if (HUD->CurrentDialogueNPC && HUD->CurrentDialogueNPC->DialogueSession && !HUD->CurrentDialogueNPC->DialogueSession->bIsEnded)
	{
		TArray<FCWDialogueChoice> OrderedChoices;
		TArray<int32> SessionIndices;
		TArray<int32> Tiers;
		TArray<bool> VisitedFlags;
		BuildOrderedExecutableChoices(HUD->CurrentDialogueNPC->DialogueSession, OrderedChoices, SessionIndices, Tiers, VisitedFlags);
		TotalChoices = OrderedChoices.Num();
	}

	const int32 MaxVisible = FMath::Clamp(HUD->MaxVisibleDialogueChoices, 1, 6);
	if (TotalChoices <= MaxVisible)
	{
		HUD->DialogueScrollOffset = 0;
		return;
	}

	const int32 MaxScrollOffset = FMath::Max(0, TotalChoices - MaxVisible);
	HUD->DialogueScrollOffset = FMath::Clamp(HUD->DialogueScrollOffset + Delta, 0, MaxScrollOffset);
}

void UCWHUDDialogueOverlay::ExecuteChannelOption(ACWHUD* HUD, int32 OptionIndex)
{
	if (!HUD) { return; }

	if (!HUD->bIsDialogueActive)
	{
		return;
	}

	if (!HUD->bDialogueTypewriterComplete)
	{
		return;
	}

	if (HUD->CurrentDialogueInteractable)
	{
		ExecuteSceneInteractableOption(HUD, OptionIndex);
		if (HUD->bIsDialogueActive)
		{
			HUD->ResetDialogueTypewriterForNextReply();
		}
		return;
	}

	if (!HUD->CurrentDialogueNPC)
	{
		return;
	}

	// 1. Check if NPC has an active DialogueSession
	if (HUD->CurrentDialogueNPC->DialogueSession && !HUD->CurrentDialogueNPC->DialogueSession->bIsEnded)
	{
		TArray<FCWDialogueChoice> OrderedChoices;
		TArray<int32> ExecutableIndices;
		TArray<int32> Tiers;
		TArray<bool> VisitedFlags;
		BuildOrderedExecutableChoices(HUD->CurrentDialogueNPC->DialogueSession, OrderedChoices, ExecutableIndices, Tiers, VisitedFlags);

		const int32 VisibleIdx = HUD->DialogueScrollOffset + (OptionIndex - 1);
		if (!ExecutableIndices.IsValidIndex(VisibleIdx) || !OrderedChoices.IsValidIndex(VisibleIdx))
		{
			return;
		}
		const int32 ChoiceIdx = ExecutableIndices[VisibleIdx];
		const FCWDialogueChoice ChosenCopy = OrderedChoices[VisibleIdx];
		bool bOk = HUD->CurrentDialogueNPC->DialogueSession->ChooseOption(ChoiceIdx);
		// 动作内部可能已关闭对话并切入其他模态（如 Dyn_Action_OpenTrade 打开以物易物商店），必须立即安全返回避免空指针解引用
		if (!HUD->bIsDialogueActive || !HUD->CurrentDialogueNPC || !HUD->CurrentDialogueNPC->DialogueSession)
		{
			HUD->HoveredOptionIndex = -1;
			return;
		}
		if (bOk)
		{
			HUD->DialogueScrollOffset = 0;
			if (ChosenCopy.bIsSubmenuNavigation)
			{
				HUD->HoveredOptionIndex = -1;
				return;
			}
			const ECWEmotion CurEmo = HUD->CurrentDialogueNPC->DialogueSession->ActiveTopicEmotion;
			const FString ChoiceIDStr = ChosenCopy.ChoiceID.ToString().ToLower();
			if (CurEmo == ECWEmotion::Panic || CurEmo == ECWEmotion::Fearful)
			{
				HUD->CurrentDialogueNPC->PlayGesture(FName(TEXT("Pain_Gesture")), 1.2f);
			}
			else if (ChoiceIDStr.Contains(TEXT("gate")) || ChoiceIDStr.Contains(TEXT("pass")) || ChoiceIDStr.Contains(TEXT("grant")))
			{
				HUD->CurrentDialogueNPC->PlayGesture(FName(TEXT("Pointing_Gesture")), 1.1f);
			}
			else if (CurEmo == ECWEmotion::Rage || CurEmo == ECWEmotion::Suspicious || CurEmo == ECWEmotion::Hostile)
			{
				HUD->CurrentDialogueNPC->PlayGesture(FName(TEXT("Dismissing_Gesture")), 1.0f);
			}
			else
			{
				HUD->CurrentDialogueNPC->PlayGesture(FName(TEXT("Head_Nod_Yes")), 1.1f);
			}

			if (HUD->CurrentDialogueNPC->DialogueSession->bIsEnded)
			{
				HUD->CloseDialogue();
				return;
			}
			// 选中选项后立即重置打字机：先隐藏选项、仅播放回复正文，播完后再展现下一批选项
			HUD->ResetDialogueTypewriterForNextReply();
			// Automatically refreshed in next DrawHUD!
			HUD->HoveredOptionIndex = -1;
			return;
		}
	}
}

void UCWHUDDialogueOverlay::GetOrderedExecutableChoices(
	UCWDialogueSession* Session,
	TArray<FCWDialogueChoice>& OutChoices,
	TArray<int32>& OutSessionIndices,
	TArray<int32>& OutTiers,
	TArray<bool>& OutVisitedTopics)
{
	BuildOrderedExecutableChoices(Session, OutChoices, OutSessionIndices, OutTiers, OutVisitedTopics);
}

void UCWHUDDialogueOverlay::RefreshSceneDialogueOptions(ACWHUD* HUD)
{
	RebuildSceneInteractableOptions(HUD);
}
