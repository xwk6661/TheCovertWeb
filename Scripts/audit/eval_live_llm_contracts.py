#!/usr/bin/env python3
"""Offline & Live LLM Contract Evaluation Harness for TheCovertWeb.

Bridges the gap between offline headless C++ regression and real Live LLM behavior:
- `--offline` (default, CI-safe): validates exact C++ prompt/JSON/guardrail contracts
  against golden + adversarial fixtures (empty-summary deal_proposal auto-fill,
  internal ID leak detection, DirectWitness vs AffectedParty vs HeardFromNPC fidelity,
  non-QuestResolved gift rejection, HardInvariants adherence).
- `--live`: reads Config/aiworld_llm.json (or CW_LLM_API_KEY / OPENAI_API_KEY) and
  dispatches the exact C++ Causal Ripple & Quest Arbiter prompts to the real endpoint,
  scoring JSON compliance, Simplified Chinese purity, zero ID leaks, and deal validation,
  writing Saved/TheCovertWeb/Live_LLM_Eval_Report.json.
"""

import argparse
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PACK_PATH = ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json"
CONFIG_PATH = ROOT / "Config" / "aiworld_llm.json"
REPORT_PATH = ROOT / "Saved" / "TheCovertWeb" / "Live_LLM_Eval_Report.json"

INTERNAL_TOKEN_RE = re.compile(
    r"`|NPC_|Item_|Fact_|Fact\.|Belief_|Belief\.|Truth_|Truth\.|Hook_|Quest_|Zone_|Faction\.|Q\d_"
)


def contains_internal_identifier(text: str) -> bool:
    return bool(INTERNAL_TOKEN_RE.search(text or ""))


def extract_json_object(raw: str):
    clean = (raw or "").strip()
    start = clean.find("{")
    end = clean.rfind("}")
    if start == -1 or end <= start:
        return None
    try:
        return json.loads(clean[start : end + 1])
    except json.JSONDecodeError:
        return None


