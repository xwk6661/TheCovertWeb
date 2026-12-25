// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWNPCStrategyServiceRipple.cpp
 * @brief 单向因果扩散（One-Shot Causal Ripple）与 AI 台词缓存统一清理
 *
 * 设计理念：
 * 1. 结构天然收敛：仅一级世界里程碑事件（任务解决/失败等）触发 1 次因果推理，
 *    产出全部为终端状态（过期信念清理、熟人传闻认知、预生成台词、可选回馈条款），
 *    在 bSuppressEventReentrancy=true 下落账，拓扑上绝不二次触发扩散；
 * 2. 无感异步 1 顶 10：事件发生瞬间在后台发 1 次紧凑请求，同时覆盖当事方与 1 跳人际关系网熟人（2~4 人），
 *    借玩家移动走去对话的数秒自然掩盖延迟，打开对话 0ms 零跳变；
 * 3. 极简常识底线：仅校验 NPC 存活、回馈标的在 NegotiableGrants/口袋内、不泄露内部 ID，避免过度门控扼杀涌现。
 */

#include "AI/CWNPCStrategyService.h"
#include "AI/CWAIController.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "Character/CWNPCCharacter.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"

namespace CWCausalRippleDetail
{
	constexpr int32 MaxRippleTargets = 4;
	constexpr int32 MaxSocialNeighbors = 2;
	constexpr int32 RippleMaxTokens = 900;
	constexpr float RippleTimeoutSeconds = 12.0f;

	static FName ResolveFactionTag(const ACWNPCCharacter* NPC, const UCWContentRegistrySubsystem* Reg)
	{
		if (NPC && NPC->SpecialStats && NPC->SpecialStats->FactionTag.IsValid())
		{
			return NPC->SpecialStats->FactionTag.GetTagName();
		}
		if (NPC && Reg)
		{
			if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPC->NPCID))
			{
				return Spec->FactionTag;
			}
		}
		return NAME_None;
	}

	static FString SanitizeShortLine(const FString& Raw, int32 MaxChars)
	{
		FString Out = Raw.TrimStartAndEnd();
		if (Out.IsEmpty() || CWDialogueHelper::ContainsInternalIdentifierToken(Out))
		{
			return FString();
		}
		if (MaxChars > 0 && Out.Len() > MaxChars)
		{
			Out = Out.Left(MaxChars).TrimEnd();
		}
		return Out;
	}

	static bool ValidateRippleDealProposal(
		const FCWDealProposal& Deal,
		const ACWNPCCharacter* NPC,
		const UCWWorldState* WS,
		const UCWContentRegistrySubsystem* Reg,
		bool bAllowPositiveOutcome = true)
	{
		if (!bAllowPositiveOutcome || !Deal.IsValidProposal() || !NPC || NPC->IsDead() || !WS || !Reg)
		{
			return false;
		}
		if (Deal.NPCOffers.Num() == 0 || Deal.NPCOffers.Num() > 4 || Deal.PlayerGives.Num() > 4)
		{
			return false;
		}

		const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(NPC->NPCID);
		const FName MyFaction = Spec ? Spec->FactionTag : NAME_None;
		const FName PocketID = NPC->GetPocketContainerID();

		// 1. 常识底线：NPC 只能提供自己合法授权（NegotiableGrants）或口袋里真实持有的标的
		for (const FCWContentInteractionEffect& Offer : Deal.NPCOffers)
		{
			const FName GrantKey = Offer.KeyOrItemID.IsNone() ? Offer.TargetID : Offer.KeyOrItemID;
			if (GrantKey.IsNone() || Offer.IntValue < 1 || Offer.IntValue > 10)
			{
				return false;
			}
			const bool bItemOp = Offer.EffectType == FName(TEXT("GiveItem"))
				|| Offer.EffectType == FName(TEXT("AddItem"))
				|| Offer.EffectType == FName(TEXT("TransferItem"));
			const bool bPrivOp = Offer.EffectType == FName(TEXT("OpenGate"))
				|| Offer.EffectType == FName(TEXT("AddGlobalFact"));
			if (!bItemOp && !bPrivOp)
			{
				return false;
			}
			const bool bAuthorized = Spec && Spec->NegotiableGrants.Contains(GrantKey);
			const bool bInPocket = bItemOp && !PocketID.IsNone() && WS->HasItem(PocketID, GrantKey, Offer.IntValue);
			if (!bAuthorized && !bInPocket)
			{
				return false;
			}
			if (bItemOp)
			{
				const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(GrantKey);
				if (!ItemSpec)
				{
					return false;
				}
				const bool bUniqueOwned = (ItemSpec->Category != ECWItemCategory::Consumable)
					&& !ItemSpec->CausalProperties.Contains(FName(TEXT("Currency")))
					&& WS->HasItem(FName(TEXT("Player_Inventory")), GrantKey, 1);
				if (bUniqueOwned)
				{
					return false; // 拒绝重复赠予玩家已持有的唯一道具（如已购特许状）
				}
			}
		}

		// 2. 玩家付出（允许为空即纯赠礼；若有付出仅允许合法 RemoveItem 且不得收购他人活跃任务道具）
		for (const FCWContentInteractionEffect& Give : Deal.PlayerGives)
		{
			const FName ItemID = Give.KeyOrItemID.IsNone() ? Give.TargetID : Give.KeyOrItemID;
			if (Give.EffectType != FName(TEXT("RemoveItem")) || ItemID.IsNone() || Give.IntValue < 1 || Give.IntValue > 9999)
			{
				return false;
			}
			if (!Reg->FindItemSpec(ItemID) && ItemID != FName(TEXT("Item_PlayerCoins")))
			{
				return false;
			}
			const CWDialogueHelper::FCWItemHandoffInfo Handoff =
				CWDialogueHelper::ResolveActiveItemHandoff(WS, Reg, NPC->NPCID, MyFaction, ItemID);
			if (Handoff.Role == CWDialogueHelper::ECWItemHandoffRole::OtherIsRecipient &&
				(Handoff.bRecipientSameFaction || Handoff.bSpeakerInSameQuest))
			{
				return false;
			}
		}
		return true;
	}
}

void UCWNPCStrategyService::ClearAllDialogueCaches()
{
	InFlightDialoguePrebakes.Reset();
	RecordedReplayCache.Reset();
	RecordedReplayOrder.Reset();
	ProcessedRippleKeys.Reset();
	PendingCausalRipples.Reset();
	bCausalRippleFlushScheduled = false;
	LastMilestoneActorNPCID = NAME_None;
	LastMilestoneOutcomeSummary.Empty();

	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		TArray<ACWNPCCharacter*> AllNPCs;
		Spatial->GetAllRegisteredNPCs(AllNPCs, false);
		for (ACWNPCCharacter* NPC : AllNPCs)
		{
			if (!NPC)
			{
				continue;
			}
			if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
			{
				Cog->InvalidateCachedBrief();
				Cog->CachedBarkLine.Empty();
				Cog->ActiveDealTerms.Empty();
				Cog->ActiveDealProposal = FCWDealProposal();
			}
		}
	}
	UE_LOG(LogCW, Log, TEXT("[NPCStrategy] 已清空本局全部 AI 台词、选项、回放与挂起条款缓存。"));
}

bool UCWNPCStrategyService::HasProcessedCausalRipple(FName EventKey) const
{
	return !EventKey.IsNone() && ProcessedRippleKeys.Contains(EventKey);
}

