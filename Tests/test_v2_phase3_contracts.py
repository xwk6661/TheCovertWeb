"""Contract tests for TheCovertWeb v2 Phase 3 (Quest Convergence, Anchored Journal, Schema v3)."""

from __future__ import annotations

import copy
import json
from pathlib import Path

from Scripts.audit import validate_content_packs as contracts


ROOT = Path(__file__).resolve().parents[1]


def _load_blackriver() -> dict:
    return json.loads(
        (ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8")
    )


def test_blackriver_migrated_to_schema_v3_with_timeless_personas_and_clean_metadata() -> None:
    pack = _load_blackriver()
    assert pack["SchemaVersion"] == 3
    report = contracts.validate_content_pack(pack)
    assert report.errors == []
    assert report.warnings == []

    # Every NPC has a non-empty timeless persona without perishable state
    assert len(pack["NPCs"]) == 12
    for npc in pack["NPCs"]:
        persona = npc.get("TimelessPersona", "")
        assert isinstance(persona, str) and len(persona.strip()) >= 10, npc["NPCID"]

    # Mirehaven leftover dirty keys are purged
    meta = pack.get("MetadataStrings", {})
    assert "Bark.TwoBeat.CellarLedgerDone" not in meta
    assert "Item.SilverCandelabra.DisplayName" not in meta
    assert meta.get("Bark.TwoBeat.DispatchDone")


def test_q2_uses_container_has_tag_fever_cure_and_blocks_remedy_exploit() -> None:
    pack = _load_blackriver()
    items = {it["ItemID"]: it for it in pack["ItemOntologies"]}
    assert "FeverCure" in (items["Item_SmuggledHerbs"].get("CausalTags") or [])
    assert "FeverCure" in (items["Item_BlackMarketHerbs"].get("CausalTags") or [])
    assert "FeverCure" not in (items["Item_FeverRemedy"].get("CausalTags") or [])

    q2 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q2_HerbShortage")
    assert q2.get("MainObjectiveText")
    assert "NPC_HerbalistSera" in (q2.get("RequiredBeneficiaryNPCs") or [])
    assert "FeverCure" in (q2.get("KeyItemTags") or [])
    assert len(q2.get("FailConditionGroups") or []) >= 2
    assert any(
        p.get("Op") == "ContainerHasTag" and p.get("TagOrKey") == "FeverCure"
        for obj in q2.get("Objectives", [])
        for grp in obj.get("CompletionPredicateGroups", [])
        for p in grp.get("Predicates", [])
    ), "Q2_HerbShortage must use ContainerHasTag(FeverCure)"

    # Q4 no longer locks convergence behind JumpablePolicy=Forbidden
    q4 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q4_BlackRiverUpheaval")
    assert all(obj.get("JumpablePolicy") != "Forbidden" for obj in q4.get("Objectives", []))
    for quest in pack["QuestFrames"]:
        assert quest.get("MainObjectiveText"), quest["QuestID"]
        assert quest.get("OnConvergeWorldFacts"), quest["QuestID"]


def test_schema_v3_validator_rejects_perishable_persona_and_bad_causal_tag() -> None:
    base = _load_blackriver()

    bad_persona = copy.deepcopy(base)
    bad_persona["NPCs"][0]["TimelessPersona"] = "目前被封在渡口，药材眼下断供。"
    rep_p = contracts.validate_content_pack(bad_persona)
    assert not rep_p.ok
    assert any("perishable crisis prose" in e for e in rep_p.errors)

    bad_tag = copy.deepcopy(base)
    q2 = next(q for q in bad_tag["QuestFrames"] if q["QuestID"] == "Q2_HerbShortage")
    q2["Objectives"][0]["CompletionPredicateGroups"][0]["Predicates"][0]["TagOrKey"] = "NonExistentCureTag"
    rep_t = contracts.validate_content_pack(bad_tag)
    assert not rep_t.ok
    assert any("unknown item causal tag" in e for e in rep_t.errors)

    bad_main = copy.deepcopy(base)
    bad_main["QuestFrames"][0]["MainObjectiveText"] = ""
    rep_m = contracts.validate_content_pack(bad_main)
    assert not rep_m.ok
    assert any("MainObjectiveText" in e for e in rep_m.errors)


def test_phase3_quest_convergence_and_zero_uasset_anchored_journal_contracts() -> None:
    qw_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp").read_text(encoding="utf-8")
    assert len(qw_cpp.splitlines()) <= 750
    assert "bBlockedByForbidden" not in qw_cpp
    assert "IsQuestUniversallyUnreachable(" in qw_cpp
    assert "SyncAnchoredPlayerKnowledge(" in qw_cpp
    assert "CommitOnConvergeWorldFacts(" in qw_cpp

    conv_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem_Convergence.cpp").read_text(encoding="utf-8")
    for token in (
        "GetQuestMainObjectiveText(",
        "IsQuestUniversallyUnreachable(",
        "SyncAnchoredPlayerKnowledge(",
        "IsCausalTagExtinctInWorld(",
        "ECWPlayerKnowledgeState::Invalidated",
        "ECWPlayerKnowledgeState::Resolved",
    ):
        assert token in conv_cpp, f"Missing {token} in CWQuestWebSubsystem_Convergence.cpp"

    qlog_widget = (ROOT / "Source/TheCovertWeb/Private/UI/CWQuestLogWidget.cpp").read_text(encoding="utf-8")
    assert "SetAutoWrapText(true)" in qlog_widget

    qlog_ctrl = (ROOT / "Source/TheCovertWeb/Private/UI/CWQuestLogController.cpp").read_text(encoding="utf-8")
    for token in (
        "GetQuestMainObjectiveText(",
        "GetPlayerKnowledge()",
        "FormatLeadSourceTag(",
        "[听%s说]",
        "[亲见]",
    ):
        assert token in qlog_ctrl, f"Missing {token} in CWQuestLogController.cpp"
