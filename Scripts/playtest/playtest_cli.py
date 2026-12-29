#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
playtest_cli.py — 零配置命令行试玩工具（无需任何第三方 API Key，也无需先配 MCP）。

供本地智能体（或子代理）直接通过终端命令操作运行中的 UE 5.9《TheCovertWeb》黑河商路：
  python Scripts/playtest/playtest_cli.py status
  python Scripts/playtest/playtest_cli.py observe
  python Scripts/playtest/playtest_cli.py observe --screenshot --reason "检查初始画面"
  python Scripts/playtest/playtest_cli.py act move_to '{"target":"托马"}'
  python Scripts/playtest/playtest_cli.py act interact '{"target":"托马"}'
  python Scripts/playtest/playtest_cli.py act dialogue_choose '{"index":0}'
  python Scripts/playtest/playtest_cli.py screenshots
  python Scripts/playtest/playtest_cli.py record-issue --severity P1 --category level_design --title "药棚门口木箱悬空" --detail "截图路径..."

调试无 UE 进程时可加 `--mock` 验证命令链路。
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
from pathlib import Path
from typing import Any

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from bridge_client import (  # noqa: E402
    FIXED_PLAYER_ACTIONS,
    LivePlaytestBridge,
    MockLivePlaytestBridge,
    default_bridge_dir,
    is_pid_alive,
)


def _make_bridge(bridge_dir: Path, use_mock: bool) -> Any:
    if use_mock:
        return MockLivePlaytestBridge(bridge_dir=bridge_dir)
    return LivePlaytestBridge(bridge_dir=bridge_dir)


def _print_json(obj: Any) -> None:
    sys.stdout.write(json.dumps(obj, ensure_ascii=False, indent=2) + "\n")
    sys.stdout.flush()


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="TheCovertWeb 零配置实机试玩命令行工具")
    parser.add_argument("--bridge-dir", default="", help="桥接信箱目录（默认 Saved/TheCovertWeb/LivePlaytest）")
    parser.add_argument("--mock", action="store_true", help="使用离线模拟桥调试（无需 UE 进程）")
    parser.add_argument("--timeout", type=float, default=35.0, help="单次动作等待超时时间（秒）")

    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("status", help="查看桥接是否在线与当前会话步数")

    p_obs = sub.add_parser("observe", help="读取当前文字局势摘要")
    p_obs.add_argument("--screenshot", action="store_true", help="同时按需补拍一张带 UI 截图")
    p_obs.add_argument("--reason", default="智能体按需观测", help="截图原因说明")

    p_act = sub.add_parser("act", help="执行一个真实玩家动作")
    p_act.add_argument("action", choices=FIXED_PLAYER_ACTIONS, help="固定玩家动作名")
    p_act.add_argument("args_json", nargs="?", default="{}", help="动作参数 JSON 字符串，例如 '{\"target\":\"托马\"}'")
    p_act.add_argument("--text-only", action="store_true", help="仅输出简短文字局势以进一步省上下文")

    p_shots = sub.add_parser("screenshots", help="列出本轮留存的关键节点截图清单")
    p_shots.add_argument("--trigger", default="", help="按触发类型过滤（zone_or_landmark / stuck_or_path_anomaly / ui_panel_opened / major_state_change / walk_random_view）")

    p_rec = sub.add_parser("record-issue", help="记录一条确认的 P0/P1 玩法或地编问题")
    p_rec.add_argument("--severity", choices=("P0", "P1"), default="P1")
    p_rec.add_argument("--category", default="gameplay_logic")
    p_rec.add_argument("--title", required=True)
    p_rec.add_argument("--detail", default="")
    p_rec.add_argument("--screenshot", default="")

    return parser


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdin, sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")

    args = build_parser().parse_args(argv)
    bridge_dir = Path(args.bridge_dir).resolve() if args.bridge_dir else default_bridge_dir(REPO_ROOT)
    bridge = _make_bridge(bridge_dir, args.mock)

    if args.cmd == "status":
        ready = bridge.get_ready_info() if hasattr(bridge, "get_ready_info") else bridge.wait_until_ready(1.0)
        latest = bridge.read_latest_state()
        ended = None
        if hasattr(bridge, "ended_path") and bridge.ended_path.exists():
            try:
                ended = json.loads(bridge.ended_path.read_text(encoding="utf-8-sig"))
            except (OSError, json.JSONDecodeError):
                ended = None
        same_session = bool(ready and latest and ready.get("session_id") == latest.get("session_id"))
        pid_alive = True if args.mock else is_pid_alive((ready or {}).get("pid"))
        connected = bool(same_session and pid_alive and not (latest and latest.get("session_ended")))
        _print_json(
            {
                "connected": connected,
                "pid_alive": pid_alive,
                "session_ended": bool((latest and latest.get("session_ended")) or ended),
                "ended_info": ended,
                "bridge_dir": str(bridge_dir),
                "ready_info": ready,
                "latest_seq": latest.get("seq") if latest else None,
            }
        )
        return 0 if connected else 1

    if args.cmd == "observe":
        state = bridge.send_action(
            "observe",
            {"capture_screenshot": bool(args.screenshot), "reason": str(args.reason)},
            timeout_seconds=args.timeout,
        )
        _print_json(state)
        return 0

    if args.cmd == "act":
        try:
            act_args = json.loads(args.args_json)
            if not isinstance(act_args, dict):
                raise ValueError("参数必须是 JSON 对象")
        except (json.JSONDecodeError, ValueError) as exc:
            sys.stderr.write(f"[ERROR] args_json 解析失败：{exc}\n")
            return 2
        state = bridge.send_action(args.action, act_args, timeout_seconds=args.timeout)
        if args.text_only:
            out = {
                "seq": state.get("seq"),
                "ok": state.get("ok"),
                "result_message": state.get("result_message", ""),
                "stuck_detected": state.get("stuck_detected", False),
                "auto_screenshots": state.get("auto_screenshots", []),
                "text_frame": state.get("text_frame", ""),
            }
            _print_json(out)
        else:
            _print_json(state)
        return 0

    if args.cmd == "screenshots":
        if hasattr(bridge, "get_ready_info"):
            bridge.get_ready_info()
        shots = bridge.list_screenshots()
        if args.trigger:
            shots = [s for s in shots if s.get("trigger") == args.trigger]
        _print_json({"count": len(shots), "screenshots": shots})
        return 0

    if args.cmd == "record-issue":
        issues_log = bridge_dir / "manual_issues.jsonl"
        entry = {
            "timestamp_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
            "severity": args.severity,
            "category": args.category,
            "title": args.title,
            "detail": args.detail,
            "screenshot_path": args.screenshot,
        }
        issues_log.parent.mkdir(parents=True, exist_ok=True)
        with issues_log.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps(entry, ensure_ascii=False) + "\n")
        _print_json({"recorded": True, "log_path": str(issues_log), "entry": entry})
        return 0

    return 1


if __name__ == "__main__":
    raise SystemExit(main())
