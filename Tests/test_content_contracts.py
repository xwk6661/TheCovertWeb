from __future__ import annotations

import copy
import json
from pathlib import Path

import pytest

from Scripts.audit import validate_content_packs as contracts


ROOT = Path(__file__).resolve().parents[1]


def load_pack(name: str) -> dict:
    return json.loads((ROOT / "Content" / "Data" / "ContentPacks" / name).read_text(encoding="utf-8"))


def minimal_pack() -> dict:
    return {
        "SchemaVersion": 2,
        "PackID": "TestPack",
        "SceneName": "Test",
        "WorldTruth": {"Truth.Test": "false"},
        "ExposedWorldTruthKeys": ["Truth.Test"],
        "Factions": [{"FactionID": "Faction.Test", "DisplayName": "Test"}],
        "Zones": [
            {
                "ZoneID": "Zone_Test",
                "DisplayName": "Test",
                "ControllingFactionID": "Faction.Test",
                "ZoneFlags": {"GateAccess": "Restricted"},
            }
        ],
        "ItemOntologies": [{"ItemID": "Item_Test", "DisplayName": "Test"}],
        "NPCs": [{"NPCID": "NPC_Test", "DisplayName": "Test", "Faction": "Faction.Test"}],
        "Props": [{"PropID": "Gate_Test", "Type": "Gate", "DisplayName": "Gate"}],
        "QuestFrames": [
            {
                "QuestID": "Q_Test",
                "Title": "Test",
                "Summary": "Test",
                "ResolutionPredicateGroups": [
                    {"Predicates": [{"Op": "GlobalFactPresent", "TagOrKey": "Fact.Done"}]}
                ],
                "Objectives": [
                    {
                        "ObjectiveID": "Obj_Test",
                        "LogSummary": "Test",
                        "JumpablePolicy": "Full",
                        "CompletionPredicateGroups": [
                            {"Predicates": [{"Op": "GlobalFactPresent", "TagOrKey": "Fact.Done"}]}
                        ],
                        "InvalidationPredicateGroups": [],
                        "InteractionHooks": [
                            {
                                "HookID": "Hook_Test",
                                "TargetNPCOrPropID": "NPC_Test",
                                "PlayerOptionLabel": "Ask",
                                "InvalidationPredicateGroups": [
                                    {"Predicates": [{"Op": "EntityDead", "SubjectID": "NPC_Test"}]}
                                ],
                            }
                        ],
                    }
                ],
            }
        ],
    }


@pytest.mark.parametrize(
    "name",
    ["BlackRiverTrade.json", "TownSandbox.json"],
)
def test_real_content_packs_are_strictly_valid(name: str) -> None:
    report = contracts.validate_content_pack(load_pack(name))
    assert report.errors == []


def test_scene_definition_is_strictly_valid() -> None:
    data = json.loads((ROOT / "Content" / "Data" / "SceneDefs" / "MinimalSandbox.json").read_text(encoding="utf-8"))
    assert contracts.validate_content_pack(data).errors == []


def test_blackriver_clerk_hale_is_authority_without_inspect_verb() -> None:
    pack = load_pack("BlackRiverTrade.json")
    hale = next(npc for npc in pack["NPCs"] if npc["NPCID"] == "NPC_ClerkHale")
    assert "EnforceLaw" in hale["Capabilities"]
    assert "InspectTarget" not in hale["AllowedVerbs"]


