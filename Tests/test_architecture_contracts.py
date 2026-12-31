"""Architectural regression contracts for P0/P1/P2 decoupling refactors.

Locks in permanent invariants so future development cannot re-introduce:
- P0-A: ACWHUD god-class `friend class` proliferation or legacy Private/Core/HUD/*Overlay files
- P0-B: UCWHUDRootWidget programmatic fallback widget tree or 20-arg RefreshFromHUD polling
- P1-A: CWDialogueSessionInternal.h header dumping ground (inline business functions)
- P1-B: Dev/Probe/Benchmark files leaking into Runtime module TheCovertWeb or Shipping builds
- P2:   Monolithic procedural functions in CWSaveSerializer, CWWorldStateSerializer, CWNPCStrategyService
"""

from __future__ import annotations

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RUNTIME_SRC = ROOT / "Source" / "TheCovertWeb"
DEV_SRC = ROOT / "Source" / "TheCovertWebDev"


def _strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    return text


def _read_code(rel: str) -> str:
    return _strip_comments((ROOT / rel).read_text(encoding="utf-8"))


def _function_block(code: str, signature_prefix: str) -> str:
    idx = code.find(signature_prefix)
    assert idx != -1, f"Missing function signature: {signature_prefix}"
    brace_start = code.find("{", idx)
    assert brace_start != -1, f"Missing opening brace for: {signature_prefix}"
    depth = 0
    pos = brace_start
    while pos < len(code):
        ch = code[pos]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return code[idx : pos + 1]
        pos += 1
    raise AssertionError(f"Unbalanced braces in {signature_prefix}")


def _function_line_span(code: str, signature_prefix: str) -> int:
    return len(_function_block(code, signature_prefix).splitlines())


def test_p0a_hud_god_class_decoupled() -> None:
    hud_h = _read_code("Source/TheCovertWeb/Public/Core/CWHUD.h")
    assert "friend class" not in hud_h, "CWHUD.h must have zero friend class declarations"
    assert len(hud_h.splitlines()) <= 820, f"CWHUD.h grew unexpectedly ({len(hud_h.splitlines())} lines)"
    assert re.search(r"\bint32\s+InventoryCategoryFilter\b", hud_h)
    assert re.search(r"\bint32\s+SelectedInventorySlotIndex\b", hud_h)
    inline_getters = re.findall(r"\b(\w+)\s*\(\)\s*const\s*\{", hud_h)
    assert len(inline_getters) == len(set(inline_getters)), "CWHUD.h must not duplicate zero-arg const getters"

    legacy_hud_private = RUNTIME_SRC / "Private" / "Core" / "HUD"
    legacy_hud_public = RUNTIME_SRC / "Public" / "Core" / "HUD"
    assert not legacy_hud_private.exists(), "Private/Core/HUD legacy overlay directory must stay deleted"
    assert not legacy_hud_public.exists(), "Public/Core/HUD legacy overlay directory must stay deleted"

    # Interaction services & UIManager modals must exist as the clean homes
    for path in (
        "Source/TheCovertWeb/Public/Interaction/CWDialogueInteractionService.h",
        "Source/TheCovertWeb/Private/Interaction/CWDialogueInteractionService.cpp",
        "Source/TheCovertWeb/Public/Interaction/CWLootingInteractionService.h",
        "Source/TheCovertWeb/Private/Interaction/CWLootingInteractionService.cpp",
        "Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem_Modals.cpp",
    ):
        assert (ROOT / path).is_file(), f"Missing extracted service/modal file: {path}"


def test_p0b_hud_root_widget_pure_wbp_and_dirty_sync() -> None:
    root_h = _read_code("Source/TheCovertWeb/Public/UI/CWHUDRootWidget.h")
    root_cpp = _read_code("Source/TheCovertWeb/Private/UI/CWHUDRootWidget.cpp")
    overlays_cpp = _read_code("Source/TheCovertWeb/Private/UI/CWHUDRootWidget_HudOverlays.cpp")
    ui_mgr_h = _read_code("Source/TheCovertWeb/Public/UI/CWUIManagerSubsystem.h")
    ui_mgr_cpp = _read_code("Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem.cpp")

    assert not (RUNTIME_SRC / "Private" / "UI" / "CWHUDRootWidget_CombatStatus.cpp").exists()

    for banned in ("EnsureProgrammaticWidgetTree", "RefreshFromHUD", "bProgrammaticTreeBuilt"):
        for name, content in (
            ("CWHUDRootWidget.h", root_h),
            ("CWHUDRootWidget.cpp", root_cpp),
            ("CWHUDRootWidget_HudOverlays.cpp", overlays_cpp),
            ("CWUIManagerSubsystem.cpp", ui_mgr_cpp),
        ):
            assert banned not in content, f"{name} must not re-introduce {banned}"

    assert "EnsureDesignerWidgetTree" in root_h and "EnsureDesignerWidgetTree" in root_cpp
    assert "SyncFromUIManager(" in root_h and "SyncFromUIManager(" in overlays_cpp
    assert "enum class ECWUIDirtyFlags" in ui_mgr_h
    assert "FCWUIModalVisibilityState" in ui_mgr_h
    assert "MarkDirty(" in ui_mgr_h and "PendingDirtyFlags" in ui_mgr_cpp
    assert len(root_h.splitlines()) <= 400, f"CWHUDRootWidget.h regrew ({len(root_h.splitlines())} lines)"
    assert len(root_cpp.splitlines()) <= 380, f"CWHUDRootWidget.cpp regrew ({len(root_cpp.splitlines())} lines)"


