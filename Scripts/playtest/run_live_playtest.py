#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
run_live_playtest.py — 《TheCovertWeb》实机智能体自动试玩主程序。

核心特点：
1. 省额度混合机制：平时只给大模型看浓缩后的中文文字局势（约几百字），仅在 4 类关键节点自动留存截图；
2. 真实规则链路：只允许大模型调用固定玩家动作，所有移动、对话、交易、开界面、战斗都走真实 UE 运行时；
3. 自动留痕与异常侦测：每步记入可回看的试玩日记（diary.jsonl），自动扫描卡死、穿地、内部 ID 泄漏、账本异常，
   并在整轮结束后（或实时按需）对关键节点截图做画面与地编集中体检，输出聚焦重大问题的中文试玩报告。
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from Scripts.playtest.bridge_client import (
    FIXED_PLAYER_ACTIONS,
    LivePlaytestBridge,
    MockLivePlaytestBridge,
    default_bridge_dir,
)
from Scripts.playtest.visual_inspector import (
    build_inspection_item,
    inspect_batch,
    inspect_screenshot_with_vlm,
)

PERSONA_GOALS: dict[str, str] = {
    "explorer": (
        "你是一名认真体验黑河镇主线与探索的普通玩家。"
        "请依次走访黑河镇各个区域，阅读告示与交互物，与关键人物对话了解局势，打开背包/任务日志/地图确认界面可读，"
        "重点验证主流程是否通顺、引导是否清晰、有没有卡路或死胡同。"
    ),
    "merchant_tester": (
        "你是一名擅长测交易与经济漏洞的RPG老玩家。"
        "请主动寻找商人进入商店货架，验证买卖差价、银币扣除与物品入包是否一致，尝试用正常与边界交互检验是否存在刷钱、重复赠礼或账本错乱。"
    ),
    "chaos": (
        "你是一名喜欢试探规则边界的混沌型玩家。"
        "请走遍不同区域测试过道碰撞，尝试对守卫或普通人发起冲突/潜行/交互，验证通缉、倒地、战斗和对话门禁是否自洽且无崩溃或卡死。"
    ),
}

INTERNAL_ID_LEAK_RE = re.compile(
    r"\b(?:NPC_[A-Za-z0-9_]+|Item_[A-Za-z0-9_]+|Zone_[A-Za-z0-9_]+|Quest_[A-Za-z0-9_]+|Fact\.[A-Za-z0-9_.]+|Truth\.[A-Za-z0-9_.]+|Belief\.[A-Za-z0-9_.]+)\b"
)

AGENT_SYSTEM_PROMPT = """你正在实机游玩虚幻引擎 5 角色扮演游戏《黑河商路》。
你每次只能根据“当前文字局势”做出 1 个真实玩家动作，并顺手记录你是否发现了明显的玩法/系统逻辑大问题。

允许的固定动作（严格限制在此列表内）：
- move_to: {"target": "区域名/人物名/交互物名"}  // 真实步行寻路前往
- look_at: {"target": "目标名"} 或 {"yaw": 90, "pitch": -8}
- interact: {"target": "人物名/交互物名/地面物品名"}  // 必须在 4 米内，否则先 move_to
- dialogue_choose: {"index": 0}  // 仅在对话打开时选择编号选项
- dialogue_back: {}  // 返回上一级对话或关闭对话
- trade_execute: {"buy": [{"item_id": "Item_xxx", "qty": 1}], "sell": []}  // 仅在商店打开时结算
- trade_close: {}
- inventory_use: {"index": 0}
- inventory_drop: {"index": 0}
- loot_take: {"index": 0} / loot_all: {} / loot_close: {}
- open_ui: {"panel": "inventory" | "quest_log" | "map" | "character_sheet"}
- close_ui: {}
- combat_action: {"type": "light_attack" | "heavy_attack" | "dodge" | "toggle_crouch"}
- wait: {"seconds": 1.5}
- observe: {"capture_screenshot": false}  // 如怀疑当前画面有大问题可设 capture_screenshot=true

找茬纪律：只报告严重问题（主流程阻断、框架/状态机故障、严重经济漏洞、明显穿帮/卡死），不要挑边角小毛病。
必须只输出严格 JSON：
{
  "thought": "简短思考（30字以内）",
  "action": "动作名",
  "args": {},
  "suspected_issue": null 或 {"severity": "P0"|"P1", "category": "gameplay_logic"|"economy"|"navigation"|"ui_ux", "title": "标题", "detail": "复现现象"},
  "done": false
}
"""


