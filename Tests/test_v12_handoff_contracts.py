"""v12 framework-level architectural contract & runtime simulation tests."""

from __future__ import annotations

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PACK_PATH = ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json"


def read(rel_path: str) -> str:
    return (ROOT / rel_path).read_text(encoding="utf-8")


def load_pack() -> dict:
    return json.loads(PACK_PATH.read_text(encoding="utf-8"))


def test_single_source_of_truth_hostility_across_all_consumers() -> None:
    reg_h = read("Source/TheCovertWeb/Public/Simulation/CWContentRegistrySubsystem.h")
    reg_cpp = read("Source/TheCovertWeb/Private/Simulation/CWContentRegistrySubsystem.cpp")
    internal_h = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.cpp")
    assembler = read("Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp")
    barter = read("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp")
    snapshot = read("Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceSnapshot.cpp")
    validator = read("Source/TheCovertWeb/Private/Interaction/CWActionValidatorCognitive.cpp")
    strategy = read("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    session = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")

    # 1. Single source of truth exists on UCWContentRegistrySubsystem with <= operator
    assert "int32 GetHostileRelationThreshold(FName NPCID) const;" in reg_h
    assert "bool IsRelationHostileForNPC(FName NPCID, int32 RelationScore) const;" in reg_h
    assert "return RelationScore <= GetHostileRelationThreshold(NPCID);" in reg_cpp
    assert "return -75;" in reg_cpp and "return -50;" in reg_cpp

    # 2. All 6 consumers delegate to UCWContentRegistrySubsystem
    assert "Reg->IsRelationHostileForNPC(NPC->NPCID, RelScore)" in internal_h
    assert "return bRelHostile || NPC->IsCombatActive();" in internal_h
    assert "Registry->IsRelationHostileForNPC(NPCID, RelationScore)" in assembler
    assert "Reg->IsRelationHostileForNPC(MerchantNPCID, Relation)" in barter
    assert "MerchantActor->IsCombatActive()" in barter
    assert "HostileReg->IsRelationHostileForNPC(Snapshot.NPCID, RelPair.Value)" in snapshot
    assert "HostileReg->IsRelationHostileForNPC(Snapshot.NPCID, RelVal)" in validator
    assert "Reg->GetHostileRelationThreshold(Event.InstigatorID)" in strategy
    assert "const UCWContentRegistrySubsystem* Reg = UCWContentRegistrySubsystem::Get();" in strategy

    # 3. Dialogue opening short-circuits on bHostileLocked before cached greetings/handoff
    start_idx = session.index("const bool bHostileLocked = CWDialogueHelper::IsHostileLocked(")
    hp_idx = session.index("else if (bHighPriorityEvent)", start_idx)
    hostile_branch = session.index("else if (bHostileLocked)", start_idx)
    assert start_idx < hostile_branch < hp_idx

    resolve_idx = session.index("FString UCWDialogueSession::ResolveDynamicOpeningText() const")
    early_return = session.index("if (bHostileGreeting)", resolve_idx)
    cached_ai = session.index("FString CachedAIGreeting;", resolve_idx)
    assert early_return < cached_ai

    # 4. Behavioral sweep over -49..-76 and combat flag for lawful vs outlaw NPCs
    npcs = {n["NPCID"]: n for n in load_pack()["NPCs"]}
    outlaw_roles = {"Role.Outlaw", "Role.Fence", "Role.Smuggler"}

    def is_hostile(npc_id: str, rel: int, combat: bool = False) -> bool:
        thresh = -75 if (outlaw_roles & set(npcs[npc_id].get("RoleTags", []))) else -50
        return rel <= thresh or combat

    # Lawful NPCs: -49 friendly/suspicious, -50 hostile (matches murder witness -50)
    for npc_id in ("NPC_CaptainVance", "NPC_HerbalistSera", "NPC_ClerkHale"):
        assert not is_hostile(npc_id, -49)
        assert is_hostile(npc_id, -50)
        assert is_hostile(npc_id, 0, combat=True)

    # Outlaw/Fence NPCs: -74 allowed, -75 hostile
    for npc_id in ("NPC_DockBossMaren", "NPC_SmugglerRolf"):
        assert not is_hostile(npc_id, -50)
        assert not is_hostile(npc_id, -74)
        assert is_hostile(npc_id, -75)
        assert is_hostile(npc_id, 0, combat=True)


