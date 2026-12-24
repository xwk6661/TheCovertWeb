#!/usr/bin/env python3
"""
TheCovertWeb 本地 LLM 连通性与双管线（Pipeline B / Pipeline A）自检脚本。
零第三方依赖（仅使用 Python 3 标准库）。

用法：
  python Scripts/verify_llm_endpoint.py
  python Scripts/verify_llm_endpoint.py --config Config/aiworld_llm.json
"""

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

SYS_PIPELINE_B = (
    "You are an NPC cognitive planner operating strictly from your local beliefs and observed events.\n"
    "Reason strictly from LocalBeliefs, MemoryEntryIDs, RecentEvents, Relations, and VisibleQuestStakes.\n"
    "Output ONLY valid JSON matching:\n"
    '{"goal":"<AllowedGoal>","target_id":"<AllowedTarget|None>","evidence_tag":"<LocalBeliefKey|None>",'
    '"belief_updates":[{"key":"Belief.<Key>","value":"<Val>","anchor_memory_id":"<GroundedKeyOrEvent>","confidence":0.8}],'
    '"relation_deltas":[{"target_id":"<Target>","delta":-25}],'
    '"rumor_policy":"Truthful|Withhold|Distort|None",'
    '"motive_boosts":{"GuardZone":15},'
    '"deal_terms":"<=64 chars optional social deal or empty",'
    '"bark_line":"<=32 chars in-character Chinese","greeting_brief":"<=50 chars in-character Chinese",'
    '"situation_comment":"<=100 chars in-character Chinese reaction to recent quest/faction/relation changes or empty"}\n'
    "Rules:\n"
    "1. Select goal ONLY from AllowedGoals and target_id ONLY from AllowedTargets (or None for MaintainRoutine).\n"
    "2. Every belief_updates item MUST anchor to LocalBeliefs or MemoryEntryIDs; NEVER invent unanchored facts.\n"
    "3. bark_line<=32 chars, greeting_brief<=50 chars, situation_comment<=100 chars, zero internal IDs."
)

USER_PIPELINE_B = json.dumps(
    {
        "NPCProfile": {
            "ID": "NPC_Merchant_Li",
            "Name": "李掌柜",
            "Objective": "保护黑河商队货款安全",
            "Traits": ["谨慎", "精明"],
            "Capabilities": ["Trade", "Report"],
        },
        "LocalBeliefs": [{"key": "Belief.CargoMissing", "value": "码头仓库少了一箱私盐", "confidence": 0.9}],
        "RecentEvents": ["看到陌生人在码头仓库附近徘徊"],
        "Relations": {"Player": 10, "NPC_Guard_Captain": 40},
        "AllowedGoals": ["InspectTarget", "ReportToAuthority", "MaintainRoutine"],
        "AllowedTargets": ["Player", "NPC_Guard_Captain", "None"],
        "MemoryEntryIDs": ["Mem_CargoCheck_01"],
        "VisibleQuestStakes": ["黑河商路商队清点"],
    },
    ensure_ascii=False,
)

SYS_PIPELINE_A = (
    "You are the causal quest arbiter supervising dynamic quest branches under strict HardInvariants.\n"
    "Output ONLY valid SchemaVersion=2 JSON:\n"
    '{"SchemaVersion":2,"QuestID":"<ID>","QuestEpoch":<int>,"SnapshotSeqID":<int>,'
    '"Actions":[{"ActionType":"AddDynamicObjective","ObjectiveID":"<ID>","LogSummary":"<简体中文目标摘要>",'
    '"JumpablePolicy":"Partial","CompletionPredicateGroups":[{"Predicates":[{"Op":"GlobalFactPresent","TagOrKey":"Fact.X"}]}],'
    '"InvalidationPredicateGroups":[],"InteractionHooks":[{"HookID":"<ID>","QuestID":"<QID>","TargetNPCOrPropID":"<AliveID>",'
    '"PlayerOptionLabel":"<简体中文玩家对话选项>","ImmediateNPCReaction":"<简体中文NPC即时回应>","OnSelectEffectPredicate":{"Op":"GlobalFactPresent","TagOrKey":"Fact.X"},'
    '"InvalidationPredicateGroups":[{"Predicates":[{"Op":"EntityDead","SubjectID":"<AliveID>"}]}]}]}],'
    '"CrossQuestSignals":[],"VisibilityHooks":[],"FactsToCommit":[]}\n'
    "Hard Rules:\n"
    "1. NEVER touch Forbidden objectives.\n"
    "2. NEVER attach InteractionHooks to dead NPCs.\n"
    "3. All player-facing text fields MUST be in natural Simplified Chinese."
)

USER_PIPELINE_A = json.dumps(
    {
        "QuestID": "Q_BlackRiver_Main",
        "TriggerReason": "KeyNPCKilled",
        "CascadeDepth": 0,
        "QuestEpoch": 2,
        "SnapshotSeqID": 104,
        "Objectives": [{"ObjectiveID": "Obj_MeetBroker", "JumpablePolicy": "Forbidden"}],
        "HardInvariants": ["不得绕过黑河货单核验"],
        "AliveInvolvedNPCs": ["NPC_Merchant_Li", "NPC_Guard_Captain"],
    },
    ensure_ascii=False,
)