def load_llm_settings(
    repo_root: Path,
    endpoint_override: str = "",
    model_override: str = "",
    api_key_override: str = "",
) -> dict[str, Any]:
    cfg_path = repo_root / "Config" / "aiworld_llm.json"
    cfg: dict[str, Any] = {}
    if cfg_path.is_file():
        try:
            cfg = json.loads(cfg_path.read_text(encoding="utf-8-sig"))
        except (OSError, json.JSONDecodeError):
            cfg = {}

    endpoint = endpoint_override or os.environ.get("CW_LLM_ENDPOINT") or str(cfg.get("endpoint", "")).strip()
    model = model_override or os.environ.get("CW_LLM_MODEL") or str(cfg.get("model", "")).strip()
    api_key = (
        api_key_override
        or os.environ.get("CW_LLM_API_KEY")
        or str(cfg.get("api_key", "")).strip()
        or os.environ.get("OPENAI_API_KEY", "").strip()
    )
    bad_placeholders = {"", "sk-your-key-here", "your-api-key", "your_api_key", "replace_me", "changeme"}
    if api_key.lower() in bad_placeholders or "your-key-here" in api_key.lower():
        api_key = ""

    env_dt = os.environ.get("CW_LLM_DISABLE_THINKING", "").strip().lower()
    if env_dt in ("1", "true", "yes"):
        disable_thinking = True
    elif env_dt in ("0", "false", "no"):
        disable_thinking = False
    else:
        disable_thinking = bool(cfg.get("disable_thinking", False))
    try:
        raw_max_tokens = int(cfg.get("max_tokens", 600))
    except (TypeError, ValueError):
        raw_max_tokens = 600
    try:
        raw_timeout = float(cfg.get("timeout_seconds", 30.0))
    except (TypeError, ValueError):
        raw_timeout = 30.0
    is_local = any(h in endpoint.lower() for h in ("localhost", "127.0.0.1", "0.0.0.0"))
    return {
        "endpoint": endpoint,
        "model": model,
        "api_key": api_key,
        "is_local": is_local,
        "timeout_seconds": max(30.0, raw_timeout),
        "max_tokens": max(300, raw_max_tokens),
        "disable_thinking": disable_thinking,
    }


def _extract_json(text: str) -> dict[str, Any]:
    cleaned = text.strip()
    if cleaned.startswith("```"):
        lines = cleaned.splitlines()
        cleaned = "\n".join(lines[1:-1] if lines and lines[-1].strip().startswith("```") else lines[1:]).strip()
    start = cleaned.find("{")
    end = cleaned.rfind("}")
    if start != -1 and end != -1 and end > start:
        cleaned = cleaned[start : end + 1]
    return json.loads(cleaned)


def call_player_llm(
    *,
    endpoint: str,
    model: str,
    api_key: str,
    goal: str,
    recent_history: list[str],
    current_text_frame: str,
    timeout_seconds: float = 30.0,
    max_tokens: int = 600,
    disable_thinking: bool = False,
) -> dict[str, Any]:
    history_block = "\n".join(recent_history[-6:]) if recent_history else "（刚进入游戏，尚未执行动作）"
    user_prompt = (
        f"【你的试玩目标】\n{goal}\n\n"
        f"【最近几步记录】\n{history_block}\n\n"
        f"【当前文字局势】\n{current_text_frame}\n\n"
        "请给出下一步真实玩家动作（仅输出 JSON）。"
    )
    payload: dict[str, Any] = {
        "model": model,
        "temperature": 0.3,
        "max_tokens": max_tokens,
        "messages": [
            {"role": "system", "content": AGENT_SYSTEM_PROMPT},
            {"role": "user", "content": user_prompt},
        ],
    }
    if disable_thinking:
        payload["chat_template_kwargs"] = {"enable_thinking": False}
    headers = {"Content-Type": "application/json"}
    if api_key:
        headers["Authorization"] = f"Bearer {api_key}"
    req = urllib.request.Request(
        endpoint,
        data=json.dumps(payload).encode("utf-8"),
        headers=headers,
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=timeout_seconds) as resp:
        body = json.loads(resp.read().decode("utf-8"))
    content = body["choices"][0]["message"]["content"]
    if not isinstance(content, str) or not content.strip():
        raise ValueError("玩家大模型返回了空内容")
    parsed = _extract_json(content)
    action = str(parsed.get("action", "observe")).strip().lower()
    if action not in FIXED_PLAYER_ACTIONS:
        action = "observe"
    args = parsed.get("args") if isinstance(parsed.get("args"), dict) else {}
    return {
        "thought": str(parsed.get("thought", "")),
        "action": action,
        "args": args,
        "suspected_issue": parsed.get("suspected_issue"),
        "done": bool(parsed.get("done", False)),
    }


