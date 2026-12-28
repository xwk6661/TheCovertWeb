"""Adapted contracts for the v11 handoff (runtime simulation fixes)."""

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


def find_hooks(obj: object, hook_id: str) -> list[dict]:
    hooks: list[dict] = []

    def walk(value: object) -> None:
        if isinstance(value, dict):
            if value.get("HookID") == hook_id:
                hooks.append(value)
            for child in value.values():
                walk(child)
        elif isinstance(value, list):
            for child in value:
                walk(child)

    walk(obj)
    return hooks


def test_starting_coins_cover_maren_shelf_and_mediation_requires_real_speech() -> None:
    pack = load_pack()
    assert pack["StartingCoins"] == 120
    assert [hook["SkillCheckDC"] for hook in find_hooks(pack, "Hook_Vance_LawfulMediation")] == [50]

    benchmark = read("Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkBlackRiverSuite.cpp")
    assert "Coins == 120" in benchmark
    assert "120 银币" in read("README.md")

    npcs = {npc["NPCID"]: npc for npc in pack["NPCs"]}
    maren_costs = npcs["NPC_DockBossMaren"]["ItemOrServiceCoinCost"]
    buy_mult = max(0.85, min(1.55, 1.30 - 34 * 0.004))
    assert sum(round(value * buy_mult) for value in maren_costs.values()) == 117


def test_expose_hale_faction_effects_resolve_through_target_id() -> None:
    rules = {rule["RuleID"]: rule for rule in load_pack()["InteractionRules"]}
    for rule_id in ("Rule_Vance_ExposeHale", "Rule_Vance_ExposeHaleSeal"):
        effects = [
            effect
            for effect in rules[rule_id]["Effects"]
            if effect["EffectType"] == "ModifyFactionReputation"
        ]
        assert len(effects) == 1
        effect = effects[0]
        assert effect.get("TargetID") == "Faction.RiverGuild"
        assert effect.get("IntValue") == -15
        assert "KeyOrItemID" not in effect

    service = read("Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp")
    assert "const FName FactionID = !KeyOrItem.IsNone() ? KeyOrItem : (!Target.IsNone() ? Target : DefaultFactionID);" in service