bool UCWNPCStrategyService::ScheduleOrDispatchCausalRipple(
	FName EventKey,
	const FString& EventCategory,
	const FString& EventSummary,
	FName PrimaryNPCID,
	const TArray<FName>& HintInvolvedNPCs,
	FName RelatedQuestID,
	bool bImmediateSync,
	bool bAllowPositiveRewards,
	const FString& ResolutionMethod,
	const FString& CulpritVisibility,
	bool bHasEventLocation,
	const FVector& EventLocation,
	const TArray<FString>& OutcomeFacts,
	const FString& RelatedQuestTitle)
{
	if (EventKey.IsNone() || ProcessedRippleKeys.Contains(EventKey))
	{
		return false;
	}

	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!World || !GM || !GM->WorldState || !GM->WorldSimulation)
	{
		return false;
	}

	ProcessedRippleKeys.Add(EventKey);

	FPendingCausalRipple Ripple;
	Ripple.EventKey = EventKey;
	Ripple.EventCategory = EventCategory;
	Ripple.EventSummary = EventSummary;
	Ripple.PrimaryNPCID = PrimaryNPCID;
	Ripple.HintInvolvedNPCs = HintInvolvedNPCs;
	Ripple.RelatedQuestID = RelatedQuestID;
	Ripple.bAllowPositiveRewards = bAllowPositiveRewards;
	Ripple.ResolutionMethod = ResolutionMethod;
	Ripple.CulpritVisibility = CulpritVisibility;
	Ripple.bHasEventLocation = bHasEventLocation;
	Ripple.EventLocation = EventLocation;
	Ripple.OutcomeFacts = OutcomeFacts;
	Ripple.RelatedQuestTitle = RelatedQuestTitle;

	UCWLLMTransportClient* Transport = GM->SemanticProvider ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	const bool bCanUseLiveLLM = (GetCognitiveMode() == ECWCognitiveMode::LiveLLM)
		&& Transport && Transport->HasConfiguredApiKey()
		&& !IsCircuitOpenForNewRequests(World->GetTimeSeconds());

	// 无头基准/离线模式立即同步落账，保证回归断言零等待且不发外部请求；LiveLLM 延后 1 帧待同帧扣物与信念写完再一次性拍快照发请求
	const bool bHeadlessBench = FParse::Param(FCommandLine::Get(), TEXT("aiwbench"))
		|| FParse::Param(FCommandLine::Get(), TEXT("cwbench"));
	if (bImmediateSync || bHeadlessBench || !bCanUseLiveLLM || GIsAutomationTesting || IsRunningCommandlet())
	{
		ExecuteCausalRippleNow(Ripple, bHeadlessBench || !bCanUseLiveLLM || bImmediateSync);
		return true;
	}

	PendingCausalRipples.Add(MoveTemp(Ripple));
	if (!bCausalRippleFlushScheduled)
	{
		bCausalRippleFlushScheduled = true;
		TWeakObjectPtr<UCWNPCStrategyService> WeakThis(this);
		World->GetTimerManager().SetTimerForNextTick([WeakThis]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->FlushPendingCausalRipples();
			}
		});
	}
	return true;
}

void UCWNPCStrategyService::FlushPendingCausalRipples()
{
	bCausalRippleFlushScheduled = false;
	if (PendingCausalRipples.Num() == 0)
	{
		return;
	}
	TArray<FPendingCausalRipple> Batch = MoveTemp(PendingCausalRipples);
	PendingCausalRipples.Reset();
	for (const FPendingCausalRipple& Ripple : Batch)
	{
		ExecuteCausalRippleNow(Ripple, false);
	}
}

