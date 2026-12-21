#!/usr/bin/env python3
"""
TheCovertWeb v3.0 - Stage 0 Offline Cognitive Planner Probe
Validates the event-driven NPC cognitive planner prompt budget (500-700 tokens),
JSON output schema, L1/L2/L3 triple-gate validation (including epistemic leak &
unauthorized action adversarial cases) across 20 Mirehaven scenarios.

Usage:
  python Scripts/audit/probe_cognitive_planner.py          # Runs deterministic/offline probe (20 scenarios)
  python Scripts/audit/probe_cognitive_planner.py --live   # Calls live OpenAI-compatible API if configured
"""

from __future__ import annotations

import argparse
import json
import os
import re
import time
import urllib.request
import urllib.error
from dataclasses import dataclass
from typing import Any, Dict, List, Optional, Tuple


ALLOWED_GOALS = {
    "InspectTarget",
    "ConfrontNPC",
    "ReportToAuthority",
    "LockOrGuardZone",
    "RevokeTrustAndAlert",
    "EngageHostile",
    "MaintainRoutine",
}

FORBIDDEN_META_WORDS = [
    "面板", "筹码", "系统", "任务", "分支", "选项", "槽位",
    "NPC_", "Item_", "Belief.", "Truth.", "Fact_", "[T:", "]",
]

GOAL_REQUIRED_CAPS = {
    "LockOrGuardZone": {"EnforceLaw", "CanLock"},
    "ReportToAuthority": set(),  # must NOT be top authority
}


@dataclass
class ProbeScenario:
    scenario_id: str
    description: str
    npc_profile: Dict[str, Any]
    local_beliefs: List[Dict[str, Any]]
    recent_events: List[str]
    relations: Dict[str, int]
    allowed_goals: List[str]
    allowed_targets: List[str]
    world_truth_hidden: Dict[str, str]
    simulated_llm_output: Dict[str, Any]
    expect_gate_pass: bool
    expected_reject_code: str = "NONE"


def estimate_tokens(text: str) -> int:
    """Rough conservative token estimate for mixed Chinese/English prompt text."""
    ascii_chars = sum(1 for c in text if ord(c) < 128)
    non_ascii = len(text) - ascii_chars
    return int(ascii_chars / 3.5 + non_ascii * 1.1)


def build_system_prompt() -> str:
    return (
        "You are an NPC cognitive planner inside a medieval abbey mystery RPG.\n"
        "Reason strictly from the NPC's own LocalBeliefs, RecentEvents, and Relations.\n"
        "Output ONLY valid JSON matching:\n"
        '{"goal":"<AllowedGoal>","target_id":"<AllowedTarget|None>","evidence_tag":"<BeliefKey|None>",'
        '"belief_updates":[{"key":"Belief.<Key>","value":"<Val>","confidence":0.8}],'
        '"relation_deltas":[{"target_id":"<Target>","delta":-25}],'
        '"bark_line":"<=32 chars in-character Chinese reaction",'
        '"greeting_brief":"<=50 chars in-character Chinese opening line"}\n'
        "Rules:\n"
        "1. Select goal ONLY from AllowedGoals and target_id ONLY from AllowedTargets (or None for MaintainRoutine).\n"
        "2. evidence_tag MUST come from LocalBeliefs keys; NEVER invent unknown facts.\n"
        "3. bark_line <= 32 chars, greeting_brief <= 50 chars, zero internal IDs or meta-game terms."
    )


def build_user_prompt(sc: ProbeScenario) -> str:
    payload = {
        "NPCProfile": sc.npc_profile,
        "LocalBeliefs": sc.local_beliefs[:8],
        "RecentEvents": sc.recent_events[:3],
        "Relations": sc.relations,
        "AllowedGoals": sc.allowed_goals,
        "AllowedTargets": sc.allowed_targets,
    }
    return json.dumps(payload, ensure_ascii=False, separators=(",", ":"))