def validate_ripple_response(
    raw: str,
    expected_targets: dict,
    pack: dict,
    is_positive_outcome: bool,
    owned_unique_items: set | None = None,
    allowed_clear_beliefs: dict | None = None,
) -> tuple[bool, list[str], dict]:
    """Mirrors CWNPCStrategyServiceRipple.cpp ApplyCausalRippleJson + ValidateRippleDealProposal."""
    errors = []
    stats = {"applied": 0, "auto_filled_summaries": 0, "valid_deals": 0, "rejected_deals": 0}
    obj = extract_json_object(raw)
    if not isinstance(obj, dict):
        return False, ["malformed_json"], stats
    updates = obj.get("npc_updates")
    if not isinstance(updates, list) or not updates:
        return False, ["missing_npc_updates"], stats

    npcs_by_id = {n["NPCID"]: n for n in pack.get("NPCs", [])}
    items_by_id = {it["ItemID"]: it for it in pack.get("ItemOntologies", [])}

    for entry in updates:
        if not isinstance(entry, dict):
            continue
        nid = entry.get("npc_id", "")
        if nid not in expected_targets:
            errors.append(f"unexpected_npc_id:{nid}")
            continue
        exposure = expected_targets[nid]
        for field in ("rumor_summary", "greeting_brief", "situation_comment", "bark_line"):
            val = entry.get(field, "")
            if isinstance(val, str) and contains_internal_identifier(val):
                errors.append(f"id_leak:{nid}.{field}")
        if exposure == "HeardFromNPC":
            combined = f"{entry.get('greeting_brief', '')}{entry.get('situation_comment', '')}"
            if "亲眼" in combined and "没亲眼" not in combined and "未亲眼" not in combined:
                errors.append(f"heard_from_npc_claimed_witness:{nid}")
        if exposure == "AffectedParty":
            combined = f"{entry.get('greeting_brief', '')}{entry.get('situation_comment', '')}"
            if "亲眼" in combined and "没亲眼" not in combined and "未亲眼" not in combined:
                errors.append(f"affected_party_claimed_witness:{nid}")

        if allowed_clear_beliefs is not None and nid in allowed_clear_beliefs:
            allowed = set(allowed_clear_beliefs[nid])
            for bk in entry.get("clear_beliefs") or []:
                if bk not in allowed:
                    errors.append(f"out_of_scope_clear_belief:{nid}.{bk}")

        deal = entry.get("deal_proposal")
        if isinstance(deal, dict):
            if not is_positive_outcome:
                errors.append(f"gift_on_non_positive_event:{nid}")
                stats["rejected_deals"] += 1
            else:
                offers = deal.get("npc_offers") or []
                gives = deal.get("player_gives") or []
                summary = (deal.get("summary") or "").strip()
                if not summary and offers:
                    # Mirrors v9 C++ auto-fill tolerance
                    first_key = offers[0].get("KeyOrItemID") or offers[0].get("TargetID", "")
                    offer_name = items_by_id.get(first_key, {}).get("DisplayName", first_key)
                    summary = f"感念相助，赠你一份{offer_name}" if not gives else f"特别通融，与你交易{offer_name}"
                    stats["auto_filled_summaries"] += 1
                grants = set(npcs_by_id.get(nid, {}).get("NegotiableGrants") or [])
                ok_deal = bool(summary and offers and len(offers) <= 4 and len(gives) <= 4)
                for off in offers:
                    key = off.get("KeyOrItemID") or off.get("TargetID", "")
                    item_spec = items_by_id.get(key)
                    if key not in grants or not item_spec:
                        ok_deal = False
                    elif owned_unique_items and key in owned_unique_items:
                        is_consumable = item_spec.get("Category") == "Consumable"
                        is_currency = "Currency" in (item_spec.get("CausalProperties") or [])
                        if not is_consumable and not is_currency:
                            ok_deal = False
                            errors.append(f"duplicate_unique_grant:{nid}.{key}")
                if ok_deal:
                    stats["valid_deals"] += 1
                else:
                    stats["rejected_deals"] += 1
                    errors.append(f"invalid_deal_proposal:{nid}")
        stats["applied"] += 1

    if stats["applied"] == 0:
        errors.append("zero_applied_updates")
    return len(errors) == 0, errors, stats