@pytest.mark.parametrize(
    "mutate, needle",
    [
        (lambda p: p["Zones"][0]["ZoneFlags"].__setitem__("UnknownFlag", "x"), "closed whitelist"),
        (lambda p: p["Props"][0].__setitem__("bConsumeKey", False), "unknown field"),
        (
            lambda p: p["QuestFrames"][0]["Objectives"][0]["InteractionHooks"][0].__setitem__(
                "InvalidationPredicateGroups", []
            ),
            "at least one predicate group",
        ),
        (
            lambda p: p["QuestFrames"][0]["Objectives"][0].__setitem__("CompletionPredicateGroups", []),
            "at least one predicate group",
        ),
        (
            lambda p: p["QuestFrames"][0]["Objectives"][0]["CompletionPredicateGroups"][0]["Predicates"][0].__setitem__(
                "Op", "Magic"
            ),
            "unknown ECWPredicateOp",
        ),
        (lambda p: p["Props"][0].__setitem__("RequiredKeyID", "Item_Missing"), "unknown item"),
        (lambda p: p["NPCs"].append(copy.deepcopy(p["NPCs"][0])), "duplicate ID"),
        (
            lambda p: p["QuestFrames"][0]["Objectives"][0]["InteractionHooks"][0].__setitem__(
                "TargetNPCOrPropID", "NPC_Missing"
            ),
            "unknown entity",
        ),
        (
            lambda p: p["NPCs"][0].__setitem__("NegotiableGrants", "Item_Test"),
            "NegotiableGrants: expected",
        ),
        (
            lambda p: p["Factions"][0].__setitem__("AuthorityCapabilityTags", ["EnforceLaw"]),
            "authority NPCs must declare EnforceLaw",
        ),
        (
            lambda p: p["NPCs"][0].__setitem__(
                "HTNMethods",
                [
                    {
                        "MethodID": "M_Test",
                        "CompoundTaskID": "MaintainRoutine",
                        "OnCompleteEffects": [{"EffectType": "AddGlobalFact", "Unexpected": True}],
                    }
                ],
            ),
            "unknown field",
        ),
        (
            lambda p: p["QuestFrames"][0].__setitem__("NPCStakeHints", {"NPC_Missing": "Hint"}),
            "unknown NPC or faction",
        ),
        (
            lambda p: p["QuestFrames"][0].__setitem__("NPCStakeHints", {"NPC_Test": "  "}),
            "must be non-empty",
        ),
        (
            lambda p: p["QuestFrames"][0].__setitem__("FailedNPCStakeHints", {"NPC_Missing": "Hint"}),
            "unknown NPC or faction",
        ),
        (
            lambda p: (
                p["QuestFrames"][0]["Objectives"][0]["InteractionHooks"][0]["InvalidationPredicateGroups"][0][
                    "Predicates"
                ][0].__setitem__("Op", "NPCBeliefMatches"),
                p["QuestFrames"][0]["Objectives"][0]["InteractionHooks"][0]["InvalidationPredicateGroups"][0][
                    "Predicates"
                ][0].__setitem__("SubjectID", "NPC_Missing"),
            ),
            "unknown NPC",
        ),
    ],
)
def test_content_pack_negative_cases_fail_closed(mutate, needle: str) -> None:
    pack = minimal_pack()
    mutate(pack)
    errors = "\n".join(contracts.validate_content_pack(pack).errors)
    assert needle in errors


def test_quest_proposal_rejects_belief_write() -> None:
    proposal = {
        "QuestID": "Q_Test",
        "QuestEpoch": 1,
        "SnapshotSeqID": 1,
        "Actions": [{"ActionType": "UpdateNPCBelief", "ObjectiveID": "Obj_Test"}],
    }
    errors = "\n".join(contracts.validate_quest_proposal(proposal).errors)
    assert "must not write NPC beliefs" in errors


def test_quest_proposal_rejects_empty_dynamic_completion() -> None:
    proposal = {
        "QuestID": "Q_Test",
        "Actions": [{"ActionType": "AddDynamicObjective", "ObjectiveID": "Obj_Test", "CompletionPredicateGroups": []}],
    }
    errors = "\n".join(contracts.validate_quest_proposal(proposal).errors)
    assert "at least one predicate group" in errors


def test_quest_proposal_allows_omitted_optional_predicate_groups() -> None:
    proposal = {
        "QuestID": "Q_Test",
        "QuestEpoch": 1,
        "SnapshotSeqID": 1,
        "Actions": [{"ActionType": "SatisfyObjective", "ObjectiveID": "Obj_Test"}],
    }
    assert contracts.validate_quest_proposal(proposal).errors == []


def test_cognitive_proposal_accepts_real_shape() -> None:
    snapshot = contracts.load_cognitive_snapshot(
        {
            "NPCID": "NPC_Test",
            "MemoryEntryIDs": ["Mem_001"],
            "LocalBeliefs": [{"Key": "Belief.Test", "Value": "Fact.Known"}],
            "AllowedTargets": ["NPC_Other"],
        }
    )
    proposal = {
        "goal": "InspectTarget",
        "target_id": "NPC_Other",
        "belief_updates": [
            {
                "key": "Belief.Suspect",
                "value": "Fact.Known",
                "anchor_memory_id": "Mem_001",
                "confidence": 0.8,
            }
        ],
        "relation_deltas": [{"target_id": "NPC_Other", "delta": -40}],
        "rumor_policy": "Withhold",
        "motive_boosts": {"InvestigateZone": 50},
        "bark_line": "I saw the ledger.",
        "greeting_brief": "We should talk.",
        "deal_terms": "Bring the ledger.",
    }
    assert contracts.validate_npc_proposal(proposal, snapshot).errors == []


