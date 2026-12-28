#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
playtest_mcp_server.py — 零第三方依赖的轻量 MCP (Model Context Protocol) stdio 服务端。

用途：
让本地支持 MCP 的大模型/IDE（如 Cursor / Trae / Windsurf / Claude Desktop / Gemini CLI）
可以直接调用工具进入运行中的 UE 5.9《黑河商路》，像真人玩家一样观察文字局势、执行固定动作、
查看 4 类关键节点自动截图并登记发现的大问题。
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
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

MCP_PROTOCOL_VERSION = "2024-11-05"
SERVER_INFO = {"name": "thecovertweb-live-playtest", "version": "1.0.0"}

TOOL_DEFINITIONS: list[dict[str, Any]] = [
    {
        "name": "cw_playtest_status",
        "description": "检查运行中的 UE 5.9 实机试玩桥接是否已就绪，并返回当前地图、会话与截图目录信息。",
        "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
    },
    {
        "name": "cw_playtest_observe",
        "description": "获取玩家此刻在游戏里的浓缩中文文字局势与结构化状态；可选按需触发一次主动截图。",
        "inputSchema": {
            "type": "object",
            "properties": {
                "capture_screenshot": {"type": "boolean", "description": "是否顺便拍一张当前视口截图"},
                "reason": {"type": "string", "description": "主动截图的原因说明"},
            },
            "additionalProperties": False,
        },
    },
    {
        "name": "cw_playtest_act",
        "description": "执行 1 个玩家真实可用的固定动作（走真实寻路、对话、交易、战斗规则链路），返回新局势及本步自动触发的关键节点截图。",
        "inputSchema": {
            "type": "object",
            "properties": {
                "action": {
                    "type": "string",
                    "enum": list(FIXED_PLAYER_ACTIONS),
                    "description": "固定玩家动作名",
                },
                "args": {
                    "type": "object",
                    "description": "动作参数（如 move_to 传 {target}，dialogue_choose 传 {index}，open_ui 传 {panel}）",
                },
            },
            "required": ["action"],
            "additionalProperties": False,
        },
    },
    {
        "name": "cw_playtest_screenshots",
        "description": "列出本轮实机试玩在 4 类关键节点自动留存的全部截图路径、触发原因与所在区域，便于集中看图找茬。",
        "inputSchema": {
            "type": "object",
            "properties": {
                "trigger_filter": {
                    "type": "string",
                    "description": "可选过滤：zone_or_landmark / stuck_or_path_anomaly / ui_panel_opened / major_state_change / on_demand",
                }
            },
            "additionalProperties": False,
        },
    },
    {
        "name": "cw_playtest_record_issue",
        "description": "将试玩或看图找茬确认的严重玩法/系统逻辑或画面/地编问题写入本轮问题清单文件。",
        "inputSchema": {
            "type": "object",
            "properties": {
                "severity": {"type": "string", "enum": ["P0", "P1"]},
                "category": {
                    "type": "string",
                    "enum": ["gameplay_logic", "economy", "navigation", "level_design", "ui_layout", "camera_or_state"],
                },
                "title": {"type": "string"},
                "detail": {"type": "string"},
                "screenshot_path": {"type": "string"},
            },
            "required": ["severity", "category", "title", "detail"],
            "additionalProperties": False,
        },
    },
]