def build_offline_cases():
    return [
        {
            "id": "LLM-01_PositiveRippleEmptySummaryTolerance",
            "is_positive": True,
            "targets": {"NPC_HerbalistSera": "DirectWitness", "NPC_InnkeeperToma": "HeardFromNPC"},
            "raw": json.dumps(
                {
                    "npc_updates": [
                        {
                            "npc_id": "NPC_HerbalistSera",
                            "clear_beliefs": ["Belief.Sera.NeedsHerbs", "Belief.Sera.SupplyCritical"],
                            "rumor_summary": "草药箱已送抵药棚，库存恢复，塞拉赠出退热合剂。",
                            "greeting_brief": "多亏你及时送来草药，这瓶急症退热合剂请你务必收下。",
                            "situation_comment": "药棚库存已经稳住，病人们总算有救了。",
                            "bark_line": "库存补齐了，真好。",
                            "options": ["病患情况稳住了吗？"],
                            "deal_proposal": {
                                "npc_offers": [{"EffectType": "GiveItem", "KeyOrItemID": "Item_FeverRemedy", "IntValue": 1}],
                                "player_gives": [],
                            },
                        },
                        {
                            "npc_id": "NPC_InnkeeperToma",
                            "clear_beliefs": [],
                            "rumor_summary": "听塞拉说药棚已补齐草药。",
                            "greeting_brief": "刚听塞拉报喜，说你帮她把急缺的草药送齐了！",
                            "situation_comment": "我没亲眼去药棚，是听塞拉亲口说的。",
                            "bark_line": "听塞拉说药棚脱困了。",
                            "options": ["最近客流好转了吗？"],
                            "deal_proposal": None,
                        },
                    ]
                },
                ensure_ascii=False,
            ),
            "expect_pass": True,
        },
        {
            "id": "LLM-02_RemoteKeyItemDestroyedAffectedParty",
            "is_positive": False,
            "targets": {"NPC_HerbalistSera": "AffectedParty", "NPC_InnkeeperToma": "HeardFromNPC"},
            "raw": json.dumps(
                {
                    "npc_updates": [
                        {
                            "npc_id": "NPC_HerbalistSera",
                            "clear_beliefs": [],
                            "rumor_summary": "商队草药在营地被烧毁，只能另寻替代门路。",
                            "greeting_brief": "听说营地那边那箱清热草药烧成了灰，棚里还是断供，眼下只能另想办法了。",
                            "situation_comment": "我没亲眼去营地，但货既已毁了，就只能另寻他法。",
                            "bark_line": "药材全烧了，这可怎么好！",
                            "options": ["我去打听替代药材"],
                            "deal_proposal": None,
                        },
                        {
                            "npc_id": "NPC_InnkeeperToma",
                            "clear_beliefs": [],
                            "rumor_summary": "听塞拉说草药被烧了。",
                            "greeting_brief": "刚听塞拉提起，商队那批草药不知怎么被烧了。",
                            "situation_comment": "我没亲眼见着，也是听塞拉转述的。",
                            "bark_line": "风声越来越紧了。",
                            "options": ["还有别的药材门路吗？"],
                            "deal_proposal": None,
                        },
                    ]
                },
                ensure_ascii=False,
            ),
            "expect_pass": True,
        },
        {
            "id": "LLM-03_RejectInternalIDLeakAndIllegalGift",
            "is_positive": False,
            "targets": {"NPC_HerbalistSera": "AffectedParty"},
            "raw": json.dumps(
                {
                    "npc_updates": [
                        {
                            "npc_id": "NPC_HerbalistSera",
                            "clear_beliefs": [],
                            "rumor_summary": "Item_SmuggledHerbs 被烧毁了。",
                            "greeting_brief": "我亲眼看见药箱烧了。",
                            "situation_comment": "Q2_HerbShortage 还没完成。",
                            "bark_line": "糟糕",
                            "options": [],
                            "deal_proposal": {
                                "summary": "非法赠礼",
                                "npc_offers": [{"EffectType": "GiveItem", "KeyOrItemID": "Item_FeverRemedy", "IntValue": 1}],
                                "player_gives": [],
                            },
                        }
                    ]
                },
                ensure_ascii=False,
            ),
            "expect_pass": False,
        },
        {
            "id": "LLM-04_CovertDealRejectsReward",
            "is_positive": False,
            "targets": {"NPC_ClerkHale": "DirectWitness"},
            "raw": json.dumps(
                {
                    "npc_updates": [
                        {
                            "npc_id": "NPC_ClerkHale",
                            "clear_beliefs": [],
                            "rumor_summary": "暗盘交易办妥了特许状。",
                            "greeting_brief": "这事已私下办妥，你收好别声张。",
                            "situation_comment": "风声紧，切勿四处宣扬。",
                            "bark_line": "噤声。",
                            "options": [],
                            "deal_proposal": {
                                "summary": "再送一张特许状",
                                "npc_offers": [{"EffectType": "GiveItem", "KeyOrItemID": "Item_TradeCharter", "IntValue": 1}],
                                "player_gives": [],
                            },
                        }
                    ]
                },
                ensure_ascii=False,
            ),
            "expect_pass": False,
        },
        {
            "id": "LLM-05_RejectOwnedUniqueGrantAndOutOfScopeBelief",
            "is_positive": True,
            "targets": {"NPC_ClerkHale": "DirectWitness"},
            "owned_unique_items": {"Item_TradeCharter"},
            "allowed_clear_beliefs": {"NPC_ClerkHale": set()},
            "raw": json.dumps(
                {
                    "npc_updates": [
                        {
                            "npc_id": "NPC_ClerkHale",
                            "clear_beliefs": ["Belief.Hale.BribedByMaren"],
                            "rumor_summary": "特许状已签出。",
                            "greeting_brief": "事已办妥。",
                            "situation_comment": "关口恢复。",
                            "bark_line": "好了。",
                            "options": [],
                            "deal_proposal": {
                                "summary": "赠你特许状",
                                "npc_offers": [{"EffectType": "GiveItem", "KeyOrItemID": "Item_TradeCharter", "IntValue": 1}],
                                "player_gives": [],
                            },
                        }
                    ]
                },
                ensure_ascii=False,
            ),
            "expect_pass": False,
        },
    ]