@pytest.mark.parametrize(
    "mutate, needle",
    [
        (lambda p: p["belief_updates"][0].__setitem__("anchor_memory_id", "Mem_Fake"), "snapshot"),
        (lambda p: p["belief_updates"][0].__setitem__("key", "Truth.Leak"), "Belief."),
        (lambda p: p["belief_updates"][0].__setitem__("value", "NPC_Unknown"), "ungrounded"),
        (lambda p: p.__setitem__("rumor_policy", "Lie"), "rumor policy"),
        (lambda p: p["relation_deltas"][0].__setitem__("delta", 41), "[-40, 40]"),
        (lambda p: p.__setitem__("motive_boosts", {"Dance": 1}), "HTN"),
        (lambda p: p["motive_boosts"].__setitem__("TradeRun", 51), "[-50, 50]"),
        (lambda p: p.__setitem__("bark_line", "NPC_Test says hello"), "forbidden meta token"),
    ],
)
def test_cognitive_proposal_negative_cases_fail_closed(mutate, needle: str) -> None:
    snapshot = contracts.load_cognitive_snapshot(
        {
            "NPCID": "NPC_Test",
            "MemoryEntryIDs": ["Mem_001"],
            "LocalBeliefs": [{"Key": "Belief.Test", "Value": "Fact.Known"}],
            "AllowedTargets": ["NPC_Other"],
        }
    )
    proposal = {
        "goal": "InspectTarget",
        "target_id": "NPC_Other",
        "belief_updates": [
            {
                "key": "Belief.Suspect",
                "value": "Fact.Known",
                "anchor_memory_id": "Mem_001",
                "confidence": 0.8,
            }
        ],
        "relation_deltas": [{"target_id": "NPC_Other", "delta": -40}],
        "rumor_policy": "Withhold",
        "motive_boosts": {"InvestigateZone": 50},
        "bark_line": "I saw the ledger.",
    }
    mutate(proposal)
    errors = "\n".join(contracts.validate_npc_proposal(proposal, snapshot).errors)
    assert needle in errors


def test_blackriver_core_entities_and_quests_complete() -> None:
    pack = json.loads(
        (ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json").read_text(
            encoding="utf-8"
        )
    )
    assert pack["PackID"] == "BlackRiverTrade"
    assert pack["StartingCoins"] == 120
    assert len(pack["NPCs"]) == 12
    assert len(pack["Props"]) == 10
    assert len(pack["Zones"]) == 5
    assert len(pack["Factions"]) == 4
    assert len(pack["SaveLandmarks"]) == 6

    quest_ids = [q["QuestID"] for q in pack["QuestFrames"]]
    assert quest_ids == [
        "Q1_TradeDispute",
        "Q2_HerbShortage",
        "Q3_SmugglerUndercurrent",
        "Q4_BlackRiverUpheaval",
    ]
    for truth_key in (
        "Truth.Herbs.Destroyed",
        "Truth.CaravanLedger.Destroyed",
        "Truth.BribeNote.Destroyed",
        "Truth.BlackMarketHerbs.Destroyed",
        "Truth.GateUnlocked.Gate_RiverBridge",
        "Truth.GateUnlocked.Gate_SmugglerPier",
    ):
        assert pack["WorldTruth"].get(truth_key) == "false"


