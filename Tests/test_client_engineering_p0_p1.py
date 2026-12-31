from __future__ import annotations

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read_text(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8")


def code_only(rel: str) -> str:
    text = read_text(rel)
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//.*", "", text)


def test_p0_asset_streaming_subsystem_dedup_and_wired_on_init() -> None:
    hdr = read_text("Source/TheCovertWeb/Public/Core/CWAssetStreamingSubsystem.h")
    cpp = read_text("Source/TheCovertWeb/Private/Core/CWAssetStreamingSubsystem.cpp")
    gm = read_text("Source/TheCovertWeb/Private/Core/CWGameModeBase.cpp")

    assert "class THECOVERTWEB_API UCWAssetStreamingSubsystem : public UGameInstanceSubsystem" in hdr
    assert "ActivePathHandles" in hdr
    assert "PreloadWeaponPresentationAsync(" in hdr
    assert "RequestAsyncLoad" in cpp
    assert "UAssetManager::GetStreamableManager()" in cpp
    assert "#if !UE_BUILD_SHIPPING" in cpp
    assert "cw.Streaming.DumpStats" in cpp
    assert "ActivePathHandles.Find(" in cpp
    assert "PreloadCoreGameplayAssets()" in gm


def test_p0_hot_paths_eliminated_sync_loads() -> None:
    hot_sync_files = [
        "Source/TheCovertWeb/Private/Character/CWAnimNotifyStateSpawnProp.cpp",
        "Source/TheCovertWeb/Private/Character/CWLocomotionComponent.cpp",
        "Source/TheCovertWeb/Private/Character/CWNPCCharacter_Presentation.cpp",
        "Source/TheCovertWeb/Private/Interaction/CWInteractableActor.cpp",
    ]
    for rel in hot_sync_files:
        body = code_only(rel)
        assert "LoadSynchronous(" not in body, f"Hot path still calls LoadSynchronous: {rel}"

    for rel in [
        "Source/TheCovertWeb/Private/Core/Scene/CWSceneSetupSubsystem.cpp",
        "Source/TheCovertWeb/Private/UI/CWUIKitSubsystem.cpp",
    ]:
        body = code_only(rel)
        assert "LoadObject<" not in body, f"Bare LoadObject< still present in {rel}"


def test_p0_profiling_macros_defined_and_instrumented() -> None:
    prof_h = read_text("Source/TheCovertWeb/Public/Core/CWProfiling.h")
    log_cpp = read_text("Source/TheCovertWeb/Private/Core/CWLog.cpp")

    assert "DECLARE_STATS_GROUP(TEXT(\"TheCovertWeb\"), STATGROUP_TheCovertWeb" in prof_h
    assert "TRACE_CPUPROFILER_EVENT_SCOPE" in prof_h
    for stat_name in [
        "STAT_CW_WorldSimTransaction",
        "STAT_CW_SpatialGridUpdate",
        "STAT_CW_SpatialRadiusQuery",
        "STAT_CW_HTNEvaluateMotives",
        "STAT_CW_HTNParallelBatch",
        "STAT_CW_HTNEvaluateAndPlan",
        "STAT_CW_CombatTick",
        "STAT_CW_CombatWeaponTrace",
        "STAT_CW_AssetStreaming",
    ]:
        assert stat_name in prof_h
        assert f"DEFINE_STAT({stat_name});" in log_cpp

    for rel in [
        "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp",
        "Source/TheCovertWeb/Private/Simulation/CWSpatialRegistrySubsystem.cpp",
        "Source/TheCovertWeb/Private/AI/CWNPCPlannerComponent.cpp",
        "Source/TheCovertWeb/Private/Combat/CWCombatComponent.cpp",
        "Source/TheCovertWeb/Private/Combat/CWCombatTraceSolver.cpp",
    ]:
        assert "CW_PROFILE_SCOPE(" in read_text(rel), f"Missing CW_PROFILE_SCOPE in {rel}"


def test_p0_spatial_item_grid_sync_and_demand_driven_tick() -> None:
    spatial_h = read_text("Source/TheCovertWeb/Public/Simulation/CWSpatialRegistrySubsystem.h")
    spatial_cpp = read_text("Source/TheCovertWeb/Private/Simulation/CWSpatialRegistrySubsystem.cpp")
    inter_cpp = code_only("Source/TheCovertWeb/Private/Interaction/CWInteractionComponent.cpp")
    item_cpp = code_only("Source/TheCovertWeb/Private/Inventory/CWItemActor.cpp")
    save_cpp = code_only("Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp")

    assert "void RegisterItem(ACWItemActor* Item);" in spatial_h
    assert "void QueryItemsInRadius(" in spatial_h
    assert "ItemGrid.Remove(" in spatial_cpp
    assert "TActorIterator" not in inter_cpp
    assert "QueryItemsInRadius(" in inter_cpp
    assert inter_cpp.count('#include "Simulation/CWSpatialRegistrySubsystem.h"') == 1
    assert "Spatial->UpdateItemLocation(this);" in item_cpp
    assert "ClearTimer(SleepTimerHandle)" in item_cpp
    assert "Spatial->UpdateItemLocation(ItemActor);" in save_cpp

    for rel, toggle in [
        ("Source/TheCovertWeb/Private/Interaction/CWSmartObjectComponent.cpp", "SetComponentTickEnabled("),
        ("Source/TheCovertWeb/Private/Interaction/CWInteractableActor.cpp", "SetActorTickEnabled("),
        ("Source/TheCovertWeb/Private/Inventory/CWItemActor.cpp", "SetActorTickEnabled("),
    ]:
        body = code_only(rel)
        assert "bStartWithTickEnabled = false;" in body, f"{rel} should disable Tick by default"
        assert toggle in body, f"{rel} missing dynamic Tick toggle {toggle}"


def test_p0_shipping_packaging_config_and_scripts_consistent() -> None:
    build_cs = read_text("Source/TheCovertWeb/TheCovertWeb.Build.cs")
    assert "UnrealTargetConfiguration.Shipping" in build_cs
    assert "bUseUnity =" in build_cs

    # DefaultGame.ini must cook maps and stage JSON/CSV data directories as UFS
    default_game = read_text("Config/DefaultGame.ini")
    assert "[/Script/UnrealEd.ProjectPackagingSettings]" in default_game
    assert '+MapsToCook=(FilePath="/Game/World/Maps/L_BlackRiverTrade")' in default_game
    for data_dir in ["Data/ContentPacks", "Data/SceneDefs", "Data/Narrative"]:
        assert f'+DirectoriesToAlwaysStageAsUFS=(Path="{data_dir}")' in default_game

    # Editor-only render pipeline plugins must not bleed into Shipping
    uproject = json.loads(read_text("TheCovertWeb.uproject"))
    for plugin in uproject.get("Plugins", []):
        if plugin.get("Name") in ("MovieRenderPipeline", "MoviePipelineMaskRenderPass"):
            assert plugin.get("TargetAllowList") == ["Editor"], f"{plugin['Name']} must be Editor-only"

    # Cross-check Insights stress scenario matches CWBenchmarkRunner.cpp
    runner_cpp = read_text("Source/TheCovertWebDev/Private/Core/CWBenchmarkRunner.cpp")
    insights_raw = (ROOT / "Scripts/launch/Run_BlackRiver_Insights.bat").read_bytes()
    assert b"\r\n" in insights_raw and insights_raw.replace(b"\r\n", b"").find(b"\n") == -1
    insights_text = insights_raw.decode("utf-8")
    m = re.search(r"-aiwscenario=([A-Za-z0-9_]+)", insights_text)
    assert m, "Run_BlackRiver_Insights.bat missing -aiwscenario="
    scenario_name = m.group(1)
    assert f'TEXT("{scenario_name}")' in runner_cpp, f"Scenario {scenario_name} not handled in CWBenchmarkRunner.cpp"
    assert "RequestExitWithStatus(false, bSuitePassed ? 0 : 1)" in runner_cpp

    pkg_raw = (ROOT / "Scripts/build/Package_Shipping.bat").read_bytes()
    assert b"\r\n" in pkg_raw and pkg_raw.replace(b"\r\n", b"").find(b"\n") == -1
    pkg_text = pkg_raw.decode("utf-8")
    for token in ["ResolveEngineRoot.bat", "BuildCookRun", "-pak", "-iostore", "-archive", "ArchivedBuilds", "TotalSizeMB"]:
        assert token in pkg_text, f"Package_Shipping.bat missing {token}"


def test_p1_parallel_for_motive_evaluation_and_determinism_suite() -> None:
    planner_h = read_text("Source/TheCovertWeb/Public/AI/CWNPCPlannerComponent.h")
    planner_cpp = read_text("Source/TheCovertWeb/Private/AI/CWNPCPlannerComponent.cpp")
    stress_cpp = read_text("Source/TheCovertWebDev/Private/Core/Benchmark/CWBenchmarkStressSuite.cpp")

    assert "struct THECOVERTWEB_API FCWNPCMotiveEvalInput" in planner_h
    assert "EvaluateFiveMotivesBatchParallel(" in planner_h
    assert '#include "Async/ParallelFor.h"' in planner_cpp
    assert "ParallelFor(" in planner_cpp
    assert "cw.AI.EnableParallelMotive" in planner_cpp
    assert "EvaluateFiveMotivesBatchParallel(" in stress_cpp
    assert "WP09-P1" in stress_cpp


def test_p1_combat_feedback_hooks_endplay_and_hitstop_safety() -> None:
    wep_h = read_text("Source/TheCovertWeb/Public/Combat/CWWeaponDataAsset.h")
    comp_h = read_text("Source/TheCovertWeb/Public/Combat/CWCombatComponent.h")
    comp_cpp = code_only("Source/TheCovertWeb/Private/Combat/CWCombatComponent.cpp")
    actions_cpp = code_only("Source/TheCovertWeb/Private/Combat/CWCombatComponent_Actions.cpp")
    solver_cpp = code_only("Source/TheCovertWeb/Private/Combat/CWCombatTraceSolver.cpp")

    for field in ["SwingSFX", "HitSFX", "BlockSFX", "ParrySFX", "HitSparkVFX", "ParrySparkVFX", "HitStopDuration"]:
        assert field in wep_h, f"Missing combat presentation field {field} in CWWeaponDataAsset.h"

    assert "FOnCombatFeedbackCue" in comp_h
    assert "ActiveHitStopActors" in comp_h
    assert "void EndPlay(" in comp_h
    assert "RestoreTimeDilation(this)" in comp_cpp
    assert "PreloadWeaponPresentationAsync(" in actions_cpp
    assert "SwingSFX" in actions_cpp
    assert "ParrySFX" in solver_cpp
    assert "CurrentWeaponData" not in solver_cpp, "Invalid member name CurrentWeaponData must not exist"
    assert "static UClass* ShakeClass" not in solver_cpp, "Dangling cross-PIE static UClass* must remain removed"
    assert "UGameplayStatics::PlaySoundAtLocation" in solver_cpp
    assert "UGameplayStatics::SpawnEmitterAtLocation" in solver_cpp


def test_round2_include_callback_shipping_guards_and_script_hardening() -> None:
    save_cpp = read_text("Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp")
    assert '#include "Simulation/CWSpatialRegistrySubsystem.h"' in save_cpp

    stream_cpp = read_text("Source/TheCovertWeb/Private/Core/CWAssetStreamingSubsystem.cpp")
    assert "CreateCombinedHandle(" in stream_cpp
    assert "PendingExistingHandles" in stream_cpp

    actions_cpp = read_text("Source/TheCovertWeb/Private/Combat/CWCombatComponent_Actions.cpp")
    assert actions_cpp.count('#include "Kismet/GameplayStatics.h"') == 1

    char_cpp = read_text("Source/TheCovertWeb/Private/Character/CWCharacter.cpp")
    clock_cpp = read_text("Source/TheCovertWeb/Private/Simulation/CWWorldClockSubsystem.cpp")
    assert "#if !UE_BUILD_SHIPPING" in char_cpp
    assert "#if !UE_BUILD_SHIPPING" in clock_cpp

    pkg_text = (ROOT / "Scripts/build/Package_Shipping.bat").read_text(encoding="utf-8")
    assert "UtcNow.ToUnixTimeSeconds()" in pkg_text
    assert "$env:ARCHIVE_DIR" in pkg_text
    assert "New-Object System.Text.UTF8Encoding($false)" in pkg_text
    assert "goto :fail_exit" in pkg_text and ":fail_exit" in pkg_text
    assert "goto :pkg_ok" in pkg_text and ":pkg_ok" in pkg_text
    assert "goto :pkg_end" in pkg_text and ":pkg_end" in pkg_text
    assert 'set "DO_PAUSE=1"' in pkg_text


def test_round3_lifecycle_uaf_nan_and_gate_locks() -> None:
    stream_cpp = read_text("Source/TheCovertWeb/Private/Core/CWAssetStreamingSubsystem.cpp")
    assert stream_cpp.count("CreateCombinedHandle(") == stream_cpp.count("GroupHandles.FindOrAdd(EffectiveGroup).Add(Combined)")
    assert "HandlesToRelease = MoveTemp(*Handles);" in stream_cpp

    runner_cpp = read_text("Source/TheCovertWebDev/Private/Core/CWBenchmarkRunner.cpp")
    assert "#if !UE_BUILD_SHIPPING" in runner_cpp
    assert "#if UE_BUILD_SHIPPING" in runner_cpp

    gm_cpp = read_text("Source/TheCovertWeb/Private/Core/CWGameModeBase.cpp")
    for probe_flag in ['TEXT("cwcombatprobe")', 'TEXT("cwsceneprobe")', 'TEXT("cwminimalprobe")', 'TEXT("cwsandboxprobe")']:
        idx = gm_cpp.find(probe_flag)
        assert idx != -1
        assert "#if !UE_BUILD_SHIPPING" in gm_cpp[max(0, idx - 120):idx]

    spatial_cpp = read_text("Source/TheCovertWeb/Private/Simulation/CWSpatialRegistrySubsystem.cpp")
    assert "NPCGrid.Remove(" in spatial_cpp
    assert "InteractableGrid.Remove(" in spatial_cpp
    assert "ItemGrid.Remove(" in spatial_cpp
    assert "RegisteredItemEntries" in spatial_cpp
    assert "RemoveAllSwap" in spatial_cpp
    assert "DistSquared2D" in spatial_cpp

    tgt_cpp = code_only("Source/TheCovertWeb/Private/Combat/CWTargetingComponent.cpp")
    assert "bStartWithTickEnabled = false;" in tgt_cpp
    assert "SetComponentTickEnabled(true);" in tgt_cpp
    assert "SetComponentTickEnabled(false);" in tgt_cpp

    terr_cpp = code_only("Source/TheCovertWeb/Private/AI/CWTerritoryEscalationComponent.cpp")
    assert "bStartWithTickEnabled = false;" in terr_cpp
    assert "SetComponentTickEnabled(bHasRestrictedTerritory);" in terr_cpp
    eval_body = terr_cpp[terr_cpp.find("void UCWTerritoryEscalationComponent::EvaluateTerritory"):]
    assert eval_body.find("DistSquared2D(") < eval_body.find("DoesIntruderHoldValidPass(")

    sim_cpp = code_only("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp")
    assert "SourceStacksCopy" in sim_cpp
    assert "FMath::IsFinite(DamageAmount)" in sim_cpp
    assert "FMath::IsFinite(HealAmount)" in sim_cpp

    solver_cpp = code_only("Source/TheCovertWeb/Private/Combat/CWCombatTraceSolver.cpp")
    assert "FinisherHopTimerHandle" in solver_cpp
    assert "DeflectRecoveryTimerHandle" in solver_cpp
    assert "!Victim || !Attacker || Victim == Attacker" in solver_cpp
    assert "FMath::IsFinite(Duration)" in solver_cpp

    comp_cpp = code_only("Source/TheCovertWeb/Private/Combat/CWCombatComponent.cpp")
    for h in ["HitStopTimerHandle", "FinisherHopTimerHandle", "DeflectRecoveryTimerHandle", "DodgeTimerHandle", "IFrameTimerHandle"]:
        assert f"ClearTimer({h})" in comp_cpp


def test_round4_streaming_class_sim_reentrancy_and_iwyu_locks() -> None:
    stream_h = read_text("Source/TheCovertWeb/Public/Core/CWAssetStreamingSubsystem.h")
    assert '#include "Templates/SubclassOf.h"' in stream_h
    assert "ResolveClassWithTrackedFallback(" in stream_h
    assert "IsChildOf<T>()" in stream_h
    assert "PreloadNPCVisualProfileAsync(" in stream_h

    char_cpp = code_only("Source/TheCovertWeb/Private/Character/CWCharacter.cpp")
    npc_cpp = code_only("Source/TheCovertWeb/Private/Character/CWNPCCharacter.cpp")
    assert "ResolveClassWithTrackedFallback(" in char_cpp
    assert "ResolveClassWithTrackedFallback(" in npc_cpp
    assert "ResolveWithTrackedFallback(" in npc_cpp

    sim_h = read_text("Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h")
    sim_cpp = code_only("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp")
    assert "MaxEventEmitDepth" in sim_h
    assert "TGuardValue<int32>" in sim_cpp
    assert "DeferredFacts" in sim_cpp
    assert "FMath::Clamp<int64>" in sim_cpp

    planner_h = read_text("Source/TheCovertWeb/Public/AI/CWNPCPlannerComponent.h")
    planner_cpp = code_only("Source/TheCovertWeb/Private/AI/CWNPCPlannerComponent.cpp")
    assert "BoundController" in planner_h
    assert "BoundController.Get()" in planner_cpp
    assert "FMath::Clamp(StakeBoost, -100, 100)" in planner_cpp

    gm_cpp = read_text("Source/TheCovertWeb/Private/Core/CWGameModeBase.cpp")
    assert "(void)Scenario;" in gm_cpp
    assert "(void)ProbeTag;" in gm_cpp

    ci_ps1 = read_text("Scripts/ci.ps1")
    assert "Get-Command python3" in ci_ps1