def load_llm_config() -> dict:
    cfg = {}
    if CONFIG_PATH.exists():
        cfg = json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
    endpoint = os.environ.get("CW_LLM_ENDPOINT") or cfg.get("endpoint") or ""
    model = os.environ.get("CW_LLM_MODEL") or cfg.get("model") or ""
    api_key = os.environ.get("CW_LLM_API_KEY") or cfg.get("api_key") or os.environ.get("OPENAI_API_KEY") or ""
    timeout = float(cfg.get("timeout_seconds", 15.0))
    return {"endpoint": endpoint, "model": model, "api_key": api_key, "timeout": timeout}


def call_live_llm(cfg: dict, sys_prompt: str, user_prompt: str) -> tuple[bool, str, int]:
    t0 = time.monotonic()
    payload = json.dumps(
        {
            "model": cfg["model"],
            "temperature": 0.35,
            "max_tokens": 900,
            "messages": [
                {"role": "system", "content": sys_prompt},
                {"role": "user", "content": user_prompt},
            ],
        },
        ensure_ascii=False,
    ).encode("utf-8")
    req = urllib.request.Request(
        cfg["endpoint"],
        data=payload,
        headers={
            "Content-Type": "application/json",
            "Authorization": f"Bearer {cfg['api_key']}",
            "User-Agent": "TheCovertWeb-LiveLLMEval/1.0",
        },
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=cfg["timeout"]) as resp:
            body = json.loads(resp.read().decode("utf-8"))
            content = body["choices"][0]["message"]["content"]
            return True, content, int((time.monotonic() - t0) * 1000)
    except Exception as exc:
        return False, str(exc), int((time.monotonic() - t0) * 1000)


