#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
离线大模型批处理脚本：为扁平事实黑板话题卡 (Content/Data/Narrative/Topics/*.csv)
批量补充 RevisitText 与 Mood 情绪变体 (Variant_Alert / Variant_Hostile / Variant_Cooperative)，
并执行严格防泄露与禁止 UI 元词清洗后写回 CSV（运行时保持 0 AI 延迟、100% 本地确定性）。

用法:
  python Scripts/assets/generate_topic_variants.py            # 按 Config/aiworld_llm.json 调离线扩写
  python Scripts/assets/generate_topic_variants.py --mock     # 使用确定性规则离线补全空缺变体（CI/无网安全）
"""
import argparse
import csv
import json
import sys
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOPICS_CSV = ROOT / "Content" / "Data" / "Narrative" / "Topics" / "Mirehaven_Topics.csv"
LLM_CFG = ROOT / "Config" / "aiworld_llm.json"

FORBIDDEN_UI_OR_PROTO = [
    "面板", "盘子", "交涉盘", "指证盘", "服务盘", "筹码", "选项",
    "Item_", "NPC_", "Gate_", "Zone_", "Fact_", "Truth.", "Belief.", "Verb.", "[T:", "[M:"
]

PERSONA_MAP = {
    "NPC_InquisitorVael": "圣座宗教裁判官·维尔：威严、谨慎、铁腕、只重铁证，忌讳欺瞒与空话。",
    "NPC_ApothecaryNera": "草药商·涅拉：精明、胆小自保、看重银币，绝不愿卷入大堂命案追责。",
    "NPC_AbbotCorvus": "修道院长·科沃斯：伪善胆怯、贪图私酒小利、怕圣座查封修道院。",
    "NPC_CaravanMasterDorn": "商队领队·多恩：粗鲁贪婪、急于脱身、狠辣但算计利益。"
}


def is_clean_variant(text: str) -> bool:
    if not text or len(text) < 4 or len(text) > 75:
        return False
    return not any(tok in text for tok in FORBIDDEN_UI_OR_PROTO)


def deterministic_fallback_variant(npc_id: str, mood: str, base_resp: str, is_revisit: bool) -> str:
    if is_revisit:
        snippet = base_resp[:22].rstrip("，。！？…")
        if npc_id == "NPC_InquisitorVael":
            return f"这桩事刚才已经交代清楚：{snippet}——不必再重复问了。"
        if npc_id == "NPC_ApothecaryNera":
            return f"刚才说过了，{snippet}——别老抓着同一句话问个没完。"
        if npc_id == "NPC_AbbotCorvus":
            return f"阿弥陀佛……老衲方才确实已经讲过：{snippet}。"
        return f"话不讲第二遍，{snippet}——听明白了就去办事！"

    if mood == "ALERT":
        return base_resp[:48].rstrip("，。！？…") + "，此事容不得半点马虎。"
    if mood == "HOSTILE":
        return "少跟我在这种细枝末节上啰嗦，再扯淡别怪我不客气！"
    if mood == "COOPERATIVE":
        return "既已说通了关窍，此事好商量——且按眼下讲定的规矩办吧。"
    return base_resp[:50]


def call_llm(endpoint: str, api_key: str, model: str, npc_id: str, prompt_text: str, base_resp: str, target_kind: str) -> str:
    persona = PERSONA_MAP.get(npc_id, "中世纪奇幻角色")
    instruction = (
        f"角色设定：{persona}\n"
        f"玩家提问：{prompt_text}\n"
        f"基准答复：{base_resp}\n"
        f"请改写一条【{target_kind}】下的超短口语回复（12~38个汉字，不加引号，不加括号动作，绝不提及面板/盘子/系统词汇）。"
    )
    payload = json.dumps({
        "model": model,
        "messages": [
            {"role": "system", "content": "You are a concise Chinese CRPG dialogue writer."},
            {"role": "user", "content": instruction},
        ],
        "max_tokens": 90,
        "temperature": 0.4,
        "chat_template_kwargs": {"enable_thinking": False},
    }).encode("utf-8")

    req = urllib.request.Request(
        endpoint,
        data=payload,
        headers={
            "Content-Type": "application/json",
            "Authorization": f"Bearer {api_key}",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=20) as resp:
        data = json.loads(resp.read().decode("utf-8"))
        text = data["choices"][0]["message"]["content"].strip().strip('"「」')
        return text


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--mock", action="store_true", help="强制离线确定性补全（不调用网络 API）")
    args = parser.parse_args()

    if not TOPICS_CSV.exists():
        print(f"[ERROR] 找不到话题表: {TOPICS_CSV}")
        return 1

    endpoint, api_key, model = "", "", "qwen3.8-27b"
    if not args.mock and LLM_CFG.exists():
        cfg = json.loads(LLM_CFG.read_text(encoding="utf-8"))
        endpoint = cfg.get("endpoint", "")
        api_key = cfg.get("api_key", "")
        model = cfg.get("model", model)
    use_http = (not args.mock) and bool(endpoint and api_key)

    with TOPICS_CSV.open("r", encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        fieldnames = list(reader.fieldnames or [])
        rows = list(reader)

    tasks = []
    for r_idx, row in enumerate(rows):
        npc_id = row.get("SpeakerNPCID", "")
        prompt = row.get("PromptText", "")
        resp = row.get("ResponseText", "")
        consume_mode = row.get("ConsumeMode", "Once")

        if consume_mode != "Once" and not (row.get("RevisitText") or "").strip():
            tasks.append((r_idx, "RevisitText", "CALM", True, npc_id, prompt, resp, "再次追问简短回应"))

        for col, mood in [("Variant_Alert", "ALERT"), ("Variant_Hostile", "HOSTILE"), ("Variant_Cooperative", "COOPERATIVE")]:
            if not (row.get(col) or "").strip() and consume_mode != "Repeatable":
                tasks.append((r_idx, col, mood, False, npc_id, prompt, resp, f"{mood}情绪短变体"))

    def resolve_task(t):
        r_idx, col, mood, is_rev, npc_id, prompt, resp, kind = t
        cand = ""
        if use_http:
            try:
                cand = call_llm(endpoint, api_key, model, npc_id, prompt, resp, kind)
            except Exception:
                cand = ""
        if not is_clean_variant(cand):
            cand = deterministic_fallback_variant(npc_id, mood, resp, is_revisit=is_rev)
        return r_idx, col, cand

    updated = 0
    if use_http and tasks:
        with ThreadPoolExecutor(max_workers=8) as pool:
            for r_idx, col, cand in pool.map(resolve_task, tasks):
                rows[r_idx][col] = cand
                updated += 1
    else:
        for t in tasks:
            r_idx, col, cand = resolve_task(t)
            rows[r_idx][col] = cand
            updated += 1

    with TOPICS_CSV.open("w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(rows)

    print(f"[PASS] 已离线处理 {len(rows)} 张话题卡，新生成/补全 {updated} 条受控变体 -> {TOPICS_CSV.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
