"""Contract tests for TheCovertWeb v2 Phase 4 (Legacy Retirement, Cleanup & Final Docs Sync)."""

from __future__ import annotations

import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def test_retired_legacy_v1_files_are_deleted() -> None:
    deleted_files = (
        "Source/TheCovertWeb/Public/AI/CWQuestArbiterService.h",
        "Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp",
        "Source/TheCovertWeb/Private/Interaction/CWActionValidatorQuest.cpp",
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceRipple.cpp",
    )
    for rel in deleted_files:
        assert not (ROOT / rel).exists(), f"Retired legacy file must be deleted: {rel}"


def test_phase4_cleanup_tails_resolved() -> None:
    settings_h = (ROOT / "Source/TheCovertWeb/Public/Core/CWProjectSettings.h").read_text(encoding="utf-8")
    assert "NPCVisualProfileRegistry" not in settings_h
    assert "NPCVisualProfile;" in settings_h

    probe_cpp = (ROOT / "Source/TheCovertWebDev/Private/Core/Scene/CWVisualProbeSubsystem.cpp").read_text(encoding="utf-8")
    assert "FInputKeyParams(" not in probe_cpp
    assert "FInputKeyEventArgs::CreateSimulated(" in probe_cpp

    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    assert "QuestArbiterRoleBrief" not in (pack.get("LLMSystemPrompts") or {})


def test_phase4_active_docs_synced_to_v2() -> None:
    readme = (ROOT / "README.md").read_text(encoding="utf-8")
    assert "phase1_foundation" in readme
    assert "phase2_dialogue_v2" in readme
    assert "phase3_quests_v3" in readme
    assert "current v1 C++ baseline" not in readme

    fw = (ROOT / "docs/FRAMEWORK_DESIGN.md").read_text(encoding="utf-8")
    assert "Phase 4：旧框架彻底退场与文档收口（已完成）" in fw

    interview = (ROOT / "INTERVIEW_GUIDE.md").read_text(encoding="utf-8")
    assert "v2" in interview
    assert "双通道" in interview
    assert "四抽屉" in interview


def test_mandatory_llm_pregame_key_gate_locked() -> None:
    gm_h = (ROOT / "Source/TheCovertWeb/Public/Core/CWGameModeBase.h").read_text(encoding="utf-8")
    gm_cpp = (ROOT / "Source/TheCovertWeb/Private/Core/CWGameModeBase.cpp").read_text(encoding="utf-8")
    assert "EvaluatePreGameLLMKeyGate(" in gm_h
    assert "EvaluatePreGameLLMKeyGate(" in gm_cpp
    assert "FMessageDialog::Open(" in gm_cpp
    assert "aiworld_llm.json" in gm_cpp

    transport = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWLLMTransportClient.cpp").read_text(encoding="utf-8")
    assert "IsPlaceholderOrBlankApiKey(" in transport
    assert "sk-your-key-here" in transport

    launcher = (ROOT / "Run_BlackRiver_Trade.bat").read_text(encoding="utf-8")
    assert "aiworld_llm.json" in launcher
    assert "CW_LLM_API_KEY" in launcher
    assert "sk-your-key-here" in launcher
    assert "DeterministicUtility" not in launcher

