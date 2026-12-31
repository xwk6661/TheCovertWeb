// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkPhase1Suite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWSaveManager.h"
#include "Core/CWSaveSerializer.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "Dialogue/CWLLMTransportClient.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Simulation/CWWorldStateSerializer.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"

#if !UE_BUILD_SHIPPING

bool FCWBenchmarkPhase1Suite::RunPhase1Suite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport)
{
	if (!Runner)
	{
		return false;
	}

	// P1-01: 传输层 json_schema 动态枚举注入 + 重试策略 + 4并发排队与取消安全
	OutReport.RunCase(TEXT("P1-01_TransportSchemaRetryAndPool"), [Runner](FString& OutDetail) -> bool
	{
		TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
		Props->SetObjectField(
			TEXT("item_id"),
			UCWLLMTransportClient::MakeEnumStringSchema(
				{ TEXT("Item_FeverHerbs"), TEXT("Item_SmuggleLedger"), TEXT("Item_FeverHerbs") },
				TEXT("Allowed real item IDs")));
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));
		Schema->SetObjectField(TEXT("properties"), Props);

		const FString BodyJson = UCWLLMTransportClient::BuildRequestBodyJson(
			TEXT("gemini-3.5-flash-lite"),
			TEXT("https://generativelanguage.googleapis.com/v1beta/openai/chat/completions"),
			TEXT("sys"),
			TEXT("usr"),
			512,
			0.2f,
			false,
			TEXT("cw_micro_tree"),
			Schema,
			true);

		TSharedPtr<FJsonObject> BodyObj;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyJson);
		if (!FJsonSerializer::Deserialize(Reader, BodyObj) || !BodyObj.IsValid())
		{
			OutDetail = TEXT("Failed to parse BuildRequestBodyJson output");
			return false;
		}
		const TSharedPtr<FJsonObject>* RespFmt = nullptr;
		const TSharedPtr<FJsonObject>* JsonSchemaObj = nullptr;
		const TSharedPtr<FJsonObject>* InnerSchema = nullptr;
		const TSharedPtr<FJsonObject>* InnerProps = nullptr;
		const TSharedPtr<FJsonObject>* ItemField = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* EnumArr = nullptr;
		FString FmtType, SchemaName;
		bool bStrict = false;
		if (!BodyObj->TryGetObjectField(TEXT("response_format"), RespFmt) || !RespFmt ||
			!(*RespFmt)->TryGetStringField(TEXT("type"), FmtType) || FmtType != TEXT("json_schema") ||
			!(*RespFmt)->TryGetObjectField(TEXT("json_schema"), JsonSchemaObj) || !JsonSchemaObj ||
			!(*JsonSchemaObj)->TryGetStringField(TEXT("name"), SchemaName) || SchemaName != TEXT("cw_micro_tree") ||
			!(*JsonSchemaObj)->TryGetBoolField(TEXT("strict"), bStrict) || !bStrict ||
			!(*JsonSchemaObj)->TryGetObjectField(TEXT("schema"), InnerSchema) || !InnerSchema ||
			!(*InnerSchema)->TryGetObjectField(TEXT("properties"), InnerProps) || !InnerProps ||
			!(*InnerProps)->TryGetObjectField(TEXT("item_id"), ItemField) || !ItemField ||
			!(*ItemField)->TryGetArrayField(TEXT("enum"), EnumArr) || !EnumArr || EnumArr->Num() != 2)
		{
			OutDetail = TEXT("response_format json_schema dynamic enum verification failed");
			return false;
		}

		// 瞬态 HTTP 重试判定与退避时间校验
		if (!UCWLLMTransportClient::IsRetryableHttpCode(429, true) ||
			!UCWLLMTransportClient::IsRetryableHttpCode(503, true) ||
			!UCWLLMTransportClient::IsRetryableHttpCode(504, true) ||
			!UCWLLMTransportClient::IsRetryableHttpCode(0, false) ||
			UCWLLMTransportClient::IsRetryableHttpCode(400, true) ||
			UCWLLMTransportClient::IsRetryableHttpCode(401, true) ||
			UCWLLMTransportClient::IsRetryableHttpCode(404, true))
		{
			OutDetail = TEXT("IsRetryableHttpCode classification mismatch");
			return false;
		}
		const float RetryAfterDelay = UCWLLMTransportClient::ComputeRetryDelaySeconds(0, TEXT("3"));
		const float ExpDelay0 = UCWLLMTransportClient::ComputeRetryDelaySeconds(0, TEXT(""));
		const float ExpDelay1 = UCWLLMTransportClient::ComputeRetryDelaySeconds(1, TEXT(""));
		if (!FMath::IsNearlyEqual(RetryAfterDelay, 3.0f, 0.01f) || !(ExpDelay1 > ExpDelay0))
		{
			OutDetail = FString::Printf(TEXT("Retry delay invalid: retryAfter=%.2f d0=%.2f d1=%.2f"), RetryAfterDelay, ExpDelay0, ExpDelay1);
			return false;
		}

		// 并发池上限（4）排队 + 取消清理
		UCWLLMTransportClient* Client = NewObject<UCWLLMTransportClient>(Runner);
		Client->ApiEndpoint = TEXT("http://127.0.0.1:1/v1/chat/completions");
		Client->ApiKeyOverride = TEXT("phase1-unit-test-key");
		Client->MaxConcurrentRequests = 4;
		Client->DefaultMaxRetries = 0;

		FCWLLMCompletionOptions Opts;
		Opts.TimeoutSecOverride = 2.0f;
		Opts.MaxRetries = 0;
		TArray<FGuid> ReqIds;
		for (int32 i = 0; i < 6; ++i)
		{
			Opts.Priority = i;
			Opts.TraceTag = FString::Printf(TEXT("P1-POOL-%d"), i);
			ReqIds.Add(Client->SendChatCompletionWithOptionsAsync(
				TEXT("sys"), TEXT("usr"), Opts,
				[](const FGuid&, bool, int32, int32, const FString&) {}));
		}

		const int32 ActiveAfterEnqueue = Client->GetActiveRequestCount();
		const int32 QueuedAfterEnqueue = Client->GetQueuedRequestCount();
		Client->CancelAllRequests();
		const int32 ActiveAfterCancel = Client->GetActiveRequestCount();
		const int32 QueuedAfterCancel = Client->GetQueuedRequestCount();
		const int32 RetriesAfterCancel = Client->GetPendingRetryCount();
		if (ActiveAfterEnqueue > 4 || (ActiveAfterEnqueue + QueuedAfterEnqueue) != 6 ||
			ActiveAfterCancel != 0 || QueuedAfterCancel != 0 || RetriesAfterCancel != 0)
		{
			OutDetail = FString::Printf(
				TEXT("Pool mismatch: active=%d queued=%d afterCancel=(%d,%d,%d)"),
				ActiveAfterEnqueue, QueuedAfterEnqueue, ActiveAfterCancel, QueuedAfterCancel, RetriesAfterCancel);
			return false;
		}

		OutDetail = TEXT("json_schema dynamic enum + 429/503 backoff + 4-slot pool & cancel clean");
		return true;
	});

	// P1-02: 独立 PlayerKnowledge + 时间差目击队列（到期前灭口截断 vs 提交后固化不回滚）
	OutReport.RunCase(TEXT("P1-02_PlayerKnowledgeAndDelayedWitness"), [Runner](FString& OutDetail) -> bool
	{
		UCWWorldState* WS = NewObject<UCWWorldState>(Runner);
		UCWWorldSimulation* Sim = NewObject<UCWWorldSimulation>(Runner);
		Sim->Initialize(WS);

		// 1. 独立玩家认知写入与重复更新保留首次序号
		const TArray<FName> Anchors = { FName(TEXT("NPC_BoatmanBuck")), FName(TEXT("Item_SmuggleLedger")) };
		Sim->UpsertPlayerKnowledge(
			FName(TEXT("Lead.BuckCabinLedger")),
			TEXT("听阿哲说船舱暗箱里藏着私盐清单"),
			ECWBeliefSource::HeardFromNPC,
			FName(TEXT("NPC_DockhandZhe")),
			Anchors,
			ECWPlayerKnowledgeState::Active);

		const FCWPlayerKnowledgeEntry* FirstEntry = WS->FindPlayerKnowledgeEntry(FName(TEXT("Lead.BuckCabinLedger")));
		if (!FirstEntry || !WS->IsPlayerKnowledgeActive(FName(TEXT("Lead.BuckCabinLedger"))) || FirstEntry->FirstAcquiredSeqID <= 0)
		{
			OutDetail = TEXT("Initial UpsertPlayerKnowledge failed");
			return false;
		}
		const int64 FirstSeq = FirstEntry->FirstAcquiredSeqID;

		// 重复刷新不改变 FirstAcquiredSeqID
		Sim->UpsertPlayerKnowledge(
			FName(TEXT("Lead.BuckCabinLedger")),
			TEXT("听阿哲说船舱暗箱里藏着私盐清单（复核）"),
			ECWBeliefSource::HeardFromNPC,
			FName(TEXT("NPC_DockhandZhe")),
			Anchors,
			ECWPlayerKnowledgeState::Active);
		Sim->SetPlayerKnowledgeState(FName(TEXT("Lead.BuckCabinLedger")), ECWPlayerKnowledgeState::Resolved);

		const FCWPlayerKnowledgeEntry* UpdatedEntry = WS->FindPlayerKnowledgeEntry(FName(TEXT("Lead.BuckCabinLedger")));
		if (!UpdatedEntry ||
			UpdatedEntry->FirstAcquiredSeqID != FirstSeq ||
			UpdatedEntry->LastUpdatedSeqID <= FirstSeq ||
			UpdatedEntry->State != ECWPlayerKnowledgeState::Resolved ||
			WS->IsPlayerKnowledgeActive(FName(TEXT("Lead.BuckCabinLedger"))))
		{
			OutDetail = TEXT("PlayerKnowledge FirstAcquiredSeqID invariance or state transition failed");
			return false;
		}

		// 2. 带目击者名单的事件发射
		const FGameplayTag TagDestroy = FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Destroyed"), false);
		const FCWWorldEvent Evt = Sim->EmitEventWithWitnesses(
			TagDestroy,
			FName(TEXT("Player")),
			FName(TEXT("Item_FeverHerbs")),
			TEXT("{}"),
			ECWEventVisibility::WitnessedMicro,
			{ FName(TEXT("NPC_WitnessA")), FName(TEXT("NPC_WitnessB")) });
		if (Evt.Visibility != ECWEventVisibility::WitnessedMicro || Evt.WitnessNPCIDs.Num() != 2)
		{
			OutDetail = TEXT("EmitEventWithWitnesses failed to record visibility/witnesses");
			return false;
		}

		// 3. 时间差目击传播：WitnessA 在到期前被灭口 -> 报告截断；WitnessB 到期提交 -> 之后灭口绝不回滚
		FCWPendingWitnessReport RepA;
		RepA.WitnessNPCID = FName(TEXT("NPC_WitnessA"));
		RepA.TargetNPCIDs = { FName(TEXT("NPC_Captain")) };
		RepA.EventTag = TagDestroy;
		RepA.EventSeqID = Evt.EventSeqID;
		RepA.EventZoneID = FName(TEXT("Zone_Docks"));
		RepA.InstigatorID = FName(TEXT("Player"));
		RepA.BeliefKey = FName(TEXT("Belief.Witnessed.HerbsBurnedByA"));
		RepA.BeliefValue = TEXT("true");
		RepA.ReadyWorldTime = 100.0;

		FCWPendingWitnessReport RepB;
		RepB.WitnessNPCID = FName(TEXT("NPC_WitnessB"));
		RepB.TargetNPCIDs = { FName(TEXT("NPC_Captain")) };
		RepB.EventTag = TagDestroy;
		RepB.EventSeqID = Evt.EventSeqID;
		RepB.EventZoneID = FName(TEXT("Zone_Docks"));
		RepB.InstigatorID = FName(TEXT("Player"));
		RepB.BeliefKey = FName(TEXT("Belief.Witnessed.HerbsBurnedByB"));
		RepB.BeliefValue = TEXT("true");
		RepB.ReadyWorldTime = 100.0;

		Sim->EnqueuePendingWitnessReport(RepA);
		Sim->EnqueuePendingWitnessReport(RepB);

		// t=80s 未到期：不能提前送达
		if (Sim->FlushDueWitnessReports(80.0, FName(TEXT("Zone_Docks")), true) != 0 ||
			WS->IsNPCBeliefTrue(FName(TEXT("NPC_Captain")), RepA.BeliefKey) ||
			WS->IsNPCBeliefTrue(FName(TEXT("NPC_Captain")), RepB.BeliefKey))
		{
			OutDetail = TEXT("Witness report flushed prematurely before ReadyWorldTime");
			return false;
		}

		// t=90s 灭口 WitnessA -> 自动截断 RepA
		Sim->MarkEntityDead(FName(TEXT("NPC_WitnessA")));

		// t=105s 到期推进：RepA 已被截断，RepB 正式提交给 Captain
		const int32 Committed = Sim->FlushDueWitnessReports(105.0);
		const FCWBeliefEntry* CapBeliefB = WS->FindIsolatedBeliefEntry(FName(TEXT("NPC_Captain")), RepB.BeliefKey);
		if (Committed != 1 ||
			WS->IsNPCBeliefTrue(FName(TEXT("NPC_Captain")), RepA.BeliefKey) ||
			!CapBeliefB || CapBeliefB->Source != ECWBeliefSource::HeardFromNPC ||
			CapBeliefB->SourceActorID != FName(TEXT("NPC_WitnessB")))
		{
			OutDetail = TEXT("Delayed witness report commit/cutoff semantics mismatch");
			return false;
		}

		// 正式提交后再击杀 WitnessB -> Captain 既得认知绝不回滚
		Sim->MarkEntityDead(FName(TEXT("NPC_WitnessB")));
		if (!WS->IsNPCBeliefTrue(FName(TEXT("NPC_Captain")), RepB.BeliefKey))
		{
			OutDetail = TEXT("Killing witness after commit improperly erased committed belief");
			return false;
		}

		OutDetail = TEXT("PlayerKnowledge invariance + pre-commit cutoff + post-commit permanence verified");
		return true;
	});

	// P1-03: 存读档缺键 Reset 防脏残留 + v3 无损往返 + Payload.DialogueMicroTrees 独立位与回灌顺序
	OutReport.RunCase(TEXT("P1-03_SaveLoadResetAndMicroTreeSlot"), [Runner](FString& OutDetail) -> bool
	{
		UCWWorldState* WS = NewObject<UCWWorldState>(Runner);
		UCWWorldSimulation* Sim = NewObject<UCWWorldSimulation>(Runner);
		Sim->Initialize(WS);

		// 写入丰富 v3 状态
		Sim->UpsertPlayerKnowledge(
			FName(TEXT("Lead.TestSave")),
			TEXT("码头发现可疑封条"),
			ECWBeliefSource::PhysicalInspection,
			FName(TEXT("Player")),
			{ FName(TEXT("Prop_Crate")) },
			ECWPlayerKnowledgeState::Active);
		FCWPendingWitnessReport Rep;
		Rep.WitnessNPCID = FName(TEXT("NPC_Scout"));
		Rep.TargetNPCIDs = { FName(TEXT("NPC_Boss")) };
		Rep.BeliefKey = FName(TEXT("Belief.ScoutSawPlayer"));
		Rep.BeliefValue = TEXT("true");
		Rep.ReadyWorldTime = 250.0;
		Sim->EnqueuePendingWitnessReport(Rep);
		Sim->SetWorldTruth(FName(TEXT("Truth.DirtyBeforeOldSave")), TEXT("true"));
		Sim->AddBounty(FName(TEXT("Player")), 120);

		// 1. 导出 v3 -> 重置 -> 导入 -> 无损验证
		FString V3Json;
		if (!Sim->ExportDeltaSave(V3Json) || V3Json.IsEmpty())
		{
			OutDetail = TEXT("ExportDeltaSave v3 failed");
			return false;
		}
		Sim->ResetWorldState();
		if (!Sim->ImportDeltaSave(V3Json))
		{
			OutDetail = TEXT("ImportDeltaSave v3 failed");
			return false;
		}
		if (!WS->HasPlayerKnowledge(FName(TEXT("Lead.TestSave"))) ||
			WS->GetPendingWitnessReports().Num() != 1 ||
			WS->GetBounty(FName(TEXT("Player"))) != 120)
		{
			OutDetail = TEXT("v3 round-trip lost PlayerKnowledge or PendingWitnessReports");
			return false;
		}

		// 2. 模拟读取缺键旧 v2 存档（不含 PlayerKnowledge / PendingWitnessReports / BountyLedger / WorldTruth）
		const FString LegacyMinimalJson = TEXT("{\"SchemaVersion\":2,\"SaveGameSeed\":\"999\",\"NextEventSeqID\":\"5\",\"Containers\":{}}");
		if (!Sim->ImportDeltaSave(LegacyMinimalJson))
		{
			OutDetail = TEXT("ImportDeltaSave legacy v2 JSON failed");
			return false;
		}
		if (WS->HasPlayerKnowledge(FName(TEXT("Lead.TestSave"))) ||
			WS->GetPendingWitnessReports().Num() != 0 ||
			WS->GetBounty(FName(TEXT("Player"))) != 0 ||
			WS->IsWorldTruthTrue(FName(TEXT("Truth.DirtyBeforeOldSave"))))
		{
			OutDetail = TEXT("Missing keys in legacy save leaked stale in-memory state!");
			return false;
		}

		// 3. 验证实际黑河场景下 SaveGame/LoadGame 的 Payload.DialogueMicroTrees 不平铺至根节点且在 ResetRuntimeStateForLoad 之后回灌
		FCWContentPackTestHarness H;
		if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
		{
			OutDetail = TEXT("Failed to setup BlackRiverTrade pack for SaveSerializer micro-tree test");
			return false;
		}
		ACWNPCCharacter* TestNPC = H.FindNPC(FName(TEXT("NPC_HerbalistSera")));
		UCWSaveManager* SaveMgr = Runner->GetSaveManager();
		if (!TestNPC || !TestNPC->GetCognitiveComponent() || !SaveMgr)
		{
			OutDetail = TEXT("Missing TestNPC/CognitiveComponent/SaveManager");
			return false;
		}
		const FString ExpectedTreeJson = TEXT("{\"opening\":\"测试开场白\",\"nodes\":[{\"id\":\"n1\",\"kind\":\"ask\"}]}");
		TestNPC->GetCognitiveComponent()->SetSerializedMicroTreeJson(ExpectedTreeJson);

		const FString SlotName = TEXT("Phase1_MicroTree_TestSlot");
		if (!UCWSaveSerializer::SaveGame(SaveMgr, SlotName, ECWSaveSlotType::Manual, TEXT("Phase1Test")))
		{
			OutDetail = TEXT("CWSaveSerializer::SaveGame failed");
			return false;
		}

		// 检查磁盘 JSON：DialogueMicroTrees 位于 Payload 下，绝不平铺在 Root 顶层或 WorldDelta 内
		FString DiskJson;
		const FString SavePath = SaveMgr->GetSaveFilePath(SlotName);
		if (!FFileHelper::LoadFileToString(DiskJson, *SavePath))
		{
			OutDetail = TEXT("Failed to read saved test slot from disk");
			return false;
		}
		TSharedPtr<FJsonObject> RootObj;
		TSharedRef<TJsonReader<>> DiskReader = TJsonReaderFactory<>::Create(DiskJson);
		if (!FJsonSerializer::Deserialize(DiskReader, RootObj) || !RootObj.IsValid())
		{
			OutDetail = TEXT("Failed to deserialize saved test slot JSON");
			return false;
		}
		if (RootObj->HasField(TEXT("DialogueMicroTrees")))
		{
			OutDetail = TEXT("DialogueMicroTrees leaked onto RootObject (double-bloat bug)!");
			return false;
		}
		const TSharedPtr<FJsonObject>* PayloadObj = nullptr;
		const TSharedPtr<FJsonObject>* WorldDeltaObj = nullptr;
		const TSharedPtr<FJsonObject>* MicroTreesObj = nullptr;
		if (!RootObj->TryGetObjectField(TEXT("Payload"), PayloadObj) || !PayloadObj ||
			!(*PayloadObj)->TryGetObjectField(TEXT("WorldDelta"), WorldDeltaObj) || !WorldDeltaObj ||
			(*WorldDeltaObj)->HasField(TEXT("DialogueMicroTrees")) ||
			!(*PayloadObj)->TryGetObjectField(TEXT("DialogueMicroTrees"), MicroTreesObj) || !MicroTreesObj ||
			!(*MicroTreesObj)->HasField(TEXT("NPC_HerbalistSera")))
		{
			OutDetail = TEXT("Payload.DialogueMicroTrees structure mismatch");
			return false;
		}

		// 先污染内存，再 LoadGame，验证在 ResetRuntimeStateForLoad() 之后正确回灌
		TestNPC->GetCognitiveComponent()->SetSerializedMicroTreeJson(TEXT("{\"stale\":true}"));
		if (!UCWSaveSerializer::LoadGame(SaveMgr, SlotName))
		{
			OutDetail = TEXT("CWSaveSerializer::LoadGame failed");
			return false;
		}
		const FString RestoredJson = TestNPC->GetCognitiveComponent()->GetSerializedMicroTreeJson();
		if (!RestoredJson.Contains(TEXT("测试开场白")) || RestoredJson.Contains(TEXT("stale")))
		{
			OutDetail = FString::Printf(TEXT("Restored micro-tree mismatch: %s"), *RestoredJson);
			return false;
		}

		// 清理临时测试存档文件
		IFileManager::Get().Delete(*SavePath, false, true, true);
		IFileManager::Get().Delete(*(SavePath + TEXT(".bak")), false, true, true);

		OutDetail = TEXT("Missing-key Reset + v3 round-trip + Payload.DialogueMicroTrees non-bloating save/load verified");
		return true;
	});

	return OutReport.AllPassed();
}

#endif // !UE_BUILD_SHIPPING