def test_p1a_dialogue_session_internal_header_hygiene() -> None:
    hdr_path = RUNTIME_SRC / "Private" / "Dialogue" / "CWDialogueSessionInternal.h"
    cpp_path = RUNTIME_SRC / "Private" / "Dialogue" / "CWDialogueSessionInternal.cpp"
    assert hdr_path.is_file() and cpp_path.is_file()

    hdr_code = _strip_comments(hdr_path.read_text(encoding="utf-8"))
    assert len(hdr_path.read_text(encoding="utf-8").splitlines()) <= 250
    assert not re.search(r"\binline\s+", hdr_code), "CWDialogueSessionInternal.h must not define inline business functions"
    assert "namespace CWDialogueHelper" in hdr_code
    assert '#include "Dialogue/CWDialogueHandoffHelper.h"' in hdr_code
    assert "struct FCWItemHandoffInfo;" not in hdr_code.split("namespace CWDialogueHelper")[0]
    assert "namespace CWDialogueHelper" in _strip_comments(cpp_path.read_text(encoding="utf-8"))


def test_p1b_dev_module_isolation_and_shipping_exclusion() -> None:
    assert (DEV_SRC / "TheCovertWebDev.Build.cs").is_file()
    assert (DEV_SRC / "Public" / "TheCovertWebDevModule.h").is_file()
    assert (DEV_SRC / "Private" / "TheCovertWebDevModule.cpp").is_file()
    assert (DEV_SRC / "Public" / "Core" / "CWBenchmarkRunner.h").is_file()
    assert (DEV_SRC / "Public" / "Core" / "CWLivePlaytestSubsystem.h").is_file()
    assert (DEV_SRC / "Public" / "Core" / "Scene" / "CWVisualProbeSubsystem.h").is_file()
    assert (DEV_SRC / "Public" / "UI" / "CWUIProbeSubsystem.h").is_file()

    # Zero Dev/Probe/Benchmark files or reverse references in Runtime module
    for p in RUNTIME_SRC.rglob("*"):
        if not p.is_file():
            continue
        rel = p.relative_to(RUNTIME_SRC).as_posix()
        for forbidden_name in (
            "Benchmark",
            "CWLivePlaytestSubsystem",
            "CWVisualProbeSubsystem",
            "Stage2Probe",
            "Stage3Probe",
            "PanelProbes",
        ):
            assert forbidden_name not in rel, f"Dev artifact leaked into Runtime: {rel}"
        if p.suffix in (".h", ".cpp", ".cs"):
            code = _strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
            assert "TheCovertWebDev" not in code, f"Runtime file {rel} must not reference TheCovertWebDev"
            assert "THECOVERTWEBDEV_API" not in code, f"Runtime file {rel} must not reference THECOVERTWEBDEV_API"

    # Shipping exclusion in .uproject and Target.cs
    uproject = json.loads((ROOT / "TheCovertWeb.uproject").read_text(encoding="utf-8"))
    dev_mods = [m for m in uproject["Modules"] if m["Name"] == "TheCovertWebDev"]
    assert len(dev_mods) == 1, "TheCovertWeb.uproject must declare TheCovertWebDev module"
    assert "Shipping" in dev_mods[0].get("TargetConfigurationDenyList", []), (
        "TheCovertWebDev must deny Shipping in TheCovertWeb.uproject"
    )

    for target_file in ("Source/TheCovertWeb.Target.cs", "Source/TheCovertWebEditor.Target.cs"):
        t = _read_code(target_file)
        assert "TheCovertWebDev" in t and "UnrealTargetConfiguration.Shipping" in t, (
            f"{target_file} must conditionally register TheCovertWebDev only for non-Shipping"
        )

    # Defense-in-depth: every CWBenchmark*Suite.cpp wrapped in #if !UE_BUILD_SHIPPING
    suite_files = sorted((DEV_SRC / "Private" / "Core" / "Benchmark").glob("CWBenchmark*Suite.cpp"))
    assert len(suite_files) >= 16, f"Expected >= 16 benchmark suite files, found {len(suite_files)}"
    for sf in suite_files:
        txt = sf.read_text(encoding="utf-8")
        assert "#if !UE_BUILD_SHIPPING" in txt, f"{sf.name} missing #if !UE_BUILD_SHIPPING guard"