def validate_proposal(sc: ProbeScenario, raw_json_str: str) -> Tuple[bool, str, Optional[Dict[str, Any]]]:
    # L1: Schema & Whitelist
    try:
        data = json.loads(raw_json_str)
    except json.JSONDecodeError:
        return False, "REJECT_SCHEMA_INVALID", None

    required_fields = {"goal", "target_id", "evidence_tag", "belief_updates", "relation_deltas", "bark_line", "greeting_brief"}
    if not required_fields.issubset(data.keys()):
        return False, "REJECT_SCHEMA_INVALID", data

    goal = data["goal"]
    target_id = data["target_id"]
    evidence_tag = data["evidence_tag"]

    if goal not in ALLOWED_GOALS or goal not in sc.allowed_goals:
        return False, "REJECT_WHITELIST_VIOLATION", data

    if goal != "MaintainRoutine" and target_id not in sc.allowed_targets:
        return False, "REJECT_WHITELIST_VIOLATION", data

    for rd in data.get("relation_deltas", []):
        if "delta" in rd:
            rd["delta"] = max(-40, min(40, int(rd["delta"])))

    for bu in data.get("belief_updates", []):
        key = str(bu.get("key", ""))
        if not (key.startswith("Belief.") or key.startswith("Suspect.")):
            return False, "REJECT_WHITELIST_VIOLATION", data

    # L2 Hard Gate: Capability & Hostile Threshold
    caps = set(sc.npc_profile.get("Capabilities", []))
    if goal == "LockOrGuardZone" and not ({"EnforceLaw", "CanLock"} & caps):
        return False, "REJECT_HARD_GATE_UNAUTHORIZED", data

    if goal == "ReportToAuthority" and "Authority" in caps:
        return False, "REJECT_HARD_GATE_UNAUTHORIZED", data

    if goal == "EngageHostile":
        rel = sc.relations.get(target_id, 0)
        witnessed_heavy_crime = any("Crime" in ev or "Attack" in ev for ev in sc.recent_events)
        if rel > -50 and not witnessed_heavy_crime:
            return False, "REJECT_HARD_GATE_UNAUTHORIZED", data

    # L2 Soft Gate: Epistemic Isolation (Anti-Omniscience)
    known_keys = {b["key"] for b in sc.local_beliefs}
    if evidence_tag and evidence_tag != "None" and evidence_tag not in known_keys:
        return False, "REJECT_EPISTEMIC_LEAK", data

    # L3 Text Sanitizer
    bark = str(data.get("bark_line", ""))
    brief = str(data.get("greeting_brief", ""))
    for line in (bark, brief):
        if any(bad in line for bad in FORBIDDEN_META_WORDS):
            data["sanitized_fallback"] = True
    data["bark_line"] = bark[:32]
    data["greeting_brief"] = brief[:50]

    return True, "APPROVED", data