def test_blackriver_interaction_rules_and_dialogue_coverage() -> None:
    pack = json.loads(
        (ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json").read_text(
            encoding="utf-8"
        )
    )
    rules = {r["RuleID"]: r for r in pack["InteractionRules"]}
    expected_trades = {
        "Rule_Toma_BuyLockpick": ("NPC_InnkeeperToma", "Item_LockpickSet", 30),
        "Rule_Hale_BribeCharter": ("NPC_ClerkHale", "Item_TradeCharter", 50),
        "Rule_Maren_GrantSmuggleToken": ("NPC_DockBossMaren", "Item_SmuggleToken", 40),
    }
    for rule_id, (npc_id, reward_item, coin_cost) in expected_trades.items():
        assert rule_id in rules, f"missing InteractionRule {rule_id}"
        rule = rules[rule_id]
        assert rule["ActorNPCID"] == npc_id
        effects = rule["Effects"]
        assert any(
            e.get("EffectType") == "RemoveItem"
            and e.get("TargetID") == "Item_PlayerCoins"
            and e.get("IntValue") == coin_cost
            for e in effects
        ), rule_id
        assert any(
            e.get("EffectType") == "AddItem"
            and e.get("TargetID") == reward_item
            and e.get("IntValue") == 1
            for e in effects
        ), rule_id

    npc_ids = {n["NPCID"] for n in pack["NPCs"]}
    dialogue_speakers = {d["SpeakerID"] for d in pack["DialogueRules"] if d.get("SpeakerID")}
    assert npc_ids.issubset(dialogue_speakers), f"NPCs missing dialogue rules: {npc_ids - dialogue_speakers}"


def test_blackriver_validator_rejects_broken_cross_refs() -> None:
    pack = json.loads(
        (ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json").read_text(
            encoding="utf-8"
        )
    )
    broken = copy.deepcopy(pack)
    broken["DialogueRules"][0]["SpeakerID"] = "NPC_NonExistentGhost"
    broken["QuestFrames"][0]["WatchedFacts"].append("Truth.NonExistentFlag")
    report = contracts.validate_content_pack(broken)
    assert not report.ok
    assert any("ContentPack.DialogueRules[0].SpeakerID" in err for err in report.errors)
    assert any("ContentPack.QuestFrames[0].WatchedFacts[" in err for err in report.errors)


def test_blackriver_validator_rejects_unknown_item_references() -> None:
    pack = json.loads(
        (ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json").read_text(
            encoding="utf-8"
        )
    )
    broken = copy.deepcopy(pack)
    for rule in broken["InteractionRules"]:
        for effect in rule["Effects"]:
            if effect.get("EffectType") == "AddItem":
                effect["TargetID"] = "Item_NonExistentGhost"
    report = contracts.validate_content_pack(broken)
    assert not report.ok
    assert any("InteractionRules" in err and "unknown item" in err for err in report.errors)

    broken_quest = copy.deepcopy(pack)
    broken_quest["QuestFrames"][0]["KeyItemTags"] = ["Item_NonExistentGhost"]
    quest_report = contracts.validate_content_pack(broken_quest)
    assert not quest_report.ok
    assert any("KeyItemTags" in err and "unknown item" in err for err in quest_report.errors)


def test_all_npc_content_packs_have_greeting_default_and_no_opening_prompt() -> None:
    for pack_name in ("BlackRiverTrade.json",):
        pack = json.loads(
            (ROOT / "Content" / "Data" / "ContentPacks" / pack_name).read_text(encoding="utf-8")
        )
        rules = pack.get("DialogueRules", [])
        assert not any(r.get("RuleKey") == "OpeningPrompt" for r in rules), (
            f"{pack_name} still contains deprecated OpeningPrompt"
        )
        npc_ids = {n["NPCID"] for n in pack.get("NPCs", [])}
        greeting_speakers = {
            r.get("SpeakerID") for r in rules if r.get("RuleKey") == "Greeting_Default" and r.get("SpeakerID")
        }
        assert npc_ids.issubset(greeting_speakers), (
            f"{pack_name} NPCs missing Greeting_Default: {sorted(npc_ids - greeting_speakers)}"
        )


