from __future__ import annotations

import json
import re
from pathlib import Path
from urllib.parse import unquote

import pytest


ROOT = Path(__file__).resolve().parents[1]
HAS_ACTIVE_TEXT = (ROOT / "README.md").exists() and (ROOT / "docs").exists()
requires_active_text = pytest.mark.skipif(
    not HAS_ACTIVE_TEXT,
    reason="minimal instruction-only condition intentionally omits repository prose",
)
ACTIVE_DOCS = [
    path
    for path in (
        ROOT / "README.md",
        *sorted((ROOT / "docs").rglob("*.md")),
    )
    if "Z_历史归档" not in path.parts
]


def text(path: Path) -> str:
    return path.read_text(encoding="utf-8")


@requires_active_text
def test_engine_association_matches_docs() -> None:
    project = json.loads(text(ROOT / "TheCovertWeb.uproject"))
    assert project["EngineAssociation"] == "5.9"
    for path in ACTIVE_DOCS:
        assert "UE 5.6" not in text(path), path
        assert "Unreal Engine 5.6" not in text(path), path


@requires_active_text
def test_no_stale_agent_tool_instruction() -> None:
    for path in ACTIVE_DOCS:
        assert "`read_file`" not in text(path), path


@requires_active_text
def test_no_removed_dialogue_dsl_in_active_docs() -> None:
    historical_markers = ("删除", "历史", "废弃", "不得", "不再", "清零", "已转", "清除")
    for path in ACTIVE_DOCS:
        content = text(path)
        for line in content.splitlines():
            if ".dialogue" in line:
                assert any(marker in line for marker in historical_markers), f"{path}: {line}"


@requires_active_text
def test_no_deleted_cpp_links_in_active_docs() -> None:
    pattern = re.compile(r"\[[^\]]*\]\(([^)#]+\.(?:h|cpp))(?:#[^)]*)?\)")
    failures: list[str] = []
    for path in ACTIVE_DOCS:
        for target in pattern.findall(text(path)):
            candidate = (path.parent / unquote(target)).resolve()
            if not candidate.exists():
                failures.append(f"{path.relative_to(ROOT)} -> {target}")
    assert failures == []


@requires_active_text
def test_active_markdown_has_no_bom() -> None:
    for path in ACTIVE_DOCS:
        assert not path.read_bytes().startswith(b"\xef\xbb\xbf"), path


@requires_active_text
def test_internal_markdown_links_exist() -> None:
    pattern = re.compile(r"\[[^\]]*\]\(([^)#]+)(?:#[^)]*)?\)")
    failures: list[str] = []
    for path in ACTIVE_DOCS:
        for target in pattern.findall(text(path)):
            if "://" in target or target.startswith("mailto:"):
                continue
            candidate = (path.parent / unquote(target)).resolve()
            if not candidate.exists():
                failures.append(f"{path.relative_to(ROOT)} -> {target}")
    assert failures == []


def test_resolve_engine_root_uses_59_registry() -> None:
    content = text(ROOT / "Scripts" / "ResolveEngineRoot.bat")
    assert "Unreal Engine\\5.9" in content
    assert "Unreal Engine\\5.6" not in content


def test_device_isolation_and_batch_helper_policies() -> None:
    for relative in ("Scripts/ResolveEngineRoot.bat", "Scripts/RepairLink.bat"):
        path = ROOT / relative
        raw = path.read_bytes()
        assert b"\r\n" in raw, relative
        assert raw.replace(b"\r\n", b"").find(b"\n") == -1, relative
        text(path)

    resolve_text = text(ROOT / "Scripts" / "ResolveEngineRoot.bat")
    assert "Config\\device.local.json" in resolve_text
    assert "Build.version" in resolve_text
    assert "EngineAssociation" in resolve_text
    assert "tokens=2 delims=:" not in resolve_text
    assert "CFG_ROOT=%CFG_ROOT: =%" not in resolve_text
    assert resolve_text.index("D:\\UnrealEngine\\UE_5.9") < resolve_text.index(
        "F:\\UnrealEngine\\UE_5.9"
    )

    repair_text = text(ROOT / "Scripts" / "RepairLink.bat")
    assert "8.0.300" not in repair_text
    assert "ThirdParty\\DotNet\\*" in repair_text
    assert "ToolchainRoot" in repair_text

    example_path = ROOT / "Config" / "device.local.json.example"
    assert example_path.exists()
    example_data = json.loads(text(example_path))
    assert "UE_ENGINE_ROOT" in example_data
    assert "Config/device.local.json" in text(ROOT / ".gitignore").splitlines()

    blackriver_bat = text(ROOT / "Run_BlackRiver_Trade.bat")
    assert blackriver_bat.count("if errorlevel 1 (") >= 2


def test_target_template_matches_59() -> None:
    template = json.loads(text(ROOT / "Scripts" / "TheCovertWebEditor.target.template.json"))
    assert template["Version"]["MajorVersion"] == 5
    assert template["Version"]["MinorVersion"] == 9
    assert template["Version"]["BranchName"] == "++UE5+Release-5.9"


def test_root_run_scripts_are_crlf_and_do_not_pause_unconditionally() -> None:
    root_runs = sorted(path.name for path in ROOT.glob("Run_*.bat"))
    assert root_runs == ["Run_BlackRiver_Trade.bat"], root_runs
    launch_runs = sorted((ROOT / "Scripts" / "launch").glob("Run_*.bat"))
    assert len(launch_runs) >= 1, "expected secondary launchers under Scripts/launch/"
    for path in [ROOT / "Run_BlackRiver_Trade.bat", *launch_runs]:
        raw = path.read_bytes()
        assert b"\r\n" in raw, path
        assert raw.replace(b"\r\n", b"").find(b"\n") == -1, path
        content = text(path)
        for match in re.finditer(r"(?m)^.*\bpause\b.*$", content):
            window = content[max(0, match.start() - 120) : match.end()]
            assert 'if "%~1"=="-pause"' in window, f"{path}: unguarded pause"
        assert "exit /b" in content, path
    for path in launch_runs:
        content = text(path)
        assert r'for %%I in ("%~dp0..\..") do set "REPO_ROOT=%%~fI\"' in content, path
        assert "%~dp0TheCovertWeb.uproject" not in content, path
        assert "%~dp0Scripts\\" not in content, path


