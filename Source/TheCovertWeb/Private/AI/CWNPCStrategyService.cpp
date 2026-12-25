// Copyright TheCovertWeb Project. All Rights Reserved.

/**
 * @file CWNPCStrategyService.cpp
 * @brief 管线 B（UCWNPCStrategyService）生命周期、事件监听、流言策略、熔断器与遥测实现
 *
 * 领域拆分结构：
 * - CWNPCStrategyService.cpp：子系统生命周期、世界事件显著性路由、流言传播、熔断与遥测；
 * - CWNPCStrategyServiceSnapshot.cpp：零 WorldTruth 隔离快照构建、泄露审计与确定性 Utility 兜底；
 * - CWNPCStrategyServicePipeline.cpp：并发调度、异步 LLM 请求派发、时序漂移检验与单写者提案提交。
 */

#include "AI/CWNPCStrategyService.h"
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
#include "Dialogue/CWLLMTransportClient.h"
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
#include "AI/CWNPCStrategyServiceInternal.h"

static TAutoConsoleVariable<int32> CVarCognitiveMode(
	TEXT("cw.Cognitive.Mode"),
	0,
	TEXT("0 = LiveLLM (管线A+B全链路); 1 = DeterministicUtility (纯本地效用规则); 2 = RecordedReplay (录制回放)"),
	ECVF_Default);

void UCWNPCStrategyService::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
	TotalLLMCallsThisSession = 0;
	InFlightRequestMeta.Reset();
	TelemetryHistory.Reset();
	RecordedReplayCache.Reset();
	RecordedReplayOrder.Reset();
	PerNPCCorrectionRejects.Reset();
	InFlightDialoguePrebakes.Reset();
	ProcessedRippleKeys.Reset();
	PendingCausalRipples.Reset();
	bCausalRippleFlushScheduled = false;
	LastMilestoneActorNPCID = NAME_None;
	bSuppressEventReentrancy = false;
	EventSuppressDepth = 0;
}
void UCWNPCStrategyService::Deinitialize()
{
	CancelAllInFlightForLoad();
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWNPCStrategyService::HandleWorldEventEmitted);
	}
	BoundSimulation.Reset();
	Super::Deinitialize();
}
void UCWNPCStrategyService::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (ACWGameModeBase* GM = InWorld.GetAuthGameMode<ACWGameModeBase>())
	{
		if (GM->WorldSimulation)
		{
			BindToWorldSimulation(GM->WorldSimulation);
		}
	}
}
void UCWNPCStrategyService::BindToWorldSimulation(UCWWorldSimulation* Simulation)
{
	if (!Simulation)
	{
		return;
	}
	if (BoundSimulation.IsValid())
	{
		BoundSimulation->OnWorldEventEmitted.RemoveDynamic(this, &UCWNPCStrategyService::HandleWorldEventEmitted);
	}
	BoundSimulation = Simulation;
	Simulation->OnWorldEventEmitted.AddUniqueDynamic(this, &UCWNPCStrategyService::HandleWorldEventEmitted);
}
ECWCognitiveMode UCWNPCStrategyService::GetCognitiveMode()
{
	const int32 Raw = FMath::Clamp(CVarCognitiveMode.GetValueOnGameThread(), 0, 2);
	return static_cast<ECWCognitiveMode>(Raw);
}
ECWCircuitBreakerState UCWNPCStrategyService::GetCircuitBreakerState() const
{
	if (CircuitState == ECWCircuitBreakerState::Open)
	{
		const double NowTime = GetWorld() ? GetWorld()->GetTimeSeconds() : FPlatformTime::Seconds();
		if ((NowTime - CircuitOpenedWorldTime) >= CWNPCStrategyDetail::CircuitOpenCooldownSeconds)
		{
			return ECWCircuitBreakerState::HalfOpen;
		}
	}
	return CircuitState;
}
int32 UCWNPCStrategyService::GetCombinedSessionLLMCalls() const
{
	int32 Combined = TotalLLMCallsThisSession;
	if (const UWorld* World = GetWorld())
	{
		if (const UCWQuestArbiterService* Arbiter = World->GetSubsystem<UCWQuestArbiterService>())
		{
			Combined += Arbiter->GetTotalLLMCallsThisSession();
		}
	}
	return Combined;
}
int32 UCWNPCStrategyService::GetSessionSoftBudgetCap(const UWorld* World)
{
	if (World)
	{
		if (const UCWContentRegistrySubsystem* Registry = World->GetSubsystem<UCWContentRegistrySubsystem>())
		{
			const int32 NPCCount = Registry->GetNPCSpecMap().Num();
			if (NPCCount > 0)
			{
				return FMath::Max(CWNPCStrategyDetail::BaseSessionSoftBudgetCap, 3 * NPCCount);
			}
		}
	}
	return CWNPCStrategyDetail::BaseSessionSoftBudgetCap;
}
void UCWNPCStrategyService::ResetCircuitBreakerForTest()
{
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
	PerNPCCorrectionRejects.Reset();
}
void UCWNPCStrategyService::ResetSessionCountersForTest()
{
	TotalLLMCallsThisSession = 0;
	PriorityDropFallbackCount = 0;
	InFlightRequestMeta.Reset();
	TelemetryHistory.Reset();
	PerNPCCorrectionRejects.Reset();
	ProcessedRippleKeys.Reset();
	PendingCausalRipples.Reset();
	bCausalRippleFlushScheduled = false;
	LastMilestoneActorNPCID = NAME_None;
	CircuitState = ECWCircuitBreakerState::Closed;
	ConsecutiveFailures = 0;
	CircuitOpenedWorldTime = -1000.0;
}
void UCWNPCStrategyService::RecordSyntheticLLMCallsForBudgetTest(int32 DeltaCalls)
{
	TotalLLMCallsThisSession = FMath::Max(0, TotalLLMCallsThisSession + DeltaCalls);
}
float UCWNPCStrategyService::EvaluateEventSalience(const FCWWorldEvent& Event)
{
	const FString TagStr = Event.EventTag.ToString();
	if (TagStr.StartsWith(TEXT("Act.Crime")) || TagStr.StartsWith(TEXT("Act.Combat.Eliminated"))
		|| TagStr.StartsWith(TEXT("Act.Combat.Death")) || TagStr.StartsWith(TEXT("Act.Combat.Attack")))
	{
		return 1.0f;
	}
	if (TagStr.StartsWith(TEXT("Act.Inspection")) || TagStr.StartsWith(TEXT("Act.Dialogue.Claim"))
		|| TagStr.StartsWith(TEXT("Act.Quest.Mutated")) || TagStr.StartsWith(TEXT("Act.Zone.ControlChanged")))
	{
		return 0.8f;
	}
	if (TagStr.StartsWith(TEXT("Act.Gate.Open")) || TagStr.StartsWith(TEXT("Act.Item.Planted")) || TagStr.StartsWith(TEXT("Act.Item.Destroyed")))
	{
		return 0.6f;
	}
	if (TagStr.StartsWith(TEXT("Act.Item.Transferred")) && Event.PayloadJSON.Contains(TEXT("\"Stolen\":true")))
	{
		return 0.6f;
	}
	if (TagStr.StartsWith(TEXT("Act.Faction.ReputationChanged")) || TagStr.StartsWith(TEXT("Act.Faction.RelationChanged")))
	{
		return 0.65f;
	}
	if (TagStr.StartsWith(TEXT("Act.Relation.Modified")))
	{
		// 个体关系跨档位（敌对<=-50 / 戒备<=-10 / 友善>=20）或单次跳变 >=15 时，触发异步局势台词刷新
		TSharedPtr<FJsonObject> RelObj;
		TSharedRef<TJsonReader<>> RelReader = TJsonReaderFactory<>::Create(Event.PayloadJSON);
		if (FJsonSerializer::Deserialize(RelReader, RelObj) && RelObj.IsValid())
		{
			double OldVal = 0.0;
			double NewVal = 0.0;
			if (RelObj->TryGetNumberField(TEXT("Old"), OldVal) && RelObj->TryGetNumberField(TEXT("New"), NewVal))
			{
				auto ResolveTier = [](int32 Score) -> int32
				{
					if (Score <= -50) { return -2; }
					if (Score <= -10) { return -1; }
					if (Score >= 20)  { return 1; }
					return 0;
				};
				const int32 OldInt = FMath::RoundToInt(OldVal);
				const int32 NewInt = FMath::RoundToInt(NewVal);
				if (ResolveTier(OldInt) != ResolveTier(NewInt) || FMath::Abs(NewInt - OldInt) >= 15)
				{
					return 0.65f;
				}
			}
		}
		return 0.35f;
	}
	if (TagStr.StartsWith(TEXT("Act.Belief.Updated")))
	{
		return 0.35f;
	}
	return 0.2f;
}
ACWNPCCharacter* UCWNPCStrategyService::FindNPCByID(FName TargetNPCID) const
{
	if (TargetNPCID.IsNone())
	{
		return nullptr;
	}
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		return Spatial->FindNPCByID(TargetNPCID, false);
	}
	return nullptr;
}