class PlaytestMCPServer:
    def __init__(self, bridge_dir: Path, use_mock: bool = False) -> None:
        self.bridge_dir = bridge_dir.resolve()
        self.bridge: Any = (
            MockLivePlaytestBridge(self.bridge_dir) if use_mock else LivePlaytestBridge(self.bridge_dir)
        )
        self.issues_log = self.bridge_dir / "mcp_recorded_issues.jsonl"

    def handle_request(self, req: dict[str, Any]) -> dict[str, Any] | None:
        req_id = req.get("id")
        method = req.get("method", "")
        params = req.get("params") or {}

        # JSON-RPC notifications (no id) do not expect a response
        if req_id is None:
            return None

        if method == "initialize":
            return self._ok(
                req_id,
                {
                    "protocolVersion": MCP_PROTOCOL_VERSION,
                    "capabilities": {"tools": {}},
                    "serverInfo": SERVER_INFO,
                },
            )
        if method == "ping":
            return self._ok(req_id, {})
        if method == "tools/list":
            return self._ok(req_id, {"tools": TOOL_DEFINITIONS})
        if method == "tools/call":
            return self._handle_tool_call(req_id, params)

        return self._err(req_id, -32601, f"Method not found: {method}")

    def _handle_tool_call(self, req_id: Any, params: dict[str, Any]) -> dict[str, Any]:
        name = str(params.get("name", ""))
        arguments = params.get("arguments") or {}

        try:
            if name == "cw_playtest_status":
                ready = self.bridge.get_ready_info() if hasattr(self.bridge, "get_ready_info") else self.bridge.wait_until_ready(1.0)
                latest = self.bridge.read_latest_state()
                same_session = bool(
                    ready and latest and ready.get("session_id") == latest.get("session_id")
                )
                payload = {
                    "connected": same_session,
                    "bridge_dir": str(self.bridge_dir),
                    "ready_info": ready,
                    "latest_seq": latest.get("seq") if latest else None,
                }
            elif name == "cw_playtest_observe":
                payload = self.bridge.send_action(
                    "observe",
                    {
                        "capture_screenshot": bool(arguments.get("capture_screenshot", False)),
                        "reason": str(arguments.get("reason", "MCP 按需观测")),
                    },
                )
            elif name == "cw_playtest_act":
                action = str(arguments.get("action", "")).strip()
                act_args = arguments.get("args") if isinstance(arguments.get("args"), dict) else {}
                payload = self.bridge.send_action(action, act_args)
            elif name == "cw_playtest_screenshots":
                shots = self.bridge.list_screenshots()
                flt = str(arguments.get("trigger_filter", "")).strip()
                if flt:
                    shots = [s for s in shots if s.get("trigger") == flt]
                payload = {"count": len(shots), "screenshots": shots}
            elif name == "cw_playtest_record_issue":
                entry = {
                    "timestamp_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
                    "severity": arguments.get("severity", "P1"),
                    "category": arguments.get("category", "gameplay_logic"),
                    "title": arguments.get("title", ""),
                    "detail": arguments.get("detail", ""),
                    "screenshot_path": arguments.get("screenshot_path", ""),
                }
                self.issues_log.parent.mkdir(parents=True, exist_ok=True)
                with self.issues_log.open("a", encoding="utf-8") as fh:
                    fh.write(json.dumps(entry, ensure_ascii=False) + "\n")
                payload = {"recorded": True, "log_path": str(self.issues_log), "entry": entry}
            else:
                return self._err(req_id, -32602, f"Unknown tool: {name}")

            return self._ok(
                req_id,
                {
                    "content": [{"type": "text", "text": json.dumps(payload, ensure_ascii=False, indent=2)}],
                    "isError": False,
                },
            )
        except Exception as exc:  # noqa: BLE001
            return self._ok(
                req_id,
                {
                    "content": [{"type": "text", "text": f"工具执行失败：{exc}"}],
                    "isError": True,
                },
            )

    @staticmethod
    def _ok(req_id: Any, result: dict[str, Any]) -> dict[str, Any]:
        return {"jsonrpc": "2.0", "id": req_id, "result": result}

    @staticmethod
    def _err(req_id: Any, code: int, message: str) -> dict[str, Any]:
        return {"jsonrpc": "2.0", "id": req_id, "error": {"code": code, "message": message}}


def run_stdio_loop(server: PlaytestMCPServer) -> None:
    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except json.JSONDecodeError:
            err = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "Parse error"}}
            sys.stdout.write(json.dumps(err, ensure_ascii=False) + "\n")
            sys.stdout.flush()
            continue
        if not isinstance(req, dict):
            err = {"jsonrpc": "2.0", "id": None, "error": {"code": -32600, "message": "Invalid Request"}}
            sys.stdout.write(json.dumps(err, ensure_ascii=False) + "\n")
            sys.stdout.flush()
            continue
        resp = server.handle_request(req)
        if resp is not None:
            sys.stdout.write(json.dumps(resp, ensure_ascii=False) + "\n")
            sys.stdout.flush()


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdin, sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description="TheCovertWeb 实机试玩 MCP stdio 服务")
    parser.add_argument("--bridge-dir", default="", help="桥接信箱目录（默认 Saved/TheCovertWeb/LivePlaytest）")
    parser.add_argument("--mock", action="store_true", help="使用离线模拟桥启动（仅用于本地调试）")
    args = parser.parse_args(argv)
    bdir = Path(args.bridge_dir).resolve() if args.bridge_dir else default_bridge_dir(REPO_ROOT)
    server = PlaytestMCPServer(bridge_dir=bdir, use_mock=args.mock)
    run_stdio_loop(server)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
