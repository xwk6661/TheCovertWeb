"""Regression contracts for Round 4-6 playtest fixes (master blueprint)."""

from __future__ import annotations

import csv
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PACK_PATH = ROOT / "Content" / "Data" / "ContentPacks" / "BlackRiverTrade.json"


def _read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8")


def _load_pack() -> dict:
    return json.loads(_read("Content/Data/ContentPacks/BlackRiverTrade.json"))


def test_save_header_validation_and_quickload_fallback() -> None:
    bench_cpp = _read("Source/TheCovertWebDev/Private/Core/Benchmark/CWBenchmarkNarrativeSuite.cpp")
    assert 'TEXT("SaveGames/Benchmark_P1_Save.json")' not in bench_cpp
    assert "CleanupBenchSave" in bench_cpp

    save_mgr = _read("Source/TheCovertWeb/Private/Core/CWSaveManager.cpp")
    assert "IsSlotCompatibleWithCurrentWorld" in save_mgr
    assert "OutMeta.bIsCorrupted = true;" in save_mgr
    assert 'TEXT("Checksum")' in save_mgr
    assert 'TEXT("Payload")' in save_mgr
    assert 'QuickPath + TEXT(".bak")' in save_mgr


def test_startup_autosave_death_menu_and_dead_guards() -> None:
    gm_cpp = _read("Source/TheCovertWeb/Private/Core/CWGameModeBase.cpp")
    assert "bSkipInitialAutoSave" in gm_cpp
    assert "TriggerAutoSave(" in gm_cpp

    setup_cpp = _read("Source/TheCovertWeb/Private/Core/Scene/CWSceneSetupSubsystem.cpp")
    assert "TriggerAutoSave(" not in setup_cpp

    ser_cpp = _read("Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp")
    assert "PlayerChar->IsDead()" in ser_cpp
    assert ser_cpp.count("保存被拒绝：玩家处于阵亡状态") == 1

    pause_vm = _read("Source/TheCovertWeb/Public/UI/CWPauseMenuViewModel.h")
    assert "RestartLevel" in pause_vm
    assert "bPlayerDead" in pause_vm

    pause_ctrl = _read("Source/TheCovertWeb/Private/UI/CWPauseMenuController.cpp")
    assert "if (HUD->bDeathScreenMode) { return; }" in pause_ctrl
    assert "if (SaveManager->QuickLoad())" in pause_ctrl

    dbg_cpp = _read("Source/TheCovertWeb/Private/Character/CWCharacterDebugLibrary.cpp")
    assert "DeathScreenTimerHandle" in dbg_cpp
    assert "OpenDeathMenu()" in dbg_cpp

    action_cpp = _read("Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp")
    assert "当前状态无法通过该药剂恢复生命值" in action_cpp

    inv_cpp = _read("Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem_Modals.cpp")
    assert "IsOverlayPlayerDead" in inv_cpp
    assert "UseInventoryItemWithResult" in inv_cpp
    assert "HUD->bIsDialogueActive || HUD->bIsCharacterSheetActive" in inv_cpp

    hud_cpp = _read("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    assert hud_cpp.count("PlayerChar->IsDead()") >= 2

    interact_cpp = _read("Source/TheCovertWeb/Private/Interaction/CWInteractionComponent.cpp")
    assert "OwnerChar->IsDead()" in interact_cpp
    assert "GetMaxInteractDistanceCm()" in interact_cpp

    status_cpp = _read("Source/TheCovertWeb/Private/UI/CWHUDStatusController.cpp")
    assert "PlayerChar->IsDead()" in status_cpp


def test_checkpoint_zone_clearance_and_evidence_bonus_dc() -> None:
    pack = _load_pack()
    npcs = {n["NPCID"]: n for n in pack["NPCs"]}
    props = {p["PropID"]: p for p in pack["Props"]}

    vance = npcs["NPC_CaptainVance"]
    tr = vance["TerritoryRule"]
    zc = tr["ZoneCenter"]
    zr = tr["ZoneRadius"]
    outer = zr + 220.0
    desk = props["Desk_TaxOffice"]["Location"]

    assert math.hypot(vance["Location"][0] - zc[0], vance["Location"][1] - zc[1]) > outer
    assert math.hypot(desk[0] - zc[0], desk[1] - zc[1]) > outer
    assert "Item_MediationAccord" in tr.get("AdditionalPassItemIDs", [])

    terr_cpp = _read("Source/TheCovertWeb/Private/AI/CWTerritoryEscalationComponent.cpp")
    assert "PostModalGraceSeconds" in terr_cpp
    assert "AdditionalPassItemIDs" in terr_cpp
    assert "bAllowPeacefulArrestPrompt" in terr_cpp

    hook_cpp = _read("Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem_PredicatesAndHooks.cpp")
    assert "BonusFactIDs" in hook_cpp
    assert "检定失败 %d/%d" in hook_cpp


def test_unique_grant_lockpick_and_preloot_theft_warning() -> None:
    pack = _load_pack()
    orin_hooks = [
        h
        for q in pack["QuestFrames"]
        for o in q["Objectives"]
        for h in o.get("InteractionHooks", [])
        if h["HookID"] == "Hook_Orin_NegotiateSettlement"
    ]
    assert len(orin_hooks) == 1
    inv_ops = [
        (p.get("Op"), p.get("TagOrKey"))
        for g in orin_hooks[0]["InvalidationPredicateGroups"]
        for p in g["Predicates"]
    ]
    assert ("GlobalFactPresent", "Fact.BlackRiver.MediationSigned") in inv_ops
    assert ("ContainerHasItem", "Item_MediationAccord") in inv_ops
    assert ("EntityStateEquals", "Opened") in inv_ops

    was_cpp = _read("Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp")
    assert "跳过重复唯一关键道具授予" in was_cpp
    assert "MoveItem(" in was_cpp

    actor_cpp = _read("Source/TheCovertWeb/Private/Interaction/CWInteractableActor.cpp")
    assert "CanLockpickContainer" in actor_cpp
    assert "IsCombatActive()" in actor_cpp

    tracker_cpp = _read("Source/TheCovertWeb/Private/Simulation/Quest/CWPreemptiveFactTracker.cpp")
    assert "PreviewTheftWitnessRisk" in tracker_cpp

    loot_overlay = _read("Source/TheCovertWeb/Private/Interaction/CWLootingInteractionService.cpp")
    assert loot_overlay.count("EvaluateStackTheftRisk(") >= 2

    loot_ctrl = _read("Source/TheCovertWeb/Private/UI/CWLootingController.cpp")
    assert "EvaluateStackTheftRisk(" in loot_ctrl
    assert "窃取 (+%d通缉)" in loot_ctrl


def test_dialogue_present_diversity_enforce_law_and_quest_helpers() -> None:
    pack = _load_pack()
    npcs = {n["NPCID"]: n for n in pack["NPCs"]}
    assert "EnforceLaw" not in npcs["NPC_CaravanGuard"]["Capabilities"]
    assert "InspectTarget" not in npcs["NPC_CaravanGuard"]["AllowedVerbs"]

    manifest_by_speaker = {
        r["SpeakerID"]: r["Text"]
        for r in pack["DialogueRules"]
        if r["RuleKey"] == "Present_Item_CaravanManifest" and r["SpeakerID"]
    }
    required = {
        "NPC_CaravanPorter",
        "NPC_CaravanGuard",
        "NPC_CaptainVance",
        "NPC_ClerkHale",
        "NPC_GuardBram",
    }
    assert required.issubset(manifest_by_speaker)
    assert len({manifest_by_speaker[k] for k in required}) == len(required)

    ont_cpp = _read("Source/TheCovertWeb/Private/Simulation/CWCausalOntologyLibrary.cpp")
    assert "IsVerbAllowed(ECWTwoBeatActionType::InspectTarget)" not in ont_cpp

    conv_cpp = _read("Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem_Convergence.cpp")
    assert "GetVisibleQuestsSnapshot" in conv_cpp
    assert "GetQuestCurrentObjectiveText" in conv_cpp

    mt_cpp = _read("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    for token in (
        "GlobalPublicSituation",
        "HasActivePublicBlockade",
        "ContainsBlockadeContradiction",
        "topic_quest_id",
        "SanitizeMetaPlayerWord",
        "keyitem_reserved_for_other_recipient",
        "deal_agreed_without_settlement",
        "LeadCommit",
    ):
        assert token in mt_cpp

    live_cpp = _read("Source/TheCovertWebDev/Private/Core/CWLivePlaytestSubsystem.cpp")
    assert "CompleteInFlightScreenshotIfReady" in live_cpp
    assert "file_exists" in live_cpp
    assert "GetVisibleQuestsSnapshot" in live_cpp
    assert "GetQuestCurrentObjectiveText" in live_cpp


def test_item_icon_coverage_and_compass_axis_metadata() -> None:
    pack = _load_pack()
    assert pack["MetadataStrings"]["HUD.Compass.NorthYawDeg"] == "90"
    assert pack["MetadataStrings"]["HUD.Dialogue.Desk.NoContainer"]

    aliases: dict[str, str] = {}
    with (ROOT / "Scripts" / "data" / "uikit_aliases.csv").open(encoding="utf-8") as fh:
        for row in csv.DictReader(fh):
            if row["Domain"] == "ItemIcon":
                aliases[row["Key"]] = row["AssetId"]

    items_dir = ROOT / "Content" / "UI" / "BlackRiver" / "Items"
    for item in pack["ItemOntologies"]:
        item_id = item["ItemID"]
        direct = items_dir / f"{item_id}.uasset"
        if direct.exists():
            continue
        assert item_id in aliases, f"Missing icon asset and ItemIcon alias for {item_id}"
        assert (items_dir / f"{aliases[item_id]}.uasset").exists(), f"Alias target missing for {item_id}"
