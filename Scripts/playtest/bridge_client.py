#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
bridge_client.py — 与运行中 UE 5.9 `UCWLivePlaytestSubsystem` 通信的原子文件桥客户端。

设计原则：
1. 与 C++ 侧 `Saved/TheCovertWeb/LivePlaytest/` 信箱协议严格 1:1 对齐；
2. 全部采用 `.tmp` + `os.replace` 原子写入，避免 Windows 下读写竞争；
3. 内置 `MockLivePlaytestBridge` 供无 UE 编辑器环境下进行端到端离线自检与回归测试。
"""
from __future__ import annotations

import json
import os
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

PROTOCOL_VERSION = 1

FIXED_PLAYER_ACTIONS: tuple[str, ...] = (
    "observe",
    "move_to",
    "look_at",
    "interact",
    "dialogue_choose",
    "dialogue_back",
    "trade_execute",
    "trade_close",
    "inventory_use",
    "inventory_drop",
    "loot_take",
    "loot_all",
    "loot_close",
    "open_ui",
    "close_ui",
    "combat_action",
    "quickload",
    "wait",
)


def is_pid_alive(pid: Any) -> bool:
    try:
        pid_int = int(pid)
    except (TypeError, ValueError):
        return False
    if pid_int <= 0:
        return False
    if os.name == "nt":
        import ctypes

        kernel32 = ctypes.windll.kernel32
        PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
        handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid_int)
        if not handle:
            return False
        try:
            exit_code = ctypes.c_ulong()
            if kernel32.GetExitCodeProcess(handle, ctypes.byref(exit_code)):
                return exit_code.value == 259  # STILL_ACTIVE
            return True
        finally:
            kernel32.CloseHandle(handle)
    try:
        os.kill(pid_int, 0)
        return True
    except OSError:
        return False


def default_bridge_dir(repo_root: Path | None = None) -> Path:
    root = repo_root or Path(__file__).resolve().parents[2]
    return root / "Saved" / "TheCovertWeb" / "LivePlaytest"


def atomic_write_json(target: Path, payload: dict[str, Any]) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = target.with_suffix(f"{target.suffix}.{os.getpid()}.tmp")
    data = json.dumps(payload, ensure_ascii=False, indent=2)
    tmp.write_text(data, encoding="utf-8")
    for attempt in range(8):
        try:
            os.replace(tmp, target)
            return
        except PermissionError:
            if attempt == 7:
                raise
            time.sleep(0.02 * (attempt + 1))


def read_json_safe(path: Path) -> dict[str, Any] | None:
    if not path.exists():
        return None
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, json.JSONDecodeError):
        return None


@dataclass
class LivePlaytestBridge:
    """运行中 UE 5.9 游戏进程的实机试玩桥接客户端。"""

    bridge_dir: Path
    poll_interval: float = 0.12
    _seq: int = 0
    _session_id: str = ""

    def __post_init__(self) -> None:
        self.bridge_dir = Path(self.bridge_dir).resolve()
        self.ready_path = self.bridge_dir / "bridge_ready.json"
        self.command_path = self.bridge_dir / "command.json"
        self.state_path = self.bridge_dir / "state.json"
        self.ended_path = self.bridge_dir / "session_ended.json"
        self.manifest_path = self.bridge_dir / "screenshots_manifest.jsonl"

    def get_ready_info(self) -> dict[str, Any] | None:
        info = read_json_safe(self.ready_path)
        if info and info.get("session_id"):
            self._session_id = str(info["session_id"])
        return info

    def wait_until_ready(self, timeout_seconds: float = 45.0) -> dict[str, Any]:
        deadline = time.monotonic() + timeout_seconds
        while time.monotonic() < deadline:
            ready = self.get_ready_info()
            state = read_json_safe(self.state_path)
            if ready and state and state.get("session_id") == ready.get("session_id"):
                self._seq = max(self._seq, int(state.get("seq", 0)))
                return ready
            time.sleep(self.poll_interval)
        raise TimeoutError(
            f"等待 UE 5.9 实机试玩桥接就绪超时（{timeout_seconds:.0f}s）。"
            f"请确认游戏已带 -cwliveplaytest 启动（或在 PIE 控制台执行 cw.LivePlaytest.Start），"
            f"信箱目录：{self.bridge_dir}"
        )

    def read_latest_state(self) -> dict[str, Any] | None:
        state = read_json_safe(self.state_path)
        if state:
            self._seq = max(self._seq, int(state.get("seq", 0)))
            if state.get("session_id"):
                self._session_id = str(state["session_id"])
        return state

    def send_action(
        self,
        action: str,
        args: dict[str, Any] | None = None,
        timeout_seconds: float = 35.0,
    ) -> dict[str, Any]:
        action_name = action.strip().lower()
        if action_name not in FIXED_PLAYER_ACTIONS:
            raise ValueError(
                f"不允许的动作 '{action_name}'；仅允许固定玩家动作：{', '.join(FIXED_PLAYER_ACTIONS)}"
            )

        current = self.read_latest_state()
        if current:
            self._seq = max(self._seq, int(current.get("seq", 0)))
            if current.get("session_ended") and (
                not self._session_id or current.get("session_id") == self._session_id
            ):
                return current
        ended = read_json_safe(self.ended_path)
        if ended and (not self._session_id or ended.get("session_id") == self._session_id):
            if current and current.get("session_id") == ended.get("session_id"):
                merged = dict(current)
                merged["session_ended"] = True
                merged["end_reason"] = ended.get("end_reason", "player_dead")
                if ended.get("result_message"):
                    merged["result_message"] = ended["result_message"]
                if ended.get("death_summary"):
                    merged["death_summary"] = ended["death_summary"]
                return merged
            return {
                "protocol_version": PROTOCOL_VERSION,
                "session_id": ended.get("session_id", self._session_id),
                "seq": int(ended.get("final_seq", self._seq)),
                "action": action_name,
                "ok": False,
                "session_ended": True,
                "end_reason": ended.get("end_reason", "player_dead"),
                "result_message": ended.get("result_message", "游戏会话已结束。"),
                "death_summary": ended.get("death_summary"),
                "auto_screenshots": ended.get("auto_screenshots", []),
            }
        next_seq = self._seq + 1

        payload = {
            "protocol_version": PROTOCOL_VERSION,
            "seq": next_seq,
            "action": action_name,
            "args": args or {},
        }
        atomic_write_json(self.command_path, payload)

        deadline = time.monotonic() + timeout_seconds
        while time.monotonic() < deadline:
            state = read_json_safe(self.state_path)
            if state and (
                int(state.get("seq", -1)) >= next_seq
                or (
                    state.get("session_ended")
                    and (not self._session_id or state.get("session_id") == self._session_id)
                )
            ):
                self._seq = int(state.get("seq", self._seq))
                return state
            ended = read_json_safe(self.ended_path)
            if ended and (not self._session_id or ended.get("session_id") == self._session_id):
                return {
                    "protocol_version": PROTOCOL_VERSION,
                    "session_id": ended.get("session_id", self._session_id),
                    "seq": int(ended.get("final_seq", self._seq)),
                    "action": action_name,
                    "ok": False,
                    "session_ended": True,
                    "end_reason": ended.get("end_reason", "player_dead"),
                    "result_message": ended.get("result_message", "游戏会话已结束。"),
                    "death_summary": ended.get("death_summary"),
                    "auto_screenshots": ended.get("auto_screenshots", []),
                }
            time.sleep(self.poll_interval)

        raise TimeoutError(
            f"等待动作 '{action_name}' (seq={next_seq}) 返回超时（{timeout_seconds:.0f}s）。"
            "请检查游戏窗口是否处于暂停、崩溃或未激活状态。"
        )

    def list_screenshots(self) -> list[dict[str, Any]]:
        if not self.manifest_path.exists():
            return []
        records: list[dict[str, Any]] = []
        for raw in self.manifest_path.read_text(encoding="utf-8-sig").splitlines():
            line = raw.strip()
            if not line:
                continue
            try:
                rec = json.loads(line)
            except json.JSONDecodeError:
                continue
            if self._session_id and rec.get("session_id") and rec["session_id"] != self._session_id:
                continue
            records.append(rec)
        return records


@dataclass
class MockLivePlaytestBridge:
    """
    无 UE 编辑器环境下的本地离线仿真桥（严格复用同一套状态结构、固定动作与 4 类自动截图触发）。
    用于离线验证脚本与 pytest 回归测试。
    """

    bridge_dir: Path
    session_id: str = "mock_session_001"
    _seq: int = 0
    _zone_id: str = "Zone_CrossroadMarket"
    _zone_name: str = "河湾中转驿集"
    _coins: int = 120
    _bounty: int = 0
    _active_ui: str = "None"
    _in_combat: bool = False
    _screenshots: list[dict[str, Any]] = field(default_factory=list)
    _visited_zones: set[str] = field(default_factory=lambda: {"Zone_CrossroadMarket"})

    def __post_init__(self) -> None:
        self.bridge_dir = Path(self.bridge_dir).resolve()
        self.screenshots_dir = self.bridge_dir / "screenshots" / self.session_id
        self.screenshots_dir.mkdir(parents=True, exist_ok=True)
        atomic_write_json(
            self.bridge_dir / "bridge_ready.json",
            {
                "protocol_version": PROTOCOL_VERSION,
                "session_id": self.session_id,
                "pid": os.getpid(),
                "started_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
                "map_name": "L_BlackRiverTrade",
                "bridge_dir": str(self.bridge_dir),
                "screenshots_dir": str(self.screenshots_dir),
            },
        )
        self._write_state("init", True, "离线模拟桥已就绪。", [])

    def _create_dummy_shot(self, trigger: str, reason: str) -> dict[str, Any]:
        # 最小合法 1x1 PNG，用于验证截图清单与视觉审查管线
        tiny_png = (
            b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01"
            b"\x08\x02\x00\x00\x00\x90wS\xde\x00\x00\x00\x0cIDATx\x9cc\xf8\xcf\xc0"
            b"\x00\x00\x03\x01\x01\x00\x18\xdd\x8d\xb0\x00\x00\x00\x00IEND\xaeB`\x82"
        )
        idx = len(self._screenshots) + 1
        path = self.screenshots_dir / f"step_{self._seq:03d}_{idx:03d}_{trigger}.png"
        path.write_bytes(tiny_png)
        rec = {
            "session_id": self.session_id,
            "step_seq": self._seq,
            "trigger": trigger,
            "reason": reason,
            "path": str(path),
            "zone_id": self._zone_id,
            "active_ui": self._active_ui,
            "timestamp_utc": "2026-12-28T00:00:00Z",
        }
        self._screenshots.append(rec)
        manifest = self.bridge_dir / "screenshots_manifest.jsonl"
        with manifest.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps(rec, ensure_ascii=False) + "\n")
        return rec

    def _write_state(
        self,
        action: str,
        ok: bool,
        message: str,
        shots: list[dict[str, Any]],
        stuck: bool = False,
        stuck_reason: str = "",
    ) -> dict[str, Any]:
        text_lines = [
            f"【局势】位置={self._zone_name} (0, 0) | 生命=180/180 | 精力=80/80 | 银币={self._coins} | 通缉={'通缉中' if self._bounty > 0 else '清白'}({self._bounty}) | 姿态={'交战' if self._in_combat else '常态'} | 界面={self._active_ui}",
            f"【上步结果】({'成功' if ok else '未完成'}) {message}",
            "【背包】空",
            "【可前往区域】北岸领主哨卡(25m)、黑河商队营地(18m)、河湾药师棚(20m)、黑水暗渡码头(30m)、河湾中转驿集(0m)",
        ]
        if self._active_ui == "Dialogue":
            text_lines.append("【对话中·驿集商贩托马】客官，黑河吊桥封了，要买点补给还是打听消息？")
            text_lines.append("  (0) 看看你的货架")
            text_lines.append("  (1) 离开")
        elif self._active_ui == "Trade":
            text_lines.append("【商店货架·驿集商贩托马】金创药水(Item_Potion_Health)×2 买价25")

        state: dict[str, Any] = {
            "protocol_version": PROTOCOL_VERSION,
            "session_id": self.session_id,
            "seq": self._seq,
            "action": action,
            "ok": ok,
            "result_message": message,
            "stuck_detected": stuck,
            "text_frame": "\n".join(text_lines),
            "structured_state": {
                "player": {
                    "zone_id": self._zone_id,
                    "zone_name": self._zone_name,
                    "location": [0.0, 0.0, 100.0],
                    "hp": 180.0,
                    "max_hp": 180.0,
                    "ap": 80.0,
                    "max_ap": 80.0,
                    "coins": self._coins,
                    "bounty": self._bounty,
                    "wanted": self._bounty > 0,
                    "is_dead": False,
                    "is_crouched": False,
                    "in_combat_stance": self._in_combat,
                },
                "active_ui": self._active_ui,
                "inventory": [],
                "nearby_npcs": [{"id": "NPC_MarketVendorToma", "name": "驿集商贩托马", "distance_cm": 150.0, "dead": False, "combat": False}],
                "nearby_interactables": [{"id": "Prop_NoticeBoard", "name": "封锁告示", "distance_cm": 220.0, "locked": False, "opened": False}],
                "nearby_items": [],
                "quests": [{"quest_id": "Q1_Passage", "title": "跨过黑河", "objective": "查明吊桥封锁并设法北上", "state": "Active"}],
                "notifications": [],
                "recent_world_events": [],
            },
            "auto_screenshots": shots,
        }
        if stuck:
            state["stuck_reason"] = stuck_reason
        atomic_write_json(self.bridge_dir / "state.json", state)
        return state

    def wait_until_ready(self, timeout_seconds: float = 5.0) -> dict[str, Any]:
        return read_json_safe(self.bridge_dir / "bridge_ready.json") or {}

    def read_latest_state(self) -> dict[str, Any] | None:
        return read_json_safe(self.bridge_dir / "state.json")

    def list_screenshots(self) -> list[dict[str, Any]]:
        return list(self._screenshots)

    def send_action(
        self,
        action: str,
        args: dict[str, Any] | None = None,
        timeout_seconds: float = 5.0,
    ) -> dict[str, Any]:
        action_name = action.strip().lower()
        if action_name not in FIXED_PLAYER_ACTIONS:
            raise ValueError(f"不允许的动作: {action_name}")
        args = args or {}
        self._seq += 1
        shots: list[dict[str, Any]] = []

        if action_name == "move_to":
            target = str(args.get("target", ""))
            if "卡住" in target or "blocked" in target.lower():
                reason = f"前往 {target} 时角色卡住或被障碍阻挡"
                shots.append(self._create_dummy_shot("stuck_or_path_anomaly", reason))
                return self._write_state(action_name, False, reason, shots, stuck=True, stuck_reason=reason)
            if "哨卡" in target or "Zone_LordCheckpoint" in target:
                self._zone_id, self._zone_name = "Zone_LordCheckpoint", "北岸领主哨卡"
            elif "药师" in target or "Zone_HerbalistShed" in target:
                self._zone_id, self._zone_name = "Zone_HerbalistShed", "河湾药师棚"
            if self._zone_id not in self._visited_zones:
                self._visited_zones.add(self._zone_id)
                shots.append(self._create_dummy_shot("zone_or_landmark", f"进入新区域: {self._zone_name}"))
            return self._write_state(action_name, True, f"已步行抵达 {target or self._zone_name}", shots)

        if action_name == "interact":
            self._active_ui = "Dialogue"
            shots.append(self._create_dummy_shot("ui_panel_opened", "打开界面: Dialogue"))
            return self._write_state(action_name, True, "已与驿集商贩托马发起交互。", shots)

        if action_name == "dialogue_choose":
            idx = int(args.get("index", 0))
            if idx == 0:
                self._active_ui = "Trade"
                shots.append(self._create_dummy_shot("ui_panel_opened", "打开界面: Trade"))
                return self._write_state(action_name, True, "已打开商店货架。", shots)
            self._active_ui = "None"
            return self._write_state(action_name, True, "已结束对话。", shots)

        if action_name == "trade_execute":
            self._coins = max(0, self._coins - 25)
            shots.append(self._create_dummy_shot("major_state_change", f"交易结算完成(银币 -> {self._coins})"))
            return self._write_state(action_name, True, "交易结算成功。", shots)

        if action_name in ("trade_close", "close_ui", "dialogue_back"):
            self._active_ui = "None"
            return self._write_state(action_name, True, "已关闭当前界面。", shots)

        if action_name == "open_ui":
            panel = str(args.get("panel", "inventory"))
            self._active_ui = panel.title()
            shots.append(self._create_dummy_shot("ui_panel_opened", f"打开界面: {self._active_ui}"))
            return self._write_state(action_name, True, f"已打开界面: {panel}", shots)

        if action_name == "combat_action":
            self._in_combat = True
            shots.append(self._create_dummy_shot("major_state_change", "进入战斗状态"))
            return self._write_state(action_name, True, "已发起攻击动作。", shots)

        return self._write_state(action_name, True, f"已执行 {action_name}。", shots)