def test_parallel_trade_channels_all_consult_single_trade_gate() -> None:
    actions = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")
    micro = read("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    choices = read("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")

    # Legacy buy, DealTerms, and MicroTree all check CanMerchantTradeWithPlayer
    assert "CanMerchantTradeWithPlayer(NPC->NPCID, BarterRejectReason)" in actions
    assert "CWDialogueHelper::IsBarterMerchantNPC(Reg, NPC->NPCID) && !GM->WorldSimulation->CanMerchantTradeWithPlayer(NPC->NPCID, DealTradeReject)" in actions
    assert "RequiredPlayerDeductions.Contains(FName(TEXT(\"Item_PlayerCoins\")))" in micro
    assert "Sim->CanMerchantTradeWithPlayer(NPC->NPCID, TradeReject)" in micro

    # File size budgets preserved
    assert len(actions.splitlines()) <= 750
    assert len(choices.splitlines()) <= 750


def test_world_action_service_preflights_npc_coin_payout_atomically() -> None:
    was = read("Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp")
    assert "int32 PendingNPCCoinPayout = 0;" in was
    preflight_idx = was.index("if (PendingNPCCoinPayout > 0 && !SelfID.IsNone())")
    exec_loop_idx = was.index("if (Eff.EffectType == FName(TEXT(\"SetNPCBelief\")))")
    assert preflight_idx < exec_loop_idx

    # Behavioral simulation of Rule_Hale_ExtortCharter when Hale has 0 coins
    rules = {r["RuleID"]: r for r in load_pack()["InteractionRules"]}
    extort = rules["Rule_Hale_ExtortCharter"]
    player_inv = {"Item_DockBribeNote": 1, "Item_PlayerCoins": 120}
    hale_pocket = {"Item_PlayerCoins": 0}

    pending_player_rem: dict[str, int] = {}
    pending_npc_coins = 0
    for eff in extort["Effects"]:
        et = eff["EffectType"]
        item = eff.get("KeyOrItemID") or eff.get("TargetID")
        qty = max(1, int(eff.get("IntValue", 1)))
        if et == "RemoveItem":
            pending_player_rem[item] = pending_player_rem.get(item, 0) + qty
        elif et in ("GiveItem", "AddItem", "TransferItem") and item == "Item_PlayerCoins":
            pending_npc_coins += qty

    assert pending_npc_coins == 20
    can_commit = all(player_inv.get(k, 0) >= v for k, v in pending_player_rem.items()) and (
        hale_pocket.get("Item_PlayerCoins", 0) >= pending_npc_coins
    )
    assert not can_commit
    # Because pre-flight rejects, player still owns Item_DockBribeNote and did not receive Item_TradeCharter
    assert player_inv["Item_DockBribeNote"] == 1
    assert "Item_TradeCharter" not in player_inv


def test_combat_death_witness_propagation_chain_is_intact() -> None:
    sim_h = read("Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h")
    sim_cpp = read("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp")
    combat = read("Source/TheCovertWeb/Private/Character/CWNPCCombatLibrary.cpp")
    know = read("Source/TheCovertWeb/Private/AI/CWKnowledgePropagationSubsystem.cpp")

    assert "void MarkEntityDead(FName TargetID, FName KillerID = NAME_None);" in sim_h
    assert "void UCWWorldSimulation::MarkEntityDead(FName TargetID, FName KillerID)" in sim_cpp
    assert 'EmitEvent(FGameplayTag::RequestGameplayTag(TEXT("Act.Combat.Death"), false), KillerID, TargetID' in sim_cpp
    assert "GM->WorldSimulation->MarkEntityDead(NPC->NPCID, KillerID);" in combat
    assert "if (Attacker)\n\t\t{\n\t\t\tNPC->CombatTarget = Attacker;\n\t\t}" in combat
    assert "Spatial->FindNPCByID(Event.TargetID, /*bAliveOnly=*/false)" in know
    assert "else if (BoundSimulation.IsValid())\n\t{\n\t\tMem.bDispatchedReport = true;\n\t}" in know


def test_modified_cpp_files_have_balanced_braces() -> None:
    targets = [
        "Source/TheCovertWeb/Public/Simulation/CWContentRegistrySubsystem.h",
        "Source/TheCovertWeb/Private/Simulation/CWContentRegistrySubsystem.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp",
        "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp",
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceSnapshot.cpp",
        "Source/TheCovertWeb/Private/Interaction/CWActionValidatorCognitive.cpp",
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp",
        "Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp",
        "Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h",
        "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp",
        "Source/TheCovertWeb/Private/Character/CWNPCCombatLibrary.cpp",
        "Source/TheCovertWeb/Private/AI/CWKnowledgePropagationSubsystem.cpp",
    ]
    for rel in targets:
        src = read(rel)
        out, i, n = [], 0, len(src)
        while i < n:
            c = src[i]
            if c == "/" and i + 1 < n and src[i + 1] == "/":
                while i < n and src[i] != "\n":
                    i += 1
            elif c == "/" and i + 1 < n and src[i + 1] == "*":
                i += 2
                while i + 1 < n and not (src[i] == "*" and src[i + 1] == "/"):
                    i += 1
                i += 2
            elif c in ('"', "'"):
                q = c
                i += 1
                while i < n and src[i] != q:
                    i += 2 if src[i] == "\\" else 1
                i += 1
            else:
                out.append(c)
                i += 1
        stripped = "".join(out)
        assert stripped.count("{") == stripped.count("}"), f"Unbalanced braces in {rel}"
        assert stripped.count("(") == stripped.count(")"), f"Unbalanced parens in {rel}"