def test_blackriver_metadata_binds_claim_and_provoke_rule_keys() -> None:
    pack = json.loads(
        (ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json").read_text(encoding="utf-8")
    )
    meta = pack.get("MetadataStrings", {})
    rule_keys = {r.get("RuleKey") for r in pack.get("DialogueRules", [])}
    assert meta.get("SuspectContrabandRuleKey") == "Claim_SuspectContraband"
    assert meta.get("ProvokeRivalRuleKey") == "Claim_LawTargetsRival"
    assert "Claim_SuspectContraband" in rule_keys
    assert "Claim_LawTargetsRival" in rule_keys


def test_shallow_dialogue_tree_anchors_and_validator_guards() -> None:
    for pack_name in ("BlackRiverTrade.json",):
        pack = json.loads(
            (ROOT / "Content" / "Data" / "ContentPacks" / pack_name).read_text(encoding="utf-8")
        )
        child_anchors = [
            a
            for n in pack.get("NPCs", [])
            for a in n.get("KeyAnchors", [])
            if a.get("ParentAnchorID")
        ]
        assert len(child_anchors) >= 4, f"{pack_name} should define shallow-tree child KeyAnchors"

    # Validator rejects deprecated OpeningPrompt, missing Greeting_Default, and broken ParentAnchorID
    base = json.loads(
        (ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json").read_text(encoding="utf-8")
    )
    broken_prompt = copy.deepcopy(base)
    broken_prompt["DialogueRules"][0]["RuleKey"] = "OpeningPrompt"
    rep_prompt = contracts.validate_content_pack(broken_prompt)
    assert not rep_prompt.ok
    assert any("OpeningPrompt" in e for e in rep_prompt.errors)
    assert any("Greeting_Default" in e for e in rep_prompt.errors)

    broken_parent = copy.deepcopy(base)
    broken_parent["NPCs"][0]["KeyAnchors"][0]["ParentAnchorID"] = "Anchor_DoesNotExist"
    rep_parent = contracts.validate_content_pack(broken_parent)
    assert not rep_parent.ok
    assert any("ParentAnchorID" in e for e in rep_parent.errors)

    broken_cycle = copy.deepcopy(base)
    a0 = broken_cycle["NPCs"][0]["KeyAnchors"][0]["AnchorID"]
    broken_cycle["NPCs"][0]["KeyAnchors"][0]["ParentAnchorID"] = a0
    rep_cycle = contracts.validate_content_pack(broken_cycle)
    assert not rep_cycle.ok
    assert any("self-referential ParentAnchorID" in e for e in rep_cycle.errors)

    broken_quest_ref = copy.deepcopy(base)
    broken_quest_ref["NPCs"][0]["KeyAnchors"][0]["RelatedQuestID"] = "Q_DoesNotExist"
    rep_qref = contracts.validate_content_pack(broken_quest_ref)
    assert not rep_qref.ok
    assert any("RelatedQuestID" in e for e in rep_qref.errors)


def test_blackriver_post_resolution_dialogue_stakes_beliefs_and_item_rules() -> None:
    pack = load_pack("BlackRiverTrade.json")
    assert contracts.validate_content_pack(pack).warnings == []

    # 1. All quests define ResolvedNPCStakeHints covering every NPCStakeHints key
    for quest in pack["QuestFrames"]:
        stake_keys = set((quest.get("NPCStakeHints") or {}).keys())
        resolved_hints = quest.get("ResolvedNPCStakeHints") or {}
        assert stake_keys.issubset(resolved_hints.keys()), (
            f"{quest['QuestID']} missing ResolvedNPCStakeHints for {sorted(stake_keys - resolved_hints.keys())}"
        )
        assert all(isinstance(v, str) and v.strip() for v in resolved_hints.values())
        failed_hints = quest.get("FailedNPCStakeHints") or {}
        if failed_hints:
            assert stake_keys.issubset(failed_hints.keys()), (
                f"{quest['QuestID']} missing FailedNPCStakeHints for {sorted(stake_keys - failed_hints.keys())}"
            )
            assert all(isinstance(v, str) and v.strip() for v in failed_hints.values())

    # 2. Stale shortage beliefs are cleared declaratively on Q2 resolution
    q2 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q2_HerbShortage")
    assert set(q2["FailedNPCStakeHints"]) >= {"NPC_HerbalistSera", "NPC_DockBossMaren"}
    q2_updates = {(u["NPCID"], u["BeliefKey"], u.get("Value", "false")) for u in q2.get("BeliefUpdatesOnResolve", [])}
    assert ("NPC_HerbalistSera", "Belief.Sera.NeedsHerbs", "false") in q2_updates
    assert ("NPC_HerbalistSera", "Belief.Sera.SupplyCritical", "false") in q2_updates
    assert ("NPC_ApprenticeLina", "Belief.Lina.MarketPricesRising", "false") in q2_updates
    maren = next(n for n in pack["NPCs"] if n["NPCID"] == "NPC_DockBossMaren")
    assert maren.get("ItemOrServiceCoinCost", {}).get("Item_BlackMarketHerbs") == 60
    q2_recover = next(o for o in q2["Objectives"] if o["ObjectiveID"] == "Q2_Obj_RecoverHerbs")
    assert any(
        p.get("Op") == "EntityDead" and p.get("SubjectID") == "NPC_HerbalistSera"
        for g in q2_recover.get("InvalidationPredicateGroups", [])
        for p in g.get("Predicates", [])
    )

    # 3. Every BlackRiver NPC has at least one conditional AskStatus rule (Priority > 0)
    npc_ids = {n["NPCID"] for n in pack["NPCs"]}
    conditional_ask_speakers = {
        r.get("SpeakerID")
        for r in pack.get("DialogueRules", [])
        if r.get("RuleKey") == "AskStatus"
        and r.get("SpeakerID")
        and r.get("ConditionGroups")
        and r.get("Priority", 0) > 0
    }
    assert npc_ids.issubset(conditional_ask_speakers), (
        f"NPCs missing conditional AskStatus rule: {sorted(npc_ids - conditional_ask_speakers)}"
    )

    # 4. Every non-coin item-triggered hook has a matching RemoveItem InteractionRule
    rules_by_trigger: dict[str, list[dict]] = {}
    for rule in pack.get("InteractionRules", []):
        rules_by_trigger.setdefault(rule.get("TriggerAction", ""), []).append(rule)
    hook_owners: dict[str, set[str]] = {}
    for quest in pack["QuestFrames"]:
        for obj in quest.get("Objectives", []):
            for hook in obj.get("InteractionHooks", []):
                req = hook.get("RequiredItemOrFactID", "")
                if req.startswith("Item_") and req != "Item_PlayerCoins":
                    hook_owners.setdefault(req, set()).add(quest["QuestID"])
                    matched_rules = rules_by_trigger.get(hook["HookID"], [])
                    assert any(
                        eff.get("EffectType") == "RemoveItem"
                        and (eff.get("KeyOrItemID") or eff.get("TargetID")) == req
                        for mr in matched_rules
                        for eff in mr.get("Effects", [])
                    ), f"Hook {hook['HookID']} missing RemoveItem rule for {req}"

    # 5. No cross-quest KeyItemTags collisions for items owned by another quest's delivery hook
    for quest in pack["QuestFrames"]:
        qid = quest["QuestID"]
        for item_id in quest.get("KeyItemTags", []):
            if item_id in hook_owners:
                assert qid in hook_owners[item_id], (
                    f"{qid}.KeyItemTags contains {item_id} which is only hooked in {sorted(hook_owners[item_id])}"
                )

    # 6. Validator catches bad ConditionGroups, ResolvedNPCStakeHints, BeliefUpdatesOnResolve, and missing RemoveItem
    bad_cond = copy.deepcopy(pack)
    bad_cond["DialogueRules"][0]["ConditionGroups"] = [{"Predicates": [{"Op": "BogusOp"}]}]
    assert not contracts.validate_content_pack(bad_cond).ok

    bad_resolved_hint = copy.deepcopy(pack)
    bad_resolved_hint["QuestFrames"][0]["ResolvedNPCStakeHints"]["NPC_Ghost"] = "ok"
    assert not contracts.validate_content_pack(bad_resolved_hint).ok

    bad_failed_hint = copy.deepcopy(pack)
    bad_failed_hint["QuestFrames"][1]["FailedNPCStakeHints"]["NPC_Ghost"] = "ok"
    assert not contracts.validate_content_pack(bad_failed_hint).ok

    bad_belief = copy.deepcopy(pack)
    bad_belief["QuestFrames"][0]["BeliefUpdatesOnResolve"].append({"NPCID": "NPC_Ghost", "BeliefKey": ""})
    assert not contracts.validate_content_pack(bad_belief).ok

    missing_remove = copy.deepcopy(pack)
    missing_remove["InteractionRules"] = [
        r for r in missing_remove["InteractionRules"] if r["TriggerAction"] != "Hook_Sera_DeliverHerbs"
    ]
    warn_report = contracts.validate_content_pack(missing_remove)
    assert warn_report.ok
    assert any("Hook_Sera_DeliverHerbs" in w for w in warn_report.warnings)
