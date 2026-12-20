// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Interaction/CWInteractionFlowDispatcher.h"
#include "Interaction/CWWorldActionService.h"
#include "Interaction/CWTwoBeatExecutionService.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Interaction/CWSmartObjectComponent.h"
#include "Simulation/CWTagMatcher.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWPreemptiveFactTracker.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Dialogue/CWTextAssembler.h"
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


UCWInteractionFlowDispatcher::UCWInteractionFlowDispatcher()
{
}

void UCWInteractionFlowDispatcher::PreviewChannel3Odds(
	UCWSpecialStatsComponent* PlayerStats,
	UCWSpecialStatsComponent* NPCStats,
	int32 LeveragePower,
	int32 BaseDifficulty,
	int32 BreakthroughMod,
	int32& OutFinalThreshold,
	int32& OutDeltaNorm,
	float& OutSuccessProbability,
	ECWNegotiationBand& OutBand)
{
	// 1. 锚点记忆威慑加成：统一从权威三层记忆组件读取最高威慑严重度
	int32 AnchorDeterrenceMod = 0;
	if (NPCStats)
	{
		const AActor* NPCOwner = NPCStats->GetOwner();
		const UCWNPCMemoryComponent* MemComp = NPCOwner ? NPCOwner->FindComponentByClass<UCWNPCMemoryComponent>() : nullptr;
		if (MemComp && MemComp->GetMaxDeterrenceSeverity() >= 80)
		{
			AnchorDeterrenceMod += 15;
		}
	}

	// 2. 性格特质修正：胆怯 (Trait.Craven) 降低交涉抵抗力 -10
	int32 PersonalityMod = 0;
	if (NPCStats && NPCStats->Traits.HasTag(FGameplayTag::RequestGameplayTag(FName(TEXT("Trait.Craven")), false)))
	{
		PersonalityMod -= 10;
	}

	// 3. 计算最终阈值：Threshold = Base + Personality - Anchor - Leverage
	OutFinalThreshold = BaseDifficulty + PersonalityMod - AnchorDeterrenceMod - LeveragePower;
	const int32 PlayerSkill = PlayerStats ? PlayerStats->GetSpeech() : 50;
	const int32 RawDelta = PlayerSkill - OutFinalThreshold;
	OutDeltaNorm = RawDelta + BreakthroughMod;

	// 4. 区段归属判定
	// 保底兜底：虽出示有效筹码但技能差距极其巨大 (RawDelta < -20)
	if (RawDelta < -20 && LeveragePower > 0)
	{
		OutBand = ECWNegotiationBand::FloorProtectionFallback;
		OutSuccessProbability = 0.0f;
	}
	// 绿色确信通过区段：净差值 >= 0，100% 成功
	else if (OutDeltaNorm >= 0)
	{
		OutBand = ECWNegotiationBand::GreenSuccess;
		OutSuccessProbability = 1.0f;
	}
	// 黄色临界博弈区段：-10 <= RawDelta < 0，基于口才与幸运掷骰
	else if (RawDelta >= -10)
	{
		OutBand = ECWNegotiationBand::StalemateBand;
		int32 Luck = PlayerStats ? PlayerStats->Luck : 5;
		float BaseP = 0.50f + (RawDelta * 0.04f) + (Luck * 0.05f);
		OutSuccessProbability = FMath::Clamp(BaseP, 0.10f, 0.90f);
	}
	// 红色确定性失败区段
	else
	{
		OutBand = ECWNegotiationBand::RedFailure;
		OutSuccessProbability = 0.0f;
	}
}

// 世界动作与语义交涉服务薄转发

FCWInventoryUseResult UCWInteractionFlowDispatcher::ExecuteUseInventoryItem(UWorld* World, int32 ItemIndex)
{
	return UCWWorldActionService::ExecuteUseInventoryItem(World, ItemIndex);
}

FCWPickpocketAttemptResult UCWInteractionFlowDispatcher::ExecutePickpocketAttempt(UWorld* World, ACWNPCCharacter* TargetNPC, int32 ItemIndex)
{
	return UCWWorldActionService::ExecutePickpocketAttempt(World, TargetNPC, ItemIndex);
}

bool UCWInteractionFlowDispatcher::HandleDialogueWorldEvent(UWorld* World, FName EventTag, ACWNPCCharacter* SourceNPC, APawn* PlayerPawn, FName CurrentDialogueNode, FString& OutNotificationMsg, FLinearColor& OutNotificationColor, float& OutNotificationDuration, int32 CoinCostOverride)
{
	return UCWWorldActionService::HandleDialogueWorldEvent(World, EventTag, SourceNPC, PlayerPawn, CurrentDialogueNode, OutNotificationMsg, OutNotificationColor, OutNotificationDuration, CoinCostOverride);
}

void UCWInteractionFlowDispatcher::RetractSceneBarriers(UWorld* World)
{
	UCWWorldActionService::RetractSceneBarriers(World);
}

FCWPickpocketAttemptResult UCWInteractionFlowDispatcher::ExecutePlantItemAttempt(UWorld* World, ACWNPCCharacter* TargetNPC, int32 PlayerInvIndex)
{
	return UCWTwoBeatExecutionService::ExecutePlantItemAttempt(World, TargetNPC, PlayerInvIndex);
}

void UCWInteractionFlowDispatcher::SettleTwoBeatAction(ACWNPCCharacter* ActingNPC, ECWTwoBeatActionType ActionType, FName TargetID)
{
	UCWTwoBeatExecutionService::SettleTwoBeatAction(this, ActingNPC, ActionType, TargetID);
}

void UCWInteractionFlowDispatcher::TriggerDecoyBoxInspection(UWorld* World)
{
	UCWTwoBeatExecutionService::TriggerDecoyBoxInspection(this, World);
}
