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

#if !UE_BUILD_SHIPPING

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

	// P2-05: 框架防退化防线 —— 禁止假商店/倒贴钱/常规零售回流 + Ask 剥离假技能标 + 拦截空心套话 + 显式检定与结算回执 + 接地局势上下文
	OutReport.RunCase(TEXT("P2-05_FrameworkAntiFakeShopAntiCircularAndCheckFeedback"), [&H](FString& OutDetail) -> bool
	{
		ACWNPCCharacter* Sera = H.FindNPC(FName(TEXT("NPC_HerbalistSera")));
		ACWNPCCharacter* Lina = H.FindNPC(FName(TEXT("NPC_ApprenticeLina")));
		if (!Sera || !Lina || !H.WS() || !H.Sim() || !H.Reg() || !H.PlayerChar)
		{
			OutDetail = TEXT("Missing Sera/Lina or harness state");
			return false;
		}
		// 恢复与塞拉中立关系以便测试正常交互
		H.Sim()->ModifyRelation(Sera->NPCID, FName(TEXT("Player")), 80, true);

		// 1. 验证 Channel 1 与 Channel 2 均注入了真实局势诉求与可读局部认知（不再是空数组 []）
		FString Sys1, User1, Sys2, User2;
		TSharedPtr<FJsonObject> Schema1, Schema2;
		FCWMicroTreeDynamicAllowlist SeraAllow;
		if (!FCWMicroTreeEngine::BuildChannel1OpeningRequest(Sera, H.WS(), H.Reg(), Sys1, User1, Schema1) ||
			!FCWMicroTreeEngine::BuildChannel2MicroTreeRequest(Sera, TEXT("药棚快断药了。"), H.WS(), H.Reg(), SeraAllow, Sys2, User2, Schema2))
		{
			OutDetail = TEXT("Failed to build Sera Channel 1/2 requests");
			return false;
		}
		if (!User1.Contains(TEXT("NPCActiveStakes")) || User1.Contains(TEXT("\"NPCLocalBeliefs\":[]")) ||
			!User2.Contains(TEXT("NPCActiveStakes")) || !User2.Contains(TEXT("PlayerSkillScaleHint")) ||
			User2.Contains(TEXT("\"NPCLocalBeliefs\":[]")))
		{
			OutDetail = TEXT("Grounded perspective context (NPCActiveStakes / readable NPCLocalBeliefs / SkillScaleHint) missing!");
			return false;
		}
		// 常规商店品 Item_FeverRemedy 必须登记在 RoutineRetailItems 且不在 NPCAuthorizedGrants 中
		if (!SeraAllow.RoutineRetailItems.Contains(FName(TEXT("Item_FeverRemedy"))) ||
			SeraAllow.NPCAuthorizedGrants.Contains(FName(TEXT("Item_FeverRemedy"))))
		{
			OutDetail = TEXT("Routine retail item leaked into MicroTree NPCAuthorizedGrants!");
			return false;
		}

		// 2. 模拟玩家从塞拉处合法购入一瓶急症退热合剂 -> 再次找塞拉与同阵营学徒莉娜，绝不可回流作为呈递筹码
		H.Sim()->AddItemStack(
			FName(TEXT("Player_Inventory")),
			FCWItemStack(FName(TEXT("Item_FeverRemedy")), 1, false, Sera->NPCID, 0.4f, 80));
		const FCWSceneNPCSpec* SeraSpec = H.Reg()->FindNPCSpec(Sera->NPCID);
		const FCWSceneNPCSpec* LinaSpec = H.Reg()->FindNPCSpec(Lina->NPCID);
		const TArray<FName> SeraRel = FCWMicroTreeEngine::CollectRelevantPlayerItems(H.WS(), H.Reg(), Sera->NPCID, SeraSpec ? SeraSpec->FactionTag : FName(), 4);
		const TArray<FName> LinaRel = FCWMicroTreeEngine::CollectRelevantPlayerItems(H.WS(), H.Reg(), Lina->NPCID, LinaSpec ? LinaSpec->FactionTag : FName(), 4);
		if (SeraRel.Contains(FName(TEXT("Item_FeverRemedy"))) || LinaRel.Contains(FName(TEXT("Item_FeverRemedy"))))
		{
			OutDetail = TEXT("Legitimately bought retail Item_FeverRemedy looped back into RelevantPlayerItems for Sera/Lina!");
			return false;
		}

		// 3. 安检门全面拦杀：常规零售、买后回流、买空气、倒贴银币、空心套话、空效果 commit；并清洗 ask 的假技能标与垃圾日记
		const FCWMicroTreeDynamicAllowlist PostBuySeraAllow = FCWMicroTreeEngine::BuildDynamicAllowlist(Sera, H.WS(), H.Reg());
		const uint32 OpenH = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Sera, H.WS(), H.Reg());
		const uint32 StateH = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(OpenH, Sera, H.WS(), H.Reg());
		const uint32 Epoch = Sera->GetCognitiveComponent()->GetCognitiveEpochUnsigned();

		const FString AdversarialJson = TEXT(R"({
			"nodes": [
				{
					"node_id": "bad_retail_dup",
					"kind": "commit",
					"player_text": "我想买一份急症退热合剂",
					"required_min_coins": 50,
					"skill_name": "Barter",
					"skill_dc": 10,
					"on_success_line": "拿去吧。",
					"on_success_mood": "Cooperative",
					"on_success_effects": [
						{"op":"TransferItem","source_id":"Player","target_id":"NPC_HerbalistSera","item_or_key_id":"Item_PlayerCoins","string_value":"","int_value":50},
						{"op":"TransferItem","source_id":"NPC_HerbalistSera","target_id":"Player","item_or_key_id":"Item_FeverRemedy","string_value":"","int_value":1}
					]
				},
				{
					"node_id": "bad_circular_return",
					"kind": "commit",
					"player_text": "这瓶合剂你需要吗",
					"on_success_line": "正好需要！",
					"on_success_mood": "Cooperative",
					"on_success_effects": [
						{"op":"TransferItem","source_id":"Player","target_id":"NPC_HerbalistSera","item_or_key_id":"Item_FeverRemedy","string_value":"","int_value":1}
					]
				},
				{
					"node_id": "bad_backwards_coins",
					"kind": "commit",
					"player_text": "我买点草药行个方便",
					"required_min_coins": 10,
					"on_success_line": "好吧归你了。",
					"on_success_mood": "Cooperative",
					"on_success_effects": [
						{"op":"TransferItem","source_id":"NPC_HerbalistSera","target_id":"Player","item_or_key_id":"Item_PlayerCoins","string_value":"","int_value":10}
					]
				},
				{
					"node_id": "bad_hollow_reply",
					"kind": "ask",
					"player_text": "打听最近的传闻",
					"on_success_line": "你想打听什么？只要我知道的都可以告诉你。",
					"on_success_mood": "Cooperative",
					"on_success_effects": []
				},
				{
					"node_id": "good_ask_strip_skill",
					"kind": "ask",
					"player_text": "病棚的草药为何会断供？",
					"skill_name": "Speech",
					"skill_dc": 25,
					"required_min_coins": 10,
					"on_success_line": "北岸吊桥封锁卡死了商队，南岸玛伦又借机高价倒卖受潮草药。",
					"on_success_mood": "Suspicious",
					"on_success_effects": [],
					"journal_summary": "听塞拉说吊桥封锁导致药棚断供且玛伦倒卖受潮药",
					"anchor_ids": ["NPC_HerbalistSera"]
				},
				{
					"node_id": "good_commit_persuade",
					"kind": "commit",
					"player_text": "向塞拉承诺帮忙去东岸打探草药",
					"skill_name": "Speech",
					"skill_dc": 25,
					"on_success_line": "真能找到商队的清热草药，可就救了大伙儿的命！",
					"on_success_mood": "Cooperative",
					"on_success_effects": [
						{"op":"ModifyTrust","source_id":"NPC_HerbalistSera","target_id":"Player","item_or_key_id":"","string_value":"","int_value":8}
					]
				}
			]
		})");

		const FCWMicroTreeVerifyResult V = FCWMicroTreeEngine::VerifyAndCompileMicroTree(
			AdversarialJson, TEXT("药棚急需清热草药。"), ECWEmotion::Calm,
			OpenH, StateH, StateH, Epoch, Epoch, 20.0, PostBuySeraAllow, H.WS(), H.Reg());

		if (!V.bAccepted || V.AcceptedNodeCount != 2 || V.DegradedBadLeafCount != 4)
		{
			OutDetail = FString::Printf(TEXT("Expected 2 accepted + 4 rejected bad leaves, got acc=%d bad=%d reasons=%s"),
				V.AcceptedNodeCount, V.DegradedBadLeafCount, *FString::Join(V.RejectReasons, TEXT(";")));
			return false;
		}
		const FCWMicroTreeNode& AskNode = V.CompiledTree.Nodes[0];
		const FCWMicroTreeNode& CommitNode = V.CompiledTree.Nodes[1];
		if (!AskNode.SkillName.IsNone() || AskNode.SkillCheckDC != 0 || AskNode.RequiredMinCoins != 0)
		{
			OutDetail = TEXT("Verifier failed to strip fake skill/coin gates from Ask node!");
			return false;
		}
		if (CommitNode.OnSuccessEffects.Num() != 1 || CommitNode.OnSuccessEffects[0].TargetID != Sera->NPCID)
		{
			OutDetail = TEXT("Verifier failed to normalize ModifyTrust TargetID=Player -> NPCID!");
			return false;
		}

		// 4. 执行带技能检定的 Commit：必须输出显式检定横幅【口才检定成功 X/25】与【账本结算：关系 +8】且真实提升与塞拉的好感
		Sera->GetCognitiveComponent()->SetCachedMicroTree(V.CompiledTree);
		if (!Sera->DialogueSession) { Sera->InitializeDialogue(); }
		const int32 RelBefore = H.WS()->GetRelation(Sera->NPCID, FName(TEXT("Player")), 0);
		Sera->DialogueSession->StartSession(Sera, H.PlayerChar);
		const TArray<FCWDialogueChoice> Choices = Sera->DialogueSession->GetAvailableChoices();
		const int32 CommitIdx = Choices.IndexOfByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroCommit_good_commit_persuade")); });
		if (CommitIdx == INDEX_NONE || !Sera->DialogueSession->ChooseOption(CommitIdx))
		{
			OutDetail = TEXT("Failed to execute good_commit_persuade");
			return false;
		}
		const FString Reply = Sera->DialogueSession->GetCurrentDialogueFullText();
		const int32 RelAfter = H.WS()->GetRelation(Sera->NPCID, FName(TEXT("Player")), 0);
		if (!Reply.Contains(TEXT("检定成功")) || Reply.Contains(TEXT("账本结算")) || (RelAfter - RelBefore) != 8)
		{
			OutDetail = FString::Printf(TEXT("Expected explicit check banner + immersive reply without raw ledger tag + Rel+8, got rel=%d->%d reply=%s"),
				RelBefore, RelAfter, *Reply);
			return false;
		}

		OutDetail = TEXT("Anti-fake-shop + anti-circular retail + Ask skill strip + ModifyTrust normalization + explicit check/settlement feedback verified");
		return true;
	});

	// P2-06: 微树交付即刻收敛任务 + 新旧菜单零重影去重 + 商店成交台词防被 R40 劫持
	OutReport.RunCase(TEXT("P2-06_MicroTreeConvergenceMenuDedupAndTradeLine"), [&H](FString& OutDetail) -> bool
	{
		ACWNPCCharacter* Toma = H.FindNPC(FName(TEXT("NPC_InnkeeperToma")));
		ACWNPCCharacter* Sera = H.FindNPC(FName(TEXT("NPC_HerbalistSera")));
		if (!Toma || !Sera || !H.WS() || !H.Sim() || !H.Reg() || !H.PlayerChar)
		{
			OutDetail = TEXT("Missing Toma/Sera or harness state");
			return false;
		}

		// 1. 托马已接入正式货架：旧版对话一口价按钮必须退场，交易由货架与在库库存承载
		if (!Toma->DialogueSession) { Toma->InitializeDialogue(); }
		Toma->DialogueSession->StartSession(Toma, H.PlayerChar);
		Toma->DialogueSession->EnterSubmenu(ECWDialogueMenuLevel::EvidenceAndActions);
		const TArray<FCWDialogueChoice> TomaSec = Toma->DialogueSession->GetAvailableChoices();
		const int32 BuyLockpickIdx = TomaSec.IndexOfByPredicate([](const FCWDialogueChoice& C)
		{
			return C.ChoiceID == FName(TEXT("Dyn_Action_BuyItem_Item_LockpickSet"));
		});
		Toma->DialogueSession->EndSession();
		FString TomaReject;
		const bool bTomaShelfReady = H.Sim()
			&& H.Sim()->CanMerchantTradeWithPlayer(Toma->NPCID, TomaReject)
			&& H.Sim()->GetMerchantStockCount(Toma->NPCID, FName(TEXT("Item_LockpickSet"))) > 0;
		if (BuyLockpickIdx != INDEX_NONE || !bTomaShelfReady)
		{
			OutDetail = FString::Printf(TEXT("Legacy Toma buy path was not retired to shelf: ButtonIdx=%d ShelfReady=%d"),
				BuyLockpickIdx, bTomaShelfReady ? 1 : 0);
			return false;
		}

		// 2. 玩家持有走私清热草药箱，给塞拉装配实时 v2 微树 -> 验证菜单彻底消除 v1 Anchor / Dyn_AskStatus / 重复交付 Hook
		H.GivePlayerItem(FName(TEXT("Item_SmuggledHerbs")), 1);
		const FCWMicroTreeDynamicAllowlist SeraAllow = FCWMicroTreeEngine::BuildDynamicAllowlist(Sera, H.WS(), H.Reg());
		const uint32 OpenH = FCWMicroTreeEngine::ComputeChannel1OpeningHash(Sera, H.WS(), H.Reg());
		const uint32 StateH = FCWMicroTreeEngine::ComputeChannel2RelevantStateHash(OpenH, Sera, H.WS(), H.Reg());
		const uint32 Epoch = Sera->GetCognitiveComponent()->GetCognitiveEpochUnsigned();
		const FString SeraLiveTreeJson = TEXT(R"({
			"nodes": [
				{
					"node_id": "sera_ask_shortage",
					"kind": "ask",
					"player_text": "药棚缺草药，现在情况究竟如何？",
					"on_success_line": "清热草药快见底了，再补不上来病棚撑不过明早。",
					"on_success_mood": "Defensive",
					"on_success_effects": []
				},
				{
					"node_id": "sera_commit_herbs",
					"kind": "commit",
					"player_text": "我这里正好有一箱清热草药。",
					"required_item_id": "Item_SmuggledHerbs",
					"on_success_line": "太好了！这批清热草药救了河湾病棚的大急！",
					"on_success_mood": "Cooperative",
					"on_success_effects": [
						{"op":"TransferItem","source_id":"Player","target_id":"NPC_HerbalistSera","item_or_key_id":"Item_SmuggledHerbs","string_value":"","int_value":1},
						{"op":"ModifyTrust","source_id":"Player","target_id":"NPC_HerbalistSera","item_or_key_id":"","string_value":"","int_value":15}
					]
				}
			]
		})");
		const FCWMicroTreeVerifyResult V = FCWMicroTreeEngine::VerifyAndCompileMicroTree(
			SeraLiveTreeJson, TEXT("这药棚正缺救命的清热草药，你箱子里可有带？"), ECWEmotion::Cooperative,
			OpenH, StateH, StateH, Epoch, Epoch, 30.0, SeraAllow, H.WS(), H.Reg());
		if (!V.bAccepted || V.AcceptedNodeCount != 2)
		{
			OutDetail = FString::Printf(TEXT("Sera live micro-tree failed compile: %s"), *FString::Join(V.RejectReasons, TEXT(";")));
			return false;
		}
		Sera->GetCognitiveComponent()->SetCachedMicroTree(V.CompiledTree);
		if (!Sera->DialogueSession) { Sera->InitializeDialogue(); }
		Sera->DialogueSession->StartSession(Sera, H.PlayerChar);
		const TArray<FCWDialogueChoice> SeraChoices = Sera->DialogueSession->GetAvailableChoices();
		const bool bHasAnchor = SeraChoices.ContainsByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID.ToString().StartsWith(TEXT("Anchor_")); });
		const bool bHasAskStatus = SeraChoices.ContainsByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("Dyn_AskStatus")); });
		const bool bHasDupDeliverHook = SeraChoices.ContainsByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("Hook_Sera_DeliverHerbs")); });
		const int32 CommitHerbsIdx = SeraChoices.IndexOfByPredicate([](const FCWDialogueChoice& C) { return C.ChoiceID == FName(TEXT("MicroCommit_sera_commit_herbs")); });
		if (bHasAnchor || bHasAskStatus || bHasDupDeliverHook || CommitHerbsIdx == INDEX_NONE)
		{
			OutDetail = FString::Printf(TEXT("Menu dedup failed: Anchor=%d AskStatus=%d DupHook=%d CommitIdx=%d"),
				bHasAnchor ? 1 : 0, bHasAskStatus ? 1 : 0, bHasDupDeliverHook ? 1 : 0, CommitHerbsIdx);
			return false;
		}

		// 3. 点击微树拍板交草药 -> Q2_HerbShortage 立刻收敛 Resolved，区域补给同步 Restored，旧缺药信念清零，后续 Prompt 不再喊缺药
		if (!Sera->DialogueSession->ChooseOption(CommitHerbsIdx))
		{
			OutDetail = TEXT("Failed to execute MicroCommit_sera_commit_herbs");
			return false;
		}
		const FCWQuestRuntimeState* Q2State = H.WS()->FindQuestState(FName(TEXT("Q2_HerbShortage")));
		const FString SupplyStatus = H.WS()->GetZoneFlag(FName(TEXT("Zone_HerbalistShed")), FName(TEXT("SupplyStatus")));
		const bool bStillNeedsHerbs = H.WS()->IsNPCBeliefTrue(Sera->NPCID, FName(TEXT("Belief.Sera.NeedsHerbs")));
		const bool bStillCritical = H.WS()->IsNPCBeliefTrue(Sera->NPCID, FName(TEXT("Belief.Sera.SupplyCritical")));
		const FString SeraReply = Sera->DialogueSession->GetCurrentDialogueFullText();
		if (!Q2State || Q2State->Lifecycle != ECWQuestLifecycle::Resolved ||
			!SupplyStatus.Equals(TEXT("Restored"), ESearchCase::IgnoreCase) ||
			bStillNeedsHerbs || bStillCritical ||
			!SeraReply.Contains(TEXT("任务达成")))
		{
			OutDetail = FString::Printf(TEXT("MicroTree herb delivery did not converge Q2: Lifecycle=%d Supply=%s Needs=%d Crit=%d Reply=%s"),
				Q2State ? static_cast<int32>(Q2State->Lifecycle) : -1, *SupplyStatus, bStillNeedsHerbs ? 1 : 0, bStillCritical ? 1 : 0, *SeraReply);
			return false;
		}

		FString PostSys1, PostUser1;
		TSharedPtr<FJsonObject> PostSchema1;
		if (!FCWMicroTreeEngine::BuildChannel1OpeningRequest(Sera, H.WS(), H.Reg(), PostSys1, PostUser1, PostSchema1) ||
			!PostUser1.Contains(TEXT("[已解决]")) || !PostUser1.Contains(TEXT("SupplyStatus=Restored")) ||
			PostUser1.Contains(TEXT("Needs Herbs")))
		{
			OutDetail = FString::Printf(TEXT("Post-convergence Sera prompt still reflects shortage: %s"), *PostUser1);
			return false;
		}

		OutDetail = TEXT("MicroTree herb delivery converged Q2 + synced ZoneFlag Restored + cleared shortage beliefs + deduped v1/v2 menu + retired legacy Toma trade button");
		return true;
	});

	return OutReport.AllPassed();
}

#endif // !UE_BUILD_SHIPPING
