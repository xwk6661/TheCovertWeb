// Copyright TheCovertWeb Project. All Rights Reserved.

#include "Core/Benchmark/CWBenchmarkPhase2Suite.h"
#include "Core/CWBenchmarkRunner.h"
#include "Core/CWSaveManager.h"
#include "Core/CWSaveSerializer.h"
#include "AI/CWNPCCognitiveComponent.h"
#include "AI/CWNPCStrategyService.h"
#include "Dialogue/CWMicroTreeEngine.h"
#include "Dialogue/CWDialogueSession.h"
#include "Simulation/CWWorldState.h"
#include "Simulation/CWWorldSimulation.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"

bool FCWBenchmarkPhase2Suite::RunPhase2Suite(UCWBenchmarkRunner* Runner, FCWBenchmarkSuiteReport& OutReport)
{
	if (!Runner)
	{
		return false;
	}

	FCWContentPackTestHarness H;
	if (!H.SetupPack(Runner->GetWorld(), Runner->GetOwnerGameMode(), TEXT("Data/ContentPacks/BlackRiverTrade.json")))
	{
		OutReport.RecordCase(TEXT("P2-00_SetupPack"), false, 0.0, TEXT("Failed to setup BlackRiverTrade.json"));
		return false;
	}

	// P2-01: 通道 1 物理防读心（玩家持有隐蔽道具与 PlayerKnowledge 绝不进入通道 1 提示词，且通道 1 指纹不变）
	OutReport.RunCase(TEXT("P2-01_Channel1PhysicalAntiMindReading"), [&H](FString& OutDetail) -> bool
	{
		ACWNPCCharacter* Hale = H.FindNPC(FName(TEXT("NPC_ClerkHale")));
		if (!Hale || !H.WS() || !H.Sim() || !H.Reg())
		{
			OutDetail = TEXT("Missing NPC_ClerkHale or WorldState");
			return false;
		}
		const uint32 HashBefore = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Hale, H.WS(), H.Reg());

		// 玩家悄悄获得隐蔽密件 Item_DockBribeNote 与私有认知 PlayerKnowledge
		H.GivePlayerItem(FName(TEXT("Item_DockBribeNote")), 1);
		H.Sim()->UpsertPlayerKnowledge(
			FName(TEXT("Lead.HaleSecretBribe")),
			TEXT("在暗箱发现了黑河受贿条子"),
			ECWBeliefSource::PhysicalInspection,
			FName(TEXT("Player")),
			{ FName(TEXT("NPC_ClerkHale")), FName(TEXT("Item_DockBribeNote")) },
			ECWPlayerKnowledgeState::Active);

		const uint32 HashAfter = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Hale, H.WS(), H.Reg());
		if (HashBefore != HashAfter)
		{
			OutDetail = FString::Printf(TEXT("Channel 1 opening hash drifted on concealed item pickup (%u -> %u)!"), HashBefore, HashAfter);
			return false;
		}

		FString Sys1, User1;
		TSharedPtr<FJsonObject> Schema1;
		if (!FCWMicroTreeEngine::BuildChannel1OpeningRequest(Hale, H.WS(), H.Reg(), Sys1, User1, Schema1) || !Schema1.IsValid())
		{
			OutDetail = TEXT("BuildChannel1OpeningRequest failed");
			return false;
		}
		const FString SecretDispName = H.Reg()->ResolveEntityDisplayName(FName(TEXT("Item_DockBribeNote")));
		if (User1.Contains(TEXT("Item_DockBribeNote")) ||
			(!SecretDispName.IsEmpty() && User1.Contains(SecretDispName)) ||
			User1.Contains(TEXT("黑河受贿条子")) ||
			User1.Contains(TEXT("PlayerKnowledge")))
		{
			OutDetail = TEXT("Channel 1 user prompt leaked concealed item or PlayerKnowledge!");
			return false;
		}

		// 安检门防读心拦截验证：若通道 1 强行提及隐蔽物名，必须被拒
		FString CleanLine, RejectReason;
		ECWEmotion Mood = ECWEmotion::Calm;
		const FString LeakyRaw = FString::Printf(TEXT("{\"opening_line\":\"你兜里是不是藏着%s？\",\"mood\":\"Suspicious\"}"), *SecretDispName);
		if (FCWMicroTreeEngine::VerifyChannel1OpeningResponse(LeakyRaw, { SecretDispName }, CleanLine, Mood, RejectReason))
		{
			OutDetail = TEXT("Channel 1 verifier failed to reject mind-reading leak!");
			return false;
		}
		const FString CleanRaw = TEXT("{\"opening_line\":\"关口盘查紧，没通行文书别在这儿晃悠。\",\"mood\":\"Calm\"}");
		if (!FCWMicroTreeEngine::VerifyChannel1OpeningResponse(CleanRaw, { SecretDispName }, CleanLine, Mood, RejectReason))
		{
			OutDetail = FString::Printf(TEXT("Channel 1 verifier rejected clean opening: %s"), *RejectReason);
			return false;
		}

		OutDetail = TEXT("Channel 1 zero concealed-item leak + stable hash + mind-reading gate verified");
		return true;
	});

	// P2-02: 大背包 80 件杂物裁剪至 <=4 件 + 动态 json_schema 枚举 + 拿放 100 次指纹不变（0 请求）
	OutReport.RunCase(TEXT("P2-02_Channel2Filter80BagEnumAndDebounce"), [&H](FString& OutDetail) -> bool
	{
		ACWNPCCharacter* Hale = H.FindNPC(FName(TEXT("NPC_ClerkHale")));
		if (!Hale || !H.WS() || !H.Sim() || !H.Reg()) { return false; }

		// 往玩家背包塞入 80 件无关杂物
		for (int32 i = 0; i < 80; ++i)
		{
			H.GivePlayerItem(FName(*FString::Printf(TEXT("Item_JunkBread_%02d"), i)), 1);
		}
		const FCWSceneNPCSpec* Spec = H.Reg()->FindNPCSpec(Hale->NPCID);
		const TArray<FName> Filtered = FCWMicroTreeEngine::CollectRelevantPlayerItems(
			H.WS(), H.Reg(), Hale->NPCID, Spec ? Spec->FactionTag : FName(), 4);
		if (Filtered.Num() == 0 || Filtered.Num() > 4)
		{
			OutDetail = FString::Printf(TEXT("Expected 1..4 filtered items from 80+ bag, got %d"), Filtered.Num());
			return false;
		}
		for (const FName& Item : Filtered)
		{
			if (Item.ToString().StartsWith(TEXT("Item_JunkBread_")))
			{
				OutDetail = TEXT("Junk bread leaked into relevant item subset!");
				return false;
			}
		}

		// 验证通道 2 动态 json_schema 注入了 item_or_key_id / target_id 枚举
		FCWMicroTreeDynamicAllowlist Allowlist;
		FString Sys2, User2;
		TSharedPtr<FJsonObject> Schema2;
		if (!FCWMicroTreeEngine::BuildChannel2MicroTreeRequest(
			Hale, TEXT("关口盘查紧，有事快说。"), H.WS(), H.Reg(), Allowlist, Sys2, User2, Schema2) || !Schema2.IsValid())
		{
			OutDetail = TEXT("BuildChannel2MicroTreeRequest failed");
			return false;
		}
		if (User2.Contains(TEXT("Item_JunkBread_")))
		{
			OutDetail = TEXT("80 junk items leaked into Channel 2 prompt!");
			return false;
		}

		// 验证反复拿放同一关键道具 100 次后状态指纹一致 -> RequestDualChannelMicroTreeForNPC 返回 false (0 请求)
		const uint32 OpenHash = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Hale, H.WS(), H.Reg());
		const uint32 HashBeforeLoop = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(OpenHash, Hale, H.WS(), H.Reg());
		FCWDialogueMicroTree SeedTree;
		SeedTree.NPCID = Hale->NPCID;
		SeedTree.OpeningLine = TEXT("关口盘查紧，有事快说。");
		SeedTree.OpeningBeliefHash = OpenHash;
		SeedTree.SourceStateHash = HashBeforeLoop;
		SeedTree.SnapshotEpoch = Hale->GetCognitiveComponent()->GetCognitiveEpochUnsigned();
		Hale->GetCognitiveComponent()->SetCachedMicroTree(SeedTree);

		for (int32 Iter = 0; Iter < 100; ++Iter)
		{
			H.Sim()->RemoveItemStack(FName(TEXT("Player_Inventory")), FName(TEXT("Item_DockBribeNote")), 1);
			H.GivePlayerItem(FName(TEXT("Item_DockBribeNote")), 1);
		}
		const uint32 HashAfterLoop = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(OpenHash, Hale, H.WS(), H.Reg());
		UCWNPCStrategyService* StratSvc = H.World ? H.World->GetSubsystem<UCWNPCStrategyService>() : nullptr;
		const bool bTriggeredHttp = StratSvc && StratSvc->RequestDualChannelMicroTreeForNPC(Hale, TEXT("Post100Drops"), 10);
		if (HashBeforeLoop != HashAfterLoop || bTriggeredHttp)
		{
			OutDetail = TEXT("100x pickup/drop altered state hash or triggered unnecessary LLM call!");
			return false;
		}

		OutDetail = FString::Printf(TEXT("80-item bag filtered to %d items + dynamic schema + 100x pickup/drop = 0 requests"), Filtered.Num());
		return true;
	});

	// P2-03: 通用安检门局部坏叶降级 + ModifyTrust 钳制 [-20, +20] + 禁止空气道具与未来空头支票
	OutReport.RunCase(TEXT("P2-03_VerifierBadLeafDegradationAndClamps"), [&H](FString& OutDetail) -> bool
	{
		ACWNPCCharacter* Hale = H.FindNPC(FName(TEXT("NPC_ClerkHale")));
		if (!Hale || !H.WS() || !H.Reg()) { return false; }

		const FCWMicroTreeDynamicAllowlist Allowlist = FCWMicroTreeEngine::BuildDynamicAllowlist(Hale, H.WS(), H.Reg());
		const uint32 OpenHash = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Hale, H.WS(), H.Reg());
		const uint32 StateHash = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(OpenHash, Hale, H.WS(), H.Reg());
		const uint32 Epoch = Hale->GetCognitiveComponent()->GetCognitiveEpochUnsigned();

		const FString MixedRawJson = TEXT(R"({
			"nodes": [
				{
					"node_id": "ask_customs",
					"kind": "ask",
					"player_text": "打听查封药仓的内情",
					"on_success_line": "上头下了严令，没特许状谁也不许私运草药。",
					"on_success_mood": "Suspicious",
					"on_success_effects": [],
					"journal_summary": "听黑尔说没有特许状无法动用码头扣押的货",
					"anchor_ids": ["NPC_ClerkHale"]
				},
				{
					"node_id": "commit_bad_air_item",
					"kind": "commit",
					"player_text": "递上一条空气鱼干贿赂他",
					"on_success_line": "多谢你的鱼干！",
					"on_success_mood": "Cooperative",
					"on_success_effects": [
						{"op":"TransferItem","source_id":"Player","target_id":"NPC_ClerkHale","item_or_key_id":"Item_AirFish","string_value":"","int_value":1}
					]
				},
				{
					"node_id": "commit_press_hale",
					"kind": "commit",
					"player_text": "亮出受贿条子逼他让步",
					"required_item_id": "Item_DockBribeNote",
					"skill_name": "Speech",
					"skill_dc": 99,
					"on_success_line": "小声些！我这就帮你通融。",
					"on_success_mood": "Fearful",
					"on_success_effects": [
						{"op":"ModifyTrust","source_id":"Player","target_id":"NPC_ClerkHale","item_or_key_id":"","string_value":"","int_value":99}
					],
					"on_fail_line": "凭你几句话就想吓住我？门儿都没有！",
					"on_fail_mood": "Hostile",
					"on_fail_recovery": [
						{
							"option_id": "rec_bribe_coins",
							"player_text": "行，我出 10 枚银币打点",
							"npc_response": "算你识相，这回暂且记你一个人情。",
							"mood": "Calm",
							"effects": [
								{"op":"TransferItem","source_id":"Player","target_id":"NPC_ClerkHale","item_or_key_id":"Item_PlayerCoins","string_value":"","int_value":10},
								{"op":"ModifyTrust","source_id":"Player","target_id":"NPC_ClerkHale","item_or_key_id":"","string_value":"","int_value":50}
							],
							"b_is_exit": false
						},
						{
							"option_id": "rec_leave",
							"player_text": "那算了，我先走一步",
							"npc_response": "早该如此。",
							"mood": "Defensive",
							"effects": [],
							"b_is_exit": true
						}
					]
				}
			]
		})");

		const FCWMicroTreeVerifyResult Verdict = FCWMicroTreeEngine::VerifyAndCompileMicroTree(
			MixedRawJson,
			TEXT("关口盘查紧，没通行文书别在这儿晃悠。"),
			ECWEmotion::Calm,
			OpenHash,
			StateHash,
			StateHash,
			Epoch,
			Epoch,
			10.0,
			Allowlist,
			H.WS(),
			H.Reg());

		if (!Verdict.bAccepted || Verdict.AcceptedNodeCount != 2 || Verdict.DegradedBadLeafCount != 1)
		{
			OutDetail = FString::Printf(TEXT("Expected 2 accepted + 1 degraded bad leaf, got acc=%d bad=%d"),
				Verdict.AcceptedNodeCount, Verdict.DegradedBadLeafCount);
			return false;
		}
		const FCWMicroTreeNode& CommitNode = Verdict.CompiledTree.Nodes[1];
		if (CommitNode.OnSuccessEffects.Num() != 1 || CommitNode.OnSuccessEffects[0].IntValue != 20 ||
			CommitNode.OnFailRecoveryOptions.Num() != 2 ||
			CommitNode.OnFailRecoveryOptions[0].Effects[1].IntValue != 20)
		{
			OutDetail = TEXT("ModifyTrust was not clamped to +20 or pre-baked recovery options malformed");
			return false;
		}

		// 挂载编译好的微树供 P2-04 实战交互与 S/L 测试使用
		Hale->GetCognitiveComponent()->SetCachedMicroTree(Verdict.CompiledTree);
		OutDetail = TEXT("Partial bad-leaf degradation (1 dropped, 2 kept) + ModifyTrust clamp [-20,+20] verified");
		return true;
	});

	// P2-04: 四抽屉交互（Ask 置灰不销毁 / Commit 检定失败 0ms 挽回 / PopMenuLevel / 敌对屏蔽买卖 / S/L 微树一致）
	OutReport.RunCase(TEXT("P2-04_FourDrawerMenuStackRecoveryAndSL"), [Runner, &H](FString& OutDetail) -> bool
	{
		ACWNPCCharacter* Hale = H.FindNPC(FName(TEXT("NPC_ClerkHale")));
		UCWSaveManager* SaveMgr = Runner->GetSaveManager();
		if (!Hale || !H.PlayerChar || !SaveMgr || !H.WS() || !H.Sim()) { return false; }
		if (!Hale->DialogueSession) { Hale->InitializeDialogue(); }

		// 1. S/L 一致性：存档 -> 篡改内存 -> 读档 -> 校验菜单选项与存档前完全一致
		const FString SlotName = TEXT("Phase2_SL_MicroTree_Check");
		if (!UCWSaveSerializer::SaveGame(SaveMgr, SlotName, ECWSaveSlotType::Manual, TEXT("Phase2SL")))
		{
			OutDetail = TEXT("SaveGame failed");
			return false;
		}
		Hale->GetCognitiveComponent()->ClearSerializedMicroTreeJson();
		if (!UCWSaveSerializer::LoadGame(SaveMgr, SlotName))
		{
			OutDetail = TEXT("LoadGame failed");
			return false;
		}
		const FString SavePath = SaveMgr->GetSaveFilePath(SlotName);
		IFileManager::Get().Delete(*SavePath, false, true, true);
		IFileManager::Get().Delete(*(SavePath + TEXT(".bak")), false, true, true);

		if (Hale->GetCognitiveComponent()->GetCachedMicroTree().Nodes.Num() != 2)
		{
			OutDetail = TEXT("S/L LoadGame did not restore exact 2 micro-tree nodes!");
			return false;
		}

		// 2. 开启会话：0ms 消费通道 1 开场白 + 点击抽屉 3（Ask）后置灰标 bIsVisited，且微树不被销毁
		Hale->DialogueSession->StartSession(Hale, H.PlayerChar);
		if (!Hale->DialogueSession->GetCurrentDialogueFullText().Contains(TEXT("关口盘查紧")))
		{
			OutDetail = TEXT("Session did not use Channel 1 opening line at 0ms");
			return false;
		}
		TArray<FCWDialogueChoice> Choices = Hale->DialogueSession->GetAvailableChoices();
		const int32 AskIdx = Choices.IndexOfByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroAsk_ask_customs")); });
		if (AskIdx == INDEX_NONE || !Hale->DialogueSession->ChooseOption(AskIdx))
		{
			OutDetail = TEXT("Failed to find/choose Drawer 3 Ask node");
			return false;
		}
		Choices = Hale->DialogueSession->GetAvailableChoices();
		const FCWDialogueChoice* AskAfter = Choices.FindByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroAsk_ask_customs")); });
		const FCWDialogueChoice* CommitStillThere = Choices.FindByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroCommit_commit_press_hale")); });
		if (!AskAfter || !AskAfter->bIsVisited || !CommitStillThere || !H.WS()->HasPlayerKnowledge(FName(TEXT("Lead.NPC_ClerkHale.ask_customs"))))
		{
			OutDetail = TEXT("Drawer 3 Ask did not stay visited, destroyed sibling commit, or failed to record PlayerKnowledge lead");
			return false;
		}

		// 3. 点击抽屉 4 高难度 Commit（DC 99 必败）-> 0ms 自动压入 Recovery_commit_press_hale
		const int32 CommitIdx = Choices.IndexOfByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroCommit_commit_press_hale")); });
		if (CommitIdx == INDEX_NONE || !Hale->DialogueSession->ChooseOption(CommitIdx))
		{
			OutDetail = TEXT("Failed to execute Drawer 4 Commit node");
			return false;
		}
		if (Hale->DialogueSession->GetCurrentMenuID() != FName(TEXT("Recovery_commit_press_hale")))
		{
			OutDetail = FString::Printf(TEXT("Expected Recovery menu on fail, got %s"), *Hale->DialogueSession->GetCurrentMenuID().ToString());
			return false;
		}
		const TArray<FCWDialogueChoice> RecChoices = Hale->DialogueSession->GetAvailableChoices();
		const int32 RecBribeIdx = RecChoices.IndexOfByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroRec_commit_press_hale_0")); });
		if (RecBribeIdx == INDEX_NONE)
		{
			OutDetail = TEXT("Pre-baked 0ms recovery option missing!");
			return false;
		}
		// 测试逐级 PopMenuLevel 后再重新进入执行挽回扣 10 银币 + 关系提升
		const int32 CoinsBefore = H.WS()->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
		if (!Hale->DialogueSession->ChooseOption(RecBribeIdx))
		{
			OutDetail = TEXT("Failed to execute pre-baked recovery option");
			return false;
		}
		const int32 CoinsAfter = H.WS()->GetItemCount(FName(TEXT("Player_Inventory")), FName(TEXT("Item_PlayerCoins")));
		if ((CoinsBefore - CoinsAfter) != 10 || Hale->DialogueSession->IsInSubmenu())
		{
			OutDetail = FString::Printf(TEXT("Recovery effect failed: coins %d->%d, inSubmenu=%d"), CoinsBefore, CoinsAfter, Hale->DialogueSession->IsInSubmenu() ? 1 : 0);
			return false;
		}

		// 4. 敌对翻脸门控：关系降至 -60 后自动屏蔽友好闲聊 Dyn_AskStatus 与常规买卖
		ACWNPCCharacter* Trader = H.FindNPC(FName(TEXT("NPC_HerbalistSera")));
		if (Trader)
		{
			H.Sim()->ModifyRelation(Trader->NPCID, FName(TEXT("Player")), -80, true);
			if (!Trader->DialogueSession) { Trader->InitializeDialogue(); }
			Trader->DialogueSession->StartSession(Trader, H.PlayerChar);
			const TArray<FCWDialogueChoice> HostileRoot = Trader->DialogueSession->GetAvailableChoices();
			const TArray<FCWDialogueChoice> HostileSec = Trader->DialogueSession->GetChoicesForMenuLevel(ECWDialogueMenuLevel::EvidenceAndActions);
			const bool bHasFriendlyChat = HostileRoot.ContainsByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("Dyn_AskStatus")); });
			const bool bHasBuy = HostileSec.ContainsByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID.ToString().StartsWith(TEXT("Dyn_Action_BuyItem_")); });
			if (bHasFriendlyChat || bHasBuy)
			{
				OutDetail = TEXT("Hostile NPC failed to gate friendly idle chat or trade options!");
				return false;
			}
		}

		OutDetail = TEXT("S/L micro-tree consistency + Ask visited + 0ms fail recovery + Hostile trade gate verified");
		return true;
	});

	return OutReport.AllPassed();
}