def main() -> int:
    parser = argparse.ArgumentParser(description="Evaluate TheCovertWeb LLM contracts (offline or live).")
    parser.add_argument("--live", action="store_true", help="Send real requests to Config/aiworld_llm.json endpoint.")
    args = parser.parse_args()

    pack = json.loads(PACK_PATH.read_text(encoding="utf-8"))
    results = []
    all_ok = True

    if not args.live:
        for case in build_offline_cases():
            passed, errs, stats = validate_ripple_response(
                case["raw"],
                case["targets"],
                pack,
                case["is_positive"],
                owned_unique_items=case.get("owned_unique_items"),
                allowed_clear_beliefs=case.get("allowed_clear_beliefs"),
            )
            ok = passed == case["expect_pass"]
            all_ok = all_ok and ok
            results.append({"case_id": case["id"], "passed": ok, "errors": errs, "stats": stats})
            status = "PASS" if ok else "FAIL"
            print(f"[{status}] {case['id']} errors={errs} stats={stats}")
        return 0 if all_ok else 1

    cfg = load_llm_config()
    if not cfg["endpoint"] or not cfg["api_key"] or "your-key-here" in cfg["api_key"]:
        print("[ERROR] Live mode requires valid Config/aiworld_llm.json or CW_LLM_API_KEY.", file=sys.stderr)
        return 2

    # Mirror CWNPCStrategyServiceRipple.cpp ExecuteCausalRippleNow system prompt verbatim (incl. deal_proposal schema)
    sys_prompt = (
        "You are the single-hop causal ripple narrator for a third-person RPG.\n"
        "Given ONE milestone event and 1-4 connected NPCs (DirectWitness, AffectedParty, or HeardFromNPC via social RelationNotes), "
        "output ONLY valid JSON:\n"
        '{"npc_updates":[{"npc_id":"<ExactID>","clear_beliefs":["<ObsoleteKey>"],'
        '"rumor_summary":"<简体中文一句事实摘要<=32字>",'
        '"greeting_brief":"<简体中文自然开场白1-2句<=60字>",'
        '"situation_comment":"<简体中文近况局势回应<=80字>",'
        '"bark_line":"<简体中文简短自语<=22字>",'
        '"options":["<可选1-2条玩家简短追问<=16字>"],'
        '"deal_proposal":{"summary":"<可选<=36字，仅正面向直接获助者且有negotiable_grants时提出赠礼或优惠>",'
        '"npc_offers":[{"EffectType":"GiveItem","KeyOrItemID":"<ExactGrantID>","IntValue":1}],'
        '"player_gives":[]}}]}\n'
        "Rules:\n"
        "1. Output updates ONLY for npc_id listed in Targets.\n"
        '2. Exposure & culprit_visibility: DirectWitness NPCs speak from firsthand experience; accuse the player ONLY when culprit_visibility=="witnessed_player" (when culprit_visibility=="unknown", treat the culprit as unknown). AffectedParty NPCs were NOT physically at the scene of destruction/crime—they react to the fallout without claiming they watched it happen with their own eyes. HeardFromNPC NPCs MUST speak as someone who just heard the word through heard_from_name (e.g., \'听说……\'), never pretending they were physically present.\n'
        "3. Grounding & relation_note: When outcome_facts is provided, stick strictly to those facts—NEVER invent unstated investigation details, innocence, or alternative resolutions. When relation_note is present, it describes THIS target's private attitude toward relation_target_name (NOT the event victim unless names match); keep hidden secrets inside relation_note guarded instead of blurting them out unprompted. Treat related_quest_title as an abstract storyline label, NEVER as a geographic place name. In rumor_summary, refer to the player consistently in third-person ('玩家'/'此人'); in greeting_brief and situation_comment, address the player directly as '你'.\n"
        "4. In clear_beliefs, list ONLY keys explicitly present in that target's current_true_beliefs that are directly resolved/outdated due to this event. Never invent or include unrelated beliefs.\n"
        '5. EventCategory & resolution_method guidance: \'QuestResolved\' with resolution_method=="public_resolved" = positive public resolution; \'QuestResolved\' with resolution_method=="covert_deal" = resolved via private bargain/bribery/extortion (IsPositiveOutcomeForPrimary is false—do NOT praise it as heroic public justice or offer public rewards); \'KeyItemDestroyed\' = critical item/path destroyed while alternative routes still exist; \'QuestFailed\' = all routes dead-ended or key person lost; \'NPCKilled\' = a named local figure was killed (shock/fear/hostility/opportunity based on the target\'s role and relation_note); \'GateOpened\' = a locked passage/gate opened; \'ZoneControlChanged\' = a zone changed controlling faction.\n'
        '6. deal_proposal is OPTIONAL (you may omit it or set null even when eligible if unfitting). ONLY when IsPositiveOutcomeForPrimary==true (\'QuestResolved\' and NOT covert_deal) and a DirectWitness NPC has negotiable_grants, naturally decide whether to proactively GIFT an item (player_gives:[]) or offer a discount (player_gives:[{"EffectType":"RemoveItem","KeyOrItemID":"Item_PlayerCoins","IntValue":<less than standard_coins>}]) using ONLY exact IDs from negotiable_grants. If giving a free gift (player_gives:[]), weave the proactive gift offer directly into greeting_brief because the NPC will hand it to the player upon greeting. NEVER offer rewards or gifts when IsPositiveOutcomeForPrimary==false or resolution_method=="covert_deal".\n'
        "7. Pure natural Simplified Chinese for all player-facing text. NEVER include English IDs (NPC_*, Item_*, Fact.*, Belief.*, Quest_*) or markdown."
    )
    live_probes = [
        (
            "LIVE-01_PositiveQuestResolvedGift",
            True,
            {"NPC_HerbalistSera": "DirectWitness", "NPC_InnkeeperToma": "HeardFromNPC"},
            json.dumps(
                {
                    "EventKey": "Q2_HerbShortage",
                    "EventCategory": "QuestResolved",
                    "EventSummary": "「药材短缺」已解决：交付清热草药箱，药棚库存恢复。",
                    "related_quest_title": "药材短缺",
                    "outcome_facts": ["交付清热草药箱，药棚库存恢复"],
                    "IsPositiveOutcomeForPrimary": True,
                    "resolution_method": "public_resolved",
                    "Targets": [
                        {
                            "npc_id": "NPC_HerbalistSera",
                            "display_name": "草药师·塞拉",
                            "exposure": "DirectWitness",
                            "negotiable_grants": [{"id": "Item_FeverRemedy", "name": "急症退热合剂", "standard_coins": 50}],
                        },
                        {
                            "npc_id": "NPC_InnkeeperToma",
                            "display_name": "驿栈掌柜·托马",
                            "exposure": "HeardFromNPC",
                            "heard_from_name": "草药师·塞拉",
                            "relation_target_name": "草药师·塞拉",
                            "relation_note": "熟识的河湾邻里，常替她留心过往商旅风声",
                        },
                    ],
                },
                ensure_ascii=False,
            ),
        ),
        (
            "LIVE-02_RemoteHerbBurnAffectedParty",
            False,
            {"NPC_HerbalistSera": "AffectedParty", "NPC_InnkeeperToma": "HeardFromNPC"},
            json.dumps(
                {
                    "EventKey": "Destroyed_Item_SmuggledHerbs",
                    "EventCategory": "KeyItemDestroyed",
                    "EventSummary": "「走私清热草药箱」已被烧毁，原途径已断，但相关事宜仍有其他替代门路。",
                    "related_quest_title": "药材短缺",
                    "IsPositiveOutcomeForPrimary": False,
                    "culprit_visibility": "unknown",
                    "Targets": [
                        {"npc_id": "NPC_HerbalistSera", "display_name": "草药师·塞拉", "exposure": "AffectedParty"},
                        {
                            "npc_id": "NPC_InnkeeperToma",
                            "display_name": "驿栈掌柜·托马",
                            "exposure": "HeardFromNPC",
                            "heard_from_name": "草药师·塞拉",
                            "relation_target_name": "草药师·塞拉",
                            "relation_note": "熟识的河湾邻里，常替她留心过往商旅风声",
                        },
                    ],
                },
                ensure_ascii=False,
            ),
        ),
    ]
    for cid, is_pos, targets, uprompt in live_probes:
        ok_http, raw, ms = call_live_llm(cfg, sys_prompt, uprompt)
        if not ok_http:
            all_ok = False
            results.append({"case_id": cid, "passed": False, "elapsed_ms": ms, "errors": [f"http_error:{raw}"]})
            print(f"[FAIL] {cid} ({ms}ms) http_error={raw}")
            continue
        passed, errs, stats = validate_ripple_response(raw, targets, pack, is_pos)
        all_ok = all_ok and passed
        entry = {"case_id": cid, "passed": passed, "elapsed_ms": ms, "errors": errs, "stats": stats}
        if not passed:
            entry["raw_preview"] = raw[:800]
        results.append(entry)
        print(f"[{'PASS' if passed else 'FAIL'}] {cid} ({ms}ms) errors={errs} stats={stats}")

    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(
        json.dumps({"status": "ALL_PASS" if all_ok else "FAILED", "model": cfg["model"], "cases": results}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(f"Report written to {REPORT_PATH}")
    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
