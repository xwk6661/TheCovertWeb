// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWNPCStrategyServiceSnapshot.cpp
 * @brief 管线 B 零上帝视角（Zero-WorldTruth）认知快照构建、防泄露审计与确定性 Utility 兜底规划
 *
 * 职责边界：
 * - BuildNPCSnapshot：仅从 NPC 自身画像、三层记忆、局部信念与可见任务诉求拼装输入快照，严禁读取 WorldTruth；
 * - IsSnapshotZeroWorldTruthClean：对构建产物执行反向真值泄露扫描，供自动化测试与安全门禁验真；
 * - EvaluateDeterministicUtilityPlan / ResolveFallbackReactionLine：离线/熔断/超预算场景下的 0ms 确定性兜底。
 */

#include "AI/CWNPCStrategyService.h"
#include "AI/CWCognitiveActionCatalogDataAsset.h"
#include "AI/CWQuestArbiterService.h"
#include "AI/CWNPCPlannerComponent.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCMemoryComponent.h"
#include "AI/CWAIController.h"
#include "AI/CWAIPackageTypes.h"
#include "Character/CWNPCCharacter.h"
#include "Character/CWNPCPerceptionComponent.h"
#include "Core/CWGameModeBase.h"
#include "Core/CWLog.h"
#include "Dialogue/CWDialogueHandoffHelper.h"
#include "Dialogue/CWSemanticProvider.h"
#include "Interaction/CWActionValidator.h"
#include "Interaction/CWInteractableActor.h"
#include "Simulation/CWCausalOntologyLibrary.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "Simulation/CWSpecialStatsComponent.h"
#include "Simulation/CWSpatialRegistrySubsystem.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/Quest/CWQuestWebSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"

