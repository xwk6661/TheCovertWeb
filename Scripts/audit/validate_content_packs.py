#!/usr/bin/env python3
"""Strict, fail-closed validator for TheCovertWeb content packs and LLM proposals.

The C++ parsers are the source of truth. This module intentionally rejects unknown fields instead
of silently accepting them, because a field that the engine never reads is configuration drift.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Iterable


ROOT = Path(__file__).resolve().parents[2]

PREDICATE_OPS = {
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
ZONE_FLAGS = {"SupplyStatus", "PriceMultiplier", "GateAccess", "PatrolLevel", "LockdownReason"}
JUMP_POLICIES = {"Full", "Partial", "Forbidden"}
QUEST_ACTIONS = {
    "ActivateQuest",
    "ResolveQuest",
    "FailQuest",
    "SatisfyObjective",
    "InvalidateObjective",
    "SkipObjective",
    "AddDynamicObjective",
    "ConsumeHook",
}
FORBIDDEN_QUEST_ACTIONS = {"SetIsolatedNPCBelief", "UpdateNPCBelief", "MutateNPCBelief"}
COGNITIVE_GOALS = {
    "MaintainRoutine",
    "InspectTarget",
    "ConfrontNPC",
    "ReportToAuthority",
    "LockOrGuardZone",
    "RevokeTrustAndAlert",
    "EngageHostile",
}
RUMOR_POLICIES = {"None", "Truthful", "Withhold", "Distort"}
HTN_TASKS = {
    "MaintainRoutine",
    "GuardZone",
    "LockOrGuardZone",
    "InvestigateZone",
    "Investigate",
    "ReportToAuthority",
    "ReportEvent",
    "SeizeCaravan",
    "EscortEntity",
    "TradeRun",
    "ArrestOrConfront",
    "ConfrontNPC",
}
ITEM_CATEGORIES = {"Consumable", "Document", "Evidence", "Misc"}
ITEM_RARITIES = {"Common", "Uncommon", "Rare", "KeyItem"}
INTERACTABLE_TYPES = {
    "Generic",
    "Chest",
    "NoticeBoard",
    "Gate",
    "Fireplace",
    "Corpse",
    "WoodDoor",
    "VentHatch",
}
LIFECYCLES = {"Latent", "Active", "Resolved", "Failed"}
PERISHABLE_PERSONA_PATTERNS = (
    "目前被封",
    "正在扣押",
    "正捂盘",
    "眼下断供",
    "已经封锁",
    "只剩半天",
    "已经被烧",
    "昨天刚",
    "刚刚失窃",
)
FORBIDDEN_LINE_TOKENS = (
    "NPC_",
    "Item_",
    "Belief.",
    "Truth.",
    "Fact_",
    "[T:",
    "[M:",
    "面板",
    "筹码",
    "系统",
    "任务",
    "分支",
    "选项",
    "槽位",
)
VALUE_TOKEN_PREFIXES = (
    "NPC_",
    "Item_",
    "Prop_",
    "Zone_",
    "Gate_",
    "Chest_",
    "Desk_",
    "Mem_",
    "Faction.",
    "Truth.",
    "Fact.",
    "Belief.",
)


@dataclass
class Report:
    errors: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)

    @property
    def ok(self) -> bool:
        return not self.errors

    def error(self, path: str, message: str) -> None:
        self.errors.append(f"{path}: {message}")

    def warn(self, path: str, message: str) -> None:
        self.warnings.append(f"{path}: {message}")

    def extend(self, other: "Report") -> None:
        self.errors.extend(other.errors)
        self.warnings.extend(other.warnings)


def _type_name(value: Any) -> str:
    if isinstance(value, bool):
        return "bool"
    if isinstance(value, int):
        return "int"
    if isinstance(value, float):
        return "number"
    if isinstance(value, str):
        return "string"
    if isinstance(value, list):
        return "array"
    if isinstance(value, dict):
        return "object"
    return type(value).__name__


def _is_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def _check_keys(obj: dict[str, Any], allowed: set[str], path: str, report: Report) -> None:
    unknown = sorted(set(obj) - allowed)
    for key in unknown:
        report.error(f"{path}.{key}", "unknown field (engine parser does not consume it)")


def _expect(
    obj: dict[str, Any],
    key: str,
    kind: type | tuple[type, ...],
    path: str,
    report: Report,
    *,
    required: bool = False,
) -> Any:
    if key not in obj:
        if required:
            report.error(f"{path}.{key}", "missing required field")
        return None
    value = obj[key]
    if kind is int:
        valid = _is_int(value)
    elif kind is float:
        valid = _is_number(value)
    else:
        valid = isinstance(value, kind)
    if not valid:
        report.error(f"{path}.{key}", f"expected {kind}, got {_type_name(value)}")
        return None
    return value


def _nonempty(value: Any) -> bool:
    return isinstance(value, str) and bool(value.strip())


def _string_array(obj: dict[str, Any], key: str, path: str, report: Report) -> list[str]:
    value = _expect(obj, key, list, path, report)
    if value is None:
        return []
    result: list[str] = []
    for index, item in enumerate(value):
        if not isinstance(item, str) or not item.strip():
            report.error(f"{path}.{key}[{index}]", "expected non-empty string")
        else:
            result.append(item)
    return result


def _object_array(obj: dict[str, Any], key: str, path: str, report: Report) -> list[dict[str, Any]]:
    value = _expect(obj, key, list, path, report)
    if value is None:
        return []
    result: list[dict[str, Any]] = []
    for index, item in enumerate(value):
        if not isinstance(item, dict):
            report.error(f"{path}.{key}[{index}]", "expected object")
        else:
            result.append(item)
    return result


def _string_map(obj: dict[str, Any], key: str, path: str, report: Report) -> dict[str, str]:
    value = _expect(obj, key, dict, path, report)
    if value is None:
        return {}
    result: dict[str, str] = {}
    for map_key, map_value in value.items():
        if not isinstance(map_key, str) or not map_key:
            report.error(f"{path}.{key}", "map key must be a non-empty string")
        elif not isinstance(map_value, str):
            report.error(f"{path}.{key}.{map_key}", "map value must be a string")
        else:
            result[map_key] = map_value
    return result


def _int_map(obj: dict[str, Any], key: str, path: str, report: Report) -> dict[str, int]:
    value = _expect(obj, key, dict, path, report)
    if value is None:
        return {}
    result: dict[str, int] = {}
    for map_key, map_value in value.items():
        if not isinstance(map_key, str) or not map_key:
            report.error(f"{path}.{key}", "map key must be a non-empty string")
        elif not _is_int(map_value):
            report.error(f"{path}.{key}.{map_key}", "map value must be an int")
        else:
            result[map_key] = map_value
    return result


def _vector(obj: dict[str, Any], key: str, path: str, report: Report, length: int) -> None:
    value = _expect(obj, key, list, path, report)
    if value is None:
        return
    if len(value) != length or any(not _is_number(item) for item in value):
        report.error(f"{path}.{key}", f"expected {length} numbers")


def _line(value: str, max_chars: int, path: str, report: Report) -> None:
    if len(value) > max_chars:
        report.error(path, f"line exceeds {max_chars} chars")
    for token in FORBIDDEN_LINE_TOKENS:
        if token.lower() in value.lower():
            report.error(path, f"contains forbidden meta token {token!r}")
            break


def extract_value_tokens(text: str) -> set[str]:
    tokens: set[str] = set()
    for prefix in VALUE_TOKEN_PREFIXES:
        for match in re.finditer(re.escape(prefix) + r"[A-Za-z0-9_.]+", text):
            token = match.group(0).rstrip(".")
            if token:
                tokens.add(token)
    return tokens


def validate_predicate(predicate: dict[str, Any], path: str, report: Report, ids: "PackIds | None" = None) -> None:
    allowed = {"Op", "SubjectID", "TargetID", "TagOrKey", "ExpectedValue", "Threshold", "bNegate"}
    _check_keys(predicate, allowed, path, report)
    op = _expect(predicate, "Op", str, path, report, required=True)
    if op is None:
        return
    if op not in PREDICATE_OPS:
        report.error(f"{path}.Op", f"unknown ECWPredicateOp {op!r}")
        return
    _expect(predicate, "SubjectID", str, path, report)
    _expect(predicate, "TargetID", str, path, report)
    _expect(predicate, "TagOrKey", str, path, report)
    _expect(predicate, "ExpectedValue", str, path, report)
    _expect(predicate, "Threshold", int, path, report)
    _expect(predicate, "bNegate", bool, path, report)

    subject = predicate.get("SubjectID")
    target = predicate.get("TargetID")
    tag = predicate.get("TagOrKey")
    threshold = predicate.get("Threshold", 0)
    if op == "NPCBeliefMatches" and not _nonempty(subject):
        report.error(f"{path}.SubjectID", "NPCBeliefMatches requires a non-empty NPC ID")
    if op == "NPCBeliefMatches" and ids and _nonempty(subject) and subject not in ids.npcs:
        report.error(f"{path}.SubjectID", f"unknown NPC {subject!r}")
    if op == "ZoneFlagEquals":
        if tag not in ZONE_FLAGS:
            report.error(f"{path}.TagOrKey", f"ZoneFlagEquals key {tag!r} is not in the closed whitelist")
        if ids and _nonempty(subject) and subject not in ids.zones:
            report.error(f"{path}.SubjectID", f"unknown zone {subject!r}")
    if op in {"FactionRelationGE", "FactionRelationLE", "EntityRelationGE"}:
        if not _is_int(threshold) or not -100 <= threshold <= 100:
            report.error(f"{path}.Threshold", "relation threshold must be in [-100, 100]")
    if op == "ContainerHasItem" and ids and _nonempty(tag) and tag not in ids.items and tag != "Item_PlayerCoins":
        report.error(f"{path}.TagOrKey", f"unknown item {tag!r}")
    if op == "ContainerHasTag":
        if not _nonempty(tag):
            report.error(f"{path}.TagOrKey", "ContainerHasTag requires a non-empty causal tag")
        elif ids and ids.item_tags and tag not in ids.item_tags:
            report.error(f"{path}.TagOrKey", f"unknown item causal tag {tag!r}")
    if op == "ZoneControlledBy" and ids:
        if _nonempty(subject) and subject not in ids.zones:
            report.error(f"{path}.SubjectID", f"unknown zone {subject!r}")
        if _nonempty(target) and target not in ids.factions:
            report.error(f"{path}.TargetID", f"unknown faction {target!r}")
    if op in {"FactionRelationGE", "FactionRelationLE"} and ids:
        if _nonempty(subject) and subject != "Player" and subject not in ids.factions:
            report.error(f"{path}.SubjectID", f"unknown faction {subject!r}")
        if _nonempty(target) and target not in ids.factions:
            report.error(f"{path}.TargetID", f"unknown faction {target!r}")
    if op in {"EntityDead", "EntityStateEquals", "GlobalFactPresent", "DealCompleted"} and not (
        _nonempty(subject) or _nonempty(tag)
    ):
        report.error(path, f"{op} requires SubjectID or TagOrKey")


def validate_predicate_groups(
    groups: Any,
    path: str,
    report: Report,
    *,
    required: bool,
    ids: "PackIds | None" = None,
) -> None:
    if groups is None:
        if required:
            report.error(path, "must contain at least one predicate group")
        return
    if not isinstance(groups, list):
        report.error(path, "expected array of predicate groups")
        return
    if required and not groups:
        report.error(path, "must contain at least one predicate group")
        return
    for group_index, group in enumerate(groups):
        group_path = f"{path}[{group_index}]"
        if not isinstance(group, dict):
            report.error(group_path, "predicate group must be an object")
            continue
        _check_keys(group, {"Predicates"}, group_path, report)
        predicates = group.get("Predicates")
        if not isinstance(predicates, list) or not predicates:
            report.error(f"{group_path}.Predicates", "must be a non-empty array")
            continue
        for predicate_index, predicate in enumerate(predicates):
            if not isinstance(predicate, dict):
                report.error(f"{group_path}.Predicates[{predicate_index}]", "predicate must be an object")
            else:
                validate_predicate(predicate, f"{group_path}.Predicates[{predicate_index}]", report, ids)


@dataclass
class PackIds:
    factions: set[str] = field(default_factory=set)
    zones: set[str] = field(default_factory=set)
    items: set[str] = field(default_factory=set)
    item_tags: set[str] = field(default_factory=set)
    npcs: set[str] = field(default_factory=set)
    props: set[str] = field(default_factory=set)
    quests: set[str] = field(default_factory=set)
    objectives: set[str] = field(default_factory=set)
    hooks: set[str] = field(default_factory=set)

    @property
    def entities(self) -> set[str]:
        return self.npcs | self.props | self.items | self.zones | self.quests | self.objectives | self.hooks


def _unique(ids: set[str], value: str, path: str, report: Report) -> None:
    if not value:
        report.error(path, "empty ID")
        return
    if value in ids:
        report.error(path, f"duplicate ID {value!r}")
    ids.add(value)


def _collect_ids(data: dict[str, Any], report: Report) -> PackIds:
    ids = PackIds()
    for index, faction in enumerate(data.get("Factions") or []):
        if isinstance(faction, dict):
            _unique(ids.factions, faction.get("FactionID", ""), f"Factions[{index}].FactionID", report)
    for index, zone in enumerate(data.get("Zones") or []):
        if isinstance(zone, dict):
            _unique(ids.zones, zone.get("ZoneID", ""), f"Zones[{index}].ZoneID", report)
    for index, item in enumerate(data.get("ItemOntologies") or []):
        if isinstance(item, dict):
            _unique(ids.items, item.get("ItemID", ""), f"ItemOntologies[{index}].ItemID", report)
            for tag_val in (item.get("CausalTags") or []):
                if isinstance(tag_val, str) and tag_val.strip():
                    ids.item_tags.add(tag_val.strip())
            for prop_val in (item.get("CausalProperties") or []):
                if isinstance(prop_val, str) and prop_val.strip():
                    ids.item_tags.add(prop_val.strip())
    for index, npc in enumerate(data.get("NPCs") or []):
        if isinstance(npc, dict):
            _unique(ids.npcs, npc.get("NPCID", ""), f"NPCs[{index}].NPCID", report)
    for index, prop in enumerate(data.get("Props") or []):
        if isinstance(prop, dict):
            _unique(ids.props, prop.get("PropID", ""), f"Props[{index}].PropID", report)
    for quest_index, quest in enumerate(data.get("QuestFrames") or []):
        if not isinstance(quest, dict):
            continue
        _unique(ids.quests, quest.get("QuestID", ""), f"QuestFrames[{quest_index}].QuestID", report)
        for objective_index, objective in enumerate(quest.get("Objectives") or []):
            if not isinstance(objective, dict):
                continue
            _unique(
                ids.objectives,
                objective.get("ObjectiveID", ""),
                f"QuestFrames[{quest_index}].Objectives[{objective_index}].ObjectiveID",
                report,
            )
            for hook_index, hook in enumerate(objective.get("InteractionHooks") or []):
                if isinstance(hook, dict):
                    _unique(
                        ids.hooks,
                        hook.get("HookID", ""),
                        f"QuestFrames[{quest_index}].Objectives[{objective_index}].InteractionHooks[{hook_index}].HookID",
                        report,
                    )
    return ids


def validate_hook(hook: dict[str, Any], path: str, report: Report, ids: PackIds | None = None) -> None:
    allowed = {
        "HookID",
        "QuestID",
        "TargetNPCOrPropID",
        "PlayerOptionLabel",
        "RequiredSkillName",
        "SkillCheckDC",
        "BonusFactIDs",
        "EvidenceBonusPerFact",
        "RequiredItemOrFactID",
        "OnSelectEffectPredicate",
        "InvalidationPredicateGroups",
        "ImmediateNPCReaction",
        "bOneShot",
        "bConsumed",
    }
    _check_keys(hook, allowed, path, report)
    for required in ("HookID", "TargetNPCOrPropID", "PlayerOptionLabel"):
        value = _expect(hook, required, str, path, report, required=True)
        if value is not None and not value.strip():
            report.error(f"{path}.{required}", "must be non-empty")
    _expect(hook, "QuestID", str, path, report)
    _expect(hook, "RequiredSkillName", str, path, report)
    _expect(hook, "SkillCheckDC", int, path, report)
    _string_array(hook, "BonusFactIDs", path, report)
    _expect(hook, "EvidenceBonusPerFact", int, path, report)
    _expect(hook, "RequiredItemOrFactID", str, path, report)
    _expect(hook, "ImmediateNPCReaction", str, path, report)
    _expect(hook, "bOneShot", bool, path, report)
    _expect(hook, "bConsumed", bool, path, report)
    target = hook.get("TargetNPCOrPropID")
    if ids and _nonempty(target) and target not in ids.entities:
        report.error(f"{path}.TargetNPCOrPropID", f"unknown entity {target!r}")
    effect = hook.get("OnSelectEffectPredicate")
    if effect is not None:
        if not isinstance(effect, dict):
            report.error(f"{path}.OnSelectEffectPredicate", "expected object")
        else:
            validate_predicate(effect, f"{path}.OnSelectEffectPredicate", report, ids)
    validate_predicate_groups(
        hook.get("InvalidationPredicateGroups"),
        f"{path}.InvalidationPredicateGroups",
        report,
        required=True,
        ids=ids,
    )


def validate_effect(effect: dict[str, Any], path: str, report: Report) -> None:
    allowed = {
        "EffectType",
        "SubjectID",
        "TargetID",
        "KeyOrItemID",
        "StringValue",
        "IntValue",
        "FloatValue",
    }
    _check_keys(effect, allowed, path, report)
    if not _nonempty(effect.get("EffectType")):
        report.error(f"{path}.EffectType", "must be non-empty")
    for key in ("SubjectID", "TargetID", "KeyOrItemID", "StringValue"):
        _expect(effect, key, str, path, report)
    _expect(effect, "IntValue", int, path, report)
    _expect(effect, "FloatValue", float, path, report)


def validate_content_pack(data: dict[str, Any]) -> Report:
    report = Report()
    if not isinstance(data, dict):
        report.error("ContentPack", "root must be an object")
        return report
    top_allowed = {
        "SchemaVersion",
        "PackID",
        "SceneName",
        "PlayerStart",
        "Ground",
        "StartingCoins",
        "CrisisSeconds",
        "WorldTruth",
        "ExposedWorldTruthKeys",
        "PropagatableEventTags",
        "AuthorityRoleTags",
        "EnvironmentLabels",
        "EntityDisplayNames",
        "MetadataStrings",
        "LLMSystemPrompts",
        "Factions",
        "FactionMatrixSeeds",
        "Zones",
        "ItemOntologies",
        "InteractionRules",
        "DialogueRules",
        "EvidenceWeightRules",
        "QuestFrames",
        "CompassPOIs",
        "SaveLandmarks",
        "NPCs",
        "Props",
    }
    _check_keys(data, top_allowed, "ContentPack", report)
    schema_version = _expect(data, "SchemaVersion", int, "ContentPack", report, required=True)
    if schema_version not in {2, 3}:
        report.error("ContentPack.SchemaVersion", "must be 2 or 3")
    for required in ("PackID", "SceneName"):
        if not _nonempty(data.get(required)):
            report.error(f"ContentPack.{required}", "must be a non-empty string")

    player_start = _expect(data, "PlayerStart", dict, "ContentPack", report)
    if player_start is not None:
        _check_keys(player_start, {"Location", "Yaw"}, "ContentPack.PlayerStart", report)
        _vector(player_start, "Location", "ContentPack.PlayerStart", report, 3)
        _expect(player_start, "Yaw", float, "ContentPack.PlayerStart", report)
    ground = _expect(data, "Ground", dict, "ContentPack", report)
    if ground is not None:
        _check_keys(ground, {"Center", "Extent", "Material"}, "ContentPack.Ground", report)
        _vector(ground, "Center", "ContentPack.Ground", report, 3)
        _vector(ground, "Extent", "ContentPack.Ground", report, 2)
        _expect(ground, "Material", str, "ContentPack.Ground", report)
    _expect(data, "StartingCoins", int, "ContentPack", report)
    _expect(data, "CrisisSeconds", float, "ContentPack", report)

    ids = _collect_ids(data, report)
    world_truth = _string_map(data, "WorldTruth", "ContentPack", report)
    for key in world_truth:
        if not key.startswith("Truth."):
            report.error(f"ContentPack.WorldTruth.{key}", "WorldTruth keys must start with Truth.")
    exposed = _string_array(data, "ExposedWorldTruthKeys", "ContentPack", report)
    for index, key in enumerate(exposed):
        if key not in world_truth:
            report.error(f"ContentPack.ExposedWorldTruthKeys[{index}]", f"{key!r} is not declared in WorldTruth")
    _string_array(data, "PropagatableEventTags", "ContentPack", report)
    _string_array(data, "AuthorityRoleTags", "ContentPack", report)
    _string_array(data, "EnvironmentLabels", "ContentPack", report)
    _string_map(data, "EntityDisplayNames", "ContentPack", report)
    _string_map(data, "MetadataStrings", "ContentPack", report)
    _string_map(data, "LLMSystemPrompts", "ContentPack", report)

    faction_allowed = {
        "FactionID",
        "DisplayName",
        "InitialPlayerReputation",
        "AuthorityCapabilityTags",
        "ProtectedClass",
        "AssaultBounty",
    }
    for index, faction in enumerate(_object_array(data, "Factions", "ContentPack", report)):
        path = f"ContentPack.Factions[{index}]"
        _check_keys(faction, faction_allowed, path, report)
        for key in ("FactionID", "DisplayName"):
            if not _nonempty(faction.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        reputation = _expect(faction, "InitialPlayerReputation", int, path, report)
        if reputation is not None and not -100 <= reputation <= 100:
            report.error(f"{path}.InitialPlayerReputation", "must be in [-100, 100]")
        _string_array(faction, "AuthorityCapabilityTags", path, report)
        _expect(faction, "ProtectedClass", bool, path, report)
        _expect(faction, "AssaultBounty", int, path, report)

    for index, seed in enumerate(_object_array(data, "FactionMatrixSeeds", "ContentPack", report)):
        path = f"ContentPack.FactionMatrixSeeds[{index}]"
        _check_keys(seed, {"FactionA", "FactionB", "Relation"}, path, report)
        for key in ("FactionA", "FactionB"):
            value = _expect(seed, key, str, path, report, required=True)
            if value and value not in ids.factions:
                report.error(f"{path}.{key}", f"unknown faction {value!r}")
        relation = _expect(seed, "Relation", int, path, report)
        if relation is not None and not -100 <= relation <= 100:
            report.error(f"{path}.Relation", "must be in [-100, 100]")

    zone_allowed = {
        "ZoneID",
        "DisplayName",
        "Center",
        "Extent",
        "ControllingFactionID",
        "AlertStateTag",
        "ZoneFlags",
        "EnterEventTag",
        "EnterFactID",
        "EnterFactText",
        "ArchwayFallbacks",
    }
    for index, zone in enumerate(_object_array(data, "Zones", "ContentPack", report)):
        path = f"ContentPack.Zones[{index}]"
        _check_keys(zone, zone_allowed, path, report)
        for key in ("ZoneID", "DisplayName"):
            if not _nonempty(zone.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        _vector(zone, "Center", path, report, 3)
        _vector(zone, "Extent", path, report, 3)
        controlling = _expect(zone, "ControllingFactionID", str, path, report)
        if controlling and controlling not in ids.factions:
            report.error(f"{path}.ControllingFactionID", f"unknown faction {controlling!r}")
        _expect(zone, "AlertStateTag", str, path, report)
        flags = _string_map(zone, "ZoneFlags", path, report)
        for key in flags:
            if key not in ZONE_FLAGS:
                report.error(f"{path}.ZoneFlags.{key}", "key is not in the closed whitelist")
        for key in ("EnterEventTag", "EnterFactID", "EnterFactText"):
            _expect(zone, key, str, path, report)
        for arch_index, arch in enumerate(_object_array(zone, "ArchwayFallbacks", path, report)):
            arch_path = f"{path}.ArchwayFallbacks[{arch_index}]"
            _check_keys(arch, {"ArchwayID", "Location", "AxisRangeMin", "AxisRangeMax"}, arch_path, report)
            _expect(arch, "ArchwayID", str, arch_path, report, required=True)
            _vector(arch, "Location", arch_path, report, 3)
            _vector(arch, "AxisRangeMin", arch_path, report, 2)
            _vector(arch, "AxisRangeMax", arch_path, report, 2)

    item_allowed = {
        "ItemID",
        "DisplayName",
        "Description",
        "Category",
        "Rarity",
        "IconGlyph",
        "IconColor",
        "CausalProperties",
        "CausalTags",
        "bCanPlant",
        "bContraband",
        "bUsable",
        "bReadable",
        "HealAmount",
        "APAmount",
        "UnitWeight",
        "UnitValue",
        "OnDestroyTruthKey",
        "DocumentFactID",
        "DocumentTitle",
        "DocumentBody",
    }
    for index, item in enumerate(_object_array(data, "ItemOntologies", "ContentPack", report)):
        path = f"ContentPack.ItemOntologies[{index}]"
        _check_keys(item, item_allowed, path, report)
        for key in ("ItemID", "DisplayName"):
            if not _nonempty(item.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        _expect(item, "Description", str, path, report)
        category = _expect(item, "Category", str, path, report)
        if category is not None and category not in ITEM_CATEGORIES:
            report.error(f"{path}.Category", f"unknown category {category!r}")
        rarity = _expect(item, "Rarity", str, path, report)
        if rarity is not None and rarity not in ITEM_RARITIES:
            report.error(f"{path}.Rarity", f"unknown rarity {rarity!r}")
        _expect(item, "IconGlyph", str, path, report)
        _vector(item, "IconColor", path, report, 4)
        _string_array(item, "CausalProperties", path, report)
        _string_array(item, "CausalTags", path, report)
        for key in ("bCanPlant", "bContraband", "bUsable", "bReadable"):
            _expect(item, key, bool, path, report)
        for key in ("HealAmount", "APAmount", "UnitWeight"):
            _expect(item, key, float, path, report)
        _expect(item, "UnitValue", int, path, report)
        for key in ("OnDestroyTruthKey", "DocumentFactID", "DocumentTitle", "DocumentBody"):
            _expect(item, key, str, path, report)

    _validate_npcs(data, ids, report)
    _validate_props(data, ids, report)
    _validate_rules(data, ids, report)
    _validate_quests(data, ids, report)
    _validate_pois(data, ids, report)
    return report


def _validate_item_ref(item: dict[str, Any], path: str, ids: PackIds, report: Report) -> None:
    _check_keys(item, {"ItemID", "Count", "Weight", "Value", "bStolen", "bCanPlant"}, path, report)
    item_id = _expect(item, "ItemID", str, path, report, required=True)
    if item_id and item_id not in ids.items and item_id != "Item_PlayerCoins":
        report.error(f"{path}.ItemID", f"unknown item {item_id!r}")
    _expect(item, "Count", int, path, report)
    _expect(item, "Weight", float, path, report)
    _expect(item, "Value", int, path, report)
    _expect(item, "bStolen", bool, path, report)
    _expect(item, "bCanPlant", bool, path, report)


def _validate_npcs(data: dict[str, Any], ids: PackIds, report: Report) -> None:
    npc_allowed = {
        "NPCID",
        "DisplayName",
        "Faction",
        "Location",
        "Yaw",
        "RoleTags",
        "Capabilities",
        "AllowedVerbs",
        "ValidTargets",
        "InitialBeliefs",
        "PocketItems",
        "AllowedIntents",
        "AcceptableChipTags",
        "ItemOrServiceCoinCost",
        "HTNMethodTableID",
        "InitialRelations",
        "RelationNotes",
        "TimelessPersona",
        "SpecialStats",
        "bPreferDynamicDialogueContext",
        "AvatarColor",
        "DefaultPackages",
        "TerritoryRule",
        "HTNMethods",
        "KeyAnchors",
        "VisualRolePieces",
        "NegotiableGrants",
    }
    package_allowed = {
        "PackageName",
        "PackageType",
        "Priority",
        "AnchorLocation",
        "WanderRadius",
        "AcceptanceRadius",
        "PatrolWaypoints",
        "bUseScheduleWindow",
        "ScheduleStartHour",
        "ScheduleEndHour",
        "DesiredSlotActionTag",
        "SmartObjectSearchRadius",
        "DwellTimeMin",
        "DwellTimeMax",
        "WorkGestureOverride",
        "bLoopWorkGesture",
        "TraitUtilityModifiers",
        "IdleBarks",
    }
    territory_allowed = {
        "ZoneID",
        "ZoneCenter",
        "ZoneRadius",
        "GuardHomeAnchor",
        "LeashDistance",
        "RequiredPassFactTag",
        "RequiredTruthOrBeliefKey",
        "RequiredInventoryPassItemID",
        "AdditionalPassItemIDs",
        "bAllowPeacefulArrestPrompt",
        "WarningGraceSeconds",
    }
    htn_allowed = {
        "MethodID",
        "CompoundTaskID",
        "PreconditionGroups",
        "SubTasks",
        "BaseUtility",
        "OnCompleteEffects",
    }
    anchor_allowed = {
        "AnchorID",
        "ParentAnchorID",
        "RelatedQuestID",
        "ConditionGroups",
        "PlayerOptionLabel",
        "RequiredSkillName",
        "SkillCheckDC",
        "NPCLine",
        "OnSelectPredicates",
        "bOneShot",
    }
    visual_allowed = {
        "PartName",
        "SocketName",
        "MeshShape",
        "Offset",
        "Rotation",
        "Scale",
        "Color",
        "bUseAvatarTint",
        "AvatarTintScale",
        "Roughness",
        "Metallic",
    }
    authority_role_tags = {"Role.Authority", "Role.Guard"}
    raw_authority_tags = data.get("AuthorityRoleTags")
    if isinstance(raw_authority_tags, list):
        authority_role_tags.update(tag for tag in raw_authority_tags if isinstance(tag, str))
    authority_factions = {
        faction.get("FactionID")
        for faction in data.get("Factions", [])
        if isinstance(faction, dict)
        and isinstance(faction.get("AuthorityCapabilityTags"), list)
        and faction.get("AuthorityCapabilityTags")
    }
    for index, npc in enumerate(_object_array(data, "NPCs", "ContentPack", report)):
        path = f"ContentPack.NPCs[{index}]"
        _check_keys(npc, npc_allowed, path, report)
        for key in ("NPCID", "DisplayName"):
            if not _nonempty(npc.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        faction = _expect(npc, "Faction", str, path, report)
        if faction and faction not in ids.factions:
            report.error(f"{path}.Faction", f"unknown faction {faction!r}")
        _vector(npc, "Location", path, report, 3)
        _expect(npc, "Yaw", float, path, report)
        for key in (
            "RoleTags",
            "Capabilities",
            "AllowedVerbs",
            "ValidTargets",
            "AllowedIntents",
            "AcceptableChipTags",
            "NegotiableGrants",
        ):
            _string_array(npc, key, path, report)
        role_tags = npc.get("RoleTags") if isinstance(npc.get("RoleTags"), list) else []
        capabilities = npc.get("Capabilities") if isinstance(npc.get("Capabilities"), list) else []
        in_authority_context = faction in authority_factions or any(
            tag in authority_role_tags for tag in role_tags if isinstance(tag, str)
        )
        if in_authority_context and "EnforceLaw" not in capabilities:
            report.error(f"{path}.Capabilities", "authority NPCs must declare EnforceLaw")
        for target_index, target in enumerate(npc.get("ValidTargets") or []):
            if isinstance(target, str) and target not in ids.entities and target != "Player":
                report.error(f"{path}.ValidTargets[{target_index}]", f"unknown entity {target!r}")
        beliefs = _string_map(npc, "InitialBeliefs", path, report)
        for key in beliefs:
            if not (key.startswith("Belief.") or key.startswith("Suspect.")):
                report.error(f"{path}.InitialBeliefs.{key}", "belief keys must start with Belief. or Suspect.")
        for item_index, item in enumerate(_object_array(npc, "PocketItems", path, report)):
            _validate_item_ref(item, f"{path}.PocketItems[{item_index}]", ids, report)
        _int_map(npc, "ItemOrServiceCoinCost", path, report)
        _expect(npc, "HTNMethodTableID", str, path, report)
        relations = _int_map(npc, "InitialRelations", path, report)
        for relation in relations.values():
            if not -100 <= relation <= 100:
                report.error(f"{path}.InitialRelations", "relation values must be in [-100, 100]")
        _string_map(npc, "RelationNotes", path, report)
        timeless_persona = _expect(npc, "TimelessPersona", str, path, report)
        if timeless_persona is not None:
            if not timeless_persona.strip():
                report.error(f"{path}.TimelessPersona", "must be non-empty when specified")
            else:
                for token in ("NPC_", "Item_", "Belief.", "Truth.", "Fact."):
                    if token in timeless_persona:
                        report.error(
                            f"{path}.TimelessPersona",
                            f"must not leak internal identifier token {token!r}",
                        )
                        break
                for stale in PERISHABLE_PERSONA_PATTERNS:
                    if stale in timeless_persona:
                        report.error(
                            f"{path}.TimelessPersona",
                            f"contains perishable crisis prose {stale!r}; keep persona timeless",
                        )
                        break
        _int_map(npc, "SpecialStats", path, report)
        _expect(npc, "bPreferDynamicDialogueContext", bool, path, report)
        _vector(npc, "AvatarColor", path, report, 4)

        for package_index, package in enumerate(_object_array(npc, "DefaultPackages", path, report)):
            package_path = f"{path}.DefaultPackages[{package_index}]"
            _check_keys(package, package_allowed, package_path, report)
            for key in ("PackageName", "PackageType"):
                if not _nonempty(package.get(key)):
                    report.error(f"{package_path}.{key}", "must be non-empty")
            _expect(package, "Priority", int, package_path, report)
            _vector(package, "AnchorLocation", package_path, report, 3)
            for key in (
                "WanderRadius",
                "AcceptanceRadius",
                "ScheduleStartHour",
                "ScheduleEndHour",
                "SmartObjectSearchRadius",
                "DwellTimeMin",
                "DwellTimeMax",
            ):
                _expect(package, key, float, package_path, report)
            for waypoint_index, waypoint in enumerate(package.get("PatrolWaypoints") or []):
                if not isinstance(waypoint, list) or len(waypoint) != 3 or any(
                    not _is_number(value) for value in waypoint
                ):
                    report.error(
                        f"{package_path}.PatrolWaypoints[{waypoint_index}]",
                        "expected [x, y, z]",
                    )
            _expect(package, "bUseScheduleWindow", bool, package_path, report)
            _expect(package, "DesiredSlotActionTag", str, package_path, report)
            _expect(package, "WorkGestureOverride", str, package_path, report)
            _expect(package, "bLoopWorkGesture", bool, package_path, report)
            _int_map(package, "TraitUtilityModifiers", package_path, report)
            idle_barks = _expect(package, "IdleBarks", list, package_path, report)
            if idle_barks is not None:
                for bark_index, bark_val in enumerate(idle_barks):
                    if not isinstance(bark_val, str) or not bark_val.strip():
                        report.error(
                            f"{package_path}.IdleBarks[{bark_index}]",
                            "expected non-empty string",
                        )

        territory = _expect(npc, "TerritoryRule", dict, path, report)
        if territory is not None:
            territory_path = f"{path}.TerritoryRule"
            _check_keys(territory, territory_allowed, territory_path, report)
            zone_id = _expect(territory, "ZoneID", str, territory_path, report)
            if zone_id and zone_id not in ids.zones:
                report.error(f"{territory_path}.ZoneID", f"unknown zone {zone_id!r}")
            _vector(territory, "ZoneCenter", territory_path, report, 3)
            _vector(territory, "GuardHomeAnchor", territory_path, report, 3)
            for key in ("ZoneRadius", "LeashDistance", "WarningGraceSeconds"):
                _expect(territory, key, float, territory_path, report)
            for key in ("RequiredPassFactTag", "RequiredTruthOrBeliefKey", "RequiredInventoryPassItemID"):
                _expect(territory, key, str, territory_path, report)
            required_item = territory.get("RequiredInventoryPassItemID")
            if required_item and required_item not in ids.items:
                report.error(f"{territory_path}.RequiredInventoryPassItemID", f"unknown item {required_item!r}")
            extra_passes = _string_array(territory, "AdditionalPassItemIDs", territory_path, report)
            for pass_idx, pass_id in enumerate(extra_passes):
                if pass_id not in ids.items:
                    report.error(
                        f"{territory_path}.AdditionalPassItemIDs[{pass_idx}]",
                        f"unknown item {pass_id!r}",
                    )
            _expect(territory, "bAllowPeacefulArrestPrompt", bool, territory_path, report)

        for method_index, method in enumerate(_object_array(npc, "HTNMethods", path, report)):
            method_path = f"{path}.HTNMethods[{method_index}]"
            _check_keys(method, htn_allowed, method_path, report)
            for key in ("MethodID", "CompoundTaskID"):
                if not _nonempty(method.get(key)):
                    report.error(f"{method_path}.{key}", "must be non-empty")
            task = method.get("CompoundTaskID")
            if task and task not in HTN_TASKS:
                report.error(f"{method_path}.CompoundTaskID", f"unknown HTN compound task {task!r}")
            validate_predicate_groups(
                method.get("PreconditionGroups"),
                f"{method_path}.PreconditionGroups",
                report,
                required=False,
                ids=ids,
            )
            _string_array(method, "SubTasks", method_path, report)
            _expect(method, "BaseUtility", int, method_path, report)
            for effect_index, effect in enumerate(_object_array(method, "OnCompleteEffects", method_path, report)):
                validate_effect(effect, f"{method_path}.OnCompleteEffects[{effect_index}]", report)

        npc_anchors = _object_array(npc, "KeyAnchors", path, report)
        anchor_parent_map: dict[str, tuple[str, str]] = {}
        seen_anchor_ids: set[str] = set()
        for anchor_index, anchor in enumerate(npc_anchors):
            anchor_path = f"{path}.KeyAnchors[{anchor_index}]"
            _check_keys(anchor, anchor_allowed, anchor_path, report)
            for key in ("AnchorID", "PlayerOptionLabel", "NPCLine"):
                if not _nonempty(anchor.get(key)):
                    report.error(f"{anchor_path}.{key}", "must be non-empty")
            anchor_id = anchor.get("AnchorID")
            if _nonempty(anchor_id):
                if anchor_id in seen_anchor_ids:
                    report.error(f"{anchor_path}.AnchorID", f"duplicate AnchorID {anchor_id!r} on NPC")
                seen_anchor_ids.add(anchor_id)
            parent_id = _expect(anchor, "ParentAnchorID", str, anchor_path, report)
            if _nonempty(anchor_id) and _nonempty(parent_id):
                anchor_parent_map[anchor_id] = (parent_id, anchor_path)
            related_quest = _expect(anchor, "RelatedQuestID", str, anchor_path, report)
            if _nonempty(related_quest) and ids.quests and related_quest not in ids.quests:
                report.error(f"{anchor_path}.RelatedQuestID", f"unknown quest {related_quest!r}")
            validate_predicate_groups(
                anchor.get("ConditionGroups"),
                f"{anchor_path}.ConditionGroups",
                report,
                required=False,
                ids=ids,
            )
            _expect(anchor, "RequiredSkillName", str, anchor_path, report)
            _expect(anchor, "SkillCheckDC", int, anchor_path, report)
            _expect(anchor, "bOneShot", bool, anchor_path, report)
            for predicate_index, predicate in enumerate(anchor.get("OnSelectPredicates") or []):
                if not isinstance(predicate, dict):
                    report.error(f"{anchor_path}.OnSelectPredicates[{predicate_index}]", "expected object")
                else:
                    validate_predicate(
                        predicate,
                        f"{anchor_path}.OnSelectPredicates[{predicate_index}]",
                        report,
                        ids,
                    )
        for anchor_id, (parent_id, anchor_path) in anchor_parent_map.items():
            if parent_id == anchor_id:
                report.error(f"{anchor_path}.ParentAnchorID", f"self-referential ParentAnchorID {parent_id!r}")
            elif parent_id not in seen_anchor_ids:
                report.error(f"{anchor_path}.ParentAnchorID", f"unknown ParentAnchorID {parent_id!r} on same NPC")
            else:
                visited = {anchor_id}
                cur = parent_id
                depth = 1
                while cur in anchor_parent_map:
                    if cur in visited:
                        report.error(f"{anchor_path}.ParentAnchorID", f"cycle detected involving {cur!r}")
                        break
                    visited.add(cur)
                    cur = anchor_parent_map[cur][0]
                    depth += 1
                    if depth > 4:
                        report.error(f"{anchor_path}.ParentAnchorID", f"shallow dialogue tree depth exceeds 4 at {anchor_id!r}")
                        break

        for visual_index, visual in enumerate(_object_array(npc, "VisualRolePieces", path, report)):
            visual_path = f"{path}.VisualRolePieces[{visual_index}]"
            _check_keys(visual, visual_allowed, visual_path, report)
            for key in ("PartName", "SocketName", "MeshShape"):
                _expect(visual, key, str, visual_path, report)
            _vector(visual, "Offset", visual_path, report, 3)
            _vector(visual, "Rotation", visual_path, report, 3)
            _vector(visual, "Scale", visual_path, report, 3)
            _vector(visual, "Color", visual_path, report, 4)
            for key in ("bUseAvatarTint",):
                _expect(visual, key, bool, visual_path, report)
            for key in ("AvatarTintScale", "Roughness", "Metallic"):
                _expect(visual, key, float, visual_path, report)


def _validate_props(data: dict[str, Any], ids: PackIds, report: Report) -> None:
    prop_allowed = {
        "PropID",
        "Type",
        "DisplayName",
        "InteractVerb",
        "Location",
        "Yaw",
        "bIsLocked",
        "RequiredKeyID",
        "bAllowLockpickItem",
        "bRequireStealthCrouch",
        "PrimaryItem",
        "PrimaryItemName",
        "OwnerID",
        "ExtraItems",
        "InspectionLead",
        "InvestigationPrompt",
        "InvestigationResult",
        "InvestigationFactID",
        "InvestigationTruthKey",
        "PropTags",
        "SmartObjectSlots",
        "MilestoneFactID",
        "MilestoneFactText",
        "OnOpenTruthKey",
        "OnDestroyTruthTemplate",
        "BurnableItems",
        "DocumentTitle",
        "DocumentBody",
        "DocumentFactID",
    }
    slot_allowed = {
        "SlotID",
        "ActionTag",
        "LocalOffset",
        "LocalRotation",
        "GestureName",
        "bUseUpperBodySlot",
        "UtilityWeight",
    }
    for index, prop in enumerate(_object_array(data, "Props", "ContentPack", report)):
        path = f"ContentPack.Props[{index}]"
        _check_keys(prop, prop_allowed, path, report)
        for key in ("PropID", "DisplayName"):
            if not _nonempty(prop.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        prop_type = _expect(prop, "Type", str, path, report)
        if prop_type is not None and prop_type not in INTERACTABLE_TYPES:
            report.error(f"{path}.Type", f"unknown interactable type {prop_type!r}")
        _expect(prop, "InteractVerb", str, path, report)
        _vector(prop, "Location", path, report, 3)
        _expect(prop, "Yaw", float, path, report)
        for key in ("bIsLocked", "bAllowLockpickItem", "bRequireStealthCrouch"):
            _expect(prop, key, bool, path, report)
        key_id = _expect(prop, "RequiredKeyID", str, path, report)
        if key_id and key_id not in ids.items:
            report.error(f"{path}.RequiredKeyID", f"unknown item {key_id!r}")
        primary = _expect(prop, "PrimaryItem", dict, path, report)
        if primary is not None:
            _validate_item_ref(primary, f"{path}.PrimaryItem", ids, report)
        for item_index, item in enumerate(_object_array(prop, "ExtraItems", path, report)):
            _validate_item_ref(item, f"{path}.ExtraItems[{item_index}]", ids, report)
        for key in (
            "PrimaryItemName",
            "OwnerID",
            "InspectionLead",
            "InvestigationPrompt",
            "InvestigationResult",
            "InvestigationFactID",
            "InvestigationTruthKey",
            "MilestoneFactID",
            "MilestoneFactText",
            "OnOpenTruthKey",
            "OnDestroyTruthTemplate",
            "DocumentTitle",
            "DocumentBody",
            "DocumentFactID",
        ):
            _expect(prop, key, str, path, report)
        _string_array(prop, "PropTags", path, report)
        burnable = _string_array(prop, "BurnableItems", path, report)
        for burn_index, item_id in enumerate(burnable):
            if item_id not in ids.items:
                report.error(f"{path}.BurnableItems[{burn_index}]", f"unknown item {item_id!r}")
        for slot_index, slot in enumerate(_object_array(prop, "SmartObjectSlots", path, report)):
            slot_path = f"{path}.SmartObjectSlots[{slot_index}]"
            _check_keys(slot, slot_allowed, slot_path, report)
            for key in ("SlotID", "ActionTag", "GestureName"):
                _expect(slot, key, str, slot_path, report)
            _vector(slot, "LocalOffset", slot_path, report, 3)
            _vector(slot, "LocalRotation", slot_path, report, 3)
            _expect(slot, "bUseUpperBodySlot", bool, slot_path, report)
            _expect(slot, "UtilityWeight", float, slot_path, report)


def _validate_rules(data: dict[str, Any], ids: PackIds, report: Report) -> None:
    rule_allowed = {
        "RuleID",
        "TriggerAction",
        "ActorNPCID",
        "TargetID",
        "RequiredItemOrFactID",
        "ConditionGroups",
        "FeedbackRuleKey",
        "FallbackReactionLine",
        "NotificationMessage",
        "NotificationColor",
        "EmotionTag",
        "Effects",
    }
    for index, rule in enumerate(_object_array(data, "InteractionRules", "ContentPack", report)):
        path = f"ContentPack.InteractionRules[{index}]"
        _check_keys(rule, rule_allowed, path, report)
        if not _nonempty(rule.get("RuleID")):
            report.error(f"{path}.RuleID", "must be non-empty")
        for key in (
            "TriggerAction",
            "ActorNPCID",
            "TargetID",
            "RequiredItemOrFactID",
            "FeedbackRuleKey",
            "FallbackReactionLine",
            "NotificationMessage",
            "EmotionTag",
        ):
            _expect(rule, key, str, path, report)
        actor = rule.get("ActorNPCID")
        if actor and actor not in ids.npcs:
            report.error(f"{path}.ActorNPCID", f"unknown NPC {actor!r}")
        validate_predicate_groups(
            rule.get("ConditionGroups", []),
            f"{path}.ConditionGroups",
            report,
            required=False,
            ids=ids,
        )
        _vector(rule, "NotificationColor", path, report, 4)
        for effect_index, effect in enumerate(_object_array(rule, "Effects", path, report)):
            effect_path = f"{path}.Effects[{effect_index}]"
            validate_effect(effect, effect_path, report)
            if (
                ids.items
                and effect.get("EffectType") in {"AddItem", "RemoveItem"}
                and isinstance(effect.get("TargetID"), str)
                and effect["TargetID"]
                and effect["TargetID"] not in ids.items
            ):
                report.error(f"{effect_path}.TargetID", f"unknown item {effect['TargetID']!r}")

    dialogue_allowed = {
        "RuleKey",
        "SpeakerID",
        "SpeakerRoleTag",
        "RequiredTruthKey",
        "ConditionGroups",
        "EmotionTag",
        "Text",
        "Priority",
        "CooldownTurns",
    }
    known_rule_keys = {
        "Greeting_Default",
        "Greeting_Suspicious",
        "Greeting_Hostile",
        "AskStatus",
        "Action_ClaimReceived",
        "Action_EvidenceReceived",
        "Trade_BuyLockpick",
        "Service_AnalyzePoison",
        "Access_CellarVent",
        "Fallback_Default",
        "TradeOrOffer",
    }
    meta_values = {
        v for v in (data.get("MetadataStrings") or {}).values() if isinstance(v, str) and v
    }
    feedback_keys = {
        r.get("FeedbackRuleKey")
        for r in (data.get("InteractionRules") or [])
        if isinstance(r, dict) and isinstance(r.get("FeedbackRuleKey"), str) and r.get("FeedbackRuleKey")
    }
    greeting_default_speakers: set[str] = set()
    has_wildcard_greeting = False

    for index, rule in enumerate(_object_array(data, "DialogueRules", "ContentPack", report)):
        path = f"ContentPack.DialogueRules[{index}]"
        _check_keys(rule, dialogue_allowed, path, report)
        rule_key = rule.get("RuleKey")
        if not _nonempty(rule_key):
            report.error(f"{path}.RuleKey", "must be non-empty")
        elif rule_key == "OpeningPrompt":
            report.error(
                f"{path}.RuleKey",
                "deprecated RuleKey 'OpeningPrompt'; use 'Greeting_Default' to match CWDialogueSession",
            )
        elif (
            rule_key not in known_rule_keys
            and rule_key not in meta_values
            and rule_key not in feedback_keys
            and not rule_key.startswith(("L1_", "Present_", "Claim_"))
        ):
            report.error(
                f"{path}.RuleKey",
                f"unreferenced DialogueRule key {rule_key!r} (not queried by C++ or MetadataStrings)",
            )
        for key in ("SpeakerID", "SpeakerRoleTag", "RequiredTruthKey", "EmotionTag", "Text"):
            _expect(rule, key, str, path, report)
        speaker = rule.get("SpeakerID")
        if speaker and speaker not in ids.npcs:
            report.error(f"{path}.SpeakerID", f"unknown NPC {speaker!r}")
        validate_predicate_groups(
            rule.get("ConditionGroups"),
            f"{path}.ConditionGroups",
            report,
            required=False,
            ids=ids,
        )
        if rule_key == "Greeting_Default":
            if speaker:
                greeting_default_speakers.add(speaker)
            else:
                has_wildcard_greeting = True
        _expect(rule, "Priority", int, path, report)
        _expect(rule, "CooldownTurns", int, path, report)

    if ids.npcs and not has_wildcard_greeting:
        missing_greetings = sorted(ids.npcs - greeting_default_speakers)
        if missing_greetings:
            report.error(
                "ContentPack.DialogueRules",
                f"NPCs missing Greeting_Default rule (would hit R40 Fallback_Default): {missing_greetings}",
            )

    for index, rule in enumerate(_object_array(data, "EvidenceWeightRules", "ContentPack", report)):
        path = f"ContentPack.EvidenceWeightRules[{index}]"
        _check_keys(rule, {"FactID", "SuspectNPCID", "WeightBonus"}, path, report)
        _expect(rule, "FactID", str, path, report, required=True)
        suspect = _expect(rule, "SuspectNPCID", str, path, report, required=True)
        if suspect and suspect not in ids.npcs:
            report.error(f"{path}.SuspectNPCID", f"unknown NPC {suspect!r}")
        _expect(rule, "WeightBonus", int, path, report)


def _validate_quests(data: dict[str, Any], ids: PackIds, report: Report) -> None:
    schema_version = data.get("SchemaVersion", 2)
    quest_allowed = {
        "QuestID",
        "Title",
        "Summary",
        "MainObjectiveText",
        "InitialLifecycle",
        "InvolvedNPCs",
        "ScopeNPCs",
        "RequiredBeneficiaryNPCs",
        "InvolvedFactions",
        "ScopeFactions",
        "KeyItemTags",
        "ScopeItemTags",
        "KeyZones",
        "ScopeZones",
        "WatchedFacts",
        "HardInvariants",
        "ResolutionPredicateGroups",
        "ResolveConditionGroups",
        "FailConditionGroups",
        "OnConvergeWorldFacts",
        "Objectives",
        "NPCStakeHints",
        "ResolvedNPCStakeHints",
        "FailedNPCStakeHints",
        "BeliefUpdatesOnResolve",
    }
    belief_update_allowed = {
        "NPCID",
        "BeliefKey",
        "Value",
        "bPropagateToFaction",
    }
    objective_allowed = {
        "ObjectiveID",
        "LogSummary",
        "JumpablePolicy",
        "CompletionPredicateGroups",
        "InvalidationPredicateGroups",
        "InteractionHooks",
        "OnSkippedDefaultFacts",
    }
    for quest_index, quest in enumerate(_object_array(data, "QuestFrames", "ContentPack", report)):
        path = f"ContentPack.QuestFrames[{quest_index}]"
        _check_keys(quest, quest_allowed, path, report)
        for key in ("QuestID", "Title", "Summary"):
            if not _nonempty(quest.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        main_obj = _expect(quest, "MainObjectiveText", str, path, report)
        if schema_version == 3 and not _nonempty(main_obj):
            report.error(f"{path}.MainObjectiveText", "Schema v3 quests must define non-empty MainObjectiveText")
        lifecycle = _expect(quest, "InitialLifecycle", str, path, report)
        if lifecycle is not None and lifecycle not in LIFECYCLES:
            report.error(f"{path}.InitialLifecycle", f"unknown lifecycle {lifecycle!r}")
        for key in (
            "InvolvedNPCs",
            "ScopeNPCs",
            "RequiredBeneficiaryNPCs",
            "InvolvedFactions",
            "ScopeFactions",
            "KeyItemTags",
            "ScopeItemTags",
            "KeyZones",
            "ScopeZones",
            "WatchedFacts",
        ):
            _string_array(quest, key, path, report)
        for npc_field in ("InvolvedNPCs", "ScopeNPCs", "RequiredBeneficiaryNPCs"):
            for npc_index, npc_id in enumerate(quest.get(npc_field) or []):
                if npc_id not in ids.npcs:
                    report.error(f"{path}.{npc_field}[{npc_index}]", f"unknown NPC {npc_id!r}")
        for fac_field in ("InvolvedFactions", "ScopeFactions"):
            for faction_index, faction_id in enumerate(quest.get(fac_field) or []):
                if faction_id not in ids.factions:
                    report.error(f"{path}.{fac_field}[{faction_index}]", f"unknown faction {faction_id!r}")
        for zone_field in ("KeyZones", "ScopeZones"):
            for zone_index, zone_id in enumerate(quest.get(zone_field) or []):
                if zone_id not in ids.zones:
                    report.error(f"{path}.{zone_field}[{zone_index}]", f"unknown zone {zone_id!r}")
        if ids.items:
            for item_field in ("KeyItemTags", "ScopeItemTags"):
                for item_index, item_id in enumerate(quest.get(item_field) or []):
                    if item_id.startswith("Item_") and item_id not in ids.items:
                        report.error(f"{path}.{item_field}[{item_index}]", f"unknown item {item_id!r}")
        converge_facts = quest.get("OnConvergeWorldFacts")
        if converge_facts is not None:
            if not isinstance(converge_facts, list):
                report.error(f"{path}.OnConvergeWorldFacts", "expected array")
            else:
                for fact_idx, fact_entry in enumerate(converge_facts):
                    f_path = f"{path}.OnConvergeWorldFacts[{fact_idx}]"
                    if isinstance(fact_entry, str):
                        if not fact_entry.strip():
                            report.error(f_path, "must be non-empty string")
                    elif isinstance(fact_entry, dict):
                        _check_keys(fact_entry, {"EntryID", "DisplayName"}, f_path, report)
                        if not _nonempty(fact_entry.get("EntryID")):
                            report.error(f"{f_path}.EntryID", "must be non-empty")
                        _expect(fact_entry, "DisplayName", str, f_path, report)
                    else:
                        report.error(f_path, "expected string or {EntryID, DisplayName}")
        world_truth = data.get("WorldTruth") if isinstance(data.get("WorldTruth"), dict) else {}
        if world_truth:
            for fact_index, fact_key in enumerate(quest.get("WatchedFacts") or []):
                if fact_key.startswith("Truth.") and fact_key not in world_truth:
                    report.error(f"{path}.WatchedFacts[{fact_index}]", f"unknown WorldTruth key {fact_key!r}")
        _string_array(quest, "HardInvariants", path, report)
        hints = _string_map(quest, "NPCStakeHints", path, report)
        for key, value in hints.items():
            if not _nonempty(value):
                report.error(f"{path}.NPCStakeHints.{key}", "must be non-empty")
            if key not in ids.npcs and key not in ids.factions:
                report.error(f"{path}.NPCStakeHints.{key}", f"unknown NPC or faction {key!r}")
        resolved_hints = _string_map(quest, "ResolvedNPCStakeHints", path, report)
        for key, value in resolved_hints.items():
            if not _nonempty(value):
                report.error(f"{path}.ResolvedNPCStakeHints.{key}", "must be non-empty")
            if key not in ids.npcs and key not in ids.factions:
                report.error(f"{path}.ResolvedNPCStakeHints.{key}", f"unknown NPC or faction {key!r}")
        failed_hints = _string_map(quest, "FailedNPCStakeHints", path, report)
        for key, value in failed_hints.items():
            if not _nonempty(value):
                report.error(f"{path}.FailedNPCStakeHints.{key}", "must be non-empty")
            if key not in ids.npcs and key not in ids.factions:
                report.error(f"{path}.FailedNPCStakeHints.{key}", f"unknown NPC or faction {key!r}")
        for update_index, entry in enumerate(_object_array(quest, "BeliefUpdatesOnResolve", path, report)):
            entry_path = f"{path}.BeliefUpdatesOnResolve[{update_index}]"
            _check_keys(entry, belief_update_allowed, entry_path, report)
            npc_id = _expect(entry, "NPCID", str, entry_path, report, required=True)
            if npc_id is not None:
                if not npc_id.strip():
                    report.error(f"{entry_path}.NPCID", "must be non-empty")
                elif npc_id not in ids.npcs:
                    report.error(f"{entry_path}.NPCID", f"unknown NPC {npc_id!r}")
            belief_key = _expect(entry, "BeliefKey", str, entry_path, report, required=True)
            if belief_key is not None and not belief_key.strip():
                report.error(f"{entry_path}.BeliefKey", "must be non-empty")
            _expect(entry, "Value", str, entry_path, report)
            _expect(entry, "bPropagateToFaction", bool, entry_path, report)
        res_groups = quest.get("ResolutionPredicateGroups")
        if res_groups is None and quest.get("ResolveConditionGroups") is not None:
            res_groups = quest.get("ResolveConditionGroups")
        validate_predicate_groups(
            res_groups,
            f"{path}.ResolutionPredicateGroups",
            report,
            required=True,
            ids=ids,
        )
        validate_predicate_groups(
            quest.get("FailConditionGroups"),
            f"{path}.FailConditionGroups",
            report,
            required=False,
            ids=ids,
        )
        for objective_index, objective in enumerate(_object_array(quest, "Objectives", path, report)):
            objective_path = f"{path}.Objectives[{objective_index}]"
            _check_keys(objective, objective_allowed, objective_path, report)
            for key in ("ObjectiveID", "LogSummary"):
                if not _nonempty(objective.get(key)):
                    report.error(f"{objective_path}.{key}", "must be non-empty")
            jump = _expect(objective, "JumpablePolicy", str, objective_path, report)
            if jump is not None and jump not in JUMP_POLICIES:
                report.error(f"{objective_path}.JumpablePolicy", f"unknown policy {jump!r}")
            validate_predicate_groups(
                objective.get("CompletionPredicateGroups"),
                f"{objective_path}.CompletionPredicateGroups",
                report,
                required=True,
                ids=ids,
            )
            validate_predicate_groups(
                objective.get("InvalidationPredicateGroups"),
                f"{objective_path}.InvalidationPredicateGroups",
                report,
                required=False,
                ids=ids,
            )
            _object_array(objective, "OnSkippedDefaultFacts", objective_path, report)
            for hook_index, hook in enumerate(_object_array(objective, "InteractionHooks", objective_path, report)):
                validate_hook(
                    hook,
                    f"{objective_path}.InteractionHooks[{hook_index}]",
                    report,
                    ids,
                )

    interaction_rules = [r for r in (data.get("InteractionRules") or []) if isinstance(r, dict)]
    for quest_index, quest in enumerate(_object_array(data, "QuestFrames", "ContentPack", report)):
        for objective_index, objective in enumerate(quest.get("Objectives") or []):
            if not isinstance(objective, dict):
                continue
            for hook_index, hook in enumerate(objective.get("InteractionHooks") or []):
                if not isinstance(hook, dict):
                    continue
                req_item = hook.get("RequiredItemOrFactID")
                hook_id = hook.get("HookID")
                if (
                    isinstance(req_item, str)
                    and req_item.startswith("Item_")
                    and req_item != "Item_PlayerCoins"
                    and isinstance(hook_id, str)
                    and hook_id
                ):
                    has_remove_rule = any(
                        rule.get("TriggerAction") == hook_id
                        and any(
                            isinstance(eff, dict)
                            and eff.get("EffectType") == "RemoveItem"
                            and eff.get("TargetID") == req_item
                            for eff in (rule.get("Effects") or [])
                        )
                        for rule in interaction_rules
                    )
                    if not has_remove_rule:
                        hook_path = (
                            f"ContentPack.QuestFrames[{quest_index}]"
                            f".Objectives[{objective_index}].InteractionHooks[{hook_index}]"
                        )
                        report.warn(
                            hook_path,
                            f"item-triggered hook {hook_id!r} requires {req_item!r} "
                            f"but has no matching InteractionRules entry removing it",
                        )


def _validate_pois(data: dict[str, Any], ids: PackIds, report: Report) -> None:
    for index, poi in enumerate(_object_array(data, "CompassPOIs", "ContentPack", report)):
        path = f"ContentPack.CompassPOIs[{index}]"
        _check_keys(poi, {"POIID", "DisplayName", "Location", "Color", "TrackQuestObjectiveID"}, path, report)
        for key in ("POIID", "DisplayName"):
            if not _nonempty(poi.get(key)):
                report.error(f"{path}.{key}", "must be non-empty")
        _vector(poi, "Location", path, report, 3)
        _vector(poi, "Color", path, report, 4)
        objective = _expect(poi, "TrackQuestObjectiveID", str, path, report)
        if objective and objective != "None" and objective not in ids.objectives:
            report.error(f"{path}.TrackQuestObjectiveID", f"unknown objective {objective!r}")
    for index, landmark in enumerate(_object_array(data, "SaveLandmarks", "ContentPack", report)):
        path = f"ContentPack.SaveLandmarks[{index}]"
        _check_keys(landmark, {"Name", "Center", "Radius"}, path, report)
        if not _nonempty(landmark.get("Name")):
            report.error(f"{path}.Name", "must be non-empty")
        _vector(landmark, "Center", path, report, 3)
        _expect(landmark, "Radius", float, path, report)


def validate_quest_proposal(data: dict[str, Any]) -> Report:
    report = Report()
    if not isinstance(data, dict):
        report.error("QuestProposal", "root must be an object")
        return report
    allowed = {
        "SchemaVersion",
        "QuestID",
        "QuestEpoch",
        "SnapshotSeqID",
        "Actions",
        "CrossQuestSignals",
        "VisibilityHooks",
        "FactsToCommit",
    }
    _check_keys(data, allowed, "QuestProposal", report)
    if not _nonempty(data.get("QuestID")):
        report.error("QuestProposal.QuestID", "must be non-empty")
    _expect(data, "SchemaVersion", int, "QuestProposal", report)
    _expect(data, "QuestEpoch", int, "QuestProposal", report)
    _expect(data, "SnapshotSeqID", int, "QuestProposal", report)
    actions = _object_array(data, "Actions", "QuestProposal", report)
    if not actions:
        report.error("QuestProposal.Actions", "must contain at least one action")
    action_allowed = {
        "ActionType",
        "QuestID",
        "ObjectiveID",
        "TargetID",
        "HookID",
        "ResolutionOutcomeTag",
        "ReasonOrSummary",
        "LogSummary",
        "JumpablePolicy",
        "CompletionPredicateGroups",
        "InvalidationPredicateGroups",
        "InteractionHooks",
    }
    for index, action in enumerate(actions):
        path = f"QuestProposal.Actions[{index}]"
        _check_keys(action, action_allowed, path, report)
        action_type = _expect(action, "ActionType", str, path, report, required=True)
        if action_type in FORBIDDEN_QUEST_ACTIONS:
            report.error(f"{path}.ActionType", f"Pipeline A must not write NPC beliefs via {action_type}")
            continue
        if action_type not in QUEST_ACTIONS:
            report.error(f"{path}.ActionType", f"unknown quest action {action_type!r}")
            continue
        for key in (
            "QuestID",
            "ObjectiveID",
            "TargetID",
            "HookID",
            "ResolutionOutcomeTag",
            "ReasonOrSummary",
            "LogSummary",
            "JumpablePolicy",
        ):
            _expect(action, key, str, path, report)
        jump = action.get("JumpablePolicy")
        if jump is not None and jump not in JUMP_POLICIES:
            report.error(f"{path}.JumpablePolicy", f"unknown policy {jump!r}")
        validate_predicate_groups(
            action.get("CompletionPredicateGroups"),
            f"{path}.CompletionPredicateGroups",
            report,
            required=action_type == "AddDynamicObjective",
        )
        validate_predicate_groups(
            action.get("InvalidationPredicateGroups"),
            f"{path}.InvalidationPredicateGroups",
            report,
            required=False,
        )
        for hook_index, hook in enumerate(_object_array(action, "InteractionHooks", path, report)):
            validate_hook(hook, f"{path}.InteractionHooks[{hook_index}]", report)

    for index, signal in enumerate(_object_array(data, "CrossQuestSignals", "QuestProposal", report)):
        path = f"QuestProposal.CrossQuestSignals[{index}]"
        _check_keys(signal, {"TargetQuestID", "SignalTag", "Summary", "PayloadSummary"}, path, report)
        for key in ("TargetQuestID", "SignalTag", "Summary", "PayloadSummary"):
            _expect(signal, key, str, path, report)
    for index, hook in enumerate(_object_array(data, "VisibilityHooks", "QuestProposal", report)):
        path = f"QuestProposal.VisibilityHooks[{index}]"
        _check_keys(hook, {"FactTag", "ZoneID", "WitnessCriteria"}, path, report)
        fact = _expect(hook, "FactTag", str, path, report, required=True)
        if fact and (fact.startswith("Belief.") or fact.startswith("Suspect.")):
            report.error(f"{path}.FactTag", "Pipeline A visibility hooks must not write NPC beliefs")
        _expect(hook, "ZoneID", str, path, report)
        _expect(hook, "WitnessCriteria", str, path, report)
    for index, fact in enumerate(_object_array(data, "FactsToCommit", "QuestProposal", report)):
        path = f"QuestProposal.FactsToCommit[{index}]"
        _check_keys(fact, {"Key", "Value"}, path, report)
        key = _expect(fact, "Key", str, path, report, required=True)
        if key and (key.startswith("Belief.") or key.startswith("Suspect.")):
            report.error(f"{path}.Key", "Pipeline A must not write NPC beliefs")
        _expect(fact, "Value", str, path, report)
    return report


@dataclass
class CognitiveSnapshot:
    npc_id: str = ""
    memory_ids: set[str] = field(default_factory=set)
    grounded: set[str] = field(default_factory=set)


def load_cognitive_snapshot(data: dict[str, Any]) -> CognitiveSnapshot:
    snapshot = CognitiveSnapshot(npc_id=data.get("NPCID", ""))
    snapshot.grounded.add(snapshot.npc_id.lower())
    for key in data.get("MemoryEntryIDs", []) or []:
        snapshot.memory_ids.add(str(key))
        snapshot.grounded.add(str(key).lower())
    for entry in data.get("LocalBeliefs", []) or []:
        if isinstance(entry, dict):
            for key in ("Key", "Value"):
                value = entry.get(key)
                if isinstance(value, str):
                    snapshot.grounded.add(value.lower())
                    snapshot.grounded.update(token.lower() for token in extract_value_tokens(value))
    for key in (
        "RecentEvents",
        "Relations",
        "AllowedTargets",
        "ExposedWorldTruthKeys",
        "PersonalityTags",
        "Capabilities",
        "VisibleQuestStakes",
    ):
        values = data.get(key, []) or []
        if isinstance(values, dict):
            values = list(values.keys())
        for value in values:
            if isinstance(value, str):
                snapshot.grounded.add(value.lower())
                snapshot.grounded.update(token.lower() for token in extract_value_tokens(value))
    return snapshot


def validate_npc_proposal(data: dict[str, Any], snapshot: CognitiveSnapshot | None = None) -> Report:
    report = Report()
    if not isinstance(data, dict):
        report.error("CognitiveProposal", "root must be an object")
        return report
    allowed = {
        "goal",
        "target_id",
        "evidence_tag",
        "belief_updates",
        "relation_deltas",
        "bark_line",
        "greeting_brief",
        "rumor_policy",
        "motive_boosts",
        "deal_terms",
    }
    _check_keys(data, allowed, "CognitiveProposal", report)
    goal = _expect(data, "goal", str, "CognitiveProposal", report, required=True)
    if goal is not None and goal not in COGNITIVE_GOALS:
        report.error("CognitiveProposal.goal", f"unknown cognitive goal {goal!r}")
    for key in ("target_id", "evidence_tag"):
        _expect(data, key, str, "CognitiveProposal", report)
    for index, update in enumerate(_object_array(data, "belief_updates", "CognitiveProposal", report)):
        path = f"CognitiveProposal.belief_updates[{index}]"
        _check_keys(update, {"key", "value", "anchor_memory_id", "AnchorMemoryID", "confidence"}, path, report)
        key = _expect(update, "key", str, path, report, required=True)
        if key and not (key.startswith("Belief.") or key.startswith("Suspect.")):
            report.error(f"{path}.key", "belief key must start with Belief. or Suspect.")
        value = _expect(update, "value", str, path, report)
        anchor = update.get("anchor_memory_id", update.get("AnchorMemoryID"))
        if not _nonempty(anchor):
            report.error(f"{path}.anchor_memory_id", "missing AnchorMemoryID (REJECT_EPISTEMIC_UNANCHORED)")
        confidence = _expect(update, "confidence", float, path, report)
        if confidence is not None and not 0 <= confidence <= 1:
            report.error(f"{path}.confidence", "must be in [0, 1]")
        if snapshot is not None:
            if snapshot.memory_ids and anchor not in snapshot.memory_ids:
                report.error(f"{path}.anchor_memory_id", "not present in the NPC snapshot")
            if value:
                for token in extract_value_tokens(value):
                    if token.lower() not in snapshot.grounded:
                        report.error(f"{path}.value", f"ungrounded identifier {token!r}")
    for index, relation in enumerate(_object_array(data, "relation_deltas", "CognitiveProposal", report)):
        path = f"CognitiveProposal.relation_deltas[{index}]"
        _check_keys(relation, {"target_id", "delta"}, path, report)
        if not _nonempty(relation.get("target_id")):
            report.error(f"{path}.target_id", "must be non-empty")
        delta = _expect(relation, "delta", int, path, report, required=True)
        if delta is not None and not -40 <= delta <= 40:
            report.error(f"{path}.delta", "must be in [-40, 40]")
    bark = _expect(data, "bark_line", str, "CognitiveProposal", report)
    if bark:
        _line(bark, 32, "CognitiveProposal.bark_line", report)
    greeting = _expect(data, "greeting_brief", str, "CognitiveProposal", report)
    if greeting:
        _line(greeting, 50, "CognitiveProposal.greeting_brief", report)
    deal = _expect(data, "deal_terms", str, "CognitiveProposal", report)
    if deal:
        _line(deal, 64, "CognitiveProposal.deal_terms", report)
    rumor = _expect(data, "rumor_policy", str, "CognitiveProposal", report)
    if rumor is not None and rumor not in RUMOR_POLICIES:
        report.error("CognitiveProposal.rumor_policy", f"unknown rumor policy {rumor!r}")
    boosts = _int_map(data, "motive_boosts", "CognitiveProposal", report)
    for task, boost in boosts.items():
        if task not in HTN_TASKS:
            report.error(f"CognitiveProposal.motive_boosts.{task}", "not a closed HTN compound task")
        if not -50 <= boost <= 50:
            report.error(f"CognitiveProposal.motive_boosts.{task}", "must be in [-50, 50]")
    return report


def validate_file(kind: str, path: Path, snapshot_path: Path | None = None) -> Report:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        report = Report()
        report.error(str(path), f"cannot read JSON: {exc}")
        return report
    if kind == "pack":
        return validate_content_pack(data)
    if kind == "quest":
        return validate_quest_proposal(data)
    if kind == "npc":
        snapshot = None
        if snapshot_path is not None:
            snapshot_data = json.loads(snapshot_path.read_text(encoding="utf-8"))
            snapshot = load_cognitive_snapshot(snapshot_data)
        return validate_npc_proposal(data, snapshot)
    report = Report()
    report.error(str(path), f"unknown validation kind {kind!r}")
    return report


def validate_repository() -> Report:
    report = Report()
    paths = sorted((ROOT / "Content" / "Data" / "ContentPacks").glob("*.json"))
    paths += sorted((ROOT / "Content" / "Data" / "SceneDefs").glob("*.json"))
    if not paths:
        report.error("Content", "no content pack JSON files found")
    for path in paths:
        report.extend(validate_file("pack", path))
    return report


def selftest() -> Report:
    report = Report()
    pack = {
        "SchemaVersion": 2,
        "PackID": "Selftest",
        "SceneName": "Selftest",
        "WorldTruth": {"Truth.Test": "false"},
        "ExposedWorldTruthKeys": ["Truth.Test"],
        "Factions": [{"FactionID": "Faction.Guard", "DisplayName": "Guard"}],
        "Zones": [
            {
                "ZoneID": "Zone_Test",
                "DisplayName": "Test",
                "ControllingFactionID": "Faction.Guard",
                "ZoneFlags": {"GateAccess": "Restricted"},
            }
        ],
        "ItemOntologies": [{"ItemID": "Item_Key", "DisplayName": "Key"}],
        "NPCs": [{"NPCID": "NPC_Test", "DisplayName": "Test", "Faction": "Faction.Guard"}],
        "DialogueRules": [{"RuleKey": "Greeting_Default", "SpeakerID": "NPC_Test", "Text": "Hello."}],
        "Props": [
            {
                "PropID": "Gate_Test",
                "Type": "Gate",
                "DisplayName": "Gate",
                "RequiredKeyID": "Item_Key",
                "bIsLocked": True,
            }
        ],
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
    report.extend(validate_content_pack(pack))

    proposal = {
        "QuestID": "Q_Test",
        "QuestEpoch": 1,
        "SnapshotSeqID": 1,
        "Actions": [
            {
                "ActionType": "AddDynamicObjective",
                "ObjectiveID": "Obj_Dyn",
                "CompletionPredicateGroups": [
                    {"Predicates": [{"Op": "GlobalFactPresent", "TagOrKey": "Fact.Done"}]}
                ],
                "InvalidationPredicateGroups": [],
            }
        ],
    }
    report.extend(validate_quest_proposal(proposal))

    snapshot_data = {
        "NPCID": "NPC_Test",
        "MemoryEntryIDs": ["Mem_001"],
        "LocalBeliefs": [{"Key": "Belief.Test", "Value": "Fact.Done"}],
        "AllowedTargets": ["NPC_Other"],
    }
    cognitive = {
        "goal": "InspectTarget",
        "target_id": "NPC_Other",
        "belief_updates": [
            {
                "key": "Belief.Suspect",
                "value": "Fact.Done",
                "anchor_memory_id": "Mem_001",
                "confidence": 0.8,
            }
        ],
        "relation_deltas": [{"target_id": "NPC_Other", "delta": -20}],
        "rumor_policy": "Withhold",
        "motive_boosts": {"InvestigateZone": 10},
    }
    report.extend(validate_npc_proposal(cognitive, load_cognitive_snapshot(snapshot_data)))

    negatives: list[tuple[str, Report]] = []
    bad_pack = json.loads(json.dumps(pack))
    bad_pack["Zones"][0]["ZoneFlags"]["UnknownFlag"] = "x"
    negatives.append(("unknown zone flag", validate_content_pack(bad_pack)))
    bad_pack = json.loads(json.dumps(pack))
    bad_pack["Props"][0]["bConsumeKey"] = False
    negatives.append(("unknown prop field", validate_content_pack(bad_pack)))
    bad_pack = json.loads(json.dumps(pack))
    bad_pack["QuestFrames"][0]["Objectives"][0]["InteractionHooks"][0]["InvalidationPredicateGroups"] = []
    negatives.append(("empty hook invalidation", validate_content_pack(bad_pack)))
    bad_proposal = json.loads(json.dumps(proposal))
    bad_proposal["Actions"][0]["CompletionPredicateGroups"] = []
    negatives.append(("empty dynamic completion", validate_quest_proposal(bad_proposal)))
    bad_cognitive = json.loads(json.dumps(cognitive))
    bad_cognitive["belief_updates"][0]["anchor_memory_id"] = "Mem_Fake"
    negatives.append(("ungrounded anchor", validate_npc_proposal(bad_cognitive, load_cognitive_snapshot(snapshot_data))))
    bad_cognitive = json.loads(json.dumps(cognitive))
    bad_cognitive["belief_updates"][0]["key"] = "Truth.Leak"
    negatives.append(("bad belief key", validate_npc_proposal(bad_cognitive, load_cognitive_snapshot(snapshot_data))))
    bad_cognitive = json.loads(json.dumps(cognitive))
    bad_cognitive["rumor_policy"] = "Lie"
    negatives.append(("bad rumor", validate_npc_proposal(bad_cognitive, load_cognitive_snapshot(snapshot_data))))
    bad_cognitive = json.loads(json.dumps(cognitive))
    bad_cognitive["relation_deltas"][0]["delta"] = 41
    negatives.append(("relation clamp", validate_npc_proposal(bad_cognitive, load_cognitive_snapshot(snapshot_data))))
    bad_pack = json.loads(json.dumps(pack))
    bad_pack["SchemaVersion"] = 3
    bad_pack["NPCs"][0]["TimelessPersona"] = "眼下断供了，目前被封着"
    negatives.append(("perishable persona prose", validate_content_pack(bad_pack)))
    bad_pack = json.loads(json.dumps(pack))
    bad_pack["SchemaVersion"] = 3
    bad_pack["QuestFrames"][0]["MainObjectiveText"] = "完成测试主目标"
    bad_pack["QuestFrames"][0]["RequiredBeneficiaryNPCs"] = ["NPC_UnknownGhost"]
    negatives.append(("unknown beneficiary npc", validate_content_pack(bad_pack)))
    for name, negative in negatives:
        if negative.ok:
            report.error("selftest", f"negative case was not rejected: {name}")
    return report


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("kind", nargs="?", choices=["pack", "quest", "npc"])
    parser.add_argument("path", nargs="?")
    parser.add_argument("--snapshot", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(list(argv) if argv is not None else None)

    if args.selftest:
        report = selftest()
    elif args.kind and args.path:
        report = validate_file(args.kind, Path(args.path), args.snapshot)
    elif args.kind or args.path:
        parser.error("kind and path must be supplied together")
    else:
        report = validate_repository()
        report.extend(selftest())

    payload = {"ok": report.ok, "errors": report.errors, "warnings": report.warnings}
    if args.json:
        print(json.dumps(payload, ensure_ascii=False, indent=2))
    else:
        for error in report.errors:
            print(f"[FAIL] {error}")
        for warning in report.warnings:
            print(f"[WARN] {warning}")
        print("[PASS] content packs and protocol fixtures" if report.ok else "[FAIL] validation failed")
    return 0 if report.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