void UCWNPCStrategyService::CollectRippleAudience(
	const FPendingCausalRipple& Ripple,
	const UCWWorldState* WS,
	const UCWContentRegistrySubsystem* Reg,
	TArray<FCWRippleTarget>& OutTargets) const
{
	OutTargets.Reset();
	if (!WS || !Reg)
	{
		return;
	}

	auto IsAliveValidNPC = [&](FName ID) -> bool
	{
		return !ID.IsNone() && !WS->IsEntityDead(ID) && FindNPCByID(ID) != nullptr;
	};
	auto AlreadyPicked = [&](FName ID) -> bool
	{
		return OutTargets.ContainsByPredicate([ID](const FCWRippleTarget& T) { return T.NPCID == ID; });
	};

	// 1. 第一当事方（优先对话钩子当事 NPC，其次任务首要存活关联 NPC）
	FName DirectPrimary = NAME_None;
	if (IsAliveValidNPC(Ripple.PrimaryNPCID))
	{
		DirectPrimary = Ripple.PrimaryNPCID;
	}
	else
	{
		for (const FName& HintID : Ripple.HintInvolvedNPCs)
		{
			if (IsAliveValidNPC(HintID))
			{
				DirectPrimary = HintID;
				break;
			}
		}
	}
	if (DirectPrimary.IsNone())
	{
		return;
	}

	const FCWSceneNPCSpec* PrimarySpec = Reg->FindNPCSpec(DirectPrimary);
	const FName PrimaryFaction = PrimarySpec ? PrimarySpec->FactionTag : NAME_None;

	FCWRippleTarget PrimaryTarget;
	PrimaryTarget.NPCID = DirectPrimary;
	PrimaryTarget.bIsDirect = true;
	OutTargets.Add(PrimaryTarget);

	// 2. 同派系近亲/同僚（如学徒、副手：优先从 RelationNotes 中选同派系角色）
	FName DirectColleague = NAME_None;
	if (PrimarySpec)
	{
		for (const TPair<FName, FString>& RelPair : PrimarySpec->RelationNotes)
		{
			if (AlreadyPicked(RelPair.Key) || !IsAliveValidNPC(RelPair.Key))
			{
				continue;
			}
			const FCWSceneNPCSpec* PeerSpec = Reg->FindNPCSpec(RelPair.Key);
			if (PeerSpec && !PrimaryFaction.IsNone() && PeerSpec->FactionTag == PrimaryFaction)
			{
				DirectColleague = RelPair.Key;
				FCWRippleTarget Colleague;
				Colleague.NPCID = RelPair.Key;
				Colleague.bIsDirect = true;
				Colleague.HeardFromNPCID = DirectPrimary;
				// 视角隔离：仅传入接收方自己对消息源的备注，绝不泄露消息源对接收方的私密戒心/把柄
				if (const FString* RecipNote = PeerSpec->RelationNotes.Find(DirectPrimary))
				{
					Colleague.RelationNote = *RecipNote;
				}
				OutTargets.Add(Colleague);
				break;
			}
		}
	}
	if (DirectColleague.IsNone() && !PrimaryFaction.IsNone())
	{
		for (const FName& HintID : Ripple.HintInvolvedNPCs)
		{
			if (AlreadyPicked(HintID) || !IsAliveValidNPC(HintID))
			{
				continue;
			}
			const FCWSceneNPCSpec* PeerSpec = Reg->FindNPCSpec(HintID);
			if (PeerSpec && PeerSpec->FactionTag == PrimaryFaction)
			{
				DirectColleague = HintID;
				FCWRippleTarget Colleague;
				Colleague.NPCID = HintID;
				Colleague.bIsDirect = true;
				Colleague.HeardFromNPCID = DirectPrimary;
				if (const FString* RecipNote = PeerSpec->RelationNotes.Find(DirectPrimary))
				{
					Colleague.RelationNote = *RecipNote;
				}
				OutTargets.Add(Colleague);
				break;
			}
		}
	}
	// 物理现场目击补充：对于销毁/命案类事件，确保距事发点 18m 内的关联 NPC（及剩余名额内的现场旁观者）直接归入 DirectWitness 而非被迫“听说”
	if (Ripple.bHasEventLocation && (Ripple.EventCategory.Equals(TEXT("KeyItemDestroyed"), ESearchCase::IgnoreCase) || Ripple.EventCategory.Equals(TEXT("NPCKilled"), ESearchCase::IgnoreCase)))
	{
		for (const FName& HintID : Ripple.HintInvolvedNPCs)
		{
			if (OutTargets.Num() >= CWCausalRippleDetail::MaxRippleTargets) { break; }
			if (AlreadyPicked(HintID) || !IsAliveValidNPC(HintID)) { continue; }
			if (const ACWNPCCharacter* NearNPC = FindNPCByID(HintID))
			{
				if (FVector::DistSquared2D(NearNPC->GetActorLocation(), Ripple.EventLocation) <= FMath::Square(1800.0f))
				{
					FCWRippleTarget Witness;
					Witness.NPCID = HintID;
					Witness.bIsDirect = true;
					OutTargets.Add(Witness);
				}
			}
		}
		if (OutTargets.Num() < CWCausalRippleDetail::MaxRippleTargets)
		{
			if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
			{
				TArray<ACWNPCCharacter*> NearAll;
				Spatial->QueryNPCsInRadius(Ripple.EventLocation, 1800.0f, NearAll, true);
				for (ACWNPCCharacter* NearNPC : NearAll)
				{
					if (OutTargets.Num() >= CWCausalRippleDetail::MaxRippleTargets) { break; }
					if (!NearNPC || NearNPC->IsDead() || AlreadyPicked(NearNPC->NPCID)) { continue; }
					FCWRippleTarget Witness;
					Witness.NPCID = NearNPC->NPCID;
					Witness.bIsDirect = true;
					OutTargets.Add(Witness);
				}
			}
		}
	}

	// 3. 1 跳社交关系网熟人（HeardFromNPC）：双向扫描 RelationNotes，优先跨派系非敌对熟人（如驿栈掌柜等消息节点）
	struct FNeighborCand
	{
		FName NPCID = NAME_None;
		FName HeardFrom = NAME_None;
		FString Note;
		int32 Score = 0;
	};
	TArray<FNeighborCand> Candidates;
	auto AddCandidate = [&](FName CandID, FName SourceID, const FString& Note, int32 BaseScore)
	{
		if (AlreadyPicked(CandID) || !IsAliveValidNPC(CandID))
		{
			return;
		}
		const FCWSceneNPCSpec* CandSpec = Reg->FindNPCSpec(CandID);
		const int32 RelVal = WS->GetRelation(SourceID, CandID, 0);
		const int32 RevRelVal = WS->GetRelation(CandID, SourceID, 0);
		if (RelVal < 0 || RevRelVal < 0)
		{
			return; // 过滤敌对/负向关系，避免对头莫名“刚听当事方透了话”
		}
		int32 Score = BaseScore;
		if (CandSpec && !PrimaryFaction.IsNone() && CandSpec->FactionTag != PrimaryFaction)
		{
			Score += 20; // 跨派系熟人让世界联动更有“消息传开了”的纵深感
		}
		if (RelVal >= 0)
		{
			Score += 15;
		}
		if (CandSpec && CandSpec->RelationNotes.Contains(SourceID))
		{
			Score += 25; // 双向互认熟人优先
		}
		if (Ripple.HintInvolvedNPCs.Contains(CandID))
		{
			Score += 10;
		}

		// 视角隔离：使用接收方自己对 SourceID 的备注，避免把 SourceID 的私密备注倒灌给接收方
		const FString SafeRecipNote = (CandSpec && CandSpec->RelationNotes.Contains(SourceID))
			? CandSpec->RelationNotes.FindRef(SourceID)
			: FString();
		for (FNeighborCand& Existing : Candidates)
		{
			if (Existing.NPCID == CandID)
			{
				if (Score > Existing.Score)
				{
					Existing.Score = Score;
					Existing.HeardFrom = SourceID;
					Existing.Note = SafeRecipNote;
				}
				return;
			}
		}
		Candidates.Add({ CandID, SourceID, SafeRecipNote, Score });
	};

	if (PrimarySpec)
	{
		for (const TPair<FName, FString>& RelPair : PrimarySpec->RelationNotes)
		{
			AddCandidate(RelPair.Key, DirectPrimary, RelPair.Value, 50);
		}
	}
	if (!DirectColleague.IsNone())
	{
		if (const FCWSceneNPCSpec* CollSpec = Reg->FindNPCSpec(DirectColleague))
		{
			for (const TPair<FName, FString>& RelPair : CollSpec->RelationNotes)
			{
				AddCandidate(RelPair.Key, DirectColleague, RelPair.Value, 35);
			}
		}
	}
	// 反向关系：谁的 RelationNotes 主动提到了第一当事方
	for (const TPair<FName, FCWSceneNPCSpec>& NPCPair : Reg->GetNPCSpecMap())
	{
		if (const FString* RevNote = NPCPair.Value.RelationNotes.Find(DirectPrimary))
		{
			AddCandidate(NPCPair.Key, DirectPrimary, *RevNote, 45);
		}
	}

	Candidates.Sort([](const FNeighborCand& A, const FNeighborCand& B)
	{
		if (A.Score != B.Score) { return A.Score > B.Score; }
		return A.NPCID.LexicalLess(B.NPCID);
	});

	int32 AddedSocial = 0;
	for (const FNeighborCand& Cand : Candidates)
	{
		if (AddedSocial >= CWCausalRippleDetail::MaxSocialNeighbors || OutTargets.Num() >= CWCausalRippleDetail::MaxRippleTargets)
		{
			break;
		}
		FCWRippleTarget Social;
		Social.NPCID = Cand.NPCID;
		Social.bIsDirect = false;
		Social.HeardFromNPCID = Cand.HeardFrom;
		Social.RelationNote = Cand.Note;
		OutTargets.Add(Social);
		++AddedSocial;
	}
}

