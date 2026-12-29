from __future__ import annotations

import json
import re
import subprocess
import sys
import threading
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SCRIPTS_PLAYTEST = ROOT / "Scripts" / "playtest"
if str(SCRIPTS_PLAYTEST) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_PLAYTEST))

import bridge_client  # noqa: E402
import run_live_playtest  # noqa: E402
import visual_inspector  # noqa: E402


def _read(relative: str) -> str:
    return (ROOT / relative).read_text(encoding="utf-8")


def test_live_playtest_cpp_contracts() -> None:
    header = _read("Source/TheCovertWeb/Public/Core/CWLivePlaytestSubsystem.h")
    impl = _read("Source/TheCovertWeb/Private/Core/CWLivePlaytestSubsystem.cpp")

    # Non-invasive architecture & shipping exclusion (UHT-safe: guard inside .cpp)
    assert "class THECOVERTWEB_API UCWLivePlaytestSubsystem : public UTickableWorldSubsystem" in header
    assert "#if !UE_BUILD_SHIPPING" in impl
    assert "return bBridgeActive;" in header or "return bBridgeActive;" in impl

    # Respect strict runtime asset/scene policy
    for forbidden in ("TActorIterator", "ConstructorHelpers", "LoadObject<", "StaticLoadObject", "#if WITH_EDITOR"):
        assert forbidden not in impl, f"forbidden token in C++ subsystem: {forbidden}"
    assert 'TEXT("/Game/' not in impl
    assert 'TEXT("/Engine/' not in impl

    # Uses real game paths (no teleporting or bypassing rules)
    for required_symbol in (
        "UCWSpatialRegistrySubsystem::Get",
        "UNavigationSystemV1",
        "AddMovementInput",
        "ExecuteChannelOption",
        "ExecuteBarterTransaction",
        "InteractWithNPC",
        "InteractWithInteractable",
        "InteractWithItem",
        "RequestLightAttack",
        "RequestDodge",
        "ToggleStealthMode",
        "FScreenshotRequest::RequestScreenshot",
    ):
        assert required_symbol in impl, f"missing real gameplay integration: {required_symbol}"

    # All 5 screenshot triggers (4 key nodes + random mid-walk viewpoint sampling)
    for trigger in (
        "zone_or_landmark",
        "stuck_or_path_anomaly",
        "ui_panel_opened",
        "major_state_change",
        "walk_random_view",
    ):
        assert trigger in impl, f"missing screenshot trigger: {trigger}"
    assert "WalkScreenshotRng" in header and "MaybeQueueWalkViewScreenshot" in impl
    assert "bAllowMultiplePerStep" in header and "camera_rotation" in impl
    assert "walk_random_view" in _read("Scripts/playtest/visual_inspector.py")
    assert "walk_random_view" in _read("Scripts/playtest/AGENT_PROMPT.md")
    assert "ExitingAfterDeath" in header and "CheckAndTriggerDeathShutdown" in impl
    assert "session_ended.json" in impl and "player_dead" in impl and "UKismetSystemLibrary::QuitGame" in impl

    # Strict 1:1 parity between C++ handled actions and Python FIXED_PLAYER_ACTIONS
    cpp_actions = set(re.findall(r'Action == TEXT\("([^"]+)"\)', impl))
    assert cpp_actions == set(bridge_client.FIXED_PLAYER_ACTIONS), (
        f"C++ vs Python action mismatch: cpp={sorted(cpp_actions)}, py={sorted(bridge_client.FIXED_PLAYER_ACTIONS)}"
    )

    # Regression guards from self-audit and live repo adaptation (v12+)
    assert "Ev.SeqID" not in impl, "FCWWorldEvent uses EventSeqID, not SeqID"
    assert "Ev.EventSeqID" in impl
    assert "GM->GetWorldState()" not in impl, "ACWGameModeBase exposes WorldState, not GetWorldState()"
    assert "IsTickableWhenPaused" in header and "IsTickableWhenPaused" in impl
    assert "GetOrderedExecutableChoices" in impl
    assert "SkipDialogueTypewriter" in impl
    assert "ExecuteChannelOption(Index + 1)" in impl
    assert "friend class UCWLivePlaytestSubsystem;" in _read("Source/TheCovertWeb/Public/Core/CWHUD.h")
    assert "PendingScreenshots" in header and "DispatchNextPendingScreenshot" in impl
    assert "IsScreenshotRequested()" in impl
    assert 'SetStringField(TEXT("session_id"), SessionID)' in impl
    assert "FCWItemStackContainer" in impl and 'TEXT("Player_Inventory")' in impl
    assert "RemoveAll(" in impl
    assert "reconfigure" in _read("Scripts/playtest/playtest_mcp_server.py")
    assert "reconfigure" in _read("Scripts/playtest/run_live_playtest.py")
    agent_prompt = _read("Scripts/playtest/AGENT_PROMPT.md")
    assert '"buy"' in agent_prompt and '"sell"' in agent_prompt
    assert '"quest_log"' in agent_prompt and '"character_sheet"' in agent_prompt
    assert '"type":"light_attack"' in agent_prompt and "toggle_crouch" in agent_prompt
    assert "player_item" not in agent_prompt and '"kind":' not in agent_prompt
    assert "quickload" in bridge_client.FIXED_PLAYER_ACTIONS
    assert "is_pid_alive" in _read("Scripts/playtest/bridge_client.py")
    assert "get_ready_info" in _read("Scripts/playtest/playtest_cli.py")
    assert "choice_id" in impl
    assert "ActiveDocumentBody" in impl
    assert "bIsDead" in _read("Source/TheCovertWeb/Private/Core/CWHUD.cpp") or "IsDead()" in _read("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    assert "ActiveOverheadBarks.Reset();" in _read("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    assert "暴露曝光" not in _read("Source/TheCovertWeb/Private/UI/CWHUDStatusController.cpp")
    assert "Cast<ICWCombatEntityInterface>(Victim)" in _read("Source/TheCovertWeb/Private/Combat/CWCombatTraceSolver.cpp")
    assert "r.DefaultFeature.MotionBlur=False" in _read("Config/DefaultEngine.ini")

    # Activation hooks
    assert "cwliveplaytest" in impl
    assert "cw.LivePlaytest.Start" in impl
    assert "cw.LivePlaytest.Stop" in impl


def test_live_playtest_launcher_contract() -> None:
    bat_path = ROOT / "Scripts" / "launch" / "Run_BlackRiver_LivePlaytest.bat"
    assert bat_path.exists()
    raw = bat_path.read_bytes()
    assert b"\r\n" in raw
    assert raw.replace(b"\r\n", b"").find(b"\n") == -1
    content = raw.decode("utf-8")
    assert "-cwliveplaytest" in content
    assert "/Game/World/Maps/L_BlackRiverTrade" in content
    assert r'for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"' in content
    assert "exit /b" in content


def test_bridge_atomic_file_ipc_roundtrip(tmp_path: Path) -> None:
    bridge_dir = tmp_path / "LivePlaytest"
    bridge_dir.mkdir(parents=True, exist_ok=True)
    session_id = "test_session_001"
    bridge_client.atomic_write_json(
        bridge_dir / "bridge_ready.json",
        {"status": "ready", "session_id": session_id, "map": "L_BlackRiverTrade", "protocol_version": 1},
    )
    bridge_client.atomic_write_json(
        bridge_dir / "state.json",
        {
            "seq": 0,
            "session_id": session_id,
            "status": "ok",
            "text_frame": "【初始状态】河湾中转驿集",
            "structured_state": {"player": {"zone_id": "Zone_CrossroadMarket", "coins": 120}},
            "screenshots": [],
        },
    )

    bridge = bridge_client.LivePlaytestBridge(bridge_dir=bridge_dir, poll_interval=0.02)
    ready = bridge.wait_until_ready(timeout_seconds=2.0)
    assert ready["status"] == "ready"

    def fake_game_loop() -> None:
        cmd_path = bridge_dir / "command.json"
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            cmd = bridge_client.read_json_safe(cmd_path)
            if cmd and cmd.get("seq") == 1:
                bridge_client.atomic_write_json(
                    bridge_dir / "state.json",
                    {
                        "seq": 1,
                        "session_id": session_id,
                        "status": "ok",
                        "action_executed": cmd["action"],
                        "text_frame": "【局势摘要】区域: 河湾中转驿集 | 银币: 120",
                        "structured_state": {
                            "player": {"zone_id": "Zone_CrossroadMarket", "coins": 120, "hp": 100}
                        },
                        "screenshots": [],
                    },
                )
                return
            time.sleep(0.02)

    worker = threading.Thread(target=fake_game_loop, daemon=True)
    worker.start()
    result = bridge.send_action("observe", {}, timeout_seconds=3.0)
    worker.join(timeout=2.0)
    assert result["seq"] == 1
    assert result["status"] == "ok"
    assert "河湾中转驿集" in result["text_frame"]


def test_bridge_returns_immediately_on_player_death_session_end(tmp_path: Path) -> None:
    bridge_dir = tmp_path / "LivePlaytest"
    bridge_dir.mkdir(parents=True, exist_ok=True)
    session_id = "test_death_001"
    bridge_client.atomic_write_json(
        bridge_dir / "state.json",
        {
            "seq": 4,
            "session_id": session_id,
            "ok": False,
            "session_ended": True,
            "end_reason": "player_dead",
            "result_message": "【试玩结束：玩家阵亡】位于 北岸领主哨卡 (0, 2100)",
            "death_summary": {"zone_name": "北岸领主哨卡", "hp": 0, "bounty": 25},
        },
    )
    bridge_client.atomic_write_json(
        bridge_dir / "session_ended.json",
        {
            "protocol_version": 1,
            "session_id": session_id,
            "final_seq": 4,
            "end_reason": "player_dead",
            "result_message": "【试玩结束：玩家阵亡】位于 北岸领主哨卡 (0, 2100)",
            "death_summary": {"zone_name": "北岸领主哨卡", "hp": 0, "bounty": 25},
        },
    )
    bridge = bridge_client.LivePlaytestBridge(bridge_dir=bridge_dir, poll_interval=0.02)
    bridge._session_id = session_id
    res = bridge.send_action("observe", {}, timeout_seconds=1.0)
    assert res["session_ended"] is True
    assert res["end_reason"] == "player_dead"
    assert res["ok"] is False
    assert "玩家阵亡" in res["result_message"]
    assert res["death_summary"]["bounty"] == 25


def test_mock_playtest_end_to_end_and_outputs(tmp_path: Path) -> None:
    bridge_dir = tmp_path / "mock_bridge"
    parser = run_live_playtest.build_arg_parser()
    args = parser.parse_args(
        [
            "--dry-run-mock",
            "--bridge-dir",
            str(bridge_dir),
            "--max-steps",
            "10",
            "--persona",
            "explorer",
            "--vision-mode",
            "batch",
        ]
    )
    summary = run_live_playtest.run_playtest(args)
    assert summary["steps_executed"] >= 5
    assert summary["screenshots_captured"] >= 1

    run_dir = Path(summary["run_dir"])
    diary_path = run_dir / "diary.jsonl"
    issues_path = run_dir / "issues.json"
    visual_path = run_dir / "visual_audit_report.json"
    report_path = run_dir / "playtest_report.md"

    for artifact in (diary_path, issues_path, visual_path, report_path):
        assert artifact.exists(), f"missing output artifact: {artifact.name}"

    diary_rows = [json.loads(line) for line in diary_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    assert len(diary_rows) == summary["steps_executed"]
    assert all("step" in row and "action" in row for row in diary_rows)

    visual_data = json.loads(visual_path.read_text(encoding="utf-8"))
    assert visual_data["total_captured"] >= 1

    report_md = report_path.read_text(encoding="utf-8")
    assert "黑河" in report_md or "试玩" in report_md


def test_anomaly_detector_flags_p0_p1_issues() -> None:
    prev_state = {
        "seq": 1,
        "structured_state": {
            "player": {"zone_id": "Zone_CrossroadMarket", "coins": 120, "hp": 100, "location": [0.0, 0.0, 100.0]},
        },
    }
    curr_state = {
        "seq": 2,
        "stuck_detected": True,
        "stuck_reason": "NavMesh 寻路受阻",
        "structured_state": {
            "player": {"zone_id": "Zone_CrossroadMarket", "coins": -15, "hp": 100, "location": [0.0, 0.0, -520.0]},
            "dialogue": {"line": "去找 NPC_Olin 拿 Item_Pass_01 吧", "choices": []},
            "notifications": [],
        },
    }
    issues = run_live_playtest.detect_runtime_anomalies(prev_state, curr_state)
    categories = {item.get("category") for item in issues}
    severities = {item.get("severity") for item in issues}
    assert "P0" in severities and "P1" in severities
    assert categories == {"navigation", "level_design", "gameplay_logic", "economy"}
    assert len(issues) == 4


def test_visual_inspector_json_extraction_and_offline_batch(tmp_path: Path) -> None:
    img = tmp_path / "shot_01.png"
    img.write_bytes(b"\x89PNG\r\n\x1a\n")
    item = visual_inspector.build_inspection_item(
        {
            "step_seq": 1,
            "path": str(img),
            "trigger": "zone_or_landmark",
            "reason": "进入河湾中转驿集",
            "zone_id": "Zone_CrossroadMarket",
            "active_ui": "None",
        },
        text_frame="当前区域: 河湾中转驿集",
    )
    assert item["trigger"] == "zone_or_landmark"
    assert item["path"] == str(img)

    parsed = visual_inspector._extract_json_object(
        '```json\n{"has_major_issue": true, "findings": [{"severity": "P1", "category": "地编穿模", "summary": "木箱悬空"}]}\n```'
    )
    assert parsed["has_major_issue"] is True
    assert parsed["findings"][0]["severity"] == "P1"

    # Without API key, batch inspection should cleanly produce queued_offline
    batch_res = visual_inspector.inspect_batch([item], endpoint="", model="", api_key="")
    assert batch_res["total_captured"] == 1
    assert batch_res["mode"] == "queued_offline"


def test_mcp_server_stdio_protocol_mock(tmp_path: Path) -> None:
    bridge_dir = tmp_path / "mcp_bridge"
    proc = subprocess.Popen(
        [sys.executable, str(SCRIPTS_PLAYTEST / "playtest_mcp_server.py"), "--mock", "--bridge-dir", str(bridge_dir)],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
    )
    assert proc.stdin is not None and proc.stdout is not None
    try:
        requests = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2024-11-05"}},
            {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
            {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "cw_playtest_observe", "arguments": {}}},
            {
                "jsonrpc": "2.0",
                "id": 4,
                "method": "tools/call",
                "params": {
                    "name": "cw_playtest_act",
                    "arguments": {"action": "open_ui", "args": {"panel": "Inventory"}},
                },
            },
            {
                "jsonrpc": "2.0",
                "id": 5,
                "method": "tools/call",
                "params": {"name": "cw_playtest_screenshots", "arguments": {}},
            },
            {
                "jsonrpc": "2.0",
                "id": 6,
                "method": "tools/call",
                "params": {
                    "name": "cw_playtest_record_issue",
                    "arguments": {
                        "severity": "P1",
                        "category": "ui_layout",
                        "title": "背包弹窗文字略微截断",
                        "detail": "1280x720 分辨率下底部按钮贴边",
                    },
                },
            },
        ]
        for req in requests:
            proc.stdin.write(json.dumps(req, ensure_ascii=False) + "\n")
            proc.stdin.flush()

        responses = []
        for _ in requests:
            line = proc.stdout.readline()
            assert line, "MCP server closed stdout unexpectedly"
            responses.append(json.loads(line))

        assert responses[0]["id"] == 1
        assert "serverInfo" in responses[0]["result"]
        tool_names = {t["name"] for t in responses[1]["result"]["tools"]}
        assert tool_names == {
            "cw_playtest_status",
            "cw_playtest_observe",
            "cw_playtest_act",
            "cw_playtest_screenshots",
            "cw_playtest_record_issue",
        }
        for idx in (2, 3, 4, 5):
            assert responses[idx]["result"]["isError"] is False, f"tool call {idx} failed: {responses[idx]}"
    finally:
        proc.stdin.close()
        proc.terminate()
        proc.wait(timeout=5)


def test_playtest_cli_mock_zero_config(tmp_path: Path) -> None:
    bridge_dir = tmp_path / "cli_bridge"
    cli = str(SCRIPTS_PLAYTEST / "playtest_cli.py")
    bat = _read("Scripts/launch/Run_BlackRiver_LivePlaytest.bat")
    assert "CW_LLM_API_KEY" in bat and "playtest_cli.py" in bat, "LivePlaytest launcher preserves game LLM key check and advertises zero-config CLI"
    assert (SCRIPTS_PLAYTEST / "AGENT_PROMPT.md").exists()

    for argv in (
        [sys.executable, cli, "--mock", "--bridge-dir", str(bridge_dir), "observe"],
        [sys.executable, cli, "--mock", "--bridge-dir", str(bridge_dir), "act", "open_ui", '{"panel":"Inventory"}', "--text-only"],
        [sys.executable, cli, "--mock", "--bridge-dir", str(bridge_dir), "act", "open_ui", '{"panel":"quest_log"}', "--text-only"],
        [sys.executable, cli, "--mock", "--bridge-dir", str(bridge_dir), "act", "open_ui", '{"panel":"character_sheet"}', "--text-only"],
        [sys.executable, cli, "--mock", "--bridge-dir", str(bridge_dir), "screenshots"],
        [sys.executable, cli, "--mock", "--bridge-dir", str(bridge_dir), "record-issue", "--severity", "P1", "--title", "测试记录"],
    ):
        proc = subprocess.run(argv, capture_output=True, text=True, encoding="utf-8", check=True)
        payload = json.loads(proc.stdout)
        assert isinstance(payload, dict)