bool UCWNPCStrategyService::IsSafeDynamicDialogueOption(const FString& InOption)
{
	const FString Trimmed = InOption.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Len() > 28)
	{
		return false;
	}
	if (CWDialogueHelper::ContainsInternalIdentifierToken(Trimmed))
	{
		return false;
	}
	return true;
}

void UCWNPCStrategyService::PrebakeDialogueForNPC(ACWNPCCharacter* NPC, FName VisibleItemID, const FString& TriggerReason)
{
	if (!NPC || NPC->IsDead() || GetCognitiveMode() != ECWCognitiveMode::LiveLLM)
	{
		return;
	}
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	UCWLLMTransportClient* Transport = (GM && GM->SemanticProvider) ? GM->SemanticProvider->GetOrCreateTransportClient() : nullptr;
	const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
	const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get(World);
	UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent();
	if (!Transport || !Transport->HasConfiguredApiKey() || !WS || !Reg || !Cog)
	{
		return;
	}
	if (IsCircuitOpenForNewRequests(World->GetTimeSeconds()))
	{
		return;
	}
	// 统一并入会话预算与并发上限，防止预烘焙绕开预算引发 429 限流风暴
	const int32 BudgetCap = GetSessionSoftBudgetCap(World);
	if (GetCombinedSessionLLMCalls() >= (BudgetCap * 2) || InFlightDialoguePrebakes.Num() >= 4)
	{
		return;
	}

	const uint32 CapturedEpoch = Cog->GetCognitiveEpochUnsigned();
	const FString DedupKey = FString::Printf(TEXT("%s:%s:%u"), *NPC->NPCID.ToString(), *VisibleItemID.ToString(), CapturedEpoch);
	if (InFlightDialoguePrebakes.Contains(DedupKey))
	{
		return;
	}
	++TotalLLMCallsThisSession;

	const FCWSceneNPCSpec* NSpec = Reg->FindNPCSpec(NPC->NPCID);
	const FName MyFaction = NSpec ? NSpec->FactionTag : FName();
	const uint32 QuestSig = CWDialogueHelper::BuildQuestStateSignature(WS, Reg, NPC->NPCID, MyFaction);
	const CWDialogueHelper::FCWItemHandoffInfo Handoff = !VisibleItemID.IsNone()
		? CWDialogueHelper::ResolveActiveItemHandoff(WS, Reg, NPC->NPCID, MyFaction, VisibleItemID)
		: CWDialogueHelper::FCWItemHandoffInfo();

	TSharedRef<FJsonObject> Ctx = MakeShared<FJsonObject>();
	const FString SpeakerDisplay = NPC->DisplayName.IsEmpty() ? NPC->NPCID.ToString() : NPC->DisplayName.ToString();
	Ctx->SetStringField(TEXT("SpeakerID"), NPC->NPCID.ToString());
	Ctx->SetStringField(TEXT("NPCName"), SpeakerDisplay);
	TSharedRef<FJsonObject> NamesObj = MakeShared<FJsonObject>();
	NamesObj->SetStringField(NPC->NPCID.ToString(), SpeakerDisplay);
	if (NSpec)
	{
		Ctx->SetStringField(TEXT("Faction"), NSpec->FactionTag.ToString());
		TArray<TSharedPtr<FJsonValue>> Roles;
		for (const FName& R : NSpec->RoleTags) { Roles.Add(MakeShared<FJsonValueString>(R.ToString())); }
		Ctx->SetArrayField(TEXT("RoleTags"), Roles);
		if (NSpec->RelationNotes.Num() > 0)
		{
			TSharedRef<FJsonObject> NotesObj = MakeShared<FJsonObject>();
			for (const TPair<FName, FString>& NP : NSpec->RelationNotes)
			{
				const FString PeerName = Reg->ResolveEntityDisplayName(NP.Key);
				NotesObj->SetStringField(PeerName, NP.Value);
				NamesObj->SetStringField(NP.Key.ToString(), PeerName);
			}
			Ctx->SetObjectField(TEXT("RelationNotes"), NotesObj);
		}
	}
	Ctx->SetNumberField(TEXT("RelationToPlayer"), WS->GetRelation(NPC->NPCID, FName(TEXT("Player")), 0));

	TArray<TSharedPtr<FJsonValue>> BeliefsArr;
	if (const FCWBeliefSlice* Slice = WS->FindNPCBeliefSlice(NPC->NPCID))
	{
		for (const TPair<FName, FCWBeliefEntry>& BP : Slice->Entries)
		{
			if (BeliefsArr.Num() >= 8) { break; }
			BeliefsArr.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s=%s"), *BP.Key.ToString(), *BP.Value.Value)));
		}
	}
	Ctx->SetArrayField(TEXT("LocalBeliefs"), BeliefsArr);

	TArray<TSharedPtr<FJsonValue>> QuestArr;
	for (const FCWContentQuestFrameSpec& QSpec : Reg->GetQuestFrames())
	{
		if (!CWDialogueHelper::IsQuestRelatedToNPC(QSpec, NPC->NPCID, MyFaction)) { continue; }
		const FCWQuestRuntimeState* QState = WS->FindQuestState(QSpec.QuestID);
		if (!QState) { continue; }
		const FString LifeStr = (QState->Lifecycle == ECWQuestLifecycle::Resolved) ? TEXT("Resolved")
			: ((QState->Lifecycle == ECWQuestLifecycle::Failed) ? TEXT("Failed")
			: ((QState->Lifecycle == ECWQuestLifecycle::Active) ? TEXT("Active") : TEXT("Latent")));
		TSharedRef<FJsonObject> QObj = MakeShared<FJsonObject>();
		QObj->SetStringField(TEXT("Title"), QSpec.Title);
		QObj->SetStringField(TEXT("Lifecycle"), LifeStr);
		const FString StakeHint = CWDialogueHelper::ResolveQuestStakeHint(QSpec, *QState, NPC->NPCID, MyFaction);
		if (!StakeHint.IsEmpty())
		{
			QObj->SetStringField(TEXT("StakeHint"), StakeHint);
		}
		QuestArr.Add(MakeShared<FJsonValueObject>(QObj));
	}
	Ctx->SetArrayField(TEXT("RelatedQuests"), QuestArr);

	TArray<TSharedPtr<FJsonValue>> VisibleItemsArr;
	if (!VisibleItemID.IsNone())
	{
		VisibleItemsArr.Add(MakeShared<FJsonValueString>(Reg->ResolveEntityDisplayName(VisibleItemID)));
		Ctx->SetStringField(TEXT("Mode"), TEXT("PrebakeIfPlayerCarriesItem"));
		if (Handoff.Role != CWDialogueHelper::ECWItemHandoffRole::None)
		{
			TSharedRef<FJsonObject> HObj = MakeShared<FJsonObject>();
			HObj->SetStringField(TEXT("item_name"), Handoff.ItemDisplayName);
			HObj->SetStringField(TEXT("role"), CWDialogueHelper::FormatItemHandoffRoleCode(Handoff.Role));
			HObj->SetStringField(TEXT("delivery_target_id"), Handoff.RecipientNPCID.IsNone() ? TEXT("") : Handoff.RecipientNPCID.ToString());
			HObj->SetStringField(TEXT("delivery_target_name"), Handoff.RecipientDisplayName);
			HObj->SetStringField(TEXT("hook_label"), Handoff.HookLabel);
			Ctx->SetObjectField(TEXT("ItemHandoff"), HObj);
			if (!Handoff.RecipientNPCID.IsNone())
			{
				NamesObj->SetStringField(Handoff.RecipientNPCID.ToString(), Handoff.RecipientDisplayName);
			}
		}
	}
	else
	{
		Ctx->SetStringField(TEXT("Mode"), TEXT("PrebakeNextGreeting"));
	}
	Ctx->SetObjectField(TEXT("NPCDisplayNames"), NamesObj);
	Ctx->SetArrayField(TEXT("PlayerVisibleCarriedItems"), VisibleItemsArr);
	Ctx->SetStringField(TEXT("TriggerReason"), TriggerReason);

	FString UserPrompt;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&UserPrompt);
	FJsonSerializer::Serialize(Ctx, Writer);

	FString RoleBrief = TEXT("You are an in-world RPG NPC speaking directly to the player in natural first-person Simplified Chinese.");
	RoleBrief = Reg->GetLLMPrompt(TEXT("NPCDialogueRoleBrief"), RoleBrief);
	const FString SysPrompt = FString::Printf(TEXT(
		"%s\n"
		"Output ONLY valid JSON: {\"line\":\"<简体中文开场白，1-2句>\",\"situation_comment\":\"<简体中文近况局势一句话，<=60字，可为空>\",\"options\":[\"<玩家可选说的话，<=18字>\"]}\n"
		"Strict Rules:\n"
		"1. Knowledge Isolation: You ONLY know LocalBeliefs, RelationNotes, RelatedQuests (Lifecycle + StakeHint), PlayerVisibleCarriedItems, and ItemHandoff. Do NOT invent weather/seasons (e.g., snowstorms) or unlisted NPC names.\n"
		"2. State Consistency & Grounding: If a related quest's Lifecycle is \"Resolved\", NEVER say its shortage/crisis is unsolved; acknowledge it is handled in both line and situation_comment. Conversely, NEVER claim any shortage, illness, blockade, or problem is solved/restored/supplied unless a RelatedQuests entry explicitly has Lifecycle==\"Resolved\"—when RelatedQuests is Active or empty, treat ongoing issues in LocalBeliefs/RelationNotes as UNRESOLVED.\n"
		"3. ItemHandoff: If role==\"self_recipient\", YOU (SpeakerID) are the intended recipient—welcome the item and ask the player to hand it to YOU directly right now; do NOT direct them elsewhere! If role==\"other_recipient\", you are NOT the recipient—do NOT offer to buy/take it yourself, guide the player to hand it to delivery_target_name, and include a natural player option mentioning you have the item. If role==\"related_only\", acknowledge it cautiously without inventing a recipient.\n"
		"4. Options: Provide 1-2 short natural Simplified Chinese player options. Never invent trades, rewards, or claim quests are resolved if they are not. Never output English IDs or markdown."), *RoleBrief);

	InFlightDialoguePrebakes.Add(DedupKey);
	TWeakObjectPtr<UCWNPCStrategyService> WeakSvc(this);
	TWeakObjectPtr<UCWNPCCognitiveComponent> WeakCog(Cog);
	Transport->SendChatCompletionAsync(
		SysPrompt,
		UserPrompt,
		8.0f,
		280,
		0.35f,
		FString::Printf(TEXT("DLG-PREBAKE-%s"), *NPC->NPCID.ToString()),
		[WeakSvc, WeakCog, DedupKey, CapturedEpoch, VisibleItemID, QuestSig](const FGuid&, bool bHttpOk, int32, int32, const FString& Content)
		{
			if (WeakSvc.IsValid())
			{
				WeakSvc->InFlightDialoguePrebakes.Remove(DedupKey);
			}
			if (!bHttpOk || !WeakCog.IsValid() || WeakCog->GetCognitiveEpochUnsigned() != CapturedEpoch)
			{
				return;
			}
			FString CleanJson = Content.TrimStartAndEnd();
			const int32 BraceStart = CleanJson.Find(TEXT("{"));
			const int32 BraceEnd = CleanJson.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			if (BraceStart == INDEX_NONE || BraceEnd <= BraceStart)
			{
				return;
			}
			CleanJson = CleanJson.Mid(BraceStart, BraceEnd - BraceStart + 1);
			TSharedPtr<FJsonObject> Obj;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CleanJson);
			if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
			{
				return;
			}
			FString NewLine;
			Obj->TryGetStringField(TEXT("line"), NewLine);
			NewLine = NewLine.TrimStartAndEnd();
			FString SafeSituation;
			FString RawSituation;
			if (Obj->TryGetStringField(TEXT("situation_comment"), RawSituation))
			{
				RawSituation = RawSituation.TrimStartAndEnd();
				if (RawSituation.Len() > 100)
				{
					RawSituation = RawSituation.Left(100).TrimEnd();
				}
				const bool bHasRawId = CWDialogueHelper::ContainsInternalIdentifierToken(RawSituation);
				if (!RawSituation.IsEmpty() && !bHasRawId)
				{
					SafeSituation = RawSituation;
				}
			}
			TArray<FString> SafeOpts;
			const TArray<TSharedPtr<FJsonValue>>* OptArr = nullptr;
			if (Obj->TryGetArrayField(TEXT("options"), OptArr) && OptArr)
			{
				for (const TSharedPtr<FJsonValue>& Val : *OptArr)
				{
					if (SafeOpts.Num() >= 2) { break; }
					const FString Candidate = Val.IsValid() ? Val->AsString().TrimStartAndEnd() : FString();
					if (UCWNPCStrategyService::IsSafeDynamicDialogueOption(Candidate))
					{
						SafeOpts.Add(Candidate);
					}
				}
			}
			if (!NewLine.IsEmpty() || SafeOpts.Num() > 0 || !SafeSituation.IsEmpty())
			{
				WeakCog->CacheDynamicDialogue(NewLine, SafeOpts, CapturedEpoch, VisibleItemID, SafeSituation, QuestSig);
			}
		});
}
void UCWNPCStrategyService::HandleWorldEventEmitted(const FCWWorldEvent& EmittedEvent)
{
	if (bSuppressEventReentrancy || EventSuppressDepth > 0)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 事件驱动预烘焙：玩家拿到进行中任务的关键物品时，不写入 NPC 局部认知（防止隔空全知），
	// 仅在后台为相关 NPC 备好“下次见面若看到此物”时的开场白与引导选项，确保打开对话 0ms 零跳变。
	const FString PreTagStr = EmittedEvent.EventTag.ToString();
	if (PreTagStr.StartsWith(TEXT("Act.Item.Transferred")))
	{
		TSharedPtr<FJsonObject> ItemObj;
		TSharedRef<TJsonReader<>> ItemReader = TJsonReaderFactory<>::Create(EmittedEvent.PayloadJSON);
		if (FJsonSerializer::Deserialize(ItemReader, ItemObj) && ItemObj.IsValid())
		{
			FString ToContainer;
			FString ItemIDStr;
			ItemObj->TryGetStringField(TEXT("To"), ToContainer);
			ItemObj->TryGetStringField(TEXT("Item"), ItemIDStr);
			if (ToContainer.Equals(TEXT("Player_Inventory"), ESearchCase::IgnoreCase) && !ItemIDStr.IsEmpty())
			{
				const FName HeldItemID(*ItemIDStr);
				const UCWQuestWebSubsystem* QW = UCWQuestWebSubsystem::Get(World);
				const ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>();
				const UCWWorldState* WS = GM ? GM->WorldState : nullptr;
				const UCWSpatialRegistrySubsystem* ItemSpatial = UCWSpatialRegistrySubsystem::Get(this);
				if (QW && WS && ItemSpatial)
				{
					TArray<ACWNPCCharacter*> AllAlive;
					ItemSpatial->GetAllRegisteredNPCs(AllAlive, true);
					for (const TPair<FName, FCWQuestRuntimeState>& QPair : WS->GetQuestWebLedger())
					{
						if (QPair.Value.Lifecycle != ECWQuestLifecycle::Active) { continue; }
						const FCWContentQuestFrameSpec* QSpec = QW->FindQuestFrameSpec(QPair.Key);
						if (!QSpec || !QSpec->KeyItemTags.Contains(HeldItemID)) { continue; }
						for (ACWNPCCharacter* AliveNPC : AllAlive)
						{
							if (!AliveNPC || AliveNPC->IsDead()) { continue; }
							FName NPCFaction = NAME_None;
							if (AliveNPC->SpecialStats && AliveNPC->SpecialStats->FactionTag.IsValid())
							{
								NPCFaction = AliveNPC->SpecialStats->FactionTag.GetTagName();
							}
							else if (const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World))
							{
								if (const FCWSceneNPCSpec* NSpec = CReg->FindNPCSpec(AliveNPC->NPCID)) { NPCFaction = NSpec->FactionTag; }
							}
							const bool bDirectInvolved = QSpec->InvolvedNPCs.Contains(AliveNPC->NPCID);
							if (bDirectInvolved)
							{
								PrebakeDialogueForNPC(AliveNPC, HeldItemID, TEXT("PlayerAcquiredQuestKeyItem"));
							}
						}
					}
				}
			}
		}
	}

	const float Salience = EvaluateEventSalience(EmittedEvent);
	if (Salience < 0.55f)
	{
		return;
	}

	const FString EventDesc = FString::Printf(TEXT("%s:%s->%s"),
		*EmittedEvent.EventTag.ToString(), *EmittedEvent.InstigatorID.ToString(), *EmittedEvent.TargetID.ToString());
	const FString TagStr = EmittedEvent.EventTag.ToString();

	// 因果对话预烘焙路由：任务变迁 / 阵营声望变化 / 关系跨档位时，非紧急异步唤醒相关 NPC 刷新 GreetingBrief 与 SituationComment
	if (const UCWSpatialRegistrySubsystem* CausalSpatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		auto ResolveNPCFactionID = [World](const ACWNPCCharacter* InNPC) -> FName
		{
			if (!InNPC) { return NAME_None; }
			if (InNPC->SpecialStats && InNPC->SpecialStats->FactionTag.IsValid())
			{
				return InNPC->SpecialStats->FactionTag.GetTagName();
			}
			if (const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World))
			{
				if (const FCWSceneNPCSpec* NSpec = CReg->FindNPCSpec(InNPC->NPCID))
				{
					return NSpec->FactionTag;
				}
			}
			return NAME_None;
		};

		if (TagStr.StartsWith(TEXT("Act.Quest.Mutated")))
		{
			if (const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World))
			{
				const ACWGameModeBase* QGM = World->GetAuthGameMode<ACWGameModeBase>();
				const UCWWorldState* QWS = QGM ? QGM->WorldState : nullptr;
				if (const FCWContentQuestFrameSpec* QSpec = QuestWeb->FindQuestFrameSpec(EmittedEvent.TargetID))
				{
					// 仅使签名过期的旧缓存失效；高危事件开场白在任务仍为 Active 的中途子目标推进期间保留有效，避免拾物/勘验冲掉目击记忆
					const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
					const FCWQuestRuntimeState* QState = QWS ? QWS->FindQuestState(QSpec->QuestID) : nullptr;
					const bool bMidQuestTick = QState && QState->Lifecycle == ECWQuestLifecycle::Active;
					for (const FName& InvolvedID : QSpec->InvolvedNPCs)
					{
						if (ACWNPCCharacter* InvolvedNPC = CausalSpatial->FindNPCByID(InvolvedID, true))
						{
							if (UCWNPCCognitiveComponent* TargetCog = InvolvedNPC->GetCognitiveComponent())
							{
								if (bMidQuestTick && TargetCog->IsHighPriorityEventGreeting())
								{
									continue;
								}
								const uint32 CurSig = (CReg && QWS)
									? CWDialogueHelper::BuildQuestStateSignature(QWS, CReg, InvolvedID, ResolveNPCFactionID(InvolvedNPC))
									: 0;
								if (CurSig == 0 || TargetCog->GetValidGreetingBriefForState(CurSig).IsEmpty())
								{
									TargetCog->InvalidateCachedBrief();
								}
							}
						}
					}

					// 仅当任务进入 Resolved / Failed 终局时，触发 1 次单向因果扩散（1 次请求替代全图 16 次并发风暴）
					if (QState && (QState->Lifecycle == ECWQuestLifecycle::Resolved || QState->Lifecycle == ECWQuestLifecycle::Failed))
					{
						const bool bResolved = (QState->Lifecycle == ECWQuestLifecycle::Resolved);
						const FString EventCat = bResolved ? TEXT("QuestResolved") : TEXT("QuestFailed");
						const FName PrimaryNPC = (!LastMilestoneActorNPCID.IsNone() && QSpec->InvolvedNPCs.Contains(LastMilestoneActorNPCID))
							? LastMilestoneActorNPCID
							: (QSpec->InvolvedNPCs.Num() > 0 ? QSpec->InvolvedNPCs[0] : NAME_None);
						const FString ConsumedOutcome = LastMilestoneOutcomeSummary.TrimStartAndEnd();
						LastMilestoneActorNPCID = NAME_None;
						LastMilestoneOutcomeSummary.Empty();
						// 按权威匹配谓词判定公开解决 vs 私下交易/贿赂（零关卡硬编码）
						// 注：DealCompleted 命中的同时可能因获得目标物而兼中 ContainerHasItem，故以任意 DealCompleted 组命中即视为交易/暗盘路径
						bool bCovertDeal = false;
						TArray<FString> OutcomeFacts;
						if (bResolved && QWS)
						{
							for (const FCWPredicateGroup& G : QSpec->ResolutionPredicateGroups)
							{
								TArray<FCWPredicateGroup> Single; Single.Add(G);
								if (UCWQuestWebSubsystem::EvaluatePredicateGroups(Single, QWS, QSpec->QuestID, CReg))
								{
									for (const FCWStructuredPredicate& P : G.Predicates)
									{
										if (P.Op == ECWPredicateOp::DealCompleted)
										{
											bCovertDeal = true;
											OutcomeFacts.AddUnique(TEXT("通过私下交易或要挟达成协议"));
										}
										else if (P.Op == ECWPredicateOp::ZoneControlledBy && CReg)
										{
											OutcomeFacts.AddUnique(FString::Printf(TEXT("「%s」现由「%s」接管控制"),
												*CReg->ResolveEntityDisplayName(P.SubjectID),
												*CReg->ResolveEntityDisplayName(P.TargetID)));
										}
										else if (P.Op == ECWPredicateOp::EntityStateEquals && CReg)
										{
											OutcomeFacts.AddUnique(FString::Printf(TEXT("「%s」状态已变更为「%s=%s」"),
												*CReg->ResolveEntityDisplayName(P.SubjectID),
												*P.TagOrKey.ToString(), *P.ExpectedValue));
										}
									}
								}
							}
						}
						if (!ConsumedOutcome.IsEmpty())
						{
							OutcomeFacts.Insert(ConsumedOutcome.Left(72), 0);
						}
						if (bResolved && !PrimaryNPC.IsNone())
						{
							if (const FString* ResolvedHint = QSpec->ResolvedNPCStakeHints.Find(PrimaryNPC))
							{
								if (!ResolvedHint->IsEmpty()) { OutcomeFacts.AddUnique(*ResolvedHint); }
							}
						}
						const FString EventSummary = bResolved
							? (OutcomeFacts.Num() > 0
								? FString::Printf(TEXT("「%s」已解决：%s"), *QSpec->Title, *OutcomeFacts[0])
								: FString::Printf(TEXT("「%s」已达成解决条件"), *QSpec->Title))
							: FString::Printf(TEXT("「%s」彻底告吹或受挫，原有途径已全部失效"), *QSpec->Title);
						const APawn* FailPawn = (!bResolved) ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
						ScheduleOrDispatchCausalRipple(
							QSpec->QuestID,
							EventCat,
							EventSummary,
							PrimaryNPC,
							QSpec->InvolvedNPCs,
							QSpec->QuestID,
							false,
							bResolved && !bCovertDeal,
							bResolved ? (bCovertDeal ? TEXT("covert_deal") : TEXT("public_resolved")) : FString(),
							FString(),
							FailPawn != nullptr,
							FailPawn ? FailPawn->GetActorLocation() : FVector::ZeroVector,
							OutcomeFacts,
							QSpec->Title);
					}
					return;
				}
			}
		}
		else if (TagStr.StartsWith(TEXT("Act.Faction.ReputationChanged")) || TagStr.StartsWith(TEXT("Act.Faction.RelationChanged")))
		{
			TArray<ACWNPCCharacter*> AllAlive;
			CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
			for (ACWNPCCharacter* AliveNPC : AllAlive)
			{
				const FName FactionID = ResolveNPCFactionID(AliveNPC);
				if (!FactionID.IsNone() && (FactionID == EmittedEvent.TargetID || FactionID == EmittedEvent.InstigatorID))
				{
					RequestReplanForNPC(AliveNPC, Salience, EventDesc, false);
				}
			}
			return;
		}
		else if (TagStr.StartsWith(TEXT("Act.Item.Destroyed")))
		{
			const FName DestroyedItemID = EmittedEvent.TargetID;
			const UCWQuestWebSubsystem* QuestWeb = UCWQuestWebSubsystem::Get(World);
			const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
			const ACWGameModeBase* QGM = World->GetAuthGameMode<ACWGameModeBase>();
			const UCWWorldState* QWS = QGM ? QGM->WorldState : nullptr;
			if (!DestroyedItemID.IsNone() && QuestWeb && CReg && QWS)
			{
				const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
				const FVector RefLoc = PlayerPawn ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;
				const FString ItemDisplay = CReg->ResolveEntityDisplayName(DestroyedItemID);

				for (const FCWContentQuestFrameSpec& QSpec : CReg->GetQuestFrames())
				{
					if (!QSpec.KeyItemTags.Contains(DestroyedItemID)) { continue; }
					const FCWQuestRuntimeState* QState = QWS->FindQuestState(QSpec.QuestID);
					if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active) { continue; }

					// 若本次销毁会导致该任务所有剩余目标全部失效（QuestWeb 紧随其后会判 Failed），让位给 QuestFailed 单向扩散，不重复发两次
					int32 SurvivingActive = 0;
					for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
					{
						if (Obj.State != ECWQuestObjectiveState::Active && Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup)
						{
							continue;
						}
						const bool bNowInvalid = Obj.InvalidationPredicateGroups.Num() > 0 &&
							UCWQuestWebSubsystem::EvaluatePredicateGroups(Obj.InvalidationPredicateGroups, QWS, QSpec.QuestID, CReg);
						if (!bNowInvalid) { ++SurvivingActive; }
					}
					if (SurvivingActive == 0)
					{
						continue;
					}

					// 优先选事发火盆附近（18m 内）且与该任务相关的存活目击 NPC 作为第一当事方，保证真实空间目击感
					FName WitnessPrimary = NAME_None;
					float BestDistSq = FMath::Square(1800.0f);
					for (const FName& InvID : QSpec.InvolvedNPCs)
					{
						if (ACWNPCCharacter* InvNPC = CausalSpatial->FindNPCByID(InvID, true))
						{
							if (UCWNPCCognitiveComponent* TargetCog = InvNPC->GetCognitiveComponent())
							{
								TargetCog->InvalidateCachedBrief();
							}
							if (!RefLoc.IsNearlyZero())
							{
								const float D2 = FVector::DistSquared2D(InvNPC->GetActorLocation(), RefLoc);
								if (D2 < BestDistSq)
								{
									BestDistSq = D2;
									WitnessPrimary = InvID;
								}
							}
						}
					}
					if (WitnessPrimary.IsNone() && QSpec.InvolvedNPCs.Num() > 0)
					{
						WitnessPrimary = QSpec.InvolvedNPCs[0];
					}

					const FName RippleEventKey(*FString::Printf(TEXT("Destroyed_%s"), *DestroyedItemID.ToString()));
					const FString Summary = FString::Printf(
						TEXT("「%s」已被烧毁，原途径已断，但相关事宜仍有其他替代门路"),
						*ItemDisplay);
					const FString CulpritVis = (!RefLoc.IsNearlyZero() && BestDistSq < FMath::Square(1800.0f))
						? TEXT("witnessed_player") : TEXT("unknown");
					ScheduleOrDispatchCausalRipple(
						RippleEventKey,
						TEXT("KeyItemDestroyed"),
						Summary,
						WitnessPrimary,
						QSpec.InvolvedNPCs,
						QSpec.QuestID,
						false,
						false,
						FString(),
						CulpritVis,
						!RefLoc.IsNearlyZero(),
						RefLoc,
						TArray<FString>(),
						QSpec.Title);
					return;
				}
			}
		}
		else if (TagStr.StartsWith(TEXT("Act.Combat.Death")))
		{
			const FName VictimID = EmittedEvent.TargetID;
			const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
			ACWGameModeBase* QGM = World->GetAuthGameMode<ACWGameModeBase>();
			const UCWWorldState* QWS = QGM ? QGM->WorldState : nullptr;
			const FCWSceneNPCSpec* VictimSpec = (!VictimID.IsNone() && CReg) ? CReg->FindNPCSpec(VictimID) : nullptr;
			if (VictimSpec && QWS)
			{
				// 区分"现场叙事目击者"(WitnessIDs) 与 "向官府报案目击者"(ReportingWitnessIDs)：
				// 保护阶层受害、权威角色在场，或非敌对保护阶层平民目击，才触发官方通缉；非保护帮派内部火拼不替官府报警
				TArray<ACWNPCCharacter*> NearbyWitnesses;
				const ACWNPCCharacter* VictimActor = CausalSpatial->FindNPCByID(VictimID, false);
				const FVector CrimeLoc = VictimActor ? VictimActor->GetActorLocation() : VictimSpec->Location;
				CausalSpatial->QueryNPCsInRadius(CrimeLoc, 1800.0f, NearbyWitnesses, true);
				const FCWContentFactionSpec* VictimFaction = CReg->FindFactionOfEntity(VictimID);
				const bool bVictimProtected = VictimFaction && VictimFaction->bProtectedClass;
				TArray<FName> WitnessIDs;
				bool bHasReportingWitness = false;
				for (ACWNPCCharacter* W : NearbyWitnesses)
				{
					if (!W || W->NPCID == VictimID || W->IsDead()) { continue; }
					WitnessIDs.AddUnique(W->NPCID);
					bool bIsAuth = false;
					for (const FName& RTag : W->RoleTags)
					{
						if (RTag == FName(TEXT("Role.Authority")) || CReg->IsAuthorityRole(RTag)) { bIsAuth = true; break; }
					}
					const FCWContentFactionSpec* WFaction = CReg->FindFactionOfEntity(W->NPCID);
					const bool bCivicBystander = WFaction && WFaction->bProtectedClass && (QWS->GetRelation(W->NPCID, VictimID, 0) >= 0);
					if (bVictimProtected || bIsAuth || bCivicBystander)
					{
						bHasReportingWitness = true;
					}
				}
				const bool bPlayerWitnessedMurder = (EmittedEvent.InstigatorID == FName(TEXT("Player")) && WitnessIDs.Num() > 0);
				const bool bPlayerReportedMurder = bPlayerWitnessedMurder && bHasReportingWitness;
				if (bPlayerWitnessedMurder && QGM && QGM->WorldSimulation)
				{
					// 当场目击命案后立即同步下调目击者对玩家的好感度（确保后续 LiveDialogue / AI 感知不再保持 0 关系）
					for (ACWNPCCharacter* W : NearbyWitnesses)
					{
						if (!W || W->NPCID == VictimID || W->IsDead()) { continue; }
						const bool bSameFac = ResolveNPCFactionID(W) == VictimSpec->FactionTag;
						const bool bIsAuthW = CWDialogueHelper::IsNPCAuthorityRole(CReg, W->RoleTags);
						if (bIsAuthW && bPlayerReportedMurder)
						{
							QGM->WorldSimulation->ModifyRelation(W->NPCID, FName(TEXT("Player")), -50, false);
						}
						else if (bSameFac || (bPlayerReportedMurder && QWS->GetRelation(W->NPCID, VictimID, 0) >= 0))
						{
							QGM->WorldSimulation->ModifyRelation(W->NPCID, FName(TEXT("Player")), -40, false);
						}
					}
				}
				if (bPlayerReportedMurder && QGM && QGM->WorldSimulation)
				{
					FCWSemanticEntry CrimeFact;
					CrimeFact.EntryID = FName(TEXT("Fact.Crime.MurderWitnessed"));
					CrimeFact.PayloadType = ECWPayloadType::WorldFact;
					CrimeFact.DisplayName = FText::FromString(FString::Printf(
						TEXT("有人当场目击玩家杀害「%s」并已报官通缉"), *CReg->ResolveEntityDisplayName(VictimID)));
					QGM->WorldSimulation->AddGlobalFact(CrimeFact);
					QGM->WorldSimulation->AddBounty(FName(TEXT("Player")), 60);
				}

				// 若该 NPC 死亡将立刻令某个活跃任务全部目标失效（QuestWeb 紧随其后会判 Failed），让位给 QuestFailed 扩散，避免重复
				bool bWillTriggerQuestFail = false;
				for (const FCWContentQuestFrameSpec& QSpec : CReg->GetQuestFrames())
				{
					const FCWQuestRuntimeState* QState = QWS->FindQuestState(QSpec.QuestID);
					if (!QState || QState->Lifecycle != ECWQuestLifecycle::Active || QState->Objectives.Num() == 0) { continue; }
					int32 SurvivingActive = 0;
					bool bAnyInv = false;
					for (const FCWQuestObjectiveRecord& Obj : QState->Objectives)
					{
						if (Obj.State != ECWQuestObjectiveState::Active && Obj.State != ECWQuestObjectiveState::ActivePendingNarrativeCatchup) { continue; }
						const bool bNowInvalid = Obj.InvalidationPredicateGroups.Num() > 0
							&& UCWQuestWebSubsystem::EvaluatePredicateGroups(Obj.InvalidationPredicateGroups, QWS, QSpec.QuestID, CReg);
						if (bNowInvalid) { bAnyInv = true; } else { ++SurvivingActive; }
					}
					if (SurvivingActive == 0 && bAnyInv) { bWillTriggerQuestFail = true; break; }
				}
				if (!bWillTriggerQuestFail)
				{
					TArray<FName> Hints;
					FName PrimaryPeer = NAME_None;
					for (const FName& WID : WitnessIDs)
					{
						Hints.AddUnique(WID);
						if (PrimaryPeer.IsNone()) { PrimaryPeer = WID; }
					}
					for (const TPair<FName, FString>& RelPair : VictimSpec->RelationNotes)
					{
						if (CausalSpatial->FindNPCByID(RelPair.Key, true))
						{
							Hints.AddUnique(RelPair.Key);
							if (PrimaryPeer.IsNone()) { PrimaryPeer = RelPair.Key; }
						}
					}
					if (PrimaryPeer.IsNone())
					{
						TArray<ACWNPCCharacter*> AllAlive;
						CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
						for (ACWNPCCharacter* AliveNPC : AllAlive)
						{
							if (AliveNPC && AliveNPC->NPCID != VictimID && ResolveNPCFactionID(AliveNPC) == VictimSpec->FactionTag)
							{
								PrimaryPeer = AliveNPC->NPCID;
								Hints.AddUnique(AliveNPC->NPCID);
								break;
							}
						}
					}
					if (!PrimaryPeer.IsNone())
					{
						const FString VictimName = CReg->ResolveEntityDisplayName(VictimID);
						const FString DeathSummary = bPlayerReportedMurder
							? FString::Printf(TEXT("「%s」已当场遇害身亡，在场目击者认出凶手正是玩家，哨卡已发通缉"), *VictimName)
							: (bPlayerWitnessedMurder
								? FString::Printf(TEXT("「%s」已当场遇害身亡，在场目击者认出凶手正是玩家（未惊动官方通缉）"), *VictimName)
								: FString::Printf(TEXT("「%s」已遇害身亡，当地局势骤然紧张"), *VictimName));
						ScheduleOrDispatchCausalRipple(
							FName(*FString::Printf(TEXT("Killed_%s"), *VictimID.ToString())),
							TEXT("NPCKilled"),
							DeathSummary,
							PrimaryPeer,
							Hints,
							NAME_None,
							false,
							false,
							FString(),
							bPlayerWitnessedMurder ? TEXT("witnessed_player") : TEXT("unknown"),
							true,
							CrimeLoc);
					}
				}
			}
		}
		else if (TagStr.StartsWith(TEXT("Act.Gate.Open")))
		{
			const FName GateID = EmittedEvent.TargetID;
			const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
			const FCWScenePropSpec* GateSpec = (!GateID.IsNone() && CReg) ? CReg->FindPropSpec(GateID) : nullptr;
			if (GateSpec)
			{
				TArray<ACWNPCCharacter*> Nearby;
				CausalSpatial->QueryNPCsInRadius(GateSpec->Location, 2400.0f, Nearby, true);
				TArray<FName> Hints;
				FName PrimaryGuard = NAME_None;
				float BestD2 = TNumericLimits<float>::Max();
				for (ACWNPCCharacter* N : Nearby)
				{
					if (!N || N->IsDead()) { continue; }
					Hints.AddUnique(N->NPCID);
					const float D2 = FVector::DistSquared2D(N->GetActorLocation(), GateSpec->Location);
					if (D2 < BestD2) { BestD2 = D2; PrimaryGuard = N->NPCID; }
				}
				if (!PrimaryGuard.IsNone())
				{
					const FString GateName = CReg->ResolveEntityDisplayName(GateID);
					ScheduleOrDispatchCausalRipple(
						FName(*FString::Printf(TEXT("GateOpened_%s"), *GateID.ToString())),
						TEXT("GateOpened"),
						FString::Printf(TEXT("封锁关口「%s」已被打开，各方通行格局生变"), *GateName),
						PrimaryGuard,
						Hints,
						NAME_None);
				}
			}
		}
		else if (TagStr.StartsWith(TEXT("Act.Zone.ControlChanged")))
		{
			const FName ZoneID = EmittedEvent.TargetID;
			const FName NewFaction = EmittedEvent.InstigatorID;
			const UCWContentRegistrySubsystem* CReg = UCWContentRegistrySubsystem::Get(World);
			if (!ZoneID.IsNone() && !NewFaction.IsNone() && CReg)
			{
				TArray<ACWNPCCharacter*> AllAlive;
				CausalSpatial->GetAllRegisteredNPCs(AllAlive, true);
				TArray<FName> Hints;
				FName PrimaryNPC = NAME_None;
				for (ACWNPCCharacter* N : AllAlive)
				{
					if (!N || N->IsDead()) { continue; }
					if (ResolveNPCFactionID(N) == NewFaction)
					{
						Hints.AddUnique(N->NPCID);
						if (PrimaryNPC.IsNone()) { PrimaryNPC = N->NPCID; }
					}
				}
				if (!PrimaryNPC.IsNone())
				{
					const FString ZoneName = CReg->ResolveEntityDisplayName(ZoneID);
					const FString FactionName = CReg->ResolveEntityDisplayName(NewFaction);
					ScheduleOrDispatchCausalRipple(
						FName(*FString::Printf(TEXT("ZoneControl_%s_%s"), *ZoneID.ToString(), *NewFaction.ToString())),
						TEXT("ZoneControlChanged"),
						FString::Printf(TEXT("「%s」现已由%s接管控制"), *ZoneName, *FactionName),
						PrimaryNPC,
						Hints,
						NAME_None);
				}
			}
			return;
		}
		else if (TagStr.StartsWith(TEXT("Act.Relation.Modified")))
		{
			ACWNPCCharacter* RelNPC = CausalSpatial->FindNPCByID(EmittedEvent.InstigatorID, true);
			if (!RelNPC)
			{
				RelNPC = CausalSpatial->FindNPCByID(EmittedEvent.TargetID, true);
			}
			if (RelNPC)
			{
				PrebakeDialogueForNPC(RelNPC, NAME_None, EventDesc);
				RequestReplanForNPC(RelNPC, Salience, EventDesc, false);
			}
			return;
		}
	}

	FVector EventLocation = FVector::ZeroVector;
	if (const ACWNPCCharacter* TargetNPC = FindNPCByID(EmittedEvent.TargetID))
	{
		EventLocation = TargetNPC->GetActorLocation();
	}
	else if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		EventLocation = PlayerPawn->GetActorLocation();
	}

	TArray<ACWNPCCharacter*> CandidateNPCs;
	if (const UCWSpatialRegistrySubsystem* Spatial = UCWSpatialRegistrySubsystem::Get(this))
	{
		if (!EventLocation.IsNearlyZero())
		{
			Spatial->QueryNPCsInRadius(EventLocation, 1100.0f, CandidateNPCs, true);
		}
		if (ACWNPCCharacter* DirectTarget = Spatial->FindNPCByID(EmittedEvent.TargetID, true))
		{
			CandidateNPCs.AddUnique(DirectTarget);
		}
	}
	for (ACWNPCCharacter* NPC : CandidateNPCs)
	{
		if (!NPC || NPC->IsDead() || NPC->NPCID == EmittedEvent.InstigatorID)
		{
			continue;
		}
		const bool bIsDirectTarget = (NPC->NPCID == EmittedEvent.TargetID);
		const bool bCanWitness = !EventLocation.IsNearlyZero() &&
			FVector::DistSquared2D(NPC->GetActorLocation(), EventLocation) <= FMath::Square(1000.0f) &&
			(!NPC->PerceptionComponent || NPC->PerceptionComponent->CanSeeLocation(EventLocation, 1000.0f, 150.0f));

		if (bIsDirectTarget || bCanWitness)
		{
			if (bCanWitness && BoundSimulation.IsValid())
			{
				const FName WitnessKey(*FString::Printf(TEXT("Belief.%s.Witnessed_%s"),
					*NPC->NPCID.ToString(), *EmittedEvent.EventTag.ToString().Replace(TEXT("."), TEXT("_"))));
				bSuppressEventReentrancy = true;
				BoundSimulation->SetIsolatedNPCBelief(
					NPC->NPCID, WitnessKey, TEXT("true"), 1.0f,
					ECWBeliefSource::DirectWitness, EmittedEvent.InstigatorID);
				bSuppressEventReentrancy = false;
			}
			const bool bEmergency = (Salience >= 1.0f);
			RequestReplanForNPC(NPC, Salience, EventDesc, bEmergency);
		}
	}
}
bool UCWNPCStrategyService::NotifyPlayerClaimOrEvidence(
	FName TargetNPCID,
	FName ClaimKey,
	const FString& ClaimValue,
	float Confidence,
	FName EvidenceItemID,
	const FString& EventDesc)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	ACWNPCCharacter* TargetNPC = FindNPCByID(TargetNPCID);
	if (!GM || !GM->WorldSimulation || !GM->WorldState || !TargetNPC || TargetNPC->IsDead())
	{
		return false;
	}

	const int32 RelToPlayer = GM->WorldState->GetRelation(TargetNPCID, FName(TEXT("Player")), 0);
	const float AdjustedConfidence = FMath::Clamp(Confidence + (RelToPlayer * 0.002f), 0.15f, 1.0f);

	bSuppressEventReentrancy = true;
	GM->WorldSimulation->SetIsolatedNPCBelief(
		TargetNPCID, ClaimKey, ClaimValue, AdjustedConfidence,
		EvidenceItemID.IsNone() ? ECWBeliefSource::PlayerClaim : ECWBeliefSource::PhysicalInspection,
		FName(TEXT("Player")));
	bSuppressEventReentrancy = false;

	if (UCWNPCCognitiveComponent* Cog = TargetNPC->GetCognitiveComponent())
	{
		Cog->IncrementEpoch(TEXT("PlayerPresentedClaimOrEvidence"));
	}

	const FString Desc = EventDesc.IsEmpty()
		? FString::Printf(TEXT("Player presented %s to %s"), *ClaimKey.ToString(), *TargetNPCID.ToString())
		: EventDesc;

	return RequestReplanForNPC(TargetNPC, 0.9f, Desc, true);
}
void UCWNPCStrategyService::NotifyTwoBeatInspectionSettled(
	ACWNPCCharacter* ActingNPC,
	FName TargetID,
	bool bAnomalyFound,
	const FString& DiscoverySummary)
{
	if (!ActingNPC || ActingNPC->IsDead())
	{
		return;
	}
	if (UCWNPCCognitiveComponent* Cog = ActingNPC->GetCognitiveComponent())
	{
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Beat2Resolving);
	}
	if (bAnomalyFound)
	{
		RequestReplanForNPC(ActingNPC, 0.95f, DiscoverySummary, true);
	}
	else if (UCWNPCCognitiveComponent* Cog = ActingNPC->GetCognitiveComponent())
	{
		Cog->SetTwoBeatStage(ECWTwoBeatStage::Idle);
	}
}
bool UCWNPCStrategyService::DispatchRumorWithPolicy(
	FName SpeakerNPCID,
	FName ListenerNPCID,
	FName BeliefKey,
	ECWRumorStrategy Policy,
	const FString& DistortedClaimValue)
{
	UWorld* World = GetWorld();
	ACWGameModeBase* GM = World ? World->GetAuthGameMode<ACWGameModeBase>() : nullptr;
	if (!GM || !GM->WorldSimulation || !GM->WorldState || SpeakerNPCID.IsNone() || ListenerNPCID.IsNone() || BeliefKey.IsNone())
	{
		return false;
	}
	if (SpeakerNPCID == ListenerNPCID || GM->WorldState->IsEntityDead(SpeakerNPCID) || GM->WorldState->IsEntityDead(ListenerNPCID))
	{
		return false;
	}

	const FCWBeliefSlice* SpeakerSlice = GM->WorldState->FindNPCBeliefSlice(SpeakerNPCID);
	const FCWBeliefEntry* SourceBelief = SpeakerSlice ? SpeakerSlice->Entries.Find(BeliefKey) : nullptr;
	if (!SourceBelief)
	{
		return false;
	}

	if (Policy == ECWRumorStrategy::Withhold || Policy == ECWRumorStrategy::None)
	{
		// 主动隐瞒：绝不向听者写入该信念，仅在说话者记忆写入“已隐瞒”痕迹
		if (ACWNPCCharacter* Speaker = FindNPCByID(SpeakerNPCID))
		{
			if (UCWNPCMemoryComponent* SpeakerMem = Speaker->GetMemoryComponent())
			{
				FCWNPCMemoryRecord ConcealRec;
				ConcealRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Withheld_%s_%s"),
					*ListenerNPCID.ToString(), *BeliefKey.ToString()));
				ConcealRec.Tier = ECWNPCMemoryTier::Episodic;
				ConcealRec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
				ConcealRec.Predicate.SubjectID = SpeakerNPCID;
				ConcealRec.Predicate.TagOrKey = BeliefKey;
				ConcealRec.Predicate.ExpectedValue = TEXT("Withheld");
				ConcealRec.Summary = FString::Printf(TEXT("Withheld %s from %s"), *BeliefKey.ToString(), *ListenerNPCID.ToString());
				ConcealRec.InitialSalience = 0.65f;
				ConcealRec.Severity = 40;
				ConcealRec.Source = ECWBeliefSource::DirectWitness;
				ConcealRec.SourceActorID = SpeakerNPCID;
				ConcealRec.ContextTags.AddUnique(ListenerNPCID);
				SpeakerMem->RecordEpisodicMemory(ConcealRec, GM->WorldSimulation);
			}
		}
		return true;
	}

	const FString PropagatedValue = (Policy == ECWRumorStrategy::Distort && !DistortedClaimValue.IsEmpty())
		? DistortedClaimValue
		: (Policy == ECWRumorStrategy::Distort ? FString::Printf(TEXT("Distorted_%s"), *SourceBelief->Value) : SourceBelief->Value);
	const float PropagatedConf = (Policy == ECWRumorStrategy::Distort)
		? FMath::Max(0.25f, SourceBelief->Confidence * 0.65f)
		: FMath::Max(0.45f, SourceBelief->Confidence * 0.85f);

	bSuppressEventReentrancy = true;
	GM->WorldSimulation->SetIsolatedNPCBelief(
		ListenerNPCID, BeliefKey, PropagatedValue, PropagatedConf, ECWBeliefSource::HeardFromNPC, SpeakerNPCID);
	bSuppressEventReentrancy = false;

	if (ACWNPCCharacter* Listener = FindNPCByID(ListenerNPCID))
	{
		if (UCWNPCMemoryComponent* ListenerMem = Listener->GetMemoryComponent())
		{
			FCWNPCMemoryRecord RumorRec;
			RumorRec.MemoryID = FName(*FString::Printf(TEXT("Mem_Rumor_%s_%s"),
				*SpeakerNPCID.ToString(), *BeliefKey.ToString()));
			RumorRec.Tier = ECWNPCMemoryTier::Episodic;
			RumorRec.Predicate.Op = ECWPredicateOp::NPCBeliefMatches;
			RumorRec.Predicate.SubjectID = ListenerNPCID;
			RumorRec.Predicate.TagOrKey = BeliefKey;
			RumorRec.Predicate.ExpectedValue = PropagatedValue;
			RumorRec.Summary = PropagatedValue;
			RumorRec.InitialSalience = 0.72f;
			RumorRec.Severity = 55;
			RumorRec.Confidence = PropagatedConf;
			RumorRec.Source = ECWBeliefSource::HeardFromNPC;
			RumorRec.SourceActorID = SpeakerNPCID;
			RumorRec.ContextTags.AddUnique(SpeakerNPCID);
			ListenerMem->RecordEpisodicMemory(RumorRec, GM->WorldSimulation);
		}
	}
	return true;
}
void UCWNPCStrategyService::RecordLLMSuccess()
{
	ConsecutiveFailures = 0;
	CircuitState = ECWCircuitBreakerState::Closed;
}
void UCWNPCStrategyService::RecordLLMFailure(double NowTime)
{
	++ConsecutiveFailures;
	if (CircuitState == ECWCircuitBreakerState::HalfOpen || ConsecutiveFailures >= CWNPCStrategyDetail::CircuitFailureThreshold)
	{
		CircuitState = ECWCircuitBreakerState::Open;
		CircuitOpenedWorldTime = NowTime;
		UE_LOG(LogCW, Warning, TEXT("[StrategyBreaker] 连续 %d 次网络/Schema 失败，熔断器开启 (Open 60s)，切换确定性策略兜底。"), ConsecutiveFailures);
	}
}
bool UCWNPCStrategyService::IsCircuitOpenForNewRequests(double NowTime)
{
	if (CircuitState == ECWCircuitBreakerState::Open)
	{
		if ((NowTime - CircuitOpenedWorldTime) >= CWNPCStrategyDetail::CircuitOpenCooldownSeconds)
		{
			CircuitState = ECWCircuitBreakerState::HalfOpen;
			return false;
		}
		return true;
	}
	return false;
}
void UCWNPCStrategyService::EmitTelemetryRecord(
	FName NPCID,
	int32 Epoch,
	int32 ElapsedMs,
	ECWCognitiveGoal Goal,
	FName TargetID,
	ECWCognitiveRejectReason VerdictCode,
	const FString& RawJson,
	const FString& Summary)
{
	FCWCognitiveTelemetryRecord Rec;
	if (BoundSimulation.IsValid() && BoundSimulation->AuthoritativeState)
	{
		Rec.SeqID = BoundSimulation->AuthoritativeState->GetCurrentSeqID();
	}
	Rec.WorldTimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : FPlatformTime::Seconds();
	Rec.NPCID = NPCID;
	Rec.Epoch = Epoch;
	Rec.ElapsedMs = ElapsedMs;
	Rec.Goal = Goal;
	Rec.TargetID = TargetID;
	Rec.VerdictCode = VerdictCode;
	Rec.RawProposalJson = RawJson;
	Rec.Summary = Summary;

	if (TelemetryHistory.Num() >= 64)
	{
		TelemetryHistory.RemoveAt(0);
	}
	TelemetryHistory.Add(Rec);

	if (OnTelemetryUpdated.IsBound())
	{
		OnTelemetryUpdated.Broadcast(Rec);
	}
}

