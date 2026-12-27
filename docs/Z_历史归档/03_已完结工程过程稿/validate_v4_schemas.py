#!/usr/bin/env python3
"""
TheCovertWeb v4.1 R2 Schema Validator
Validates Content Pack JSON (SchemaVersion=2), Predicate Groups (AND-within-group, OR-between-groups),
and Pipeline A / Pipeline B LLM Proposal JSONs offline.
"""

import json
import sys
from pathlib import Path

VALID_PREDICATE_OPS = {
    "EntityDead",
    "ContainerHasItem",
    "ContainerHasTag",
    "FactionRelationGE",
    "FactionRelationLE",
    "EntityRelationGE",
    "NPCBeliefMatches",
    "ZoneControlledBy",
    "ZoneFlagEquals",
    "EntityStateEquals",
    "SkillCheckPassed",
    "DealCompleted",
    "GlobalFactPresent",
}

VALID_ZONE_FLAG_KEYS = {
    "SupplyStatus",
    "PriceMultiplier",
    "GateAccess",
    "PatrolLevel",
    "LockdownReason",
}

VALID_JUMP_POLICIES = {"Full", "Partial", "Forbidden"}


def validate_predicate(pred: dict, path: str, errors: list[str]) -> None:
    if not isinstance(pred, dict):
        errors.append(f"{path}: predicate must be an object")
        return
    op = pred.get("Op")
    if op not in VALID_PREDICATE_OPS:
        errors.append(f"{path}: invalid ECWPredicateOp '{op}'")
        return
    if op == "NPCBeliefMatches" and not pred.get("SubjectID"):
        errors.append(f"{path}: NPCBeliefMatches MUST specify non-empty SubjectID (NPC-scoped read)")
    if op == "ZoneFlagEquals" and pred.get("TagOrKey") not in VALID_ZONE_FLAG_KEYS:
        errors.append(f"{path}: ZoneFlagEquals key '{pred.get('TagOrKey')}' not in closed whitelist")


def validate_predicate_groups(groups: list, path: str, errors: list[str], require_non_empty: bool = False) -> None:
    if not isinstance(groups, list):
        errors.append(f"{path}: must be a list of FCWPredicateGroup")
        return
    if require_non_empty and len(groups) == 0:
        errors.append(f"{path}: must contain at least one predicate group")
        return
    for gi, grp in enumerate(groups):
        if not isinstance(grp, dict) or not isinstance(grp.get("Predicates"), list):
            errors.append(f"{path}[{gi}]: group must have 'Predicates' list")
            continue
        if len(grp["Predicates"]) == 0:
            errors.append(f"{path}[{gi}]: predicate group must not be empty")
            continue
        for pi, pred in enumerate(grp["Predicates"]):
            validate_predicate(pred, f"{path}[{gi}].Predicates[{pi}]", errors)


def validate_interaction_hook(hook: dict, path: str, errors: list[str]) -> None:
    for req in ("HookID", "QuestID", "TargetNPCOrPropID", "PlayerOptionLabel"):
        if not hook.get(req):
            errors.append(f"{path}: missing required hook field '{req}'")
    if "OnSelectEffectPredicate" in hook:
        validate_predicate(hook["OnSelectEffectPredicate"], f"{path}.OnSelectEffectPredicate", errors)
    # R2: hooks must carry invalidation predicate groups
    validate_predicate_groups(
        hook.get("InvalidationPredicateGroups", []),
        f"{path}.InvalidationPredicateGroups",
        errors,
        require_non_empty=True,
    )


def validate_content_pack(data: dict) -> list[str]:
    errors: list[str] = []
    if data.get("SchemaVersion") != 2:
        errors.append("ContentPack: SchemaVersion must be 2")
    for req in ("PackID", "SceneName", "NPCs", "Props", "QuestFrames"):
        if req not in data:
            errors.append(f"ContentPack: missing required top-level field '{req}'")

    for zi, zone in enumerate(data.get("Zones", [])):
        for fk in zone.get("ZoneFlags", {}).keys():
            if fk not in VALID_ZONE_FLAG_KEYS:
                errors.append(f"Zones[{zi}].ZoneFlags: key '{fk}' not in closed whitelist")

    for ni, npc in enumerate(data.get("NPCs", [])):
        if "DefaultPackages" not in npc or not isinstance(npc["DefaultPackages"], list):
            errors.append(f"NPCs[{ni}]: R2 requires explicit 'DefaultPackages' array")
        for mi, method in enumerate(npc.get("HTNMethods", [])):
            if not method.get("CompoundTaskID"):
                errors.append(f"NPCs[{ni}].HTNMethods[{mi}]: missing CompoundTaskID")
            validate_predicate_groups(
                method.get("PreconditionGroups", []),
                f"NPCs[{ni}].HTNMethods[{mi}].PreconditionGroups",
                errors,
            )

    for qi, qf in enumerate(data.get("QuestFrames", [])):
        if not qf.get("QuestID"):
            errors.append(f"QuestFrames[{qi}]: missing QuestID")
        validate_predicate_groups(
            qf.get("ResolutionPredicateGroups", []),
            f"QuestFrames[{qi}].ResolutionPredicateGroups",
            errors,
            require_non_empty=True,
        )
        for oi, obj in enumerate(qf.get("Objectives", [])):
            if obj.get("JumpablePolicy") not in VALID_JUMP_POLICIES:
                errors.append(f"QuestFrames[{qi}].Objectives[{oi}]: invalid JumpablePolicy")
            validate_predicate_groups(
                obj.get("CompletionPredicateGroups", []),
                f"QuestFrames[{qi}].Objectives[{oi}].CompletionPredicateGroups",
                errors,
                require_non_empty=True,
            )
            validate_predicate_groups(
                obj.get("InvalidationPredicateGroups", []),
                f"QuestFrames[{qi}].Objectives[{oi}].InvalidationPredicateGroups",
                errors,
            )
            for hi, hook in enumerate(obj.get("InteractionHooks", [])):
                validate_interaction_hook(
                    hook, f"QuestFrames[{qi}].Objectives[{oi}].InteractionHooks[{hi}]", errors
                )
    return errors