def test_mcp_config_project_path_exists() -> None:
    for relative in (".agents/mcp_config.json", ".trae/mcp.json"):
        path = ROOT / relative
        if not path.exists():
            continue
        data = json.loads(text(path))
        project = data["mcpServers"]["unreal-engine"]["env"]["UE_PROJECT_PATH"]
        assert "$" not in project, f"{relative}: project path must be literal"
        assert Path(project).resolve() == ROOT, f"{relative}: {project}"


def test_root_agent_file_is_minimal_and_has_no_code_duplication() -> None:
    path = ROOT / "AGENTS.md"
    assert path.exists(), "root AGENTS.md is required for condition C"
    content = text(path)
    assert len(content.encode("utf-8")) <= 1000
    assert "UE 5." not in content
    assert "ECWPredicateOp" not in content
    assert "Content/ContentPacks" not in content


def test_shared_branch_policy_forbids_ai_side_branches() -> None:
    agents = text(ROOT / "AGENTS.md")
    gemini = text(ROOT / "GEMINI.md")
    sync_workflow = text(ROOT / ".github" / "workflows" / "sync-tgit.yml")
    assert "do not create `ai/*` side branches" in agents
    assert "`master`" in agents
    assert "AI 改动走 `ai/*`" not in gemini
    assert "不再新建 `ai/*`" in gemini
    for stale_branch in ('"ai/**"', '"gemini/**"', '"antigravity/**"', "refs/remotes/origin/ai/"):
        assert stale_branch not in sync_workflow, stale_branch


@requires_active_text
def test_active_tree_has_only_executable_contract_pointers() -> None:
    engineering = sorted(
        path.relative_to(ROOT).as_posix()
        for path in (ROOT / "docs" / "B_工程规约").rglob("*.md")
    )
    assert engineering == []
    assert sorted(path.relative_to(ROOT).as_posix() for path in ACTIVE_DOCS) == [
        "README.md",
        "docs/ABLATION_PREREGISTRATION.md",
        "docs/AGENT_CONTEXT_AUDIT.md",
        "docs/BLACKBOX_SIM_TEST_GUIDE.md",
        "docs/FRAMEWORK_DESIGN.md",
        "docs/LEVEL_DRESSING_FIX_LIST.md",
        "docs/PROJECT_GOALS.md",
        "docs/TODO.md",
    ]


def test_removed_markdown_archive_matches_manifest() -> None:
    import csv
    import hashlib

    manifest = ROOT / "docs" / "agent_context_removed_files.csv"
    with manifest.open(encoding="utf-8-sig", newline="") as handle:
        rows = list(csv.DictReader(handle))
    assert len(rows) == 41
    exact = 0
    snapshots = 0
    for row in rows:
        path = ROOT / row["Path"]
        assert path.exists(), row["Path"]
        data = path.read_bytes()
        assert len(data) == int(row["ArchiveBytes"]), row["Path"]
        assert (
            hashlib.sha256(data).hexdigest().upper() == row["ArchiveSha256"]
        ), row["Path"]
        if row["ArchiveStatus"] == "exact_original":
            assert len(data) == int(row["InventoryBytes"]), row["Path"]
            assert (
                hashlib.sha256(data).hexdigest().upper()
                == row["InventorySha256"]
            ), row["Path"]
            exact += 1
        else:
            assert row["ArchiveStatus"] == "git_history_snapshot", row["Path"]
            snapshots += 1
    assert exact == 29
    assert snapshots == 12


def test_blackriver_benchmark_and_probe_contracts() -> None:
    bench = text(ROOT / "Scripts" / "launch" / "Run_BlackRiver_Benchmark.bat")
    assert "-aiwbench" in bench
    assert "-aiwscenario=blackriver_trade" in bench
    assert "Regression_Summary_BlackRiver.json" in bench

    runner = text(ROOT / "Source" / "TheCovertWebDev" / "Private" / "Core" / "CWBenchmarkRunner.cpp")
    assert 'TEXT("blackriver_trade")' in runner
    assert "Regression_Summary_BlackRiver.json" in runner

    suite = text(
        ROOT / "Source" / "TheCovertWebDev" / "Private" / "Core" / "Benchmark" / "CWBenchmarkBlackRiverSuite.cpp"
    )
    assert suite.count("OutReport.RunCase(") == 8
    assert "Truth.Herbs.Destroyed" in suite
    assert "BR-07_Q2_TotalDestructionFail" in suite

    probe = text(
        ROOT / "Source" / "TheCovertWebDev" / "Private" / "Core" / "Scene" / "CWVisualProbeSubsystem.cpp"
    )
    assert "RequestScreenshot(Label, bShowUI, false)" in probe
    for suffix in (
        "08_Dialogue_UI",
        "09_Inventory_UI",
        "10_CharacterSheet_UI",
        "11_QuestLog_UI",
        "12_Map_UI",
        "13_PauseMenu_UI",
    ):
        assert f'Snapshot(TEXT("{suffix}"), true)' in probe
    assert "Probe_BlackRiver_Summary.json" in probe
    assert "FallenNPCs" in probe