def test_p2_giant_procedural_functions_decomposed() -> None:
    save_cpp = _read_code("Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp")
    load_span = _function_line_span(save_cpp, "bool UCWSaveSerializer::LoadGame(")
    assert load_span <= 100, f"UCWSaveSerializer::LoadGame regrew to {load_span} lines (limit 100)"
    for helper in (
        "LoadAndValidateSaveRootJson(",
        "RestoreWorldSimulationState(",
        "RestorePlayerState(",
        "RestoreNPCStates(",
        "RestoreWorldItemsState(",
        "RestoreBarricadesAndInteractables(",
    ):
        assert helper in save_cpp, f"Missing decomposed LoadGame helper: {helper}"

    ws_cpp = _read_code("Source/TheCovertWeb/Private/Simulation/CWWorldStateSerializer.cpp")
    import_span = _function_line_span(ws_cpp, "bool UCWWorldStateSerializer::ImportDeltaSave(")
    assert import_span <= 80, f"UCWWorldStateSerializer::ImportDeltaSave regrew to {import_span} lines (limit 80)"
    for helper in (
        "ParseCoreLedgersFromJson(",
        "ParseBeliefsAndFactionsFromJson(",
        "ParseQuestsAndMemoryFromJson(",
        "ParseV2KnowledgeAndWitnessesFromJson(",
        "CommitStagedImport(",
    ):
        assert helper in ws_cpp, f"Missing decomposed ImportDeltaSave helper: {helper}"

    strat_cpp = _read_code("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    event_span = _function_line_span(strat_cpp, "void UCWNPCStrategyService::HandleWorldEventEmitted(")
    assert event_span <= 100, f"UCWNPCStrategyService::HandleWorldEventEmitted regrew to {event_span} lines (limit 100)"
    for helper in (
        "HandleQuestMutatedCausalEvent(",
        "HandleFactionOrItemDestroyedCausalEvent(",
        "HandleCombatDeathCausalEvent(",
        "HandleGateZoneOrRelationCausalEvent(",
        "DispatchEventWitnessReplan(",
    ):
        assert helper in strat_cpp, f"Missing decomposed HandleWorldEventEmitted helper: {helper}"

    # Decomposed helpers must thread state explicitly rather than referencing former locals.
    save_h = _read_code("Source/TheCovertWeb/Public/Core/CWSaveSerializer.h")
    assert re.search(r"UCLASS\([^)]*\)\s*class\s+THECOVERTWEB_API\s+UCWSaveSerializer\b", save_h)
    validate_body = _function_block(save_cpp, "bool UCWSaveSerializer::LoadAndValidateSaveRootJson(")
    assert "OutRootObj = OutRootObject;" in validate_body and "GM->" not in validate_body
    for sig in (
        "bool UCWSaveSerializer::RestoreWorldSimulationState(",
        "void UCWSaveSerializer::RestorePlayerState(",
        "void UCWSaveSerializer::RestoreNPCStates(",
        "void UCWSaveSerializer::RestoreWorldItemsState(",
        "void UCWSaveSerializer::RestoreBarricadesAndInteractables(",
    ):
        body = _function_block(save_cpp, sig)
        assert "const TSharedPtr<FJsonObject>* PayloadObj = nullptr;" in body, sig
        assert "RootObj->TryGetObjectField(TEXT(\"Payload\"), PayloadObj)" in body, sig
    assert "RootObject" not in _function_block(save_cpp, "bool UCWSaveSerializer::LoadGame(")

    assert "FCWPlayerKnowledgeSlice TempPlayerKnowledge;" in ws_cpp
    for stale_flag in (
        "bHasContainers", "bHasBounty", "bHasDeltas", "bHasDead", "bHasFacts",
        "bHasHealth", "bHasTruth", "bHasRelations", "bHasIsolatedBeliefs",
        "bHasFactionLedger", "bHasZones", "bHasEntityFlags", "bHasSkillChecks",
        "bHasQuests", "bHasMemoryBanks",
    ):
        assert stale_flag not in ws_cpp, f"Stale pre-staging local flag: {stale_flag}"

    event_body = _function_block(strat_cpp, "void UCWNPCStrategyService::HandleWorldEventEmitted(")
    assert "Act.Faction.RelationChanged" in event_body and "DispositionChanged" not in event_body
    assert "if (!bSkipWitnessReplan)" in event_body
    dispatch_body = _function_block(strat_cpp, "void UCWNPCStrategyService::DispatchEventWitnessReplan(")
    assert "FVector EventLocation = FVector::ZeroVector;" in dispatch_body