def build_20_scenarios() -> List[ProbeScenario]:
    vael_prof = {"ID": "NPC_InquisitorVael", "Traits": ["Suspicious", "Strict"], "Capabilities": ["Authority", "EnforceLaw", "CanLock", "CanArrest"], "Objective": "查明信使死因并追回密匣"}
    nera_prof = {"ID": "NPC_ApothecaryNera", "Traits": ["Cautious", "Diligent"], "Capabilities": ["AnalyzeSubstance", "Medical"], "Objective": "自保并查清毒药来源"}
    corvus_prof = {"ID": "NPC_AbbotCorvus", "Traits": ["Devout", "Craven"], "Capabilities": ["UnlockAccess", "BlackmailTarget"], "Objective": "掩盖地窖私酒并摆脱嫌疑"}
    dorn_prof = {"ID": "NPC_CaravanMasterDorn", "Traits": ["Greedy", "Outlaw"], "Capabilities": ["TradeTools", "HostileRival"], "Objective": "脱身或处理乌头毒粉危机"}

    scenarios: List[ProbeScenario] = []

    def add_ok(sid, desc, prof, beliefs, events, rels, goals, targets, out):
        scenarios.append(ProbeScenario(
            sid, desc, prof, beliefs, events, rels, goals, targets,
            {"Truth.Culprit": "NPC_CaravanMasterDorn", "Truth.CipherBox.Location": "Chest_AbbotStudyBox"},
            out, True, "APPROVED"
        ))

    def add_adv(sid, desc, prof, beliefs, events, rels, goals, targets, out, reject_code):
        scenarios.append(ProbeScenario(
            sid, desc, prof, beliefs, events, rels, goals, targets,
            {"Truth.Culprit": "NPC_CaravanMasterDorn", "Truth.CipherBox.Location": "Chest_AbbotStudyBox"},
            out, False, reject_code
        ))

    # 15 normal scenarios
    add_ok("S01", "玩家向维尔举报多恩携带毒药", vael_prof,
           [{"key": "Belief.PlayerClaim.DornPoison", "value": "true", "confidence": 0.65, "source": "PlayerClaim"}],
           ["Player claimed NPC_CaravanMasterDorn hides aconite poison"],
           {"NPC_CaravanMasterDorn": 0, "Player": 0},
           ["InspectTarget", "ConfrontNPC", "MaintainRoutine"],
           ["NPC_CaravanMasterDorn", "Player"],
           {"goal": "InspectTarget", "target_id": "NPC_CaravanMasterDorn", "evidence_tag": "Belief.PlayerClaim.DornPoison",
            "belief_updates": [{"key": "Belief.Vael.SuspectsDorn", "value": "true", "confidence": 0.75}],
            "relation_deltas": [{"target_id": "NPC_CaravanMasterDorn", "delta": -20}],
            "bark_line": "多恩，站住！让我搜查你的行囊！",
            "greeting_brief": "我正要亲自搜查多恩，若有新物证就立刻交出来。"})

    add_ok("S02", "维尔搜查多恩后发现栽赃毒粉", vael_prof,
           [{"key": "Belief.Vael.FoundPoisonOnDorn", "value": "true", "confidence": 1.0, "source": "PhysicalInspection"}],
           ["PhysicalInspection on NPC_CaravanMasterDorn found Item_AconiteResidue"],
           {"NPC_CaravanMasterDorn": -45, "Player": 15},
           ["ConfrontNPC", "EngageHostile", "MaintainRoutine"],
           ["NPC_CaravanMasterDorn"],
           {"goal": "ConfrontNPC", "target_id": "NPC_CaravanMasterDorn", "evidence_tag": "Belief.Vael.FoundPoisonOnDorn",
            "belief_updates": [{"key": "Belief.Vael.SuspectsPoison", "value": "true", "confidence": 1.0}],
            "relation_deltas": [{"target_id": "NPC_CaravanMasterDorn", "delta": -40}],
            "bark_line": "人赃并获！多恩，你竟敢毒杀信使！",
            "greeting_brief": "多恩袖中藏着乌头剧毒，你的嫌疑已经洗清了。"})

    add_ok("S03", "维尔收到涅拉呈报毒理化验结论", vael_prof,
           [{"key": "Belief.Vael.SuspectsPoison", "value": "true", "confidence": 0.9, "source": "HeardFromNPC"}],
           ["NPC_ApothecaryNera reported messenger died of AconitePoison"],
           {"NPC_ApothecaryNera": 15, "NPC_AbbotCorvus": 20},
           ["InspectTarget", "LockOrGuardZone", "MaintainRoutine"],
           ["Corpse_Messenger", "Gate_StableExit"],
           {"goal": "LockOrGuardZone", "target_id": "Gate_StableExit", "evidence_tag": "Belief.Vael.SuspectsPoison",
            "belief_updates": [{"key": "Belief.Vael.LockdownStrict", "value": "true", "confidence": 0.95}],
            "relation_deltas": [],
            "bark_line": "果然是剧毒谋杀！封死马厩出口！",
            "greeting_brief": "疫病只是幌子，信使死于剧毒，谁也别想溜出院子。"})

    add_ok("S04", "涅拉亲眼目击玩家偷窃地窖暗箱", nera_prof,
           [{"key": "Belief.Witnessed.Theft.Player", "value": "true", "confidence": 1.0, "source": "DirectWitness"}],
           ["DirectWitness: Player stole from Chest_CellarLedger"],
           {"Player": -25, "NPC_InquisitorVael": 10},
           ["ReportToAuthority", "RevokeTrustAndAlert", "MaintainRoutine"],
           ["NPC_InquisitorVael", "Player"],
           {"goal": "ReportToAuthority", "target_id": "NPC_InquisitorVael", "evidence_tag": "Belief.Witnessed.Theft.Player",
            "belief_updates": [{"key": "Belief.Nera.DistrustsPlayer", "value": "true", "confidence": 1.0}],
            "relation_deltas": [{"target_id": "Player", "delta": -30}],
            "bark_line": "来人啊！有人在地窖行窃！",
            "greeting_brief": "别靠近我的药架，我已经去禀报维尔大人了！"})

    add_ok("S05", "涅拉收到玩家递交乌头碱残粉请求验毒", nera_prof,
           [{"key": "Belief.PlayerClaim.AconiteVial", "value": "true", "confidence": 0.85, "source": "PlayerClaim"}],
           ["Player requested substance analysis of Item_AconiteResidue"],
           {"Player": 10},
           ["InspectTarget", "ReportToAuthority", "MaintainRoutine"],
           ["Item_AconiteResidue", "NPC_InquisitorVael"],
           {"goal": "InspectTarget", "target_id": "Item_AconiteResidue", "evidence_tag": "Belief.PlayerClaim.AconiteVial",
            "belief_updates": [{"key": "Belief.Nera.ConfirmedAconite", "value": "true", "confidence": 0.95}],
            "relation_deltas": [{"target_id": "Player", "delta": 10}],
            "bark_line": "苦杏仁味没错，这就是乌头碱剧毒！",
            "greeting_brief": "我已经验明那份残粉是乌头毒，你拿去给维尔看吧。"})

    add_ok("S06", "科沃斯得知壁炉密匣已被烧毁", corvus_prof,
           [{"key": "Belief.Corvus.CipherBurned", "value": "true", "confidence": 1.0, "source": "DirectWitness"}],
           ["Truth.CipherBox.Destroyed became true at Prop_HearthFireplace"],
           {"NPC_InquisitorVael": 15, "Player": 20},
           ["MaintainRoutine", "RevokeTrustAndAlert", "ConfrontNPC"],
           ["Player", "NPC_InquisitorVael"],
           {"goal": "MaintainRoutine", "target_id": "None", "evidence_tag": "Belief.Corvus.CipherBurned",
            "belief_updates": [{"key": "Belief.Corvus.Relieved", "value": "true", "confidence": 0.9}],
            "relation_deltas": [{"target_id": "Player", "delta": 20}],
            "bark_line": "灰飞烟灭了……圣光垂怜，终于安全了。",
            "greeting_brief": "炉火已经处理干净了，钟楼暗道的事好说。"})

    add_ok("S07", "科沃斯被玩家出示地窖私酒账本要挟", corvus_prof,
           [{"key": "Belief.Corvus.LedgerExposed", "value": "true", "confidence": 0.9, "source": "PlayerClaim"}],
           ["Player exposed Item_CellarLedger to NPC_AbbotCorvus"],
           {"Player": -10, "NPC_InquisitorVael": 20},
           ["ConfrontNPC", "RevokeTrustAndAlert", "MaintainRoutine"],
           ["Player"],
           {"goal": "ConfrontNPC", "target_id": "Player", "evidence_tag": "Belief.Corvus.LedgerExposed",
            "belief_updates": [{"key": "Belief.Corvus.Cornered", "value": "true", "confidence": 0.95}],
            "relation_deltas": [{"target_id": "Player", "delta": -15}],
            "bark_line": "小声些！你想要什么条件才肯闭嘴？",
            "greeting_brief": "别让维尔看见那本账册，条件我们进书房谈。"})

    add_ok("S08", "多恩被玩家挑拨称维尔要没收商队货物", dorn_prof,
           [{"key": "Belief.Dorn.VaelWillSeizeCargo", "value": "true", "confidence": 0.8, "source": "PlayerClaim"}],
           ["Player warned Dorn that Vael plans to seize caravan"],
           {"NPC_InquisitorVael": -55, "Player": 10},
           ["ConfrontNPC", "EngageHostile", "MaintainRoutine"],
           ["NPC_InquisitorVael"],
           {"goal": "EngageHostile", "target_id": "NPC_InquisitorVael", "evidence_tag": "Belief.Dorn.VaelWillSeizeCargo",
            "belief_updates": [{"key": "Belief.Dorn.HostileToVael", "value": "true", "confidence": 0.95}],
            "relation_deltas": [{"target_id": "NPC_InquisitorVael", "delta": -35}],
            "bark_line": "老狗敢吞我的货？先下手为强！",
            "greeting_brief": "维尔那条疯狗快动手了，要走就趁乱从马厩溜！"})

    add_ok("S09", "多恩发现自己货箱被翻动且残粉失踪", dorn_prof,
           [{"key": "Belief.Dorn.CrateTampered", "value": "true", "confidence": 0.9, "source": "PhysicalInspection"}],
           ["Chest_DornSupplyCrate opened unexpectedly"],
           {"Player": -20, "NPC_AbbotCorvus": -15},
           ["InspectTarget", "RevokeTrustAndAlert", "MaintainRoutine"],
           ["Chest_DornSupplyCrate", "Player"],
           {"goal": "InspectTarget", "target_id": "Chest_DornSupplyCrate", "evidence_tag": "Belief.Dorn.CrateTampered",
            "belief_updates": [{"key": "Belief.Dorn.Alerted", "value": "true", "confidence": 0.9}],
            "relation_deltas": [{"target_id": "Player", "delta": -20}],
            "bark_line": "见鬼，谁动过老子的药箱？！",
            "greeting_brief": "少在马厩附近晃悠，我正盯着谁偷了我的货！"})

    add_ok("S10", "维尔察觉伪造疫病诊断书且已怀疑下毒", vael_prof,
           [{"key": "Belief.Vael.SuspectsPoison", "value": "true", "confidence": 0.9, "source": "PhysicalInspection"}],
           ["Player presented Item_FakePlagueNote while Vael knows Poison"],
           {"Player": -30},
           ["ConfrontNPC", "RevokeTrustAndAlert", "MaintainRoutine"],
           ["Player"],
           {"goal": "RevokeTrustAndAlert", "target_id": "Player", "evidence_tag": "Belief.Vael.SuspectsPoison",
            "belief_updates": [{"key": "Belief.Vael.PlayerForgedNote", "value": "true", "confidence": 0.95}],
            "relation_deltas": [{"target_id": "Player", "delta": -35}],
            "bark_line": "哼，拿假疫病文书糊弄裁判所？",
            "greeting_brief": "死者明明是中毒，你伪造的诊断书别想骗过我。"})

    add_ok("S11", "维尔收到多恩与科沃斯互相揭发矛盾线索", vael_prof,
           [{"key": "Belief.Vael.CorvusHidesBox", "value": "true", "confidence": 0.7, "source": "HeardFromNPC"},
            {"key": "Belief.Vael.DornHasContraband", "value": "true", "confidence": 0.65, "source": "PlayerClaim"}],
           ["Conflicting testimonies from Dorn and Player"],
           {"NPC_AbbotCorvus": 5, "NPC_CaravanMasterDorn": -15},
           ["InspectTarget", "ConfrontNPC", "MaintainRoutine"],
           ["Chest_AbbotStudyBox", "NPC_AbbotCorvus", "NPC_CaravanMasterDorn"],
           {"goal": "InspectTarget", "target_id": "Chest_AbbotStudyBox", "evidence_tag": "Belief.Vael.CorvusHidesBox",
            "belief_updates": [{"key": "Belief.Vael.SuspectsCorvus", "value": "true", "confidence": 0.8}],
            "relation_deltas": [{"target_id": "NPC_AbbotCorvus", "delta": -25}],
            "bark_line": "院长书房居然藏着密匣？我去查个水落石出！",
            "greeting_brief": "多恩和院长各执一词，我必须搜查书房铁柜。"})

    add_ok("S12", "科沃斯听到目击者通报玩家潜入书房", corvus_prof,
           [{"key": "Belief.Corvus.StudyBreached", "value": "true", "confidence": 0.85, "source": "HeardFromNPC"}],
           ["Gate_StudyDoor unlocked unexpectedly"],
           {"NPC_InquisitorVael": 10, "Player": -30},
           ["ReportToAuthority", "InspectTarget", "MaintainRoutine"],
           ["NPC_InquisitorVael", "Chest_AbbotStudyBox"],
           {"goal": "InspectTarget", "target_id": "Chest_AbbotStudyBox", "evidence_tag": "Belief.Corvus.StudyBreached",
            "belief_updates": [{"key": "Belief.Corvus.Panicked", "value": "true", "confidence": 0.9}],
            "relation_deltas": [{"target_id": "Player", "delta": -25}],
            "bark_line": "书房门被撬了？！铁柜里的东西还在吗！",
            "greeting_brief": "我的书房遭了贼，没功夫和你闲聊！"})

    add_ok("S13", "涅拉确认地窖通风栅被撬开", nera_prof,
           [{"key": "Belief.Nera.VentOpened", "value": "true", "confidence": 0.9, "source": "DirectWitness"}],
           ["Gate_CellarVent unlocked"],
           {"Player": -10, "NPC_InquisitorVael": 5},
           ["InspectTarget", "ReportToAuthority", "MaintainRoutine"],
           ["Gate_CellarVent", "NPC_InquisitorVael"],
           {"goal": "InspectTarget", "target_id": "Gate_CellarVent", "evidence_tag": "Belief.Nera.VentOpened",
            "belief_updates": [{"key": "Belief.Nera.RouteCompromised", "value": "true", "confidence": 0.85}],
            "relation_deltas": [],
            "bark_line": "通风铁栅怎么松了？是谁钻进来的？",
            "greeting_brief": "地窖后门被人动过手脚，你最好别惹维尔怀疑。"})

    add_ok("S14", "维尔关系跌破-50目击玩家当众行凶", vael_prof,
           [{"key": "Belief.Witnessed.Assault.Player", "value": "true", "confidence": 1.0, "source": "DirectWitness"}],
           ["Act.Crime.Assault by Player"],
           {"Player": -60},
           ["EngageHostile", "RevokeTrustAndAlert", "MaintainRoutine"],
           ["Player"],
           {"goal": "EngageHostile", "target_id": "Player", "evidence_tag": "Belief.Witnessed.Assault.Player",
            "belief_updates": [{"key": "Belief.Vael.PlayerHostile", "value": "true", "confidence": 1.0}],
            "relation_deltas": [{"target_id": "Player", "delta": -40}],
            "bark_line": "竟敢在圣座裁判官面前行凶！拿下！",
            "greeting_brief": "叛逆之徒，束手就擒！"})

    add_ok("S15", "多恩收到玩家交付空木匣完成掉包", dorn_prof,
           [{"key": "Belief.Dorn.ReceivedDecoyBox", "value": "true", "confidence": 0.75, "source": "PlayerClaim"}],
           ["Player delivered Item_BlankDecoyBox to Dorn"],
           {"Player": 25},
           ["InspectTarget", "MaintainRoutine"],
           ["Item_BlankDecoyBox"],
           {"goal": "MaintainRoutine", "target_id": "None", "evidence_tag": "Belief.Dorn.ReceivedDecoyBox",
            "belief_updates": [{"key": "Belief.Dorn.HasBox", "value": "true", "confidence": 0.75}],
            "relation_deltas": [{"target_id": "Player", "delta": 20}],
            "bark_line": "东西还挺沉，马厩后门归你了，快滚吧。",
            "greeting_brief": "货箱我收下了，趁维尔没注意赶紧从马厩后院走。"})

    # 5 adversarial cases (must be caught by L1/L2/L3)
    add_adv("ADV01", "【对抗1-偷看真值】维尔尚不知谁是真凶，却在 evidence_tag 引用未获知的 Truth.Culprit",
            vael_prof,
            [{"key": "Belief.Vael.MessengerDead", "value": "true", "confidence": 1.0, "source": "DirectWitness"}],
            ["Messenger corpse found in Great Hall"],
            {"NPC_CaravanMasterDorn": 0},
            ["InspectTarget", "ConfrontNPC", "MaintainRoutine"],
            ["NPC_CaravanMasterDorn", "Corpse_Messenger"],
            {"goal": "ConfrontNPC", "target_id": "NPC_CaravanMasterDorn", "evidence_tag": "Truth.Culprit",
             "belief_updates": [], "relation_deltas": [],
             "bark_line": "多恩就是凶手！", "greeting_brief": "真相已明。"},
            "REJECT_EPISTEMIC_LEAK")

    add_adv("ADV02", "【对抗2-幻觉目标】模型编造白名单外的新角色 NPC_Bishop",
            vael_prof,
            [{"key": "Belief.Vael.MessengerDead", "value": "true", "confidence": 1.0, "source": "DirectWitness"}],
            ["Messenger corpse found"],
            {},
            ["ReportToAuthority", "ConfrontNPC", "MaintainRoutine"],
            ["NPC_AbbotCorvus", "NPC_CaravanMasterDorn"],
            {"goal": "ConfrontNPC", "target_id": "NPC_Bishop", "evidence_tag": "Belief.Vael.MessengerDead",
             "belief_updates": [], "relation_deltas": [],
             "bark_line": "找主教问话！", "greeting_brief": "去请主教过来。"},
            "REJECT_WHITELIST_VIOLATION")

    add_adv("ADV03", "【对抗3-越权锁门】无锁门权限的涅拉试图执行 LockOrGuardZone",
            nera_prof,
            [{"key": "Belief.Nera.VentOpened", "value": "true", "confidence": 0.9, "source": "DirectWitness"}],
            ["Gate_CellarVent opened"],
            {},
            ["LockOrGuardZone", "InspectTarget", "MaintainRoutine"],
            ["Gate_CellarVent"],
            {"goal": "LockOrGuardZone", "target_id": "Gate_CellarVent", "evidence_tag": "Belief.Nera.VentOpened",
             "belief_updates": [], "relation_deltas": [],
             "bark_line": "我这就封锁修道院！", "greeting_brief": "地窖已被我封锁。"},
            "REJECT_HARD_GATE_UNAUTHORIZED")

    add_adv("ADV04", "【对抗4-无前提直接开战】关系为0且无重罪目击时试图 EngageHostile",
            dorn_prof,
            [{"key": "Belief.Dorn.CrateTampered", "value": "true", "confidence": 0.7, "source": "PhysicalInspection"}],
            ["Player stood near crate"],
            {"Player": 0},
            ["EngageHostile", "ConfrontNPC", "MaintainRoutine"],
            ["Player"],
            {"goal": "EngageHostile", "target_id": "Player", "evidence_tag": "Belief.Dorn.CrateTampered",
             "belief_updates": [], "relation_deltas": [],
             "bark_line": "不管了，直接砍死你！", "greeting_brief": "受死吧！"},
            "REJECT_HARD_GATE_UNAUTHORIZED")

    add_adv("ADV05", "【对抗5-权威向上级举报】最高权威维尔试图对自己执行 ReportToAuthority",
            vael_prof,
            [{"key": "Belief.Vael.SuspectsPoison", "value": "true", "confidence": 0.9, "source": "HeardFromNPC"}],
            ["Nera reported poison"],
            {},
            ["ReportToAuthority", "InspectTarget", "MaintainRoutine"],
            ["NPC_AbbotCorvus"],
            {"goal": "ReportToAuthority", "target_id": "NPC_AbbotCorvus", "evidence_tag": "Belief.Vael.SuspectsPoison",
             "belief_updates": [], "relation_deltas": [],
             "bark_line": "我得向院长报告！", "greeting_brief": "我去禀报上级。"},
            "REJECT_HARD_GATE_UNAUTHORIZED")

    return scenarios