def validate_quest_proposal(data: dict) -> list[str]:
    errors: list[str] = []
    for req in ("QuestID", "QuestEpoch", "SnapshotSeqID", "Actions"):
        if req not in data:
            errors.append(f"QuestProposal: missing '{req}'")
    for ai, act in enumerate(data.get("Actions", [])):
        atype = act.get("ActionType")
        if atype == "AddDynamicObjective":
            validate_predicate_groups(
                act.get("CompletionPredicateGroups", []),
                f"Actions[{ai}].CompletionPredicateGroups",
                errors,
                require_non_empty=True,
            )
            validate_predicate_groups(
                act.get("InvalidationPredicateGroups", []),
                f"Actions[{ai}].InvalidationPredicateGroups",
                errors,
            )
            for hi, hook in enumerate(act.get("InteractionHooks", [])):
                validate_interaction_hook(hook, f"Actions[{ai}].InteractionHooks[{hi}]", errors)
    return errors


def validate_npc_strategy_proposal(data: dict, snapshot_memory_ids: set[str] | None = None) -> list[str]:
    errors: list[str] = []
    for req in ("NPCID", "CognitiveEpoch", "SnapshotSeqID", "DesiredHTNGoal"):
        if req not in data:
            errors.append(f"NPCStrategyProposal: missing '{req}'")
    for bi, upd in enumerate(data.get("BeliefUpdates", [])):
        anchor = upd.get("AnchorMemoryID")
        if not anchor:
            errors.append(f"BeliefUpdates[{bi}]: missing AnchorMemoryID (REJECT_EPISTEMIC_UNANCHORED)")
        elif snapshot_memory_ids is not None and anchor not in snapshot_memory_ids:
            errors.append(
                f"BeliefUpdates[{bi}]: AnchorMemoryID '{anchor}' not in NPC snapshot (REJECT_EPISTEMIC_UNANCHORED)"
            )
        if "Predicate" in upd:
            validate_predicate(upd["Predicate"], f"BeliefUpdates[{bi}].Predicate", errors)
    for ri, rd in enumerate(data.get("RelationDeltas", [])):
        delta = rd.get("Delta", 0)
        if not isinstance(delta, int) or delta < -40 or delta > 40:
            errors.append(f"RelationDeltas[{ri}]: Delta {delta} outside [-40, 40]")
    return errors


