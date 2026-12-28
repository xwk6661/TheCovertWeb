"""Adapted contracts for the v10 handoff (trade, dialogue, AI idle, quest hints)."""

from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(rel_path: str) -> str:
    return (ROOT / rel_path).read_text(encoding="utf-8")


def load_pack() -> dict:
    return json.loads(
        (ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8")
    )


def test_starting_coins_and_merchant_roster_cleanup() -> None:
    pack = load_pack()
    assert pack["StartingCoins"] == 120

    npcs = {npc["NPCID"]: npc for npc in pack["NPCs"]}
    assert "ItemOrServiceCoinCost" not in npcs["NPC_ClerkHale"]
    for npc_id in ("NPC_InnkeeperToma", "NPC_HerbalistSera", "NPC_DockBossMaren"):
        assert npcs[npc_id].get("ItemOrServiceCoinCost"), npc_id
    assert npcs["NPC_MerchantOrin"]["ItemOrServiceCoinCost"] == {"Item_CaravanManifest": 40}

    items = {item["ItemID"]: item for item in pack["ItemOntologies"]}
    for item_id in ("Item_SmuggledHerbs", "Item_BlackMarketHerbs"):
        assert items[item_id]["bContraband"] is True
        assert "Concealed" not in items[item_id]["CausalProperties"]


def test_gate_quest_and_faction_data_updates() -> None:
    pack = load_pack()
    props = {prop["PropID"]: prop for prop in pack["Props"]}
    lead = props["Gate_RiverBridge"]["InspectionLead"]
    assert "特许状" in lead and "调解书" in lead

    quests = {quest["QuestID"]: quest for quest in pack["QuestFrames"]}
    failed_hints = quests["Q2_HerbShortage"]["FailedNPCStakeHints"]
    assert {"NPC_HerbalistSera", "NPC_DockBossMaren"} <= set(failed_hints)
    assert all(isinstance(v, str) and v.strip() for v in failed_hints.values())

    hooks = []

    def walk(obj: object) -> None:
        if isinstance(obj, dict):
            if obj.get("HookID") == "Hook_Vance_LawfulMediation":
                hooks.append(obj)
            for value in obj.values():
                walk(value)
        elif isinstance(obj, list):
            for value in obj:
                walk(value)

    walk(pack)
    assert [hook["SkillCheckDC"] for hook in hooks] == [50]

    rules = {rule["RuleID"]: rule for rule in pack["InteractionRules"]}
    for rule_id in ("Rule_Vance_ExposeHale", "Rule_Vance_ExposeHaleSeal"):
        assert any(
            effect.get("EffectType") == "ModifyFactionReputation"
            and effect.get("TargetID") == "Faction.RiverGuild"
            and effect.get("IntValue") == -15
            for effect in rules[rule_id]["Effects"]
        ), rule_id


def test_failed_stake_hints_are_parsed_and_resolved_by_engine() -> None:
    types_h = read("Source/TheCovertWeb/Public/Core/CWContentPackTypes.h")
    parser_cpp = read("Source/TheCovertWeb/Private/Core/Scene/CWSceneDefinitionDataAsset.cpp")
    helper_h = read("Source/TheCovertWeb/Public/Dialogue/CWDialogueHandoffHelper.h")
    validator_py = read("Scripts/audit/validate_content_packs.py")

    assert "TMap<FName, FString> FailedNPCStakeHints;" in types_h
    assert 'TryGetObjectField(TEXT("FailedNPCStakeHints")' in parser_cpp
    assert "Q.FailedNPCStakeHints.Add" in parser_cpp
    assert "QSpec.FailedNPCStakeHints.Find(NPCID)" in helper_h
    assert "QSpec.FailedNPCStakeHints.Find(FactionTag)" in helper_h
    assert helper_h.index("QSpec.FailedNPCStakeHints.Find(NPCID)") < helper_h.index("已告吹或失效")
    assert '"FailedNPCStakeHints"' in validator_py
    assert '{path}.FailedNPCStakeHints.{key}' in validator_py


def test_stationary_npc_idle_switch_keeps_combat_and_flee() -> None:
    settings_h = read("Source/TheCovertWeb/Public/Core/CWProjectSettings.h")
    default_ini = read("Config/DefaultGame.ini")
    ai_cpp = read("Source/TheCovertWeb/Private/AI/CWAIController.cpp")
    knowledge_cpp = read("Source/TheCovertWeb/Private/AI/CWKnowledgePropagationSubsystem.cpp")

    assert "bool bEnableStationaryNPCIdle = true;" in settings_h
    assert "bEnableStationaryNPCIdle=True" in default_ini

    assert '#include "Core/CWProjectSettings.h"' in ai_cpp
    assert "bEnableStationaryNPCIdle" in ai_cpp
    assert "CurrentDestination = NPC->InitialSpawnLocation;" in ai_cpp
    assert "CurrentPackage.PackageType == ECWAIPackageType::Combat" in ai_cpp
    assert "CurrentPackage.PackageType == ECWAIPackageType::Flee" in ai_cpp
    assert "NPC->IsCombatActive()" in ai_cpp

    assert '#include "Core/CWProjectSettings.h"' in knowledge_cpp
    assert 'TagStr.StartsWith(TEXT("Act.Combat.Death"))' in knowledge_cpp
    assert "DelayedRep.EventZoneID = ZSpec.ZoneID;" in knowledge_cpp
    assert "if (!bStationaryIdle)" in knowledge_cpp
    assert knowledge_cpp.index("if (!bStationaryIdle)") < knowledge_cpp.index("EnqueueDynamicPackage(ReportPkg)")


def test_barter_thresholds_contraband_fence_and_legacy_trade_guards() -> None:
    barter_cpp = read("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp")
    choices_cpp = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    actions_cpp = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")
    internal_h = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.h")

    assert "Reg->IsRelationHostileForNPC(MerchantNPCID, Relation)" in barter_cpp
    assert "-55" not in barter_cpp
    assert "ItemSpec->Rarity == ECWItemRarity::KeyItem && !(bIsFence && bIsContraband)" in barter_cpp
    assert "(bHasShopkeeperRole && (bHasCatalog || bHasTradableStock))" in barter_cpp
    assert "(bIsFence && (bHasCatalog || bHasTradableStock))" in barter_cpp

    assert '#include "Simulation/CWWorldSimulation.h"' in choices_cpp
    assert "!bHasBarterShop" in choices_cpp
    assert "&& !CWDialogueHelper::IsPlayerWanted(WS)" in choices_cpp
    assert choices_cpp.count("CWDialogueHelper::IsHostileLocked(WS, Reg, NPC)") == 4
    assert "CanMerchantTradeWithPlayer(NPC->NPCID, BarterRejectReason)" in actions_cpp

    assert "inline bool IsHostileLocked(" in internal_h
    assert "Reg->IsRelationHostileForNPC(NPC->NPCID, RelScore)" in internal_h


def test_bounty_confiscates_stolen_goods_and_requires_authority() -> None:
    internal_h = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.h")
    assert "Stack.bIsStolen && Stack.ItemID != FName(TEXT(\"Item_PlayerCoins\"))" in internal_h
    assert "RemoveItemStack(FName(TEXT(\"Player_Inventory\")), Pair.Key, Pair.Value, /*bStolenOnly=*/true)" in internal_h
    assert internal_h.count("IsNPCAuthorityRole(Reg, NPC->RoleTags)") >= 2
    assert "已正式撤销" in internal_h


def test_failed_skill_check_consumes_node_before_recovery_menu() -> None:
    micro_cpp = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_MicroTree.cpp")
    failed_branch = micro_cpp.index("// 检定失败分支")
    consume_at = micro_cpp.index("Cog->MarkMicroTreeNodeConsumed(NodeCopy.NodeID);", failed_branch)
    choices_at = micro_cpp.index("ChoicesTaken.Add(Choice.ChoiceID);", failed_branch)
    recovery_at = micro_cpp.index("PushMenuLevel(FName(*FString::Printf(TEXT(\"Recovery_%s\")", failed_branch)
    assert consume_at < recovery_at
    assert choices_at < recovery_at


def test_microtree_coin_cap_channel1_grounding_and_recovery_validation() -> None:
    src = read("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")

    assert "DeliveredQty = FMath::Min(Qty, PocketCount);" in src
    assert "对方手头银币不足，拿不出这笔钱。" in src
    assert "FString::Printf(TEXT(\"获得 %d 银币\"), DeliveredQty)" in src

    assert "const bool bIsContraband = HSpec && HSpec->bContraband;" in src
    assert "if (!H.bConcealed && !bIsContraband && !H.bSpeakerIsAdverseToHandoff)" in src
    assert "ContainsHollowMetaReply(Line)" in src
    assert "channel1_hollow_meta_reply" in src

    assert "bool bInvalidReqItem = false;" in src
    assert "if (bInvalidReqItem ||" in src
    assert "(RecOpt.Effects.Num() > 0 || RecOpt.RequiredMinCoins > 0)" in src

    for phrase in ("三更天去", "三更来找我", "下回请你", "下月发饷", "一并结清", "下令拿办", "今晚换防"):
        assert phrase in src
    for phrase in ("尽管跟我讲", "尽管说出来"):
        assert phrase in src
    assert 'TEXT("有话直说")' not in src
    assert 'TEXT("不妨直说")' not in src