FCWCognitiveSnapshot UCWNPCStrategyService::BuildNPCSnapshot(const ACWNPCCharacter* NPC, const FString& TriggerReason) const
{
	FCWCognitiveSnapshot Snapshot;
	if (!NPC)
	{
		return Snapshot;
	}

	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();

	Snapshot.NPCID = NPC->NPCID;
	Snapshot.DisplayName = NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString();
	Snapshot.CoreObjective = (Cog && !Cog->CoreObjective.IsEmpty()) ? Cog->CoreObjective : TEXT("维护当前职责并应对局势变化");
	Snapshot.CognitiveEpoch = Cog ? Cog->GetCognitiveEpoch() : 1;
	Snapshot.SnapshotSeqID = WS ? WS->GetCurrentSeqID() : 0;
	Snapshot.TriggerReason = TriggerReason;

	if (NPC->SpecialStats)
	{
		TArray<FGameplayTag> TraitTags;
		NPC->SpecialStats->Traits.GetGameplayTagArray(TraitTags);
		for (const FGameplayTag& Tag : TraitTags)
		{
			Snapshot.PersonalityTags.Add(Tag.ToString());
		}
	}

	const TArray<ECWNPCCapability> Caps = UCWCausalOntologyLibrary::GetEffectiveNPCCapabilities(NPC->NPCID, NPC->ActionRuleSet);
	for (ECWNPCCapability Cap : Caps)
	{
		Snapshot.Capabilities.Add(UCWCausalOntologyLibrary::CapabilityToTagString(Cap));
	}
	const bool bIsAuthority = Caps.Contains(ECWNPCCapability::EnforceLaw);
	if (bIsAuthority)
	{
		Snapshot.Capabilities.AddUnique(TEXT("Authority"));
		Snapshot.Capabilities.AddUnique(TEXT("CanLock"));
	}

	// 严格零上帝视角：绝不读取 WorldState::WorldTruth 或 GlobalFacts，仅读取 NPC 自身 IsolatedNPCBeliefs、三层相关性记忆与非涉密任务诉求
	if (WS)
	{
		if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPC->NPCID))
		{
			TArray<FCWBeliefEntry> SortedBeliefs;
			Slice->Entries.GenerateValueArray(SortedBeliefs);
			SortedBeliefs.Sort([](const FCWBeliefEntry& A, const FCWBeliefEntry& B)
			{
				return A.LastUpdatedSeqID > B.LastUpdatedSeqID;
			});
			const int32 CapCount = FMath::Min(8, SortedBeliefs.Num());
			for (int32 i = 0; i < CapCount; ++i)
			{
				Snapshot.LocalBeliefs.Add(SortedBeliefs[i]);
			}
		}

		Snapshot.Relations.Add(FName(TEXT("Player")), WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0));
		if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
		{
			TArray<ACWNPCCharacter*> RegisteredNPCs;
			Spatial->GetAllRegisteredNPCs(RegisteredNPCs, true);
			for (ACWNPCCharacter* Other : RegisteredNPCs)
			{
				if (Other && Other != NPC && !Other->IsDead())
				{
					Snapshot.Relations.Add(Other->NPCID, WS->GetRelation(NPC->NPCID, Other->NPCID, 0));
					Snapshot.AllowedTargets.AddUnique(Other->NPCID);
				}
			}
			TArray<ACWInteractableActor*> RegisteredProps;
			Spatial->GetAllRegisteredInteractables(RegisteredProps);
			for (ACWInteractableActor* Prop : RegisteredProps)
			{
				if (Prop && !Prop->InteractableID.IsNone())
				{
					Snapshot.AllowedTargets.AddUnique(Prop->InteractableID);
				}
			}
		}
		Snapshot.AllowedTargets.AddUnique(FName(TEXT("Player")));
	}

	const UCWContentRegistrySubsystem* Registry = UCWContentRegistrySubsystem::Get(World);
	if (Registry)
	{
		Snapshot.ExposedWorldTruthKeys = Registry->GetExposedWorldTruthKeys();
		for (const FCWContentZoneSpec& Z : Registry->GetAllZones())
		{
			if (!Z.ZoneID.IsNone())
			{
				Snapshot.AllowedTargets.AddUnique(Z.ZoneID);
			}
		}

		// 仅提取当前激活/已解决且显式涉及该 NPC 的角色视角任务诉求（按生命周期选用 ResolvedNPCStakeHints / NPCStakeHints）
		if (WS)
		{
			FName MyFaction = NAME_None;
			if (NPC->SpecialStats && NPC->SpecialStats->FactionTag.IsValid())
			{
				MyFaction = NPC->SpecialStats->FactionTag.GetTagName();
			}
			else if (const FCWSceneNPCSpec* SelfSpec = Registry->FindNPCSpec(NPC->NPCID))
			{
				MyFaction = SelfSpec->FactionTag;
			}
			for (const FCWContentQuestFrameSpec& QSpec : Registry->GetQuestFrames())
			{
				if (!QSpec.InvolvedNPCs.Contains(NPC->NPCID))
				{
					continue;
				}
				const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
				if (!QState || (QState->Lifecycle != ECWQuestLifecycle::Active &&
					QState->Lifecycle != ECWQuestLifecycle::Resolved &&
					QState->Lifecycle != ECWQuestLifecycle::Failed))
				{
					continue;
				}
				const TCHAR* LifecycleTag = (QState->Lifecycle == ECWQuestLifecycle::Resolved)
					? TEXT("[Resolved] ")
					: ((QState->Lifecycle == ECWQuestLifecycle::Failed) ? TEXT("[Failed] ") : TEXT(""));
				const FString Hint = CWDialogueHelper::ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
				if (!Hint.IsEmpty())
				{
					Snapshot.VisibleQuestStakes.Add(FString::Printf(TEXT("%s%s: %s"), LifecycleTag, *QSpec.QuestID.ToString(), *Hint));
				}
				if (Snapshot.VisibleQuestStakes.Num() >= 4)
				{
					break;
				}
			}
		}
	}

	if (const UCWNPCMemoryComponent* MemComp = NPC->GetMemoryComponent())
	{
		TArray<FName> FocusFactions;
		if (NPC->SpecialStats && NPC->SpecialStats->FactionTag.IsValid())
		{
			FocusFactions.Add(NPC->SpecialStats->FactionTag.GetTagName());
		}
		TArray<FName> FocusQuests;
		if (WS)
		{
			for (const TPair<FName, FCWQuestRuntimeState>& QPair : WS->GetQuestWebLedger())
			{
				if (QPair.Value.Lifecycle == ECWQuestLifecycle::Active)
				{
					FocusQuests.Add(QPair.Key);
				}
			}
		}

		const TArray<FCWNPCMemoryRecord> Relevant = MemComp->RetrieveRelevantMemories(
			Snapshot.AllowedTargets, FocusFactions, FocusQuests, -1.0, 8);
		for (const FCWNPCMemoryRecord& Mem : Relevant)
		{
			Snapshot.MemoryEntryIDs.AddUnique(Mem.MemoryID);
			const FName BeliefKey = !Mem.Predicate.TagOrKey.IsNone() ? Mem.Predicate.TagOrKey : Mem.MemoryID;
			const bool bAlreadyHasKey = Snapshot.LocalBeliefs.ContainsByPredicate([&](const FCWBeliefEntry& B)
			{
				return B.Key == BeliefKey;
			});
			if (!bAlreadyHasKey && Snapshot.LocalBeliefs.Num() < 8)
			{
				FCWBeliefEntry RelEntry;
				RelEntry.Key = BeliefKey;
				RelEntry.Value = Mem.Summary.IsEmpty() ? Mem.Predicate.ExpectedValue : Mem.Summary;
				RelEntry.Confidence = Mem.Confidence;
				RelEntry.Source = Mem.Source;
				RelEntry.SourceActorID = Mem.SourceActorID;
				RelEntry.LastUpdatedSeqID = Mem.CreatedSeqID;
				Snapshot.LocalBeliefs.Add(MoveTemp(RelEntry));
			}
		}
	}

	if (Cog)
	{
		Snapshot.RecentEvents = Cog->GetRecentPerceivedEvents();
	}

	if (const UCWContentRegistrySubsystem* GrantsReg = UCWContentRegistrySubsystem::Get(World))
	{
		if (const FCWSceneNPCSpec* GrantsNPCSpec = GrantsReg->FindNPCSpec(NPC->NPCID))
		{
			Snapshot.NegotiableGrants = GrantsNPCSpec->NegotiableGrants;
			for (const TPair<FName, FString>& NotePair : GrantsNPCSpec->RelationNotes)
			{
				if (!NotePair.Key.IsNone() && !NotePair.Value.IsEmpty())
				{
					Snapshot.RelationNotes.Add(NotePair.Key, NotePair.Value);
				}
			}
		}
	}

	if (WS)
	{
		if (const FCWItemStackContainer* Pocket = WS->FindContainer(NPC->GetPocketContainerID()))
		{
			for (const FCWItemStack& Stack : Pocket->Stacks)
			{
				if (!Stack.ItemID.IsNone() && Stack.Count > 0)
				{
					Snapshot.PocketItemCounts.FindOrAdd(Stack.ItemID) += Stack.Count;
				}
			}
		}
	}

	// Phase 2 数据驱动动作目录过滤：按当前 NPC 的 Capabilities / PersonalityTags 动态裁剪合法动作
	const TArray<FCWCognitiveActionDef> AllActions = UCWCognitiveActionCatalogDataAsset::ResolveAllActions();
	for (const FCWCognitiveActionDef& Def : AllActions)
	{
		if (!UCWCognitiveActionCatalogDataAsset::DoesNPCSatisfyActionGates(Def, Snapshot.Capabilities, Snapshot.PersonalityTags))
		{
			continue;
		}
		Snapshot.AllowedActionIDs.AddUnique(Def.ActionID);
		if (!Def.PromptSummary.IsEmpty())
		{
			Snapshot.AllowedActionDescriptions.Add(Def.ActionID, Def.PromptSummary);
		}
		if (Def.bAllowsDealProposal)
		{
			Snapshot.AllowedDealActionIDs.AddUnique(Def.ActionID);
		}
		ECWCognitiveGoal LegacyGoal = ECWCognitiveGoal::MaintainRoutine;
		if (UCWNPCCognitiveComponent::ParseGoalFromString(Def.ActionID.ToString(), LegacyGoal))
		{
			Snapshot.AllowedGoals.AddUnique(LegacyGoal);
		}
	}

	return Snapshot;
}
bool UCWNPCStrategyService::IsSnapshotZeroWorldTruthClean(
	const FCWCognitiveSnapshot& Snapshot,
	const UCWWorldState* State,
	FString& OutLeakDetail)
{
	OutLeakDetail.Empty();
	if (!State)
	{
		return true;
	}

	TSet<FString> UnexposedTruthKeysLower;
	for (const TPair<FName, FString>& TruthPair : State->GetWorldTruthMap())
	{
		if (!Snapshot.ExposedWorldTruthKeys.Contains(TruthPair.Key))
		{
			UnexposedTruthKeysLower.Add(TruthPair.Key.ToString().ToLower());
		}
	}
	if (UnexposedTruthKeysLower.Num() == 0)
	{
		return true;
	}

	auto ContainsLeakedTruth = [&](const FString& Text) -> FString
	{
		const FString Lower = Text.ToLower();
		for (const FString& SecretKey : UnexposedTruthKeysLower)
		{
			if (!SecretKey.IsEmpty() && Lower.Contains(SecretKey))
			{
				return SecretKey;
			}
		}
		return FString();
	};

	for (const FCWBeliefEntry& B : Snapshot.LocalBeliefs)
	{
		if (FString Hit = ContainsLeakedTruth(B.Key.ToString()); !Hit.IsEmpty())
		{
			OutLeakDetail = FString::Printf(TEXT("LocalBeliefs.Key leaked unexposed WorldTruth '%s'"), *Hit);
			return false;
		}
		if (FString Hit = ContainsLeakedTruth(B.Value); !Hit.IsEmpty())
		{
			OutLeakDetail = FString::Printf(TEXT("LocalBeliefs.Value leaked unexposed WorldTruth '%s'"), *Hit);
			return false;
		}
	}
	for (const FString& Ev : Snapshot.RecentEvents)
	{
		if (FString Hit = ContainsLeakedTruth(Ev); !Hit.IsEmpty())
		{
			OutLeakDetail = FString::Printf(TEXT("RecentEvents leaked unexposed WorldTruth '%s'"), *Hit);
			return false;
		}
	}
	for (const FString& Stake : Snapshot.VisibleQuestStakes)
	{
		if (FString Hit = ContainsLeakedTruth(Stake); !Hit.IsEmpty())
		{
			OutLeakDetail = FString::Printf(TEXT("VisibleQuestStakes leaked unexposed WorldTruth '%s'"), *Hit);
			return false;
		}
	}
	return true;
}
FCWCognitiveProposal UCWNPCStrategyService::EvaluateDeterministicUtilityPlan(const FCWCognitiveSnapshot& Snapshot)
{
	FCWCognitiveProposal Out;
	Out.Goal = ECWCognitiveGoal::MaintainRoutine;
	Out.TargetID = FName(TEXT("None"));
	Out.EvidenceTag = Snapshot.LocalBeliefs.Num() > 0 ? Snapshot.LocalBeliefs[0].Key : FName(TEXT("None"));
	Out.RumorStrategy = ECWRumorStrategy::None;

	auto BuildDeterministicSituationComment = [&Snapshot]() -> FString
	{
		FString Chosen;
		for (const FString& Stake : Snapshot.VisibleQuestStakes)
		{
			if (Stake.StartsWith(TEXT("[Resolved] ")))
			{
				Chosen = Stake.RightChop(11);
				break;
			}
		}
		if (Chosen.IsEmpty())
		{
			for (const FString& Stake : Snapshot.VisibleQuestStakes)
			{
				if (Stake.StartsWith(TEXT("[Failed] ")))
				{
					continue;
				}
				Chosen = Stake;
				break;
			}
		}
		if (Chosen.IsEmpty())
		{
			return FString();
		}
		const int32 ColonIdx = Chosen.Find(TEXT(": "));
		if (ColonIdx != INDEX_NONE)
		{
			const FString Prefix = Chosen.Left(ColonIdx);
			const bool bIsIdPrefix = !Prefix.IsEmpty() && Prefix.IsNumeric() == false && Prefix.Find(TEXT("_")) != INDEX_NONE;
			if (bIsIdPrefix)
			{
				Chosen = Chosen.Mid(ColonIdx + 2);
			}
		}
		Chosen = Chosen.TrimStartAndEnd();
		if (Chosen.Len() > 96)
		{
			Chosen = Chosen.Left(96).TrimEnd();
		}
		if (Chosen.Contains(TEXT("`")) || Chosen.Contains(TEXT("NPC_")) || Chosen.Contains(TEXT("Item_")) ||
			Chosen.Contains(TEXT("Fact_")) || Chosen.Contains(TEXT("Belief_")) || Chosen.Contains(TEXT("Truth_")) ||
			Chosen.Contains(TEXT("Hook_")) || Chosen.Contains(TEXT("Quest_")) || Chosen.Contains(TEXT("Q1_")) ||
			Chosen.Contains(TEXT("Q2_")) || Chosen.Contains(TEXT("Q3_")) || Chosen.Contains(TEXT("Q4_")))
		{
			return FString();
		}
		return Chosen;
	};

	const bool bIsAuthority = Snapshot.Capabilities.Contains(TEXT("Authority")) || Snapshot.Capabilities.Contains(TEXT("EnforceLaw"));

	for (const auto& RelPair : Snapshot.Relations)
	{
		if (RelPair.Value <= -50 && Snapshot.AllowedTargets.Contains(RelPair.Key) && Snapshot.AllowedGoals.Contains(ECWCognitiveGoal::EngageHostile))
		{
			Out.Goal = ECWCognitiveGoal::EngageHostile;
			Out.TargetID = RelPair.Key;
			Out.BarkLine = TEXT("事已至此，休想再逃！拿下！");
			Out.GreetingBrief = TEXT("我们已经撕破脸了，束手就擒吧。");
			return Out;
		}
	}

	for (const FCWBeliefEntry& B : Snapshot.LocalBeliefs)
	{
		const FString KeyStr = B.Key.ToString();
		if (bIsAuthority && Snapshot.AllowedGoals.Contains(ECWCognitiveGoal::InspectTarget))
		{
			FName MatchedTarget = NAME_None;
			for (const FName& Cand : Snapshot.AllowedTargets)
			{
				const FString CandStr = Cand.ToString();
				if (!CandStr.StartsWith(TEXT("NPC_"))) { continue; }
				FString ShortName = CandStr;
				const int32 LastUnderscore = CandStr.Find(TEXT("_"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
				if (LastUnderscore != INDEX_NONE) { ShortName = CandStr.Mid(LastUnderscore + 1); }
				if ((!ShortName.IsEmpty() && KeyStr.Contains(ShortName)) ||
					((KeyStr.Contains(TEXT("Contraband")) || KeyStr.Contains(TEXT("Planted"))) &&
					 UCWCausalOntologyLibrary::HasNPCCapability(Cand, ECWNPCCapability::HostileRival)))
				{
					MatchedTarget = Cand;
					break;
				}
			}
			if (!MatchedTarget.IsNone())
			{
				Out.Goal = ECWCognitiveGoal::InspectTarget;
				Out.TargetID = MatchedTarget;
				Out.EvidenceTag = B.Key;
				Out.BarkLine = TEXT("且慢！让我亲自搜查嫌疑人的随身物品！");
				Out.GreetingBrief = TEXT("我正准备彻查此事，若有实证尽管呈上。");
				Out.SituationComment = BuildDeterministicSituationComment();
				return Out;
			}
		}
		if (!bIsAuthority && B.Source == ECWBeliefSource::DirectWitness &&
			Snapshot.AllowedGoals.Contains(ECWCognitiveGoal::ReportToAuthority))
		{
			FName AuthorityTarget = NAME_None;
			for (const FName& Cand : Snapshot.AllowedTargets)
			{
				if (UCWCausalOntologyLibrary::HasNPCCapability(Cand, ECWNPCCapability::EnforceLaw))
				{
					AuthorityTarget = Cand;
					break;
				}
			}
			if (!AuthorityTarget.IsNone())
			{
				Out.Goal = ECWCognitiveGoal::ReportToAuthority;
				Out.TargetID = AuthorityTarget;
				Out.EvidenceTag = B.Key;
				Out.BarkLine = TEXT("不好！这事得立刻禀报执法官大人！");
				Out.GreetingBrief = TEXT("我亲眼撞见了异动，正要去向执法官禀报。");
				Out.SituationComment = BuildDeterministicSituationComment();
				return Out;
			}
		}
	}

	Out.BarkLine = ResolveFallbackReactionLine(Snapshot.NPCID, Out.Goal, Out.TargetID);
	Out.GreetingBrief = TEXT("封锁期间各司其职，无事莫要阻拦查案。");
	Out.SituationComment = BuildDeterministicSituationComment();
	return Out;
}
FString UCWNPCStrategyService::ResolveFallbackReactionLine(FName NPCID, ECWCognitiveGoal Goal, FName TargetID)
{
	if (Goal == ECWCognitiveGoal::InspectTarget) { return TEXT("先别急着下结论，我亲自过去查验清楚。"); }
	if (Goal == ECWCognitiveGoal::ConfrontNPC) { return TEXT("站住！把刚才查出的破绽当面说清楚！"); }
	if (Goal == ECWCognitiveGoal::ReportToAuthority) { return TEXT("事关重大，必须马上禀告执法官大人！"); }
	if (Goal == ECWCognitiveGoal::EngageHostile) { return TEXT("大胆狂徒！今日定要将你就地正法！"); }
	if (Goal == ECWCognitiveGoal::RevokeTrustAndAlert) { return TEXT("你的说辞破绽百出，别想再糊弄过去！"); }
	if (UCWCausalOntologyLibrary::HasNPCCapability(NPCID, ECWNPCCapability::EnforceLaw)) { return TEXT("封锁令尚未解除，任何人不得擅离。"); }
	if (UCWCausalOntologyLibrary::HasNPCCapability(NPCID, ECWNPCCapability::AnalyzeSubstance)) { return TEXT("若非急症或药理化验，莫要打扰我配药。"); }
	if (UCWCausalOntologyLibrary::HasNPCCapability(NPCID, ECWNPCCapability::BlackmailTarget)) { return TEXT("但愿风波早些平息，莫再牵连无辜……"); }
	return TEXT("天色阴沉，山道雾气还没散呢。");
}