void UCWNPCStrategyService::ExecuteCausalRippleNow(const FPendingCausalRipple& Ripple, bool bForceDeterministic)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (!World || !GM || !WS || !Reg)
	{
		return;
	}

	TArray<FCWRippleTarget> Targets;
	CollectRippleAudience(Ripple, WS, Reg, Targets);
	if (Targets.Num() == 0)
	{
		return;
	}

	UCWLLMTransportClient* Transport = GM->SemanticProvider ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	const int32 BudgetCap = GetSessionSoftBudgetCap(World);
	const bool bBudgetExhausted = GetCombinedSessionLLMCalls() >= (BudgetCap * 2);
	const bool bUseDeterministic = bForceDeterministic
		|| GetCognitiveMode() != ECWCognitiveMode::LiveLLM
		|| !Transport || !Transport->HasConfiguredApiKey()
		|| IsCircuitOpenForNewRequests(World->GetTimeSeconds())
		|| bBudgetExhausted;

	if (bUseDeterministic)
	{
		ApplyDeterministicCausalRipple(Ripple, Targets,
			bBudgetExhausted ? TEXT("BudgetExhausted") : TEXT("DeterministicMode"));
		return;
	}

	// 组装 1 次紧凑合并 Prompt，同时覆盖 2~4 名关联 NPC（当事方 + 1 跳熟人）
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("EventKey"), Ripple.EventKey.ToString());
	Root->SetStringField(TEXT("EventCategory"), Ripple.EventCategory);
	Root->SetStringField(TEXT("EventSummary"), Ripple.EventSummary);
	const bool bPositiveOutcome = Ripple.EventCategory.Equals(TEXT("QuestResolved"), ESearchCase::IgnoreCase) && Ripple.bAllowPositiveRewards;
	Root->SetBoolField(TEXT("IsPositiveOutcomeForPrimary"), bPositiveOutcome);
	if (!Ripple.ResolutionMethod.IsEmpty()) { Root->SetStringField(TEXT("resolution_method"), Ripple.ResolutionMethod); }
	if (!Ripple.CulpritVisibility.IsEmpty()) { Root->SetStringField(TEXT("culprit_visibility"), Ripple.CulpritVisibility); }
	if (!Ripple.RelatedQuestTitle.IsEmpty()) { Root->SetStringField(TEXT("related_quest_title"), Ripple.RelatedQuestTitle); }
	if (Ripple.OutcomeFacts.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> FactsArr;
		for (const FString& FactLine : Ripple.OutcomeFacts)
		{
			if (!FactLine.IsEmpty()) { FactsArr.Add(MakeShared<FJsonValueString>(FactLine)); }
		}
		if (FactsArr.Num() > 0) { Root->SetArrayField(TEXT("outcome_facts"), FactsArr); }
	}
	const UCWQuestWebSubsystem* RippleQW = UCWQuestWebSubsystem::Get(World);
	const FCWContentQuestFrameSpec* RelatedQSpec = (!Ripple.RelatedQuestID.IsNone() && RippleQW)
		? RippleQW->FindQuestFrameSpec(Ripple.RelatedQuestID) : nullptr;

	TMap<FName, uint32> CapturedEpochs;
	TArray<TSharedPtr<FJsonValue>> TargetArr;
	for (const FCWRippleTarget& T : Targets)
	{
		ACWNPCCharacter* NPC = FindNPCByID(T.NPCID);
		const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(T.NPCID);
		if (!NPC || NPC->IsDead())
		{
			continue;
		}
		if (const UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
		{
			CapturedEpochs.Add(T.NPCID, Cog->GetCognitiveEpochUnsigned());
		}

		TSharedRef<FJsonObject> TObj = MakeShared<FJsonObject>();
		TObj->SetStringField(TEXT("npc_id"), T.NPCID.ToString());
		TObj->SetStringField(TEXT("display_name"), NPC->DisplayName.IsEmpty() ? T.NPCID.ToString() : NPC->DisplayName.ToString());
		const bool bDistanceSensitive = Ripple.EventCategory.Equals(TEXT("KeyItemDestroyed"), ESearchCase::IgnoreCase)
			|| Ripple.EventCategory.Equals(TEXT("QuestFailed"), ESearchCase::IgnoreCase)
			|| Ripple.EventCategory.Equals(TEXT("NPCKilled"), ESearchCase::IgnoreCase);
		bool bPhysicallyNearEvent = !bDistanceSensitive;
		if (bDistanceSensitive)
		{
			FVector EventPos = Ripple.EventLocation;
			bool bHavePos = Ripple.bHasEventLocation;
			if (!bHavePos && World->GetFirstPlayerController() && World->GetFirstPlayerController()->GetPawn())
			{
				EventPos = World->GetFirstPlayerController()->GetPawn()->GetActorLocation();
				bHavePos = true;
			}
			bPhysicallyNearEvent = bHavePos && (FVector::DistSquared2D(NPC->GetActorLocation(), EventPos) <= FMath::Square(1800.0f));
		}
		const TCHAR* ExposureStr = T.bIsDirect
			? (bPhysicallyNearEvent ? TEXT("DirectWitness") : TEXT("AffectedParty"))
			: TEXT("HeardFromNPC");
		TObj->SetStringField(TEXT("exposure"), ExposureStr);
		if (!T.HeardFromNPCID.IsNone() && (!T.bIsDirect || !bPhysicallyNearEvent))
		{
			TObj->SetStringField(TEXT("heard_from_name"), Reg->ResolveEntityDisplayName(T.HeardFromNPCID));
		}
		if (!T.RelationNote.IsEmpty() && !T.HeardFromNPCID.IsNone())
		{
			TObj->SetStringField(TEXT("relation_target_name"), Reg->ResolveEntityDisplayName(T.HeardFromNPCID));
			TObj->SetStringField(TEXT("relation_note"), T.RelationNote);
		}
		if (const UCWNPCCognitiveComponent* CogObj = NPC->GetCognitiveComponent())
		{
			if (!CogObj->CoreObjective.IsEmpty())
			{
				TObj->SetStringField(TEXT("core_objective"), CogObj->CoreObjective);
			}
		}
		if (Spec)
		{
			TObj->SetStringField(TEXT("faction"), Spec->FactionTag.ToString());
			// 仅当公开正向解决且玩家尚未持有非消耗唯一标的时，透传可用回馈列表
			if (bPositiveOutcome && T.bIsDirect && Spec->NegotiableGrants.Num() > 0)
			{
				TArray<TSharedPtr<FJsonValue>> GrantsArr;
				for (const FName& GrantID : Spec->NegotiableGrants)
				{
					const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(GrantID);
					const bool bAlreadyOwnedUnique = ItemSpec
						&& ItemSpec->Category != ECWItemCategory::Consumable
						&& !ItemSpec->CausalProperties.Contains(FName(TEXT("Currency")))
						&& WS->HasItem(FName(TEXT("Player_Inventory")), GrantID, 1);
					if (bAlreadyOwnedUnique) { continue; }
					TSharedRef<FJsonObject> GObj = MakeShared<FJsonObject>();
					GObj->SetStringField(TEXT("id"), GrantID.ToString());
					GObj->SetStringField(TEXT("name"), Reg->ResolveEntityDisplayName(GrantID));
					if (const int32* CostPtr = Spec->ItemOrServiceCoinCost.Find(GrantID))
					{
						GObj->SetNumberField(TEXT("standard_coins"), *CostPtr);
					}
					GrantsArr.Add(MakeShared<FJsonValueObject>(GObj));
				}
				if (GrantsArr.Num() > 0) { TObj->SetArrayField(TEXT("negotiable_grants"), GrantsArr); }
			}
		}

		// 仅暴露与本事件关联任务登记在 BeliefUpdatesOnResolve 内的信念，防止无关秘密信念泄漏或被误清
		TArray<TSharedPtr<FJsonValue>> BeliefArr;
		if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(T.NPCID))
		{
			TSet<FName> ScopedKeys;
			if (RelatedQSpec)
			{
				for (const FCWContentBeliefUpdate& Upd : RelatedQSpec->BeliefUpdatesOnResolve)
				{
					if (Upd.NPCID == T.NPCID || Upd.bPropagateToFaction) { ScopedKeys.Add(Upd.BeliefKey); }
				}
			}
			for (const TPair<FName, FCWBeliefEntry>& BP : Slice->Entries)
			{
				if (RelatedQSpec && !ScopedKeys.Contains(BP.Key)) { continue; }
				if (!RelatedQSpec && !Ripple.RelatedQuestID.IsNone()) { continue; }
				if (BP.Value.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) && BeliefArr.Num() < 8)
				{
					BeliefArr.Add(MakeShared<FJsonValueString>(BP.Key.ToString()));
				}
			}
		}
		TObj->SetArrayField(TEXT("current_true_beliefs"), BeliefArr);
		TargetArr.Add(MakeShared<FJsonValueObject>(TObj));
	}
	Root->SetArrayField(TEXT("Targets"), TargetArr);

	FString UserPrompt;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&UserPrompt);
	FJsonSerializer::Serialize(Root, Writer);

	const FString SysPrompt = TEXT(
		"You are the single-hop causal ripple narrator for a third-person RPG.\n"
		"Given ONE milestone event and 1-4 connected NPCs (DirectWitness, AffectedParty, or HeardFromNPC via social RelationNotes), "
		"output ONLY valid JSON:\n"
		"{\"npc_updates\":[{\"npc_id\":\"<ExactID>\",\"clear_beliefs\":[\"<ObsoleteKey>\"],"
		"\"rumor_summary\":\"<简体中文一句事实摘要<=32字>\","
		"\"greeting_brief\":\"<简体中文自然开场白1-2句<=60字>\","
		"\"situation_comment\":\"<简体中文近况局势回应<=80字>\","
		"\"bark_line\":\"<简体中文简短自语<=22字>\","
		"\"options\":[\"<可选1-2条玩家简短追问<=16字>\"],"
		"\"deal_proposal\":{\"summary\":\"<可选<=36字，仅正面向直接获助者且有negotiable_grants时提出赠礼或优惠>\","
		"\"npc_offers\":[{\"EffectType\":\"GiveItem\",\"KeyOrItemID\":\"<ExactGrantID>\",\"IntValue\":1}],"
		"\"player_gives\":[]}}]}\n"
		"Rules:\n"
		"1. Output updates ONLY for npc_id listed in Targets.\n"
		"2. Exposure & culprit_visibility: DirectWitness NPCs speak from firsthand experience; accuse the player ONLY when culprit_visibility==\"witnessed_player\" (when culprit_visibility==\"unknown\", treat the culprit as unknown). AffectedParty NPCs were NOT physically at the scene of destruction/crime—they react to the fallout without claiming they watched it happen with their own eyes. HeardFromNPC NPCs MUST speak as someone who just heard the word through heard_from_name (e.g., '听说……'), never pretending they were physically present.\n"
		"3. Grounding & relation_note: When outcome_facts is provided, stick strictly to those facts—NEVER invent unstated investigation details, innocence, or alternative resolutions. When relation_note is present, it describes THIS target's private attitude toward relation_target_name (NOT the event victim unless names match); keep hidden secrets inside relation_note guarded instead of blurting them out unprompted. Treat related_quest_title as an abstract storyline label, NEVER as a geographic place name. In rumor_summary, refer to the player consistently in third-person ('玩家'/'此人'); in greeting_brief and situation_comment, address the player directly as '你'.\n"
		"4. In clear_beliefs, list ONLY keys explicitly present in that target's current_true_beliefs that are directly resolved/outdated due to this event. Never invent or include unrelated beliefs.\n"
		"5. EventCategory & resolution_method guidance: 'QuestResolved' with resolution_method==\"public_resolved\" = positive public resolution; 'QuestResolved' with resolution_method==\"covert_deal\" = resolved via private bargain/bribery/extortion (IsPositiveOutcomeForPrimary is false—do NOT praise it as heroic public justice or offer public rewards); 'KeyItemDestroyed' = critical item/path destroyed while alternative routes still exist; 'QuestFailed' = all routes dead-ended or key person lost; 'NPCKilled' = a named local figure was killed (shock/fear/hostility/opportunity based on the target's role and relation_note); 'GateOpened' = a locked passage/gate opened; 'ZoneControlChanged' = a zone changed controlling faction.\n"
		"6. deal_proposal is OPTIONAL (you may omit it or set null even when eligible if unfitting). ONLY when IsPositiveOutcomeForPrimary==true ('QuestResolved' and NOT covert_deal) and a DirectWitness NPC has negotiable_grants, naturally decide whether to proactively GIFT an item (player_gives:[]) or offer a discount (player_gives:[{\"EffectType\":\"RemoveItem\",\"KeyOrItemID\":\"Item_PlayerCoins\",\"IntValue\":<less than standard_coins>}]) using ONLY exact IDs from negotiable_grants. If giving a free gift (player_gives:[]), weave the proactive gift offer directly into greeting_brief because the NPC will hand it to the player upon greeting. NEVER offer rewards or gifts when IsPositiveOutcomeForPrimary==false or resolution_method==\"covert_deal\".\n"
		"7. Pure natural Simplified Chinese for all player-facing text. NEVER include English IDs (NPC_*, Item_*, Fact.*, Belief.*, Quest_*) or markdown.");

	++TotalLLMCallsThisSession;
	TWeakObjectPtr<UCWNPCStrategyService> WeakThis(this);
	Transport->SendChatCompletionAsync(
		SysPrompt,
		UserPrompt,
		CWCausalRippleDetail::RippleTimeoutSeconds,
		CWCausalRippleDetail::RippleMaxTokens,
		0.35f,
		FString::Printf(TEXT("RIPPLE-%s"), *Ripple.EventKey.ToString()),
		[WeakThis, Ripple, Targets, CapturedEpochs](const FGuid&, bool bHttpOk, int32, int32 ElapsedMs, const FString& Content)
		{
			if (!WeakThis.IsValid())
			{
				return;
			}
			UWorld* W = WeakThis->GetWorld();
			const double Now = W ? W->GetTimeSeconds() : FPlatformTime::Seconds();
			if (!bHttpOk || Content.IsEmpty())
			{
				WeakThis->RecordLLMFailure(Now);
				WeakThis->ApplyDeterministicCausalRipple(Ripple, Targets, TEXT("HttpTimeoutOrFailure"));
				return;
			}
			if (WeakThis->ApplyCausalRippleJson(Ripple, Targets, CapturedEpochs, Content, ElapsedMs))
			{
				WeakThis->RecordLLMSuccess();
			}
			else
			{
				WeakThis->ApplyDeterministicCausalRipple(Ripple, Targets, TEXT("MalformedRippleJson"));
			}
		});
}