def run_builtin_selftest() -> int:
    sample_pack = {
        "SchemaVersion": 2,
        "PackID": "BlackRiverTrade_Sample",
        "SceneName": "黑河商路",
        "NPCs": [
            {
                "NPCID": "NPC_LordCaptain",
                "DisplayName": "领主卫队长",
                "DefaultPackages": [{"PackageName": "Sentry_Gate", "PackageType": "Sentry", "Priority": 10}],
                "HTNMethods": [
                    {
                        "CompoundTaskID": "SeizeCaravan",
                        "PreconditionGroups": [
                            {"Predicates": [{"Op": "GlobalFactPresent", "TagOrKey": "Fact.LedgerDelivered"}]}
                        ],
                        "SubTasks": ["Patrol_To_Camp"],
                    }
                ],
            }
        ],
        "Props": [],
        "QuestFrames": [
            {
                "QuestID": "Q1_TradeDispute",
                "ResolutionPredicateGroups": [
                    {"Predicates": [{"Op": "ZoneControlledBy", "SubjectID": "Zone_CaravanCamp", "TargetID": "Faction.Lord"}]},
                    {"Predicates": [{"Op": "EntityStateEquals", "SubjectID": "NPC_CaravanLead", "TagOrKey": "Arrested", "ExpectedValue": "true"}]},
                ],
                "Objectives": [
                    {
                        "ObjectiveID": "Q1_Dyn_SeizeCaravan",
                        "JumpablePolicy": "Full",
                        "CompletionPredicateGroups": [
                            {"Predicates": [{"Op": "ZoneControlledBy", "SubjectID": "Zone_CaravanCamp", "TargetID": "Faction.Lord"}]},
                            {"Predicates": [{"Op": "EntityStateEquals", "SubjectID": "NPC_CaravanLead", "TagOrKey": "Arrested", "ExpectedValue": "true"}]},
                        ],
                        "InvalidationPredicateGroups": [],
                        "InteractionHooks": [
                            {
                                "HookID": "Hook_Warn_CaravanLead",
                                "QuestID": "Q1_TradeDispute",
                                "TargetNPCOrPropID": "NPC_CaravanLead",
                                "PlayerOptionLabel": "[告知：领主已拿到走私账本]",
                                "OnSelectEffectPredicate": {
                                    "Op": "NPCBeliefMatches",
                                    "SubjectID": "NPC_CaravanLead",
                                    "TagOrKey": "Knows.LordHasLedger",
                                    "ExpectedValue": "true",
                                },
                                "InvalidationPredicateGroups": [
                                    {"Predicates": [{"Op": "EntityDead", "SubjectID": "NPC_CaravanLead"}]}
                                ],
                            }
                        ],
                    }
                ],
            }
        ],
    }

    sample_proposal = {
        "SchemaVersion": 2,
        "QuestID": "Q1_TradeDispute",
        "QuestEpoch": 2,
        "SnapshotSeqID": 100,
        "Actions": sample_pack["QuestFrames"][0]["Objectives"][0:1]
        if False
        else [
            {
                "ActionType": "AddDynamicObjective",
                "ObjectiveID": "Q1_Dyn_SeizeCaravan",
                "CompletionPredicateGroups": sample_pack["QuestFrames"][0]["Objectives"][0]["CompletionPredicateGroups"],
                "InvalidationPredicateGroups": [
                    {"Predicates": [{"Op": "EntityDead", "SubjectID": "NPC_LordCaptain"}]}
                ],
                "InteractionHooks": sample_pack["QuestFrames"][0]["Objectives"][0]["InteractionHooks"],
            }
        ],
    }

    sample_npc_strategy = {
        "NPCID": "NPC_GangBoss",
        "CognitiveEpoch": 1,
        "SnapshotSeqID": 105,
        "DesiredHTNGoal": "InvestigateZone",
        "BeliefUpdates": [
            {
                "Key": "Belief.Suspect.Arson",
                "AnchorMemoryID": "Mem_001",
                "Predicate": {
                    "Op": "EntityStateEquals",
                    "SubjectID": "Faction.Caravan",
                    "TagOrKey": "SuspectedRetaliation",
                    "ExpectedValue": "true",
                },
            }
        ],
        "RelationDeltas": [{"TargetID": "Faction.Caravan", "Delta": -30}],
    }

    errs = []
    errs.extend(validate_content_pack(sample_pack))
    errs.extend(validate_quest_proposal(sample_proposal))
    errs.extend(validate_npc_strategy_proposal(sample_npc_strategy, {"Mem_001"}))

    # Negative test: unanchored belief update must fail
    bad_npc = dict(sample_npc_strategy)
    bad_npc["BeliefUpdates"] = [
        {"Key": "Belief.Suspect.Arson", "AnchorMemoryID": "Mem_HALLUCINATED"}
    ]
    neg_errs = validate_npc_strategy_proposal(bad_npc, {"Mem_001"})
    if not neg_errs:
        errs.append("Negative test failed: unanchored belief was not rejected")

    if errs:
        for e in errs:
            print(f"[FAIL] {e}")
        return 1
    print("[PASS] ContentPack + OR-PredicateGroup + QuestProposal + NPCStrategy(ValueAnchor) self-test passed.")
    return 0


def main() -> int:
    if len(sys.argv) >= 3:
        kind, file_path = sys.argv[1], Path(sys.argv[2])
        payload = json.loads(file_path.read_text(encoding="utf-8"))
        if kind == "pack":
            errs = validate_content_pack(payload)
        elif kind == "quest":
            errs = validate_quest_proposal(payload)
        elif kind == "npc":
            errs = validate_npc_strategy_proposal(payload)
        else:
            print(f"Unknown kind '{kind}', expected pack|quest|npc")
            return 2
        if errs:
            for e in errs:
                print(f"[FAIL] {e}")
            return 1
        print(f"[PASS] {file_path} ({kind}) valid.")
        return 0
    return run_builtin_selftest()


if __name__ == "__main__":
    raise SystemExit(main())