def load_config(config_path: Path) -> dict:
    cfg = {
        "endpoint": "https://api.openai.com/v1/chat/completions",
        "model": "",
        "api_key": "",
        "timeout_seconds": 10.0,
        "max_tokens": 1536,
        "disable_thinking": False,
    }
    if config_path.exists():
        data = json.loads(config_path.read_text(encoding="utf-8"))
        for k in cfg:
            if k in data and data[k] not in ("", None):
                cfg[k] = data[k]

    # Match CWLLMTransportClient.cpp precedence: CW_LLM_API_KEY > config api_key > OPENAI_API_KEY
    env_key = os.environ.get("CW_LLM_API_KEY", "").strip()
    openai_key = os.environ.get("OPENAI_API_KEY", "").strip()
    if env_key:
        cfg["api_key"] = env_key
    elif not cfg["api_key"] and openai_key:
        cfg["api_key"] = openai_key

    if os.environ.get("CW_LLM_ENDPOINT"):
        cfg["endpoint"] = os.environ["CW_LLM_ENDPOINT"].strip()
    if os.environ.get("CW_LLM_MODEL"):
        cfg["model"] = os.environ["CW_LLM_MODEL"].strip()
    env_dt = os.environ.get("CW_LLM_DISABLE_THINKING", "").strip().lower()
    if env_dt in ("1", "true"):
        cfg["disable_thinking"] = True
    elif env_dt in ("0", "false"):
        cfg["disable_thinking"] = False
    return cfg


def extract_json(raw: str) -> dict:
    cleaned = raw.strip()
    if cleaned.startswith("```"):
        nl = cleaned.find("\n")
        if nl != -1:
            cleaned = cleaned[nl + 1 :]
        if cleaned.endswith("```"):
            cleaned = cleaned[:-3]
        cleaned = cleaned.strip()
    s, e = cleaned.find("{"), cleaned.rfind("}")
    if s != -1 and e > s:
        cleaned = cleaned[s : e + 1]
    return json.loads(cleaned)


def run_probe(name: str, cfg: dict, sys_prompt: str, user_prompt: str, temperature: float, required_keys: list) -> bool:
    body = {
        "model": cfg["model"],
        "max_tokens": int(cfg["max_tokens"]),
        "temperature": temperature,
        "messages": [
            {"role": "system", "content": sys_prompt},
            {"role": "user", "content": user_prompt},
        ],
    }
    if cfg["disable_thinking"]:
        ep = cfg["endpoint"].lower()
        if "groq.com" in ep or "cerebras.ai" in ep:
            body["reasoning_effort"] = "none"
        elif "googleapis.com" in ep:
            body["reasoning_effort"] = "minimal" if "gemini-3" in cfg["model"].lower() else "none"
        elif "bigmodel.cn" in ep:
            body["thinking"] = {"type": "disabled"}
        else:
            body["chat_template_kwargs"] = {"enable_thinking": False}

    req = urllib.request.Request(
        cfg["endpoint"],
        data=json.dumps(body).encode("utf-8"),
        headers={
            "Content-Type": "application/json",
            "Authorization": f"Bearer {cfg['api_key']}",
        },
        method="POST",
    )

    t0 = time.perf_counter()
    try:
        with urllib.request.urlopen(req, timeout=float(cfg["timeout_seconds"])) as resp:
            payload = json.loads(resp.read().decode("utf-8", errors="replace"))
            ms = int((time.perf_counter() - t0) * 1000)
            content = payload["choices"][0]["message"].get("content") or ""
            usage = payload.get("usage", {})
            parsed = extract_json(content)
            missing = [k for k in required_keys if k not in parsed]
            if missing:
                print(f"[FAIL] {name} | {ms}ms | Missing keys: {missing}")
                return False
            print(f"[PASS] {name} | HTTP 200 | {ms}ms | tokens={usage.get('total_tokens', '?')} | keys={list(parsed.keys())[:6]}")
            return True
    except urllib.error.HTTPError as e:
        ms = int((time.perf_counter() - t0) * 1000)
        err = e.read().decode("utf-8", errors="replace")[:300]
        print(f"[FAIL] {name} | HTTP {e.code} | {ms}ms | {err}")
        return False
    except Exception as e:
        ms = int((time.perf_counter() - t0) * 1000)
        print(f"[FAIL] {name} | EXC | {ms}ms | {e}")
        return False


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify TheCovertWeb LLM endpoint & JSON pipelines.")
    parser.add_argument("--config", default="Config/aiworld_llm.json", help="Path to aiworld_llm.json")
    args = parser.parse_args()

    cfg = load_config(Path(args.config))
    if not cfg["api_key"] or cfg["api_key"].startswith("REPLACE_WITH_"):
        print("[ERROR] 未检测到有效 API Key。请先填写 Config/aiworld_llm.json 或设置环境变量 CW_LLM_API_KEY。")
        return 2
    if not cfg["model"]:
        print("[ERROR] 未配置 model 字段。")
        return 2

    print(f"Endpoint: {cfg['endpoint']}")
    print(f"Model:    {cfg['model']} | Timeout: {cfg['timeout_seconds']}s | DisableThinking: {cfg['disable_thinking']}")
    print("-" * 60)

    ok_b = run_probe("Pipeline B (NPC Strategy)", cfg, SYS_PIPELINE_B, USER_PIPELINE_B, 0.25, ["goal", "target_id", "bark_line"])
    ok_a = run_probe("Pipeline A (Quest Arbiter)", cfg, SYS_PIPELINE_A, USER_PIPELINE_A, 0.20, ["SchemaVersion", "QuestID", "Actions"])

    print("-" * 60)
    if ok_b and ok_a:
        print("ALL CHECKS PASSED. 可以直接运行 Run_BlackRiver_Trade.bat 进行联调。")
        return 0
    print("部分检测失败，请检查网络、Key 权限、模型名或超时配置。")
    return 1


if __name__ == "__main__":
    sys.exit(main())