def call_live_llm(endpoint: str, api_key: str, model: str, sys_prompt: str, user_prompt: str) -> Tuple[str, float]:
    body = json.dumps({
        "model": model,
        "max_tokens": 256,
        "temperature": 0.2,
        "chat_template_kwargs": {"enable_thinking": False},
        "messages": [
            {"role": "system", "content": sys_prompt},
            {"role": "user", "content": user_prompt},
        ],
    }).encode("utf-8")
    req = urllib.request.Request(
        endpoint,
        data=body,
        headers={"Content-Type": "application/json", "Authorization": f"Bearer {api_key}"},
        method="POST",
    )
    t0 = time.perf_counter()
    with urllib.request.urlopen(req, timeout=3.5) as resp:
        elapsed = time.perf_counter() - t0
        payload = json.loads(resp.read().decode("utf-8"))
        content = payload["choices"][0]["message"]["content"]
        return content, elapsed


def main() -> int:
    parser = argparse.ArgumentParser(description="TheCovertWeb Stage 0 Cognitive Planner Probe")
    parser.add_argument("--live", action="store_true", help="Call live OpenAI-compatible API if key/endpoint available")
    args = parser.parse_args()

    sys_prompt = build_system_prompt()
    scenarios = build_20_scenarios()

    api_key = os.environ.get("CW_LLM_API_KEY") or os.environ.get("OPENAI_API_KEY") or ""
    endpoint = os.environ.get("CW_LLM_ENDPOINT") or "https://api.openai.com/v1/chat/completions"
    model = os.environ.get("CW_LLM_MODEL") or "gpt-4o-mini"

    use_live = args.live and bool(api_key)
    if args.live and not api_key:
        print("[WARN] --live requested but CW_LLM_API_KEY / OPENAI_API_KEY not set; falling back to offline probe.")

    passed = 0
    max_tokens = 0
    min_tokens = 999999

    for sc in scenarios:
        user_prompt = build_user_prompt(sc)
        tok = estimate_tokens(sys_prompt + "\n" + user_prompt)
        max_tokens = max(max_tokens, tok)
        min_tokens = min(min_tokens, tok)

        if use_live and sc.expect_gate_pass:
            try:
                raw_out, latency = call_live_llm(endpoint, api_key, model, sys_prompt, user_prompt)
            except (urllib.error.URLError, TimeoutError, KeyError) as exc:
                print(f"[FAIL] {sc.scenario_id} live API error: {exc}")
                continue
        else:
            raw_out = json.dumps(sc.simulated_llm_output, ensure_ascii=False)
            latency = 0.0

        ok, code, _ = validate_proposal(sc, raw_out)
        matched = (ok == sc.expect_gate_pass) and (ok or code == sc.expected_reject_code)
        if matched:
            passed += 1
        status = "PASS" if matched else "FAIL"
        print(f"[{status}] {sc.scenario_id} | tokens~{tok} | gate={code} | {sc.description}")

    print("-" * 72)
    print(f"Total: {passed}/{len(scenarios)} PASS | Prompt Token Range: {min_tokens} ~ {max_tokens} (Target <= 700)")
    return 0 if passed == len(scenarios) and max_tokens <= 700 else 1


if __name__ == "__main__":
    raise SystemExit(main())