def script_policy_next_action(step_idx: int, state: dict[str, Any]) -> dict[str, Any]:
    """无需大模型即可运行的确定性冒烟策略（供 --dry-run-mock 与本地离线验通使用）。"""
    plan: list[tuple[str, dict[str, Any], str]] = [
        ("open_ui", {"panel": "quest_log"}, "查看任务日志界面排版"),
        ("close_ui", {}, "关闭任务日志"),
        ("interact", {"target": "驿栈掌柜·托马"}, "与驿栈掌柜对话"),
        ("dialogue_choose", {"index": 0}, "选择首条对话选项"),
        ("trade_execute", {"buy": [{"item_id": "Item_LockpickSet", "qty": 1}], "sell": []}, "测试购买结算"),
        ("trade_close", {}, "关闭商店界面"),
        ("move_to", {"target": "北岸领主哨卡"}, "步行前往北岸领主哨卡"),
        ("move_to", {"target": "blocked_obstacle_check"}, "验证卡路异常检测与自动截图"),
    ]
    if step_idx < len(plan):
        act, args, thought = plan[step_idx]
        return {"thought": thought, "action": act, "args": args, "suspected_issue": None, "done": False}
    return {"thought": "冒烟链路完成", "action": "observe", "args": {}, "suspected_issue": None, "done": True}


def detect_runtime_anomalies(prev_state: dict[str, Any] | None, curr_state: dict[str, Any]) -> list[dict[str, Any]]:
    """确定性运行时异常侦测：只抓严重框架/主流程/账本/穿帮/ID泄漏问题。"""
    issues: list[dict[str, Any]] = []
    step_seq = int(curr_state.get("seq", 0))
    structured = curr_state.get("structured_state") or {}
    player = structured.get("player") or {}

    # 1. 角色卡住 / 寻路阻挡
    if curr_state.get("stuck_detected"):
        issues.append(
            {
                "severity": "P1",
                "category": "navigation",
                "step_seq": step_seq,
                "title": "实机步行寻路卡住或被障碍阻挡",
                "detail": str(curr_state.get("stuck_reason") or curr_state.get("result_message", "")),
                "source": "runtime_detector",
            }
        )

    # 2. 掉出地面
    loc = player.get("location") or [0.0, 0.0, 0.0]
    if isinstance(loc, list) and len(loc) >= 3 and float(loc[2]) < -450.0:
        issues.append(
            {
                "severity": "P0",
                "category": "level_design",
                "step_seq": step_seq,
                "title": "玩家角色坐标异常跌落（疑似穿地）",
                "detail": f"当前位置 Z={loc[2]}，远低于正常地面高度。",
                "source": "runtime_detector",
            }
        )

    # 3. 玩家可见对话/通知中的内部 ID 泄漏
    dialogue = structured.get("dialogue") or {}
    visible_texts: list[str] = []
    if dialogue.get("line"):
        visible_texts.append(str(dialogue["line"]))
    for ch in dialogue.get("choices") or []:
        if ch.get("text"):
            visible_texts.append(str(ch["text"]))
    for notif in structured.get("notifications") or []:
        visible_texts.append(str(notif))

    for text in visible_texts:
        match = INTERNAL_ID_LEAK_RE.search(text)
        if match:
            issues.append(
                {
                    "severity": "P1",
                    "category": "gameplay_logic",
                    "step_seq": step_seq,
                    "title": f"玩家可见文案泄漏内部标识符 ({match.group(0)})",
                    "detail": f"出现在可见文本中：{text[:120]}",
                    "source": "runtime_detector",
                }
            )
            break

    # 4. 交易成功后银币出现负数
    coins = int(player.get("coins", 0))
    if coins < 0:
        issues.append(
            {
                "severity": "P0",
                "category": "economy",
                "step_seq": step_seq,
                "title": "玩家银币账本出现负数",
                "detail": f"当前银币为 {coins}，违反交易非负守恒。",
                "source": "runtime_detector",
            }
        )

    return issues