void UCWNPCStrategyService::CancelAllInFlightForLoad()
{
	TArray<FGuid> ReqIds;
	InFlightRequestMeta.GetKeys(ReqIds);
	if (UWorld* World = GetWorld())
	{
		if (UCWSpatialRegistrySubsystem* SpatialReg = World->GetSubsystem<UCWSpatialRegistrySubsystem>())
		{
			for (const auto& Pair : InFlightRequestMeta)
			{
				if (ACWNPCCharacter* NPC = SpatialReg->FindNPCByID(Pair.Value.NPCID))
				{
					if (UCWNPCCognitiveComponent* Cog = NPC->GetCognitiveComponent())
					{
						Cog->bHasInFlightRequest = false;
					}
				}
			}
		}
		if (ACWGameModeBase* GM = World->GetAuthGameMode<ACWGameModeBase>())
		{
			if (GM->SemanticProvider && ReqIds.Num() > 0)
			{
				for (const FGuid& ReqId : ReqIds)
				{
					GM->SemanticProvider->CancelRequest(ReqId);
				}
			}
		}
	}
	InFlightRequestMeta.Empty();
	InFlightDialoguePrebakes.Empty();
	PendingCausalRipples.Empty();
	ProcessedRippleKeys.Empty();
	bCausalRippleFlushScheduled = false;
	LastMilestoneActorNPCID = NAME_None;
	bSuppressEventReentrancy = false;
}