def test_death_event_propagation_and_contraband_concealment() -> None:
    pack = load_pack()
    assert "Act.Combat.Death" in pack["PropagatableEventTags"]
    registry = read("Source/TheCovertWeb/Private/Simulation/CWContentRegistrySubsystem.cpp")
    assert 'TagStr.StartsWith(TEXT("Act.Combat.Death"))' in registry

    helper = read("Source/TheCovertWeb/Public/Dialogue/CWDialogueHandoffHelper.h")
    assert 'return Spec->bContraband || Spec->CausalProperties.Contains(FName(TEXT("Concealed")));' in helper
    items = {item["ItemID"]: item for item in pack["ItemOntologies"]}
    for item_id in ("Item_SmuggledHerbs", "Item_BlackMarketHerbs"):
        assert items[item_id]["bContraband"] is True
        assert "Concealed" not in items[item_id]["CausalProperties"]

    session = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    choices = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    micro_tree = read("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    benchmark = read("Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkBlackRiverSuite.cpp")
    assert "!Handoff.bConcealed" in session
    assert "!Handoff.bConcealed" in choices
    assert "CWDialogueHelper::IsConcealedItem(Reg, ItemID)" in micro_tree
    assert "bConcealedHandoffSilent" in benchmark


def test_hostility_thresholds_are_uniform_across_greeting_choices_and_trade() -> None:
    internal = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.h")
    session = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    assembler = read("Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp")
    choices = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    barter = read("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp")

    assert "return RelScore < (bIsOutlaw ? -75 : -50) || NPC->IsCombatActive();" in internal
    assert "CWDialogueHelper::IsHostileLocked(GM->WorldState, UCWContentRegistrySubsystem::Get(NPC), NPC)" in session
    assert "const int32 HostileThreshold = bIsOutlawSpeaker ? -75 : -50;" in assembler
    assert "RelationScore < HostileThreshold" in assembler
    assert "const int32 MinAllowedRelation = bIsFence ? -75 : -50;" in barter

    assert choices.count("CWDialogueHelper::IsHostileLocked(WS, Reg, NPC)") == 4
    assert "if (!bHostileLocked && !bUseTopicDirectory && QuestWeb && WS)" in choices
    assert "if (!bHostileLocked && Caps.Contains(ECWNPCCapability::EnforceLaw)" in choices
    assert "if (!bHostileLocked && Caps.Contains(ECWNPCCapability::HostileRival)" in choices

    npcs = {npc["NPCID"]: npc for npc in load_pack()["NPCs"]}
    outlaw_roles = {"Role.Outlaw", "Role.Fence", "Role.Smuggler"}

    def threshold_for(npc_id: str) -> int:
        return -75 if outlaw_roles & set(npcs[npc_id].get("RoleTags", [])) else -50

    assert threshold_for("NPC_CaptainVance") == -50
    assert threshold_for("NPC_HerbalistSera") == -50
    assert threshold_for("NPC_DockBossMaren") == -75
    assert threshold_for("NPC_SmugglerRolf") == -75


def test_barter_merchants_never_fall_back_to_legacy_buy_buttons() -> None:
    internal = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.h")
    choices = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    actions = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")

    assert "inline bool IsBarterMerchantNPC(" in internal
    assert "Spec->ItemOrServiceCoinCost.Num() == 0" in internal
    assert "!bIsBarterMerchant" in choices
    assert "if (CWDialogueHelper::IsBarterMerchantNPC(Reg, NPC->NPCID))" in actions

    npcs = {npc["NPCID"]: npc for npc in load_pack()["NPCs"]}
    merchant_roles = {
        "Role.Merchant",
        "Role.Healer",
        "Role.Innkeeper",
        "Role.Trader",
        "Role.Outlaw",
        "Role.Fence",
        "Role.Smuggler",
    }
    for npc in npcs.values():
        has_catalog = bool(npc.get("ItemOrServiceCoinCost"))
        expected = has_catalog and bool(merchant_roles & set(npc.get("RoleTags", [])))
        if npc["NPCID"] == "NPC_ClerkHale":
            assert not expected
        if has_catalog:
            assert expected, npc["NPCID"]


def test_hale_extortion_coins_are_transferred_from_his_pocket() -> None:
    pack = load_pack()
    npcs = {npc["NPCID"]: npc for npc in pack["NPCs"]}
    rules = {rule["RuleID"]: rule for rule in pack["InteractionRules"]}
    coin_effects = [
        effect
        for effect in rules["Rule_Hale_ExtortCharter"]["Effects"]
        if effect["EffectType"] == "AddItem" and effect["TargetID"] == "Item_PlayerCoins"
    ]
    assert [effect["IntValue"] for effect in coin_effects] == [20]
    hale_coins = sum(
        stack["Count"]
        for stack in npcs["NPC_ClerkHale"].get("PocketItems", [])
        if stack["ItemID"] == "Item_PlayerCoins"
    )
    assert hale_coins >= 20

    service = read("Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp")
    assert "const bool bIsCoins = (EffectTarget == FName(TEXT(\"Item_PlayerCoins\")));" in service
    assert "bIsCoins && !SelfID.IsNone() && GM->WorldState" in service
    assert "MoveItem(SrcPocket, PlayerInvID, EffectTarget, DeliveredQty" in service
    assert "if (PocketCount < Qty ||" in service
    assert 'OutFailReason = TEXT("对方手头银币不足，拿不出这笔钱。");' in service


def test_microtree_npc_coin_preflight_covers_all_payouts_before_execution() -> None:
    src = read("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    assert "bool bHasNPCCoinPayout = false;" in src
    assert "int32 RequiredNPCCoinPayout = 0;" in src
    assert "RequiredNPCCoinPayout += FMath::Max(1, Eff.IntValue);" in src
    assert "WS->GetItemCount(NPC->GetPocketContainerID(), FName(TEXT(\"Item_PlayerCoins\"))) < RequiredNPCCoinPayout" in src
    assert src.index("if (bHasNPCCoinPayout") < src.index("TArray<FString> ReceiptParts;")

    assert "RecOpt.NPCResponse.IsEmpty()" in src
    for phrase in ("下周", "过阵子", "明早", "送过去", "把钱给你", "银子给你", "叫人去抓", "叫人去拿", "派人拿下", "别来找我", "不打折"):
        assert f'TEXT("{phrase}")' in src
    for phrase in ("尽量告诉你", "尽管问", "了解哪方面", "静听高见"):
        assert f'TEXT("{phrase}")' in src

    strategy = read("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    assert "QSpec->FailedNPCStakeHints.Find(PrimaryNPC)" in strategy


def test_v11_dialogue_modules_stay_within_line_budgets() -> None:
    actions = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")
    choices = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    assert len(actions.splitlines()) <= 750
    assert len(choices.splitlines()) <= 750