def write_markdown_report(
    report_path: Path,
    *,
    run_id: str,
    persona: str,
    mode_label: str,
    diary_entries: list[dict[str, Any]],
    logic_issues: list[dict[str, Any]],
    visual_report: dict[str, Any],
) -> None:
    lines: list[str] = [
        f"# 实机智能体试玩与地编体检报告（{run_id}）",
        "",
        f"- 运行模式：{mode_label}",
        f"- 玩家画像：{persona}",
        f"- 执行步数：{len(diary_entries)}",
        f"- 关键节点留存截图：{visual_report.get('total_captured', 0)} 张（视觉审查模式：{visual_report.get('mode', 'none')}）",
        "",
        "## 一、玩法与系统逻辑大问题（仅 P0/P1）",
        "",
    ]

    if not logic_issues:
        lines.append("- 本轮未发现明显的主流程阻断、严重逻辑/经济漏洞或卡死问题。")
    else:
        for idx, issue in enumerate(logic_issues, 1):
            lines.append(
                f"{idx}. **[{issue.get('severity', 'P1')}][{issue.get('category', 'gameplay')}] {issue.get('title', '')}**"
                f"（第 {issue.get('step_seq', '?')} 步）"
            )
            if issue.get("detail"):
                lines.append(f"   - 现象：{issue['detail']}")

    lines.extend(["", "## 二、画面、界面、镜头与地编问题清单", ""])
    v_findings = visual_report.get("major_findings") or []
    v_results = visual_report.get("results") or []
    inspected_count = sum(1 for r in v_results if r.get("status") == "inspected")
    failed_count = sum(1 for r in v_results if r.get("status") in ("vlm_error", "missing_file"))
    if visual_report.get("mode") == "disabled":
        lines.append(
            f"- 本轮使用 `--vision-mode off` 关闭了自动看图，共留存 **{visual_report.get('total_captured', 0)} 张关键节点截图**。"
        )
    elif visual_report.get("mode") == "queued_offline":
        lines.append(
            f"- 本轮未配置自动看图模型，已按优先级整理 **{visual_report.get('selected_count', 0)} 张关键节点截图** 到同目录 `visual_audit_report.json`，"
            "可直接投喂给任意多模态大模型或通过 MCP 集中看图找茬。"
        )
    elif inspected_count == 0:
        lines.append(
            f"- 本轮**未能成功完成任何截图的自动看图审查**（待审 {visual_report.get('selected_count', 0)} 张，失败/缺失 {failed_count} 张），"
            "请检查看图模型配置或 `visual_audit_report.json` 中的错误详情。"
        )
    elif not v_findings:
        extra = f"（另有 {failed_count} 张截图审查失败或文件缺失，请查看 `visual_audit_report.json`）" if failed_count else ""
        lines.append(f"- 实际审查了 **{inspected_count} 张**关键节点截图，未发现明显穿帮、悬空、堵路、UI 截断重叠或镜头遮挡大问题。{extra}")
    else:
        for idx, vf in enumerate(v_findings, 1):
            lines.append(
                f"{idx}. **[{vf.get('severity', 'P1')}][{vf.get('category', 'visual')}] {vf.get('title', '')}**"
                f"（第 {vf.get('step_seq', '?')} 步 · 触发 `{vf.get('trigger', '')}`）"
            )
            lines.append(f"   - 证据：{vf.get('evidence', '')}")
            if vf.get("suggested_fix"):
                lines.append(f"   - 排查建议：{vf['suggested_fix']}")
            if vf.get("screenshot"):
                lines.append(f"   - 截图：`{vf['screenshot']}`")

    lines.extend(["", "## 三、试玩过程日记摘要", ""])
    for entry in diary_entries:
        shots = entry.get("auto_screenshots") or []
        shot_note = f" | 自动截图 {len(shots)} 张({', '.join(s.get('trigger', '') for s in shots)})" if shots else ""
        lines.append(
            f"- **第 {entry['step']} 步** `{entry['action']}` {json.dumps(entry.get('args', {}), ensure_ascii=False)} "
            f"-> {'成功' if entry.get('ok') else '未完成'}：{entry.get('result_message', '')}{shot_note}"
        )

    report_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def run_playtest(args: argparse.Namespace) -> dict[str, Any]:
    bridge_dir = Path(args.bridge_dir).resolve() if args.bridge_dir else default_bridge_dir(REPO_ROOT)
    run_id = dt.datetime.now().strftime("%Y%m%d_%H%M%S") + f"_{args.persona}"
    run_dir = bridge_dir / "runs" / run_id
    run_dir.mkdir(parents=True, exist_ok=True)

    llm_cfg = load_llm_settings(REPO_ROOT, args.endpoint, args.model, args.api_key)
    vision_endpoint = args.vision_endpoint or llm_cfg["endpoint"]
    vision_model = args.vision_model or (llm_cfg["model"] if args.vision_mode != "off" and args.vision_same_model else "")
    vision_key = args.vision_api_key or llm_cfg["api_key"]

    if args.dry_run_mock:
        bridge: Any = MockLivePlaytestBridge(bridge_dir=bridge_dir)
        mode_label = "离线模拟桥冒烟验证（无 UE 进程）"
    else:
        bridge = LivePlaytestBridge(bridge_dir=bridge_dir)
        bridge.wait_until_ready(timeout_seconds=args.ready_timeout)
        mode_label = "UE 5.9 实机桥接试玩"

    goal = args.goal or PERSONA_GOALS.get(args.persona, PERSONA_GOALS["explorer"])
    curr_state = bridge.read_latest_state() or bridge.send_action("observe", {})
    prev_state: dict[str, Any] | None = None

    diary_entries: list[dict[str, Any]] = []
    logic_issues: list[dict[str, Any]] = []
    captured_items: list[dict[str, Any]] = []
    realtime_visual_results: list[dict[str, Any]] = []
    recent_history: list[str] = []

    def record_shots(state_obj: dict[str, Any]) -> None:
        is_local_vision = any(h in vision_endpoint.lower() for h in ("localhost", "127.0.0.1", "0.0.0.0"))
        for shot in state_obj.get("auto_screenshots") or []:
            item = build_inspection_item(shot, str(state_obj.get("text_frame", "")))
            captured_items.append(item)
            if args.vision_mode == "realtime" and vision_endpoint and vision_model and (vision_key or is_local_vision):
                res = inspect_screenshot_with_vlm(
                    item,
                    endpoint=vision_endpoint,
                    model=vision_model,
                    api_key=vision_key,
                )
                realtime_visual_results.append(res)

    record_shots(curr_state)
    diary_path = run_dir / "diary.jsonl"

    use_llm = (not args.dry_run_mock) and bool(llm_cfg["endpoint"] and llm_cfg["model"] and (llm_cfg["api_key"] or llm_cfg["is_local"]))
    if (not args.dry_run_mock) and (not use_llm):
        print("[WARN] 未检测到完整的大模型配置（endpoint/model/api_key），将使用内置冒烟脚本策略推进！", file=sys.stderr)
        mode_label = "UE 5.9 实机桥接试玩（未配 LLM，内置冒烟策略）"

    for step in range(1, args.max_steps + 1):
        if not use_llm:
            decision = script_policy_next_action(step - 1, curr_state)
        else:
            try:
                decision = call_player_llm(
                    endpoint=llm_cfg["endpoint"],
                    model=llm_cfg["model"],
                    api_key=llm_cfg["api_key"],
                    goal=goal,
                    recent_history=recent_history,
                    current_text_frame=str(curr_state.get("text_frame", "")),
                    timeout_seconds=llm_cfg["timeout_seconds"],
                    max_tokens=llm_cfg["max_tokens"],
                    disable_thinking=llm_cfg["disable_thinking"],
                )
            except Exception as exc:  # noqa: BLE001
                print(f"[WARN] 第 {step} 步大模型调用失败，降级为 observe：{exc}", file=sys.stderr)
                decision = {"thought": f"LLM 调用异常：{exc}", "action": "observe", "args": {}, "done": False}

        if decision.get("suspected_issue"):
            si = dict(decision["suspected_issue"])
            si["step_seq"] = int(curr_state.get("seq", step))
            si["source"] = "agent_llm"
            logic_issues.append(si)

        if decision.get("done"):
            break

        prev_state = curr_state
        curr_state = bridge.send_action(decision["action"], decision["args"])
        record_shots(curr_state)
        logic_issues.extend(detect_runtime_anomalies(prev_state, curr_state))

        entry = {
            "step": step,
            "seq": curr_state.get("seq"),
            "thought": decision.get("thought", ""),
            "action": decision["action"],
            "args": decision["args"],
            "ok": curr_state.get("ok"),
            "result_message": curr_state.get("result_message", ""),
            "auto_screenshots": curr_state.get("auto_screenshots", []),
            "text_frame": curr_state.get("text_frame", ""),
        }
        diary_entries.append(entry)
        recent_history.append(
            f"第{step}步: {decision['action']}({json.dumps(decision['args'], ensure_ascii=False)}) -> "
            f"{'成功' if entry['ok'] else '失败'}: {entry['result_message']}"
        )
        with diary_path.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps(entry, ensure_ascii=False) + "\n")

    if args.vision_mode == "realtime":
        major_v = []
        for res in realtime_visual_results:
            for f in res.get("findings", []):
                enriched = dict(f)
                enriched["screenshot"] = res.get("path", "")
                enriched["step_seq"] = res.get("step_seq", 0)
                enriched["trigger"] = res.get("trigger", "")
                major_v.append(enriched)
        visual_report = {
            "mode": "vlm_realtime",
            "total_captured": len(captured_items),
            "selected_count": len(realtime_visual_results),
            "results": realtime_visual_results,
            "major_findings": major_v,
        }
    elif args.vision_mode == "off":
        visual_report = {
            "mode": "disabled",
            "total_captured": len(captured_items),
            "selected_count": 0,
            "results": [],
            "major_findings": [],
        }
    else:
        visual_report = inspect_batch(
            captured_items,
            endpoint=vision_endpoint,
            model=vision_model,
            api_key=vision_key,
            max_images=args.max_visual_images,
        )

    (run_dir / "issues.json").write_text(json.dumps(logic_issues, ensure_ascii=False, indent=2), encoding="utf-8")
    (run_dir / "visual_audit_report.json").write_text(
        json.dumps(visual_report, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    report_path = run_dir / "playtest_report.md"
    write_markdown_report(
        report_path,
        run_id=run_id,
        persona=args.persona,
        mode_label=mode_label,
        diary_entries=diary_entries,
        logic_issues=logic_issues,
        visual_report=visual_report,
    )

    summary = {
        "run_id": run_id,
        "run_dir": str(run_dir),
        "report_path": str(report_path),
        "steps_executed": len(diary_entries),
        "logic_issues_count": len(logic_issues),
        "screenshots_captured": len(captured_items),
        "visual_mode": visual_report.get("mode"),
        "visual_major_findings": len(visual_report.get("major_findings") or []),
    }
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    return summary


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="TheCovertWeb 实机智能体试玩驱动器")
    p.add_argument("--bridge-dir", default="", help="桥接信箱目录（默认 Saved/TheCovertWeb/LivePlaytest）")
    p.add_argument("--persona", default="explorer", choices=list(PERSONA_GOALS.keys()), help="内置玩家画像")
    p.add_argument("--goal", default="", help="自定义试玩目标（覆盖画像默认目标）")
    p.add_argument("--max-steps", type=int, default=20, help="最大试玩步数（默认 20）")
    p.add_argument("--ready-timeout", type=float, default=45.0, help="等待 UE 启动就绪超时秒数")
    p.add_argument("--endpoint", default="", help="玩家决策大模型 OpenAI 兼容端点（默认读 Config/aiworld_llm.json）")
    p.add_argument("--model", default="", help="玩家决策大模型名称")
    p.add_argument("--api-key", default="", help="玩家决策大模型 Key")
    p.add_argument("--vision-mode", default="batch", choices=["batch", "realtime", "off"], help="截图找茬模式（默认 batch 最省额度）")
    p.add_argument("--vision-endpoint", default="", help="看图大模型端点（留空则复用主端点）")
    p.add_argument("--vision-model", default="", help="看图大模型名称（如 gpt-4o / qwen-vl-max / gemini-2.5-flash）")
    p.add_argument("--vision-api-key", default="", help="看图大模型 Key")
    p.add_argument("--vision-same-model", action="store_true", help="主模型本身支持看图时，直接用主模型做视觉体检")
    p.add_argument("--max-visual-images", type=int, default=12, help="批量体检最多审查的关键截图数（默认 12）")
    p.add_argument("--dry-run-mock", action="store_true", help="使用离线模拟桥本地跑通全流程（无需 UE）")
    return p


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    run_playtest(args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