bool UCWNPCStrategyService::ApplyCausalRippleJson(
	const FPendingCausalRipple& Ripple,
	const TArray<FCWRippleTarget>& Targets,
	const TMap<FName, uint32>& CapturedEpochs,
	const FString& RawContent,
	int32 ElapsedMs)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (!World || !GM || !GM->WorldState || !GM->WorldSimulation || !Reg)
	{
		return false;
	}

	FString Clean = RawContent.TrimStartAndEnd();
	const int32 Start = Clean.Find(TEXT("{"));
	const int32 End = Clean.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (Start == INDEX_NONE || End <= Start)
	{
		return false;
	}
	Clean = Clean.Mid(Start, End - Start + 1);

	TSharedPtr<FJsonObject> RootObj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Clean);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* UpdatesArr = nullptr;
	if (!RootObj->TryGetArrayField(TEXT("npc_updates"), UpdatesArr) || !UpdatesArr || UpdatesArr->Num() == 0)
	{
		return false;
	}

	const FName RippleBeliefKey(*FString::Printf(TEXT("Belief.Ripple.%s"), *Ripple.EventKey.ToString()));
	int32 AppliedCount = 0;
	int32 ClearedBeliefCount = 0;
	TArray<FString> AppliedTags;

	for (const TSharedPtr<FJsonValue>& Val : *UpdatesArr)
	{
		const TSharedPtr<FJsonObject>* EntryPtr = nullptr;
		if (!Val.IsValid() || !Val->TryGetObject(EntryPtr) || !EntryPtr || !(*EntryPtr).IsValid())
		{
			continue;
		}
		const TSharedPtr<FJsonObject>& Entry = *EntryPtr;

		FString NPCIDStr;
		if (!Entry->TryGetStringField(TEXT("npc_id"), NPCIDStr) || NPCIDStr.IsEmpty())
		{
			continue;
		}
		const FName NPCID(*NPCIDStr);
		const FCWRippleTarget* TargetMeta = Targets.FindByPredicate([NPCID](const FCWRippleTarget& T) { return T.NPCID == NPCID; });
		if (!TargetMeta)
		{
			continue;
		}

		ACWNPCCharacter* NPC = FindNPCByID(NPCID);
		UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
		if (!NPC || NPC->IsDead() || !Cog)
		{
			continue;
		}

		// 如果期间角色进入了战斗或死亡等实质打断，跳过覆盖；常规对话态允许后台安全入库（会话 UI 已快照冻结，不会跳变）
		if (const uint32* ExpectedEpoch = CapturedEpochs.Find(NPCID))
		{
			if (NPC->IsCombatActive() && Cog->GetCognitiveEpochUnsigned() != *ExpectedEpoch)
			{
				continue;
			}
		}

		bSuppressEventReentrancy = true;

		// 1. 仅清理被本事件作用域允许且确实过时的旧认知（严禁误清无关私密信念）
		TSet<FName> AllowedClearKeys;
		const UCWQuestWebSubsystem* ClearQW = UCWQuestWebSubsystem::Get(World);
		const FCWContentQuestFrameSpec* ClearQSpec = (!Ripple.RelatedQuestID.IsNone() && ClearQW)
			? ClearQW->FindQuestFrameSpec(Ripple.RelatedQuestID) : nullptr;
		if (ClearQSpec)
		{
			for (const FCWContentBeliefUpdate& Upd : ClearQSpec->BeliefUpdatesOnResolve)
			{
				if (Upd.NPCID == NPCID || Upd.bPropagateToFaction) { AllowedClearKeys.Add(Upd.BeliefKey); }
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* ClearArr = nullptr;
		if (Entry->TryGetArrayField(TEXT("clear_beliefs"), ClearArr) && ClearArr)
		{
			for (const TSharedPtr<FJsonValue>& BVal : *ClearArr)
			{
				const FString KeyStr = BVal.IsValid() ? BVal->AsString().TrimStartAndEnd() : FString();
				const FName BeliefKey(*KeyStr);
				const bool bAllowedByScope = !ClearQSpec || AllowedClearKeys.Contains(BeliefKey);
				if (bAllowedByScope && !BeliefKey.IsNone() && GM->WorldState->HasIsolatedBelief(NPCID, BeliefKey))
				{
					GM->WorldSimulation->SetIsolatedNPCBelief(
						NPCID, BeliefKey, TEXT("false"), 1.0f,
						TargetMeta->bIsDirect ? ECWBeliefSource::DirectWitness : ECWBeliefSource::HeardFromNPC,
						TargetMeta->HeardFromNPCID.IsNone() ? Ripple.EventKey : TargetMeta->HeardFromNPCID);
					++ClearedBeliefCount;
				}
			}
		}

		// 2. 写入单跳因果认知事实（DirectWitness 或 HeardFromNPC），不二次触发扩散
		FString RumorSummary;
		Entry->TryGetStringField(TEXT("rumor_summary"), RumorSummary);
		RumorSummary = CWCausalRippleDetail::SanitizeShortLine(RumorSummary, 48);
		if (RumorSummary.IsEmpty())
		{
			RumorSummary = Ripple.EventSummary.Left(48);
		}
		GM->WorldSimulation->SetIsolatedNPCBelief(
			NPCID,
			RippleBeliefKey,
			RumorSummary,
			TargetMeta->bIsDirect ? 1.0f : 0.8f,
			TargetMeta->bIsDirect ? ECWBeliefSource::DirectWitness : ECWBeliefSource::HeardFromNPC,
			TargetMeta->HeardFromNPCID.IsNone() ? FName(TEXT("Player")) : TargetMeta->HeardFromNPCID);

		if (UCWNPCMemoryComponent* Mem = NPC->GetMemoryComponent())
		{
			FCWNPCMemoryRecord Rec;
			Rec.MemoryID = FName(*FString::Printf(TEXT("Mem_Ripple_%s_%s"), *Ripple.EventKey.ToString(), *NPCID.ToString()));
			Rec.Tier = ECWNPCMemoryTier::Episodic;
			Rec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
			Rec.Predicate.SubjectID = NPCID;
			Rec.Predicate.TagOrKey = RippleBeliefKey;
			Rec.Predicate.ExpectedValue = RumorSummary;
			Rec.Summary = RumorSummary;
			Rec.InitialSalience = TargetMeta->bIsDirect ? 0.9f : 0.78f;
			Rec.Severity = TargetMeta->bIsDirect ? 75 : 55;
			Rec.Confidence = TargetMeta->bIsDirect ? 1.0f : 0.8f;
			Rec.Source = TargetMeta->bIsDirect ? ECWBeliefSource::DirectWitness : ECWBeliefSource::HeardFromNPC;
			Rec.SourceActorID = TargetMeta->HeardFromNPCID.IsNone() ? FName(TEXT("Player")) : TargetMeta->HeardFromNPCID;
			Mem->RecordEpisodicMemory(Rec, GM->WorldSimulation);
		}

		bSuppressEventReentrancy = false;

		// 3. 写入预生成台词与选项（供玩家走到面前 0ms 无感打开）
		FString GreetingStr, SituationStr, BarkStr;
		Entry->TryGetStringField(TEXT("greeting_brief"), GreetingStr);
		Entry->TryGetStringField(TEXT("situation_comment"), SituationStr);
		Entry->TryGetStringField(TEXT("bark_line"), BarkStr);
		GreetingStr = CWCausalRippleDetail::SanitizeShortLine(GreetingStr, 72);
		SituationStr = CWCausalRippleDetail::SanitizeShortLine(SituationStr, 100);
		BarkStr = CWCausalRippleDetail::SanitizeShortLine(BarkStr, 32);

		TArray<FString> SafeOpts;
		const TArray<TSharedPtr<FJsonValue>>* OptArr = nullptr;
		if (Entry->TryGetArrayField(TEXT("options"), OptArr) && OptArr)
		{
			for (const TSharedPtr<FJsonValue>& OVal : *OptArr)
			{
				if (SafeOpts.Num() >= 2) { break; }
				const FString Opt = OVal.IsValid() ? OVal->AsString().TrimStartAndEnd() : FString();
				if (IsSafeDynamicDialogueOption(Opt))
				{
					SafeOpts.Add(Opt);
				}
			}
		}

		const FName MyFaction = CWCausalRippleDetail::ResolveFactionTag(NPC, Reg);
		const uint32 FreshSig = CWDialogueHelper::BuildQuestStateSignature(GM->WorldState, Reg, NPCID, MyFaction);
		const uint32 LiveEpoch = Cog->GetCognitiveEpochUnsigned();
		const bool bHighPriorityEvt = Ripple.EventCategory.Equals(TEXT("NPCKilled"), ESearchCase::IgnoreCase)
			|| Ripple.EventCategory.Equals(TEXT("QuestFailed"), ESearchCase::IgnoreCase)
			|| Ripple.EventCategory.Equals(TEXT("KeyItemDestroyed"), ESearchCase::IgnoreCase);
		if (!GreetingStr.IsEmpty() || !SituationStr.IsEmpty() || SafeOpts.Num() > 0)
		{
			Cog->CacheDynamicDialogue(GreetingStr, SafeOpts, LiveEpoch, NAME_None, SituationStr, FreshSig, bHighPriorityEvt);
		}
		if (!BarkStr.IsEmpty())
		{
			Cog->CachedBarkLine = BarkStr;
			if (ACWAIController* AI = NPC->GetCWAIController())
			{
				if (!AI->IsInDialogue() && !NPC->IsCombatActive())
				{
					AI->EmitBark(FText::FromString(BarkStr));
				}
			}
		}

		// 4. 可选一次性回馈/优惠条款（仅做两条常识校验：标的合法 + 不劫持他人任务道具）
		bool bHasDeal = false;
		const TSharedPtr<FJsonObject>* DealObjPtr = nullptr;
		if (Entry->TryGetObjectField(TEXT("deal_proposal"), DealObjPtr) && DealObjPtr && (*DealObjPtr).IsValid())
		{
			FCWDealProposal Deal;
			FString RawSummary;
			(*DealObjPtr)->TryGetStringField(TEXT("summary"), RawSummary);
			Deal.Summary = CWCausalRippleDetail::SanitizeShortLine(RawSummary, 48);

			auto ParseEffects = [](const TSharedPtr<FJsonObject>& Parent, const TCHAR* Field, TArray<FCWContentInteractionEffect>& Out)
			{
				const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
				if (Parent->TryGetArrayField(Field, Arr) && Arr)
				{
					for (const TSharedPtr<FJsonValue>& EV : *Arr)
					{
						const TSharedPtr<FJsonObject>* EObj = nullptr;
						if (EV.IsValid() && EV->TryGetObject(EObj) && EObj && (*EObj).IsValid())
						{
							FCWContentInteractionEffect Eff;
							FString TypeS, KeyS, TargetS, ValS;
							(*EObj)->TryGetStringField(TEXT("EffectType"), TypeS);
							(*EObj)->TryGetStringField(TEXT("KeyOrItemID"), KeyS);
							(*EObj)->TryGetStringField(TEXT("TargetID"), TargetS);
							(*EObj)->TryGetStringField(TEXT("StringValue"), ValS);
							double Num = 1.0;
							(*EObj)->TryGetNumberField(TEXT("IntValue"), Num);
							Eff.EffectType = FName(*TypeS);
							Eff.KeyOrItemID = FName(*KeyS);
							Eff.TargetID = FName(*TargetS);
							Eff.StringValue = ValS;
							Eff.IntValue = FMath::Max(1, FMath::RoundToInt(Num));
							if (!Eff.EffectType.IsNone())
							{
								Out.Add(Eff);
							}
						}
					}
				}
			};
			ParseEffects(*DealObjPtr, TEXT("npc_offers"), Deal.NPCOffers);
			ParseEffects(*DealObjPtr, TEXT("player_gives"), Deal.PlayerGives);

			// 容错：若真实 LLM 返回了合法 npc_offers 却漏写 summary，自动按标的显示名补全摘要，避免主动赠礼被静默丢弃
			if (Deal.Summary.IsEmpty() && Deal.NPCOffers.Num() > 0)
			{
				const FName FirstKey = Deal.NPCOffers[0].KeyOrItemID.IsNone() ? Deal.NPCOffers[0].TargetID : Deal.NPCOffers[0].KeyOrItemID;
				const FString OfferName = Reg->ResolveEntityDisplayName(FirstKey);
				Deal.Summary = Deal.PlayerGives.Num() == 0
					? FString::Printf(TEXT("感念相助，赠你一份%s"), *OfferName)
					: FString::Printf(TEXT("特别通融，与你交易%s"), *OfferName);
			}

			const bool bRippleAllowRewards = Ripple.EventCategory.Equals(TEXT("QuestResolved"), ESearchCase::IgnoreCase) && Ripple.bAllowPositiveRewards;
			if (CWCausalRippleDetail::ValidateRippleDealProposal(Deal, NPC, GM->WorldState, Reg, bRippleAllowRewards))
			{
				Cog->ActiveDealTerms = Deal.Summary;
				Cog->ActiveDealProposal = Deal;
				bHasDeal = true;
			}
		}

		++AppliedCount;
		const FString Display = Reg->ResolveEntityDisplayName(NPCID);
		AppliedTags.Add(FString::Printf(TEXT("%s(%s%s)"),
			*Display,
			TargetMeta->bIsDirect ? TEXT("当事") : TEXT("熟人传闻"),
			bHasDeal ? TEXT("+回馈条款") : TEXT("")));
	}

	if (AppliedCount == 0)
	{
		return false;
	}

	const FString Summary = FString::Printf(
		TEXT("[CausalRipple] %s(%s) -> %d人 [%s] | 清旧认知:%d | 1次LLM"),
		*Ripple.EventKey.ToString(),
		*Ripple.EventCategory,
		AppliedCount,
		*FString::Join(AppliedTags, TEXT(", ")),
		ClearedBeliefCount);
	UE_LOG(LogCW, Display, TEXT("%s"), *Summary);
	EmitTelemetryRecord(
		Targets[0].NPCID, 0, ElapsedMs,
		ECWCognitiveGoal::MaintainRoutine, Ripple.EventKey,
		ECWCognitiveRejectReason::Approved, Clean, Summary);
	return true;
}

void UCWNPCStrategyService::ApplyDeterministicCausalRipple(
	const FPendingCausalRipple& Ripple,
	const TArray<FCWRippleTarget>& Targets,
	const FString& FallbackReason)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	if (!World || !GM || !GM->WorldState || !GM->WorldSimulation || !Reg)
	{
		return;
	}

	const FName RippleBeliefKey(*FString::Printf(TEXT("Belief.Ripple.%s"), *Ripple.EventKey.ToString()));
	const bool bPositive = Ripple.EventCategory.Equals(TEXT("QuestResolved"), ESearchCase::IgnoreCase);
	const bool bItemDestroyed = Ripple.EventCategory.Equals(TEXT("KeyItemDestroyed"), ESearchCase::IgnoreCase);
	const bool bNPCKilled = Ripple.EventCategory.Equals(TEXT("NPCKilled"), ESearchCase::IgnoreCase);
	const bool bWorldShift = Ripple.EventCategory.Equals(TEXT("GateOpened"), ESearchCase::IgnoreCase)
		|| Ripple.EventCategory.Equals(TEXT("ZoneControlChanged"), ESearchCase::IgnoreCase);
	TArray<FString> AppliedTags;

	for (const FCWRippleTarget& T : Targets)
	{
		ACWNPCCharacter* NPC = FindNPCByID(T.NPCID);
		UCWNPCCognitiveComponent* Cog = NPC ? NPC->GetCognitiveComponent() : nullptr;
		if (!NPC || NPC->IsDead() || !Cog)
		{
			continue;
		}

		const FString HeardFromName = !T.HeardFromNPCID.IsNone()
			? Reg->ResolveEntityDisplayName(T.HeardFromNPCID)
			: TEXT("熟人");
		const FString ShortFact = Ripple.EventSummary.IsEmpty()
			? (bPositive ? TEXT("先前那桩棘手事总算有了着落") : TEXT("先前那桩事出了变故"))
			: Ripple.EventSummary.Left(40);

		bSuppressEventReentrancy = true;
		GM->WorldSimulation->SetIsolatedNPCBelief(
			T.NPCID,
			RippleBeliefKey,
			ShortFact,
			T.bIsDirect ? 1.0f : 0.8f,
			T.bIsDirect ? ECWBeliefSource::DirectWitness : ECWBeliefSource::HeardFromNPC,
			T.HeardFromNPCID.IsNone() ? FName(TEXT("Player")) : T.HeardFromNPCID);
		bSuppressEventReentrancy = false;

		const FName MyFaction = CWCausalRippleDetail::ResolveFactionTag(NPC, Reg);
		const uint32 FreshSig = CWDialogueHelper::BuildQuestStateSignature(GM->WorldState, Reg, T.NPCID, MyFaction);
		const uint32 LiveEpoch = Cog->GetCognitiveEpochUnsigned();

		FString GreetingLine;
		FString SituationLine;
		if (T.bIsDirect)
		{
			if (bPositive)
			{
				const UCWQuestWebSubsystem* QW = UCWQuestWebSubsystem::Get(World);
				if (const FCWContentQuestFrameSpec* QSpec = (!Ripple.RelatedQuestID.IsNone() && QW)
					? QW->FindQuestFrameSpec(Ripple.RelatedQuestID) : nullptr)
				{
					if (const FCWQuestRuntimeState* QState = GM->WorldState->FindQuestState(QSpec->QuestID))
					{
						SituationLine = CWDialogueHelper::ResolveQuestStakeHint(*QSpec, *QState, T.NPCID, MyFaction);
					}
				}
			}
			if (SituationLine.IsEmpty())
			{
				if (bPositive)
				{
					SituationLine = Ripple.bAllowPositiveRewards
						? TEXT("多亏你把这事办妥了，眼下这边总算稳住阵脚了。")
						: TEXT("眼下这桩事总算私下有了了结，外头风声还得留神。");
				}
				else if (bItemDestroyed)
				{
					SituationLine = FString::Printf(TEXT("刚才那东西已经化作灰烬了——%s，眼下只能另寻门路了。"), *ShortFact);
				}
				else if (bNPCKilled)
				{
					SituationLine = FString::Printf(TEXT("「%s」——出了人命，眼下谁都不敢大意。"), *ShortFact);
				}
				else if (bWorldShift)
				{
					SituationLine = FString::Printf(TEXT("「%s」——这一带的格局已经变了。"), *ShortFact);
				}
				else
				{
					SituationLine = FString::Printf(TEXT("「%s」——所有门路全断了，这桩事彻底没指望了。"), *ShortFact);
				}
			}
			GreetingLine = SituationLine;
		}
		else
		{
			if (bPositive)
			{
				GreetingLine = Ripple.bAllowPositiveRewards
					? FString::Printf(TEXT("听说%s那边「%s」，这消息一传开，大伙儿心里都踏实了不少。"), *HeardFromName, *ShortFact)
					: FString::Printf(TEXT("听说%s那边「%s」，具体怎么谈拢的外人倒不清楚，眼下先安稳些了。"), *HeardFromName, *ShortFact);
			}
			else if (bItemDestroyed)
			{
				GreetingLine = FString::Printf(TEXT("听说%s那边出了岔子，%s，眼下风声更紧了。"), *HeardFromName, *ShortFact);
			}
			else if (bNPCKilled)
			{
				GreetingLine = FString::Printf(TEXT("刚听%s那边传出惊人消息——%s，你最好多加小心。"), *HeardFromName, *ShortFact);
			}
			else if (bWorldShift)
			{
				GreetingLine = FString::Printf(TEXT("听说%s那边有了大动静：%s。"), *HeardFromName, *ShortFact);
			}
			else
			{
				GreetingLine = FString::Printf(TEXT("听说%s那边「%s」，这下彻底没指望了，真是让人揪心。"), *HeardFromName, *ShortFact);
			}
			SituationLine = GreetingLine;
		}

		Cog->CacheDynamicDialogue(GreetingLine, TArray<FString>(), LiveEpoch, NAME_None, SituationLine, FreshSig, bNPCKilled || bItemDestroyed || (!bPositive && !bWorldShift));

		// 真实游玩时若 LLM 离线/超额失败，绝不伪造硬编码奖励冒充 AI 涌现；仅无头自动化基准验证回馈交割通路本身
		const bool bAllowBenchSyntheticGift = FParse::Param(FCommandLine::Get(), TEXT("aiwbench"))
			|| FParse::Param(FCommandLine::Get(), TEXT("cwbench"))
			|| GIsAutomationTesting;
		bool bHasDeal = false;
		if (bAllowBenchSyntheticGift && bPositive && T.bIsDirect && T.HeardFromNPCID.IsNone() && !Cog->HasActiveDealProposal())
		{
			if (const FCWSceneNPCSpec* Spec = Reg->FindNPCSpec(T.NPCID))
			{
				for (const FName& GrantID : Spec->NegotiableGrants)
				{
					const FCWContentItemSpec* ItemSpec = Reg->FindItemSpec(GrantID);
					if (!ItemSpec)
					{
						continue;
					}
					bool bHookSoldGrant = false;
					for (const FCWContentInteractionRule& IR : Reg->GetAllInteractionRules())
					{
						if (!IR.TriggerAction.ToString().StartsWith(TEXT("Hook_"))) { continue; }
						if (!IR.ActorNPCID.IsNone() && IR.ActorNPCID != T.NPCID) { continue; }
						for (const FCWContentInteractionEffect& Eff : IR.Effects)
						{
							const FName EffItem = Eff.KeyOrItemID.IsNone() ? Eff.TargetID : Eff.KeyOrItemID;
							if ((Eff.EffectType == FName(TEXT("AddItem")) || Eff.EffectType == FName(TEXT("GiveItem"))) && EffItem == GrantID)
							{
								bHookSoldGrant = true;
								break;
							}
						}
						if (bHookSoldGrant) { break; }
					}
					if (bHookSoldGrant)
					{
						continue;
					}
					FCWDealProposal Deal;
					const FString ItemName = ItemSpec->DisplayName.IsEmpty() ? GrantID.ToString() : ItemSpec->DisplayName;
					Deal.Summary = FString::Printf(TEXT("感念相助，赠你一份%s"), *ItemName);
					FCWContentInteractionEffect Offer;
					Offer.EffectType = FName(TEXT("GiveItem"));
					Offer.KeyOrItemID = GrantID;
					Offer.IntValue = 1;
					Deal.NPCOffers.Add(Offer);
					if (CWCausalRippleDetail::ValidateRippleDealProposal(Deal, NPC, GM->WorldState, Reg, bPositive && Ripple.bAllowPositiveRewards))
					{
						Cog->ActiveDealTerms = Deal.Summary;
						Cog->ActiveDealProposal = Deal;
						bHasDeal = true;
						break;
					}
				}
			}
		}

		AppliedTags.Add(FString::Printf(TEXT("%s(%s%s)"),
			*Reg->ResolveEntityDisplayName(T.NPCID),
			T.bIsDirect ? TEXT("当事") : TEXT("熟人传闻"),
			bHasDeal ? TEXT("+回馈条款") : TEXT("")));
	}

	const FString Summary = FString::Printf(
		TEXT("[CausalRipple/Fallback:%s] %s(%s) -> %d人 [%s]"),
		*FallbackReason,
		*Ripple.EventKey.ToString(),
		*Ripple.EventCategory,
		AppliedTags.Num(),
		*FString::Join(AppliedTags, TEXT(", ")));
	UE_LOG(LogCW, Display, TEXT("%s"), *Summary);
	EmitTelemetryRecord(
		Targets[0].NPCID, 0, 0,
		ECWCognitiveGoal::MaintainRoutine, Ripple.EventKey,
		ECWCognitiveRejectReason::Approved, FString(), Summary);
}
