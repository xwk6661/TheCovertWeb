from __future__ import annotations

import json
import re
from pathlib import Path

from Scripts.audit import validate_content_packs as contracts


ROOT = Path(__file__).resolve().parents[1]


def source(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def code_without_comments(path: str) -> str:
    content = source(path)
    content = re.sub(r"/\*.*?\*/", "", content, flags=re.S)
    return re.sub(r"//.*", "", content)


def config_section(path: str, section: str) -> dict[str, str]:
    values: dict[str, str] = {}
    active_section: str | None = None
    for raw_line in source(path).splitlines():
        line = raw_line.strip()
        if not line or line.startswith((";", "#")):
            continue
        if line.startswith("[") and line.endswith("]"):
            active_section = line[1:-1].strip()
            continue
        if active_section != section or "=" not in line:
            continue
        key, value = line.split("=", 1)
        values[key.strip().lstrip("+!")] = value.strip()
    return values


def enum_values(path: str, enum_name: str) -> set[str]:
    text = source(path)
    match = re.search(
        rf"enum\s+class\s+{re.escape(enum_name)}\s*:\s*uint8\s*\{{(.*?)\}};",
        text,
        re.S,
    )
    assert match, f"{enum_name} not found in {path}"
    body = re.sub(r"/\*.*?\*/", "", match.group(1), flags=re.S)
    body = re.sub(r"//.*", "", body)
    return set(re.findall(r"^\s*([A-Za-z_]\w*)\s*(?:UMETA|,)", body, re.M))


def test_predicate_ops_match_cpp() -> None:
    assert contracts.PREDICATE_OPS == enum_values(
        "Source/TheCovertWeb/Public/Core/Types/CWQuestAndMemoryTypes.h", "ECWPredicateOp"
    )


def test_quest_actions_match_cpp() -> None:
    assert contracts.QUEST_ACTIONS == enum_values(
        "Source/TheCovertWeb/Public/Core/Types/CWQuestAndMemoryTypes.h", "ECWQuestMutationActionType"
    )


def test_cognitive_goals_match_cpp() -> None:
    assert contracts.COGNITIVE_GOALS == enum_values(
        "Source/TheCovertWeb/Public/AI/CWCognitiveTypes.h", "ECWCognitiveGoal"
    )


def test_rumor_policies_match_cpp() -> None:
    assert contracts.RUMOR_POLICIES == enum_values(
        "Source/TheCovertWeb/Public/AI/CWCognitiveTypes.h", "ECWRumorStrategy"
    )


def test_htn_tasks_match_cpp() -> None:
    cpp_values = enum_values("Source/TheCovertWeb/Public/AI/CWHTNTypes.h", "ECWHTNCompoundTask")
    assert cpp_values <= contracts.HTN_TASKS
    aliases = {"LockOrGuardZone", "Investigate", "ReportEvent", "ConfrontNPC"}
    assert contracts.HTN_TASKS - cpp_values == aliases


def test_zone_flags_match_cpp_whitelist() -> None:
    text = source("Source/TheCovertWeb/Private/Interaction/CWActionValidatorQuest.cpp")
    match = re.search(r"GValidZoneFlagKeys\[\].*?\{(.*?)\};", text, re.S)
    assert match, "zone flag whitelist not found"
    cpp_values = set(re.findall(r'TEXT\("([^"]+)"\)', match.group(1)))
    assert cpp_values == contracts.ZONE_FLAGS


def test_jump_policies_match_cpp() -> None:
    assert contracts.JUMP_POLICIES == enum_values(
        "Source/TheCovertWeb/Public/Core/Types/CWCoreGameplayTypes.h", "ECWJumpablePolicy"
    )


def test_line_limits_match_cpp() -> None:
    text = source("Source/TheCovertWeb/Private/Interaction/CWActionValidatorCognitive.cpp")
    assert "SanitizeCognitiveLine(Proposal.DealProposalTerms, 64" in text
    assert "SanitizeCognitiveLine(Proposal.BarkLine, 32" in text
    assert "SanitizeCognitiveLine(Proposal.GreetingBrief, 50" in text


def test_protocol_budget_constants_match_cpp() -> None:
    arbiter = source("Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp")
    strategy = source("Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceInternal.h")
    assert "ArbiterMaxTokens = 1536" in arbiter
    assert "MaxInFlightConcurrent = 2" in arbiter
    assert "MaxInFlightConcurrent = 4" in strategy
    assert "BaseSessionSoftBudgetCap = 24" in strategy
    assert "MaxCorrectionRetries = 1" in strategy
    assert "MaxReplayCacheEntries = 64" in strategy


def test_real_pipeline_shapes_are_present_in_cpp() -> None:
    cognitive = source("Source/TheCovertWeb/Private/Interaction/CWActionValidatorCognitive.cpp")
    for field in (
        "goal",
        "target_id",
        "evidence_tag",
        "belief_updates",
        "anchor_memory_id",
        "relation_deltas",
        "bark_line",
        "greeting_brief",
        "rumor_policy",
        "motive_boosts",
        "deal_terms",
    ):
        assert f'TEXT("{field}")' in cognitive
    quest = source("Source/TheCovertWeb/Private/Interaction/CWActionValidatorQuest.cpp")
    for field in (
        "QuestID",
        "QuestEpoch",
        "SnapshotSeqID",
        "Actions",
        "CrossQuestSignals",
        "VisibilityHooks",
        "FactsToCommit",
        "InvalidationPredicateGroups",
        "CompletionPredicateGroups",
    ):
        assert f'TEXT("{field}")' in quest


def test_world_state_authority_boundary_is_not_widened() -> None:
    state = code_without_comments("Source/TheCovertWeb/Public/Simulation/CWWorldState.h")
    match = re.search(r"class\s+THECOVERTWEB_API\s+UCWWorldState\b(.*?)\n\};", state, re.S)
    assert match, "UCWWorldState class not found"
    class_body = match.group(1)
    friends = set(re.findall(r"\bfriend\s+class\s+(\w+)\s*;", class_body))
    assert friends == {"UCWWorldSimulation", "UCWWorldStateSerializer"}

    private_pos = class_body.find("\nprivate:")
    assert private_pos >= 0, "the state ledger must be private"
    public_positions = [match.start() for match in re.finditer(r"\npublic:", class_body)]
    assert all(position < private_pos for position in public_positions), (
        "state storage must not be exposed by a public section after the ledger"
    )


def test_retired_subsystems_are_not_implemented() -> None:
    retired = {
        "CWCognitiveScheduler",
        "CWDeclarativeQuestSubsystem",
        "ECWOfferTray",
        "FCWTopicCard",
        "DialogueScriptRelativePath",
    }
    hits: list[str] = []
    for path in sorted((ROOT / "Source").rglob("*")):
        if path.suffix not in {".h", ".cpp", ".inl"}:
            continue
        content = source(path.relative_to(ROOT).as_posix())
        content = re.sub(r"/\*.*?\*/", "", content, flags=re.S)
        content = re.sub(r"//.*", "", content)
        for identifier in retired:
            if re.search(rf"\b{re.escape(identifier)}\b", content):
                hits.append(f"{path.relative_to(ROOT)}: {identifier}")
    assert hits == []


def test_protocol_failures_have_deterministic_fallbacks() -> None:
    strategy = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyServicePipeline.cpp"
    )
    arbiter = code_without_comments("Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp")
    assert strategy.count("EvaluateDeterministicUtilityPlan(Snapshot)") >= 4
    for mode_or_failure in ("DeterministicUtility", "bCircuitOpen", "!bHasApiKey"):
        assert mode_or_failure in strategy
    assert "DeterministicUtility" in arbiter
    assert "bCircuitOpen" in arbiter
    assert "!bHasApiKey" in arbiter


def test_configured_ui_widget_classes_resolve_to_saved_assets() -> None:
    settings = config_section(
        "Config/DefaultGame.ini",
        "/Script/TheCovertWeb.CWProjectSettings",
    )
    for property_name in (
        "HUDRootWidgetClass",
        "DialogueWidgetClass",
        "OverheadBarkWidgetClass",
        "InventoryScreenClass",
        "DocumentReaderClass",
        "CausalTelemetryWidgetClass",
        "QuestLogWidgetClass",
        "MapWidgetClass",
        "PauseMenuWidgetClass",
        "LootingWidgetClass",
        "CharacterSheetWidgetClass",
    ):
        class_path = settings.get(property_name)
        assert class_path, f"{property_name} must be configured"
        package_path, separator, class_name = class_path.partition(".")
        assert separator and package_path.startswith("/Game/UI/Widgets/"), class_path
        asset_path = ROOT / "Content" / (
            package_path.removeprefix("/Game/") + ".uasset"
        )
        assert asset_path.is_file(), f"{property_name} references missing {asset_path}"
        assert class_name == f"{asset_path.stem}_C", class_path


def test_inventory_widget_bindings_exist_in_saved_assets() -> None:
    binding_pattern = re.compile(
        r"UPROPERTY\([^\n]*meta\s*=\s*\(BindWidget(?:Optional)?\)\)"
        r"\s*\n\s*TObjectPtr<[^>]+>\s+(\w+)"
    )
    widgets = (
        (
            "Source/TheCovertWeb/Public/UI/CWInventorySlotWidget.h",
            "Content/UI/Widgets/WBP_CWInventorySlot.uasset",
            "CWInventorySlotWidget",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWInventoryScreenWidget.h",
            "Content/UI/Widgets/WBP_CWInventoryScreen.uasset",
            "CWInventoryScreenWidget",
        ),
    )
    for header_path, asset_path, native_class in widgets:
        bindings = binding_pattern.findall(code_without_comments(header_path))
        assert bindings, f"no BindWidget properties found in {header_path}"
        asset_bytes = (ROOT / asset_path).read_bytes()
        missing = [
            binding
            for binding in bindings
            if binding.encode("ascii") not in asset_bytes
        ]
        assert missing == [], f"{asset_path} is missing {missing}"
        assert native_class.encode("ascii") in asset_bytes, asset_path

    screen_bytes = (
        ROOT / "Content/UI/Widgets/WBP_CWInventoryScreen.uasset"
    ).read_bytes()
    missing_slots = [
        slot
        for slot in (f"InventorySlot{index}" for index in range(20))
        if slot.encode("ascii") not in screen_bytes
    ]
    assert missing_slots == []


def test_inventory_screen_uses_project_settings_resolver() -> None:
    settings_h = source("Source/TheCovertWeb/Public/Core/CWProjectSettings.h")
    assert "TSoftClassPtr<UCWInventoryScreenWidget> InventoryScreenClass" in settings_h
    assert "ResolveInventoryScreenWidgetClass() const" in settings_h
    settings_cpp = source("Source/TheCovertWeb/Private/Core/CWProjectSettings.cpp")
    assert "UCWProjectSettings::ResolveInventoryScreenWidgetClass() const" in settings_cpp
    hud_inventory = source(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Inventory.cpp"
    )
    assert "ResolveInventoryScreenWidgetClass()" in hud_inventory
    assert "GConfig->GetString" not in hud_inventory


def test_document_reader_widget_bindings_exist_in_saved_assets() -> None:
    binding_pattern = re.compile(
        r"UPROPERTY\([^\n]*meta\s*=\s*\(BindWidget(?:Optional)?\)\)"
        r"\s*\n\s*TObjectPtr<[^>]+>\s+(\w+)"
    )
    header_path = "Source/TheCovertWeb/Public/UI/CWDocumentReaderWidget.h"
    asset_path = "Content/UI/Widgets/WBP_CWDocumentReader.uasset"
    bindings = binding_pattern.findall(code_without_comments(header_path))
    assert bindings, f"no BindWidget properties found in {header_path}"
    asset_bytes = (ROOT / asset_path).read_bytes()
    missing = [
        binding for binding in bindings if binding.encode("ascii") not in asset_bytes
    ]
    assert missing == [], f"{asset_path} is missing {missing}"
    assert b"CWDocumentReaderWidget" in asset_bytes


def test_document_reader_uses_project_settings_resolver() -> None:
    settings_h = source("Source/TheCovertWeb/Public/Core/CWProjectSettings.h")
    assert "TSoftClassPtr<UCWDocumentReaderWidget> DocumentReaderClass" in settings_h
    assert "ResolveDocumentReaderWidgetClass() const" in settings_h
    settings_cpp = source("Source/TheCovertWeb/Private/Core/CWProjectSettings.cpp")
    assert "UCWProjectSettings::ResolveDocumentReaderWidgetClass() const" in settings_cpp
    hud_inventory = source(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Inventory.cpp"
    )
    assert "ResolveDocumentReaderWidgetClass()" in hud_inventory
    assert "GConfig->GetString" not in hud_inventory


def test_causal_telemetry_widget_bindings_exist_in_saved_assets() -> None:
    binding_pattern = re.compile(
        r"UPROPERTY\([^\n]*meta\s*=\s*\(BindWidget(?:Optional)?\)\)"
        r"\s*\n\s*TObjectPtr<[^>]+>\s+(\w+)"
    )
    header_path = "Source/TheCovertWeb/Public/UI/CWCausalTelemetryWidget.h"
    asset_path = "Content/UI/Widgets/WBP_CWCausalTelemetry.uasset"
    bindings = binding_pattern.findall(code_without_comments(header_path))
    assert bindings, f"no BindWidget properties found in {header_path}"
    asset_bytes = (ROOT / asset_path).read_bytes()
    missing = [
        binding for binding in bindings if binding.encode("ascii") not in asset_bytes
    ]
    assert missing == [], f"{asset_path} is missing {missing}"
    assert b"TelemetryLogRow_9" in asset_bytes


def test_causal_telemetry_uses_project_settings_resolver() -> None:
    settings_h = source("Source/TheCovertWeb/Public/Core/CWProjectSettings.h")
    assert "TSoftClassPtr<UCWCausalTelemetryWidget> CausalTelemetryWidgetClass" in settings_h
    assert "ResolveCausalTelemetryWidgetClass() const" in settings_h
    settings_cpp = source("Source/TheCovertWeb/Private/Core/CWProjectSettings.cpp")
    assert "UCWProjectSettings::ResolveCausalTelemetryWidgetClass() const" in settings_cpp
    hud_cpp = source("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    assert "ResolveCausalTelemetryWidgetClass()" in hud_cpp


def test_inventory_model_is_presentation_only() -> None:
    model = code_without_comments(
        "Source/TheCovertWeb/Public/UI/CWInventoryViewModel.h"
    )
    for forbidden in (
        "Blueprint/",
        "Components/",
        "Core/CWHUD.h",
        "Core/CWGameplayTypes.h",
        "Simulation/CWWorldState.h",
        "UI/CWUIKit",
    ):
        assert forbidden not in model
    for required_type in (
        "FCWInventoryScreenViewModel",
        "FCWInventorySlotViewModel",
        "FCWInventoryInspectorViewModel",
        "ECWInventoryAction",
    ):
        assert required_type in model


def test_inventory_views_do_not_access_gameplay_backend() -> None:
    view_paths = (
        "Source/TheCovertWeb/Public/UI/CWInventoryScreenWidget.h",
        "Source/TheCovertWeb/Private/UI/CWInventoryScreenWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWInventorySlotWidget.h",
        "Source/TheCovertWeb/Private/UI/CWInventorySlotWidget.cpp",
    )
    forbidden = (
        "Core/CWHUD.h",
        "Core/CWGameplayTypes.h",
        "Simulation/CWWorldState.h",
        "Simulation/CWSpecialStatsComponent.h",
        "ACWHUD",
        "UCWWorldState",
        "FCWItemUtils",
        "CWUIKitMap::ItemIcon",
        "GetCWHUD",
        "RefreshFromHUD",
    )
    for path in view_paths:
        view = code_without_comments(path)
        hits = [token for token in forbidden if token in view]
        assert hits == [], f"{path} depends on gameplay backend: {hits}"

    screen_h = source("Source/TheCovertWeb/Public/UI/CWInventoryScreenWidget.h")
    screen_cpp = source(
        "Source/TheCovertWeb/Private/UI/CWInventoryScreenWidget.cpp"
    )
    slot_cpp = source("Source/TheCovertWeb/Private/UI/CWInventorySlotWidget.cpp")
    assert "FCWInventoryActionSignature OnInventoryAction" in screen_h
    assert "ApplyViewModel(const FCWInventoryScreenViewModel& ViewModel)" in screen_h
    assert "OnInventoryAction.Broadcast(Action, Value)" in screen_cpp
    assert "RefreshFromHUD" not in screen_h + screen_cpp
    assert "ApplyViewModel(const FCWInventorySlotViewModel& ViewModel)" in slot_cpp


def test_inventory_controller_is_the_backend_bridge() -> None:
    controller_h = code_without_comments(
        "Source/TheCovertWeb/Public/UI/CWInventoryController.h"
    )
    controller_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWInventoryController.cpp"
    )
    for required in (
        "Initialize(UCWInventoryScreenWidget* InView)",
        "Refresh(ACWHUD* InHUD)",
        "HandleViewAction(ECWInventoryAction Action, int32 Value)",
        "TObjectPtr<UCWInventoryScreenWidget> View",
    ):
        assert required in controller_h
    for required in (
        "Core/CWHUD.h",
        "Simulation/CWWorldState.h",
        "CWUIKitMap::ItemIcon",
        "View->ApplyViewModel(Model)",
        "BoundHUD->CloseInventory()",
        "BoundHUD->OpenCharacterSheet()",
        "BoundHUD->SetInventoryCategoryFilter(Value)",
        "BoundHUD->SetSelectedInventorySlotIndex(Value)",
        "BoundHUD->UseInventoryItem",
        "BoundHUD->DropInventoryItem",
    ):
        assert required in controller_cpp
    assert controller_cpp.count("Refresh(BoundHUD)") >= 1


def test_hud_owns_inventory_controller_without_global_side_channel() -> None:
    hud_h = source("Source/TheCovertWeb/Public/UI/CWHUDRootWidget.h")
    hud_inventory = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Inventory.cpp"
    )
    assert "TObjectPtr<UCWInventoryScreenWidget> CustomInventoryScreenWidget" in hud_h
    assert "TObjectPtr<UCWInventoryController> InventoryController" in hud_h
    for required in (
        "InventoryController = NewObject<UCWInventoryController>(this)",
        "InventoryController->Initialize(CustomInventoryScreenWidget)",
        "CustomInventoryScreenWidget->SetVisibility(",
    ):
        assert required in hud_inventory
    hud_overlays = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_HudOverlays.cpp"
    )
    assert "InventoryController->Refresh(HUD)" in hud_overlays
    assert "GInventoryScreenByHUD" not in hud_inventory
    assert "TWeakObjectPtr<UCWInventoryScreenWidget>" not in hud_inventory


def test_quest_log_and_map_open_with_pointer_input_mode() -> None:
    hud_cpp = code_without_comments("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    for function_name in ("OpenQuestLog", "OpenMap"):
        start = hud_cpp.index(f"void ACWHUD::{function_name}()")
        body = hud_cpp[start:hud_cpp.index("\n}", start)]
        assert "ApplyJournalPointerMode(this);" in body, function_name
    for function_name in ("CloseQuestLog", "CloseMap"):
        start = hud_cpp.index(f"void ACWHUD::{function_name}()")
        body = hud_cpp[start:hud_cpp.index("\n}", start)]
        assert "RestoreGameplayInputAfterJournal(this);" in body, function_name

    pointer_mode = hud_cpp.split("void ApplyJournalPointerMode", 1)[1].split(
        "void RestoreGameplayInputAfterJournal", 1
    )[0]
    assert "bShowMouseCursor = true" in pointer_mode
    assert "FInputModeGameAndUI" in pointer_mode
    restore_mode = hud_cpp.split("void RestoreGameplayInputAfterJournal", 1)[1]
    assert "bShowMouseCursor = false" in restore_mode
    assert "FInputModeGameOnly" in restore_mode


def test_dialogue_header_identity_never_overlaps_body_copy() -> None:
    generator = source("Scripts/ui/generate_dialogue_wbp.py")
    # Compact 44px header: the whole speaker identity cluster (small icon + smaller
    # gold name + emotion/subtitle + utility bar) is one right-aligned row in the
    # rear half of the reading column. Divider and speech region start right below
    # HEADER_H so the header can never overlap the body copy.
    assert "BAND_CONTENT_H = 500.0" in generator
    assert "HEADER_H = 44.0" in generator
    assert '"IdentityIconBox", identity_bar.widget)' in generator
    assert '"IdentityIconOverlay", icon_box.widget)' in generator
    assert 'icon_box.widget.set_width_override(40.0)' in generator
    assert '"DialogueHeaderIdentity", content_col.widget)' in generator
    assert 'set_canvas_slot(identity_bar, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-6.0, 2.0), auto_size=True)' in generator
    assert '"HeaderMetaRow"' in generator
    assert 'style_text(title.widget, "渡口管事 · 维恩", 15, COL_GOLD, justify=unreal.TextJustify.RIGHT)' in generator
    assert 'set_box_slot(title.slot, padding=(0.0, 0.0, 12.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)' in generator
    assert 'set_anchors(speaker_div.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, HEADER_H, 0.0, 1.5))' in generator
    assert 'set_stretch(speech_btn, (0.0, 0.0), (1.0, 1.0), (0.0, HEADER_H + 6.0, 0.0, 282.0))' in generator

    dialogue_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWDialogueWidget.cpp"
    )
    assert "const bool bCrestDrawn = CrestImage" in dialogue_cpp
    assert "&& !bPortraitDrawn" in dialogue_cpp
    assert "ApplyFontSize(TitleText, 15.0f * SafeScale)" in dialogue_cpp
    assert "ApplyFontSize(SubtitleText, 11.0f * SafeScale)" in dialogue_cpp
    assert "SetHeaderSlotLeft" not in dialogue_cpp


def test_quest_log_cards_have_layered_card_chrome_and_watermark() -> None:
    generator = source("Scripts/ui/generate_quest_log_wbp.py")
    assert 'st.set_border_style(card.widget, "UI_Panel_SideCard"' in generator
    assert 'f"{card_name}LifecyclePill"' in generator
    assert '"QuestLogWatermark"' in generator
    assert '"UI_Compass_Rose"' in generator
    assert "(28.0, 144.0, 28.0, 52.0)" in generator


def test_map_labels_reserve_horizontal_clearance() -> None:
    map_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWMapWidget.cpp")
    assert "Position - FVector2D(10.0, 4.0)" in map_cpp
    assert "Position + FVector2D(LabelWidth + 10.0, 22.0)" in map_cpp


def test_all_ui_viewmodels_are_presentation_only() -> None:
    model_paths = (
        "Source/TheCovertWeb/Public/UI/CWInventoryViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWInventoryWidgetViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWDialogueViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWBarkViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWCausalTelemetryViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWCharacterSheetViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWInventoryViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWHUDStatusViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWLootingViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWPauseMenuViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWDocumentViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWQuestLogViewModel.h",
    )
    forbidden = (
        "Core/CWHUD",
        "Core/CWGameplayTypes",
        "Core/CWGameModeBase",
        "Simulation/CWWorldState",
        "Simulation/CWWorldSimulation",
        "Simulation/CWSpecialStatsComponent",
        "Character/",
        "Inventory/",
        "AI/",
        "Blueprint/",
        "Components/",
        "UI/CWUIKit",
        "ACWHUD",
        "ACWCharacter",
        "UCWWorldState",
        "UCWWorldSimulation",
        "UCWSpecialStatsComponent",
    )
    for path in model_paths:
        model = code_without_comments(path)
        hits = [token for token in forbidden if token in model]
        assert hits == [], f"{path} is not presentation-only: {hits}"


def test_all_ui_views_do_not_access_gameplay_backend() -> None:
    view_paths = (
        "Source/TheCovertWeb/Public/UI/CWInventoryScreenWidget.h",
        "Source/TheCovertWeb/Private/UI/CWInventoryScreenWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWInventorySlotWidget.h",
        "Source/TheCovertWeb/Private/UI/CWInventorySlotWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWInventoryWidget.h",
        "Source/TheCovertWeb/Private/UI/CWInventoryWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWDialogueWidget.h",
        "Source/TheCovertWeb/Private/UI/CWDialogueWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWDialogueChoiceWidget.h",
        "Source/TheCovertWeb/Private/UI/CWDialogueChoiceWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWOverheadBarkWidget.h",
        "Source/TheCovertWeb/Private/UI/CWOverheadBarkWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWCausalTelemetryWidget.h",
        "Source/TheCovertWeb/Private/UI/CWCausalTelemetryWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWCharacterSheetWidget.h",
        "Source/TheCovertWeb/Private/UI/CWCharacterSheetWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWUserWidget.h",
        "Source/TheCovertWeb/Private/UI/CWUserWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWDocumentReaderWidget.h",
        "Source/TheCovertWeb/Private/UI/CWDocumentReaderWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWQuestLogWidget.h",
        "Source/TheCovertWeb/Private/UI/CWQuestLogWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWPauseMenuWidget.h",
        "Source/TheCovertWeb/Private/UI/CWPauseMenuWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWLootingWidget.h",
        "Source/TheCovertWeb/Private/UI/CWLootingWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWCharacterSheetPanelWidget.h",
        "Source/TheCovertWeb/Private/UI/CWCharacterSheetPanelWidget.cpp",
    )
    forbidden = (
        "Core/CWHUD.h",
        "Core/CWGameplayTypes.h",
        "Core/CWGameModeBase.h",
        "Simulation/CWWorldState.h",
        "Simulation/CWWorldSimulation.h",
        "Simulation/CWSpecialStatsComponent.h",
        "Character/CWCharacter.h",
        "Character/CWNPCCharacter.h",
        "ACWHUD",
        "ACWCharacter",
        "UCWWorldState",
        "UCWWorldSimulation",
        "UCWSpecialStatsComponent",
        "CWUIKitMap::ItemIcon",
        "FCWItemUtils",
        "GetCWHUD",
        "GetWorldState",
        "GetOwningSpecialStats",
        "GetOwningCWCharacter",
        "GetAuthGameMode",
        "FindComponentByClass",
    )
    for path in view_paths:
        view = code_without_comments(path)
        hits = [token for token in forbidden if token in view]
        assert hits == [], f"{path} depends on gameplay backend: {hits}"


def test_migrated_ui_views_apply_viewmodels_only() -> None:
    required = (
        (
            "Source/TheCovertWeb/Public/UI/CWDialogueWidget.h",
            "ApplyViewModel(const FCWDialogueViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWDialogueChoiceWidget.h",
            "ApplyViewModel(const FCWDialogueChoiceViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWOverheadBarkWidget.h",
            "ApplyViewModel(const FCWBarkViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWCausalTelemetryWidget.h",
            "ApplyViewModel(const FCWCausalTelemetryViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWCharacterSheetWidget.h",
            "ApplyViewModel(const FCWCharacterSheetViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWInventoryWidget.h",
            "ApplyViewModel(const FCWInventoryWidgetViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWDocumentReaderWidget.h",
            "ApplyViewModel(const FCWDocumentViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWQuestLogWidget.h",
            "ApplyViewModel(const FCWQuestLogViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWPauseMenuWidget.h",
            "ApplyViewModel(const FCWPauseMenuViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWLootingWidget.h",
            "ApplyLootingViewModel(const FCWLootingViewModel& ViewModel)",
        ),
        (
            "Source/TheCovertWeb/Public/UI/CWCharacterSheetPanelWidget.h",
            "ApplyViewModel(const FCWCharacterSheetViewModel& ViewModel, bool bShow)",
        ),
    )
    for path, signature in required:
        assert signature in source(path), f"{path} missing {signature}"


def test_all_ui_controllers_bridge_backend_to_viewmodel() -> None:
    hud_controllers = (
        "Source/TheCovertWeb/Private/UI/CWInventoryController.cpp",
        "Source/TheCovertWeb/Private/UI/CWInventoryWidgetController.cpp",
        "Source/TheCovertWeb/Private/UI/CWDialogueController.cpp",
        "Source/TheCovertWeb/Private/UI/CWCharacterSheetController.cpp",
    )
    for path in hud_controllers:
        controller = code_without_comments(path)
        assert "View->ApplyViewModel(" in controller, (
            f"{path} must push ViewModel into its view"
        )
        assert "Core/CWHUD.h" in controller, f"{path} must own HUD access"

    telemetry = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWCausalTelemetryController.cpp"
    )
    assert "View->ApplyViewModel(Model)" in telemetry
    assert "Simulation/CWWorldSimulation.h" in telemetry
    assert "Simulation/CWWorldState.h" in telemetry

    assert "UCWSpecialStatsComponent" in code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWCharacterSheetController.cpp"
    )
    assert "CWUIKitMap::ItemIcon" in code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWInventoryController.cpp"
    )
    assert "CWUIKitMap::ItemIcon" in code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWInventoryWidgetController.cpp"
    )


def test_dialogue_view_uses_intent_delegate_not_backend_calls() -> None:
    view_h = source("Source/TheCovertWeb/Public/UI/CWDialogueWidget.h")
    view_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWDialogueWidget.cpp"
    )
    controller_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWDialogueController.cpp"
    )
    assert "OnDialogueAction" in view_h
    assert view_cpp.count("OnDialogueAction.Broadcast(ECWDialogueAction::") == 8
    assert "View->OnDialogueAction.AddUniqueDynamic(this" in controller_cpp
    assert "DispatchAction(ECWDialogueAction Action, int32 Value)" in controller_cpp
    assert "BoundHUD->CloseDialogue()" in controller_cpp
    assert "BoundHUD->ExecuteChannelOption(" in controller_cpp
    assert "friend class UCWDialogueController;" in source("Source/TheCovertWeb/Public/Core/CWHUD.h")


def test_character_sheet_and_legacy_inventory_own_controllers() -> None:
    for path in (
        "Source/TheCovertWeb/Public/UI/CWCharacterSheetWidget.h",
        "Source/TheCovertWeb/Public/UI/CWInventoryWidget.h",
    ):
        header = source(path)
        assert "TObjectPtr<UCW" in header and "Controller" in header
        assert "ApplyViewModel(" in header
    for path in (
        "Source/TheCovertWeb/Private/UI/CWCharacterSheetWidget.cpp",
        "Source/TheCovertWeb/Private/UI/CWInventoryWidget.cpp",
    ):
        view_cpp = code_without_comments(path)
        assert "NewObject<UCW" in view_cpp
        assert "Controller->Activate()" in view_cpp
        assert "Controller->Deactivate()" in view_cpp


def test_root_hud_views_consume_viewmodels_without_backend_access() -> None:
    strict_view_paths = (
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_CombatStatus.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Dialogue.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Inventory.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_CharacterSheet.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Looting.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_PauseMenu.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_QuestLog.cpp",
    )
    forbidden = (
        "Core/CWHUD.h",
        "Core/CWGameplayTypes.h",
        "Core/CWGameModeBase.h",
        "Simulation/CWWorldState.h",
        "Simulation/CWSpecialStatsComponent.h",
        "Character/CWCharacter.h",
        "Character/CWNPCCharacter.h",
        "Interaction/CWInteractionComponent.h",
        "FCWItemUtils",
        "CWUIKitMap::ItemIcon",
        "ACWHUD",
        "UCWWorldState",
        "UCWSpecialStatsComponent",
        "GetCWHUD",
        "GetAuthGameMode",
        "HUD->",
        "FindComponentByClass",
    )
    for path in strict_view_paths:
        view = code_without_comments(path)
        hits = [token for token in forbidden if token in view]
        assert hits == [], f"{path} still depends on gameplay backend: {hits}"

    overlays = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_HudOverlays.cpp"
    )
    for token in forbidden:
        if token == "ACWHUD":
            continue
        assert token not in overlays, f"HudOverlays still reads backend state: {token}"
    assert "ACWHUD* HUD" in overlays


def test_root_hud_passes_viewmodels_and_controller_intents() -> None:
    overlays = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_HudOverlays.cpp"
    )
    for required in (
        "StatusController->Refresh(HUD, ViewW, ViewH, S, bAdvanceLife)",
        "StatusController->GetViewModel()",
        "CustomDialogueController->Refresh(HUD, bShowDialoguePanel, S)",
        "CustomDialogueController->GetViewModel()",
        "InventoryController->Refresh(HUD)",
        "CharacterSheetController->Refresh(HUD)",
        "CharacterSheetController->GetViewModel()",
        "RefreshDialogue(\n\t\t\tCustomDialogueController->GetViewModel(), ViewW, ViewH, S)",
        "RefreshCharacterSheet(CharacterSheetController->GetViewModel(),",
    ):
        assert required in overlays, f"HudOverlays missing ViewModel handoff: {required}"

    dialogue = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Dialogue.cpp"
    )
    assert "RefreshDialogue(\n\tconst FCWDialogueViewModel& ViewModel," in dialogue
    assert "RootDialogueController" not in dialogue

    inventory = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Inventory.cpp"
    )
    assert "RefreshInventory(\n\tconst FCWInventoryScreenViewModel& ViewModel," in inventory
    assert "RootInventoryController" not in inventory
    assert "ConstructWidget" not in inventory

    character_sheet = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_CharacterSheet.cpp"
    )
    assert "RefreshCharacterSheet(\n\tconst FCWCharacterSheetViewModel& ViewModel," in character_sheet
    assert "HandleCharacterSheetPanelAction(" in character_sheet
    assert "ConstructWidget" not in character_sheet


def test_root_hud_controllers_bridge_backend_and_intents() -> None:
    status = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDStatusController.cpp"
    )
    for required in (
        "Core/CWHUD.h",
        "Simulation/CWWorldState.h",
        "UCWInteractionComponent",
        "BuildCompass",
        "BuildPrompt",
        "BuildStealth",
        "BuildSituation",
        "BuildCombat",
        "BuildBarks",
        "ViewModel.bShowControlsHelp",
    ):
        assert required in status

    character_sheet = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDCharacterSheetController.cpp"
    )
    for required in (
        "Core/CWHUD.h",
        "Simulation/CWWorldState.h",
        "CWCharacterSheetModelBuilder::Fill",
        "AllocateStatPoint",
        "AllocateSkillPoint",
        "ShowNotification",
        "BoundHUD->CloseCharacterSheet()",
        "BoundHUD->OpenInventory()",
    ):
        assert required in character_sheet


def test_root_hud_instantiates_viewmodel_controllers() -> None:
    root = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget.cpp"
    )
    for required in (
        "QuestLogController = NewObject<UCWQuestLogController>(this)",
        "LootingController = NewObject<UCWLootingController>(this)",
        "PauseMenuController = NewObject<UCWPauseMenuController>(this)",
        "DocumentController = NewObject<UCWDocumentController>(this)",
        "CharacterSheetController = NewObject<UCWHUDCharacterSheetController>(this)",
        "StatusController = NewObject<UCWHUDStatusController>(this)",
    ):
        assert required in root


def test_quest_log_and_pause_menu_use_project_settings_resolvers() -> None:
    quest_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_QuestLog.cpp"
    )
    pause_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_PauseMenu.cpp"
    )
    assert "ResolveQuestLogWidgetClass()" in quest_cpp
    assert "CustomQuestLogWidget->ApplyViewModel(ViewModel)" in quest_cpp
    assert "ResolvePauseMenuWidgetClass()" in pause_cpp
    assert "CustomPauseMenuWidget->ApplyViewModel(ViewModel)" in pause_cpp
    assert "HandlePauseMenuWidgetAction" in pause_cpp


def test_looting_and_character_sheet_panels_use_project_settings_resolvers() -> None:
    looting_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Looting.cpp"
    )
    sheet_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_CharacterSheet.cpp"
    )
    assert "ResolveLootingWidgetClass()" in looting_cpp
    assert "CustomLootingWidget->ApplyLootingViewModel(ViewModel)" in looting_cpp
    assert "CustomLootingWidget->ApplyPickpocketViewModel(ViewModel)" in looting_cpp
    assert "HandleLootingWidgetAction" in looting_cpp
    assert "ResolveCharacterSheetWidgetClass()" in sheet_cpp
    assert "CustomCharacterSheetWidget->ApplyViewModel(ViewModel, bShow)" in sheet_cpp
    assert "HandleCharacterSheetPanelAction" in sheet_cpp


def test_mcp_wbp_cutover_manifest_and_probe_telemetry() -> None:
    import json
    manifest = json.loads(
        (ROOT / "Scripts" / "ui" / "wbp_cutover_manifest.json").read_text(encoding="utf-8")
    )
    assert len(manifest["panels"]) == 9
    root_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWHUDRootWidget.cpp")
    stage2_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem_Stage2Probe.cpp"
    )
    assert "cw.UI.AuditWBPCutover" in stage2_cpp
    assert "all_modal_wbp_active" in root_cpp
    for panel in manifest["panels"]:
        flag = panel.get("probe_wbp_flag")
        if flag:
            assert flag in root_cpp, f"DumpProbeJson missing {flag}"
        hdr = source(panel["cpp_header"])
        for item in panel["required_bind_widgets"]:
            assert item["name"] in hdr, f"{panel['cpp_header']} missing {item['name']}"


def test_audit_ui_wbp_cutover_verify_probe_accepts_utf16_json(tmp_path) -> None:
    import json
    from Scripts.audit import audit_ui_wbp_cutover as auditor

    manifest = json.loads(
        (ROOT / "Scripts" / "ui" / "wbp_cutover_manifest.json").read_text(encoding="utf-8")
    )
    probe = {
        panel["probe_wbp_flag"]: True
        for panel in manifest["panels"]
        if panel.get("probe_wbp_flag")
    }
    probe["all_modal_wbp_active"] = True
    probe_path = tmp_path / "umg_wbp_cutover_audit.json"
    probe_path.write_bytes(json.dumps(probe, indent=1).encode("utf-16"))
    assert auditor.verify_probe_json(probe_path, manifest["panels"]) == 0


def test_modal_panel_row_widgets_are_designer_authored_not_built_in_code() -> None:
    import json

    manifest = json.loads(
        (ROOT / "Scripts" / "ui" / "wbp_cutover_manifest.json").read_text(encoding="utf-8")
    )
    panel_map = {panel["panel"]: panel for panel in manifest["panels"]}
    expected_generator_tokens = {
        "QuestLog": ('"QuestCard{card_idx}"', 'f"{card_name}Obj{obj_idx}"'),
        "PauseMenu": ('"SaveRow{row_idx}"', '"LoadRow{row_idx}"', 'f"{row_name}Button"'),
        "Looting": ('"LootRow{row_idx}"', '"PickRow{row_idx}"'),
        "CharacterSheet": ('"StatRow{row_idx}"', '"SkillRow{row_idx}"'),
        "Map": ('f"POIMarker{row_idx}"', 'f"LegendName{row_idx}"'),
    }
    for panel_name, tokens in expected_generator_tokens.items():
        panel = panel_map[panel_name]
        static_widgets = panel.get("required_static_widgets", [])
        assert static_widgets, f"{panel_name} manifest must lock designer row widgets"
        cpp_path = panel["cpp_header"].replace("/Public/", "/Private/").replace(".h", ".cpp")
        cpp = code_without_comments(cpp_path)
        assert "ConstructWidget" not in cpp, f"{cpp_path} must not build rows in code"
        assert "ClearChildren" not in cpp, f"{cpp_path} must not clear designer rows in code"
        generator = source(panel["generator_script"])
        for token in tokens:
            assert token in generator, f"{panel['generator_script']} missing designer row {token}"


def test_all_modal_views_are_designer_authored_and_never_build_widgets_in_code() -> None:
    import json

    manifest = json.loads(
        (ROOT / "Scripts" / "ui" / "wbp_cutover_manifest.json").read_text(encoding="utf-8")
    )
    for panel in manifest["panels"]:
        cpp_path = panel["cpp_header"].replace("/Public/", "/Private/").replace(".h", ".cpp")
        cpp = code_without_comments(cpp_path)
        assert "ConstructWidget" not in cpp, f"{cpp_path} still builds widgets in code"
        assert "ClearChildren" not in cpp, f"{cpp_path} still clears designer children in code"
        assert panel.get("required_static_widgets"), f"{panel['panel']} missing static widget contract"

    dialogue_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWDialogueWidget.cpp")
    assert "CreateWidget<UCWDialogueChoiceWidget>" not in dialogue_cpp
    assert "CollectDesignerChildren" in dialogue_cpp
    dialogue_gen = source("Scripts/migrations/migrate_dialogue_wbp_static_children.py")
    assert "ChoiceSlot{i}" in dialogue_gen and "DialogueHistoryEntry_{i}" in dialogue_gen

    telemetry_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWCausalTelemetryWidget.cpp")
    assert "EnsureProgrammaticWidgetTree" not in telemetry_cpp
    assert "MakeTelemetryText" not in telemetry_cpp
    telemetry_gen = source("Scripts/ui/generate_causal_telemetry_wbp.py")
    assert 'f"TelemetryLogRow_{index}"' in telemetry_gen

    for asset in manifest.get("supporting_assets", []):
        raw = (ROOT / asset["uasset_relpath"]).read_bytes()
        missing = [
            name
            for name in asset["required_static_widgets"]
            if name.encode("ascii") not in raw and name.encode("utf-16le") not in raw
        ]
        assert missing == [], f"{asset['wbp_name']} missing designer widgets {missing}"


def test_hud_root_wbp_is_designer_authoritative() -> None:
    root_h = code_without_comments("Source/TheCovertWeb/Public/UI/CWHUDRootWidget.h")
    root_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWHUDRootWidget.cpp")
    hud_gen = source("Scripts/ui/generate_hud_root_wbp.py")
    assert "BindDesignerWidgetTree" in root_h
    assert "BindWidgetOptional" in root_h
    assert "BindDesignerWidgetTree" in root_cpp
    assert "hud_root_wbp_active" in root_cpp
    for token in (
        "HUDRootCanvas",
        "HUDLayer",
        "ModalLayer",
        "NotificationLayer",
        "CompassWidget",
        "CenterReticleWidget",
        "InteractionPromptWidget",
        "SituationWidget",
        "VitalsWidget",
        "CombatOverlayWidget",
        "NotificationStackWidget",
        "OverheadBark_",
    ):
        assert token in hud_gen, f"generate_hud_root_wbp.py missing {token}"


def test_modular_sub_widgets_are_presentation_only() -> None:
    sub_widget_files = (
        "Source/TheCovertWeb/Public/UI/CWDossierHeaderWidget.h",
        "Source/TheCovertWeb/Private/UI/CWDossierHeaderWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWCharacterSheetRowWidgets.h",
        "Source/TheCovertWeb/Private/UI/CWCharacterSheetRowWidgets.cpp",
        "Source/TheCovertWeb/Public/UI/CWHUDSubWidgets.h",
        "Source/TheCovertWeb/Private/UI/CWHUDSubWidgets.cpp",
    )
    forbidden = (
        "ConstructWidget",
        "ClearChildren",
        "Core/CWHUD.h",
        "Core/CWGameplayTypes.h",
        "Simulation/CWWorldState.h",
        "ACWHUD",
        "UCWWorldState",
    )
    for path in sub_widget_files:
        text = code_without_comments(path)
        hits = [tok for tok in forbidden if tok in text]
        assert hits == [], f"{path} violates sub-widget purity: {hits}"


def test_llm_transport_respects_disable_thinking_config() -> None:
    import json

    transport_h = code_without_comments(
        "Source/TheCovertWeb/Public/Dialogue/CWLLMTransportClient.h"
    )
    transport_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWLLMTransportClient.cpp"
    )
    provider_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWHttpSemanticProvider.cpp"
    )
    assert "bool bDisableThinking = false;" in transport_h
    assert "CW_LLM_DISABLE_THINKING" in transport_cpp
    assert "<EMPTY_OR_NULL_MESSAGE_CONTENT>" in transport_cpp
    assert "Client->bDisableThinking = true" not in provider_cpp

    example_cfg = json.loads(
        (ROOT / "Config" / "aiworld_llm.json.example").read_text(encoding="utf-8")
    )
    assert example_cfg["disable_thinking"] is False


def test_save_load_cancels_inflight_llm_and_persists_interactables_and_pack_id() -> None:
    serializer_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp"
    )
    save_mgr_h = code_without_comments(
        "Source/TheCovertWeb/Public/Core/CWSaveManager.h"
    )
    save_mgr_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Core/CWSaveManager.cpp"
    )
    cog_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWNPCCognitiveComponent.cpp"
    )
    interactable_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Interaction/CWInteractableActor.cpp"
    )

    for token in (
        'TEXT("Interactables")',
        'TEXT("MapName")',
        'TEXT("PackID")',
        "GetActiveQuestsSnapshot",
        "CancelAllRequests()",
        "CancelAllInFlightForLoad()",
        "ResetRuntimeStateForLoad()",
        "ApplySavedState(",
        "CloseAllModalStates()",
    ):
        assert token in serializer_cpp, f"CWSaveSerializer.cpp missing {token}"

    assert "FString MapName;" in save_mgr_h
    assert "FString PackID;" in save_mgr_h
    assert 'TryGetStringField(TEXT("PackID"), OutMeta.PackID)' in save_mgr_cpp
    assert "void UCWNPCCognitiveComponent::ResetRuntimeStateForLoad()" in cog_cpp
    assert "void ACWInteractableActor::ApplySavedState(" in interactable_cpp


def test_ui_hud_skips_double_inventory_refresh_and_retires_dead_canvas_draw() -> None:
    overlays = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_HudOverlays.cpp"
    )
    assert "RootInventoryController" not in overlays
    assert "RootDialogueController" not in overlays
    assert "bShowCharacterSheetPanel || bLastCharacterSheetVisible" in overlays
    assert "bShowQuestLogPanel || bLastQuestLogVisible" in overlays
    assert "bShowPausePanel || bLastPauseVisible" in overlays

    hud_h = code_without_comments("Source/TheCovertWeb/Public/Core/CWHUD.h")
    hud_cpp = code_without_comments("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    for dead_fn in (
        "DrawUIKitTexture",
        "DrawUIKitBrush",
        "DrawUIKitTagPill",
        "DrawUIKitIcon",
        "DrawUIKitBar",
        "DrawShadowedText",
        "DrawTextCentered",
    ):
        assert dead_fn not in hud_h, f"CWHUD.h still declares dead {dead_fn}"
        assert dead_fn not in hud_cpp, f"CWHUD.cpp still defines dead {dead_fn}"


def test_special_stats_deprecated_shadow_memory_retired() -> None:
    stats_h = code_without_comments(
        "Source/TheCovertWeb/Public/Simulation/CWSpecialStatsComponent.h"
    )
    stats_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Simulation/CWSpecialStatsComponent.cpp"
    )
    dispatcher_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Interaction/CWInteractionFlowDispatcher.cpp"
    )
    assert "UE_DEPRECATED" not in stats_h
    for retired in (
        "RecordGrievance",
        "RecordFavor",
        "AnchorLedger",
        "RecentWindow",
        "SemanticEntries",
        "AddMemory",
        "AddSemanticPayload",
    ):
        assert retired not in stats_h, f"CWSpecialStatsComponent.h still has {retired}"
        assert retired not in stats_cpp, f"CWSpecialStatsComponent.cpp still has {retired}"
    assert "AnchorLedger" not in dispatcher_cpp
    assert stats_cpp.count("GetMaxDeterrenceSeverity") >= 2


def test_llm_transport_lifecycle_and_cancellation_are_safe() -> None:
    transport_h = code_without_comments(
        "Source/TheCovertWeb/Public/Dialogue/CWLLMTransportClient.h"
    )
    transport_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWLLMTransportClient.cpp"
    )
    assert "BeginDestroy() override;" in transport_h
    assert "void UCWLLMTransportClient::BeginDestroy()" in transport_cpp
    assert "RemoveAndCopyValue(RequestId, RequestToCancel)" in transport_cpp
    assert "MoveTemp(ActiveRequests)" in transport_cpp
    assert "if (!WeakThis.IsValid())" in transport_cpp
    assert "bool bWasActive = true;" not in transport_cpp

    strategy_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp"
    )
    arbiter_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp"
    )
    assert "GM->SemanticProvider->CancelRequest(ReqId)" in strategy_cpp
    assert "Cog->bHasInFlightRequest = false" in strategy_cpp
    assert "GM->SemanticProvider->CancelRequest(ReqId)" in arbiter_cpp
    assert (
        "GM->SemanticProvider->GetOrCreateTransportClient() && "
        "GM->SemanticProvider->GetOrCreateTransportClient()->HasConfiguredApiKey()"
        in arbiter_cpp
    )


def test_save_load_integrity_fixes_are_locked() -> None:
    save_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp"
    )
    for token in (
        'TEXT("UnassignedStatPoints")',
        'TEXT("NPCGuid")',
        'TEXT("SceneBarriers")',
        'TEXT("CrisisActive")',
        'TEXT("CrisisRemainingSeconds")',
        'TEXT("WorldClockTimeScale")',
        'TEXT("WorldClockPaused")',
        "RestoreCrisisState(",
        "SavedWorldItemsByID",
        'if (!bDead && NPCObj->HasField(TEXT("BehaviorPackage")))',
    ):
        assert token in save_cpp, f"CWSaveSerializer.cpp missing {token}"
    assert "StoredChecksumVal != 0.0" not in save_cpp
    assert "BakChecksumVal" in save_cpp

    ws_ser = code_without_comments(
        "Source/TheCovertWeb/Private/Simulation/CWWorldStateSerializer.cpp"
    )
    assert 'SetStringField(TEXT("LastUpdatedSeqID")' in ws_ser
    assert "FCString::Atoi64(*SeqStr)" in ws_ser

    quest_web = code_without_comments(
        "Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp"
    )
    assert "PendingEscalations.Empty();" in quest_web


def test_dialogue_csv_path_currency_parser_and_legacy_names_fixed() -> None:
    assembler = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp"
    )
    assert 'TEXT("Data/Narrative/CWDialogueRuleDB.csv")' in assembler
    assert "Narrative/DataTables/CWDialogueRuleDB.csv" not in assembler

    session = "\n".join(
        code_without_comments(path)
        for path in (
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.h",
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp",
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp",
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp",
        )
    )
    assert "ParseCurrencyAmount(" in session
    assert "ParseFirstInteger" not in session
    assert 'TEXT("OpeningPrompt")' not in session
    assert 'TEXT("Access_EscapeVent")' not in session
    assert 'TEXT("Claim_LawTargetsRival")' not in session

    types_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueTypes.cpp"
    )
    for legacy_name in ("库尼什", "拉迪姆", "阿廖娜", "弗里茨"):
        assert legacy_name not in types_cpp, f"CWDialogueTypes.cpp still has legacy name {legacy_name}"


def test_two_beat_and_action_service_guards() -> None:
    two_beat = code_without_comments(
        "Source/TheCovertWeb/Private/Interaction/CWTwoBeatExecutionService.cpp"
    )
    assert "ActingNPC->IsDead()" in two_beat
    assert "int32 MovedCount = 0;" in two_beat
    assert "if (bFoundPoison || bFoundCipher)" in two_beat
    assert "Beat2_Dispatch_%s" in two_beat

    action_svc = code_without_comments(
        "Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp"
    )
    assert "const FCWContentItemSpec* DocSpec = Registry ? Registry->FindItemSpec(ItemID) : nullptr;" in action_svc


def test_ui_probe_console_commands_excluded_from_shipping() -> None:
    panel_text = source("Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem_PanelProbes.cpp")
    assert panel_text.count("#if !UE_BUILD_SHIPPING") == 1
    assert "#endif // !UE_BUILD_SHIPPING" in panel_text
    for path in (
        "Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem_Stage2Probe.cpp",
        "Source/TheCovertWeb/Private/UI/CWUIManagerSubsystem_Stage3Probe.cpp",
    ):
        text = source(path)
        cmd_count = text.count("static FAutoConsoleCommandWithWorld ")
        assert cmd_count > 0, f"{path} expected console commands"
        assert text.count("#if !UE_BUILD_SHIPPING") == cmd_count, path
        assert text.count("#endif") >= cmd_count, path


def test_hud_modal_cleanup_and_ai_logic_fixes() -> None:
    hud_cpp = code_without_comments("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    ctor = hud_cpp.split("ACWHUD::ACWHUD()", 1)[1].split("void ACWHUD::CloseAllModalStates()", 1)[0]
    assert "NotifyDialogueEnded" not in ctor
    close_all = hud_cpp.split("void ACWHUD::CloseAllModalStates()", 1)[1].split("\n}", 1)[0]
    assert "CloseDialogue();" in close_all
    assert "CurrentPickpocketNPC = nullptr;" in close_all
    assert "PC->SetPause(false)" in close_all

    mem_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCMemoryComponent.cpp")
    assert "MaxSemanticMemoryCapacity" in mem_cpp

    kp_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWKnowledgePropagationSubsystem.cpp")
    assert "FactionTag.GetTagName()" in kp_cpp

    esc_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWTerritoryEscalationComponent.cpp")
    assert "const bool bPerceivesPlayer = OwnerNPC->PerceptionComponent &&" in esc_cpp

    tactics_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWAICombatTactics.cpp")
    assert "GetPlayerPawn(AI->GetWorld(), 0)" not in tactics_cpp.split("1.", 1)[1][:350]


def test_hud_root_modal_hosts_have_no_dead_fallback_trees() -> None:
    for path in (
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_PauseMenu.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_CharacterSheet.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Inventory.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Looting.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_QuestLog.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Map.cpp",
    ):
        text = code_without_comments(path)
        assert "ConstructWidget" not in text, f"{path} must not contain fallback ConstructWidget"
        assert len(text.splitlines()) <= 160, f"{path} grew unexpectedly: {len(text.splitlines())} lines"

    dialogue_text = code_without_comments("Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Dialogue.cpp")
    assert dialogue_text.count("ConstructWidget") == 1  # single WBP instantiation fallback guard
    assert len(dialogue_text.splitlines()) <= 100

    root_h = code_without_comments("Source/TheCovertWeb/Public/UI/CWHUDRootWidget.h")
    for dead in ("RootInventoryController", "RootDialogueController", "BuildSaveBrowser", "BuildLoadBrowser", "BuildPickpocketing"):
        assert dead not in root_h, f"CWHUDRootWidget.h still declares dead {dead}"

    inv_overlay = code_without_comments("Source/TheCovertWeb/Private/Core/HUD/CWHUDInventoryOverlay.cpp")
    assert "HUD->bIsDialogueActive || HUD->bIsCharacterSheetActive" in inv_overlay


def test_v4_root_cause_fixes_are_locked() -> None:
    ds = "\n".join(
        code_without_comments(path)
        for path in (
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp",
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp",
            "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp",
        )
    )
    assert 'TEXT("Claim_SuspectContraband")' not in ds
    assert 'TEXT("SuspectContrabandRuleKey")' in ds

    perc = code_without_comments("Source/TheCovertWeb/Private/Character/CWNPCPerceptionComponent.cpp")
    for trace_name in ("NPCSoundTrace", "NPCVisionTrace", "PerceptionVisTrace"):
        assert f'TEXT("{trace_name}"), false' in perc

    llm = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWLLMTransportClient.cpp")
    assert "MaxTraceLogBytes" in llm

    strat_p = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyServicePipeline.cpp")
    arb = code_without_comments("Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp")
    assert "RecordLLMFailure(NowTime);" not in strat_p.split("ECWCognitiveRejectReason::SchemaInvalid", 1)[0][-80:]
    assert "RecordNetworkFailure(NowTime);" not in arb.split("if (!Verdict.bApproved)", 1)[1][:220]

    sp = code_without_comments("Source/TheCovertWeb/Private/Simulation/CWSpatialRegistrySubsystem.cpp")
    prune = sp.split("void UCWSpatialRegistrySubsystem::PruneStaleEntriesIfNeeded() const", 1)[1]
    for container in ("NPCByID", "NPCGrid", "RegisteredInteractableEntries", "InteractableByID", "InteractableGrid"):
        assert container in prune, f"PruneStaleEntriesIfNeeded missing {container}"

    esc = code_without_comments("Source/TheCovertWeb/Private/AI/CWTerritoryEscalationComponent.cpp")
    assert "TrespassBountyCooldownSec" in esc

    qw_h = code_without_comments("Source/TheCovertWeb/Public/Simulation/Quest/CWQuestWebSubsystem.h")
    qw_cpp = code_without_comments("Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp")
    assert "DeferredReentrancyEvents" in qw_h
    assert "MaxDrainPasses" in qw_cpp

    ws_ser = code_without_comments("Source/TheCovertWeb/Private/Simulation/CWWorldStateSerializer.cpp")
    assert 'SetArrayField(TEXT("EventLog")' in ws_ser
    assert 'TryGetArrayField(TEXT("EventLog")' in ws_ser

    vp = source("Source/TheCovertWeb/Private/Core/Scene/CWVisualProbeSubsystem.cpp")
    assert vp.count("#if UE_BUILD_SHIPPING") == 5


def test_v5_audit_fixes_are_locked() -> None:
    qw_h = code_without_comments("Source/TheCovertWeb/Public/Simulation/Quest/CWQuestWebSubsystem.h")
    qw_cpp = code_without_comments("Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp")
    assert "bIsDrainingDeferredEvents" in qw_h
    assert "if (!bIsDrainingDeferredEvents)" in qw_cpp

    ws_ser = code_without_comments("Source/TheCovertWeb/Private/Simulation/CWWorldStateSerializer.cpp")
    reset_idx = ws_ser.index("State->EventLog.Reset();")
    if_idx = ws_ser.index('TryGetArrayField(TEXT("EventLog")', reset_idx - 120)
    assert reset_idx < if_idx

    save_ser = source("Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp")
    assert "主存档缺少 Header/Checksum/Payload 字段" in save_ser

    strat_p = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyServicePipeline.cpp")
    assert "bCallbackCompleted" in strat_p
    assert "bDispatchReturned" in strat_p
    arb_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp")
    assert "bDispatchReturned" in arb_cpp

    mem_h = code_without_comments("Source/TheCovertWeb/Public/AI/CWNPCMemoryComponent.h")
    mem_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCMemoryComponent.cpp")
    plan_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCPlannerComponent.cpp")
    assert "const FString& ExpectedValue = FString(), int32 Threshold = 0" in mem_h
    assert "R.Predicate.ExpectedValue.Equals(ExpectedValue" in mem_cpp
    assert "R.Predicate.Threshold < Threshold" in mem_cpp
    assert "HasMatchingPredicateMemory(P.Op, P.SubjectID, P.TagOrKey, P.ExpectedValue, P.Threshold)" in plan_cpp


def test_dialogue_shallow_tree_fallback_warning_and_causal_refresh_locked() -> None:
    pack_types = code_without_comments("Source/TheCovertWeb/Public/Core/CWContentPackTypes.h")
    assert "FName ParentAnchorID = NAME_None;" in pack_types

    scene_def = code_without_comments("Source/TheCovertWeb/Private/Core/Scene/CWSceneDefinitionDataAsset.cpp")
    assert 'A.ParentAnchorID = FName(*ReadString(AObj, TEXT("ParentAnchorID")));' in scene_def

    assembler = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp")
    assert 'Rule miss -> Fallback_Default' in assembler

    # v7 已将 UCWDialogueSession 拆分为 Choices / Actions 实现文件，契约断言随实现归属拆分
    choices = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    assert "Anchor.ParentAnchorID.IsNone()" in choices
    actions = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")
    assert "GetValidSituationComment()" in actions

    cog_types = code_without_comments("Source/TheCovertWeb/Public/AI/CWCognitiveTypes.h")
    assert "FString SituationComment;" in cog_types

    cog_h = code_without_comments("Source/TheCovertWeb/Public/AI/CWNPCCognitiveComponent.h")
    cog_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCCognitiveComponent.cpp")
    assert "FString CachedSituationComment;" in cog_h
    assert "FString GetValidSituationComment() const;" in cog_h
    assert "CachedSituationComment.Empty();" in cog_cpp

    provider = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWHttpSemanticProvider.cpp")
    assert "situation_comment" in provider

    validator = code_without_comments("Source/TheCovertWeb/Private/Interaction/CWActionValidatorCognitive.cpp")
    assert 'TEXT("situation_comment")' in validator
    assert "SanitizeCognitiveLine(Proposal.SituationComment, 100, CleanSituation)" in validator

    pipeline = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyServicePipeline.cpp")
    assert "P.SituationComment" in pipeline

    strategy = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    assert 'TEXT("Act.Faction.ReputationChanged")' in strategy
    assert 'TEXT("Act.Quest.Mutated")' in strategy
    assert "TActorIterator" not in strategy

    nar_bench = code_without_comments("Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkNarrativeSuite.cpp")
    assert 'TEXT("OpeningPrompt")' not in nar_bench


def test_v7_fnv_dialogue_ui_and_two_level_menu_locked() -> None:
    gen = source("Scripts/ui/generate_dialogue_wbp.py")
    assert "ChoiceRow" not in gen, "2x2 ChoiceRow matrix must be replaced by FNV single-column list"
    assert "for i in range(6):" in gen
    assert "ChoicesTopDivider" in gen

    widget_h = code_without_comments("Source/TheCovertWeb/Public/UI/CWDialogueWidget.h")
    assert "MaxChoiceSlots = 6" in widget_h
    assert "GetChoiceSlotCount()" in widget_h

    hud_h = code_without_comments("Source/TheCovertWeb/Public/Core/CWHUD.h")
    assert "MaxVisibleDialogueChoices = 6;" in hud_h

    vm_h = code_without_comments("Source/TheCovertWeb/Public/UI/CWDialogueViewModel.h")
    for field in ("bool bEnabled = true;", "bool bIsVisited = false;", "bool bIsSubmenuNavigation = false;", "bool bInSubmenu = false;"):
        assert field in vm_h, f"Missing {field} in CWDialogueViewModel.h"

    choices_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    root_fn = choices_cpp.split("BuildRootChoices() const", 1)[1].split("BuildSecondaryActionChoices() const", 1)[0]
    sec_fn = choices_cpp.split("BuildSecondaryActionChoices() const", 1)[1]
    assert "SubmenuEvidenceActionsID" in root_fn
    for hidden_action in ("Dyn_Present_", "Dyn_Claim_", "Dyn_Action_InspectTarget_", "Dyn_Action_ProvokeRival"):
        assert hidden_action not in root_fn, f"{hidden_action} must not be exposed in root dialogue choices"
        assert hidden_action in sec_fn, f"{hidden_action} must be inside BuildSecondaryActionChoices"

    input_cpp = code_without_comments("Source/TheCovertWeb/Private/Character/CWCharacter_Input.cpp")
    assert "IsInSubmenu()" in input_cpp
    assert "ReturnToRootMenu()" in input_cpp


def test_v7_god_class_refactors_and_dead_modal_cleanup_locked() -> None:
    root_h_text = source("Source/TheCovertWeb/Public/UI/CWHUDRootWidget.h")
    assert len(root_h_text.splitlines()) <= 670, f"CWHUDRootWidget.h regrew: {len(root_h_text.splitlines())} lines"
    for dead_struct in (
        "FQuestLogRowWidgets",
        "FDialogueChoiceWidgets",
        "FDialogueHistoryRowWidgets",
        "FLootRowWidgets",
        "FPickpocketRowWidgets",
        "FSaveRowWidgets",
        "FLoadRowWidgets",
        "FInventorySlotWidgets",
        "FCharacterStatRowWidgets",
        "FCharacterSkillRowWidgets",
    ):
        assert dead_struct not in root_h_text, f"Dead struct {dead_struct} still in CWHUDRootWidget.h"

    for split_file in (
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp",
        "Source/TheCovertWeb/Private/Combat/CWCombatComponent.cpp",
        "Source/TheCovertWeb/Private/Combat/CWCombatComponent_Actions.cpp",
        "Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp",
        "Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem_PredicatesAndHooks.cpp",
    ):
        line_count = len(source(split_file).splitlines())
        assert line_count <= 750, f"{split_file} exceeds 750-line modularity budget ({line_count})"


def test_v7_bug_fixes_are_locked() -> None:
    actions_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")
    assert "QueryRuleLineSafe(" in actions_cpp
    assert "GM->TextAssembler->" not in actions_cpp.split("ExecutePresentItem(", 1)[1]

    session_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    assert "CWDialogueLocalization::ResolveSkillDisplayName(Choice.RequiredStatName)" in session_cpp

    ctrl_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWDialogueController.cpp")
    assert "ECWEmotion::Hostile" in ctrl_cpp
    assert "ECWEmotion::Defensive" in ctrl_cpp

    choice_w_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWDialogueChoiceWidget.cpp")
    assert "ChoiceButton->SetIsEnabled(ViewModel.bEnabled)" in choice_w_cpp

    overlay_cpp = code_without_comments("Source/TheCovertWeb/Private/Core/HUD/CWHUDDialogueOverlay.cpp")
    assert "bIsSoftLockedGate" in overlay_cpp
    assert "HUD->CurrentDialogueNPC->DialogueSession->EndSession();" in overlay_cpp

    combat_cpp = code_without_comments("Source/TheCovertWeb/Private/Combat/CWCombatComponent.cpp")
    assert "if (Amount <= 0.0f)" in combat_cpp
    assert "PoiseDamage <= 0.0f" in combat_cpp
    assert "CurrentCombatState == ECWCombatActionState::PoiseBroken" in combat_cpp


def test_global_dialogue_handoff_status_and_inventory_tab_alignment_locked() -> None:
    helper_h = code_without_comments("Source/TheCovertWeb/Public/Dialogue/CWDialogueHandoffHelper.h")
    for token in (
        "enum class ECWItemHandoffRole",
        "SelfIsRecipient",
        "OtherIsRecipient",
        "QuestKeyItemNoHook",
        "ResolveActiveItemHandoff(",
        "ResolveAllActiveItemHandoffs(",
        "ResolveQuestStakeHint(",
        "BuildQuestStateSignature(",
        "HasAnyRelatedQuestMutatedFromInitial(",
        "IsCurrencyItem(",
        '"Currency"',
    ):
        assert token in helper_h, f"Missing {token} in CWDialogueHandoffHelper.h"

    for rel_path in (
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp",
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp",
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp",
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyServicePipeline.cpp",
    ):
        text = code_without_comments(rel_path)
        assert "若是要交付的人在这边" not in text, f"Stale ambiguous fallback remains in {rel_path}"
        assert "ClearStaleShortageBeliefs" not in text, f"Hardcoded Sera belief cleanup remains in {rel_path}"
        assert "NeedsHerbs" not in text and "SupplyCritical" not in text, (
            f"Hardcoded herb belief key remains in {rel_path}"
        )

    session_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    assert "ResolveActiveItemHandoff(" in session_cpp
    assert "ResolveAllActiveItemHandoffs(" in session_cpp
    assert "self_recipient" in session_cpp and "other_recipient" in session_cpp

    strategy_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    assert "ResolveActiveItemHandoff(" in strategy_cpp
    assert "CapturedEpoch" in strategy_cpp and "situation_comment" in strategy_cpp
    assert "%s:%s:%u" in strategy_cpp
    assert "EventSuppressDepth > 0" in strategy_cpp

    setup_cpp = code_without_comments("Source/TheCovertWeb/Private/Core/Scene/CWSceneSetupSubsystem.cpp")
    assert "PushEventSuppression()" in setup_cpp and "PopEventSuppression()" in setup_cpp

    cog_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCCognitiveComponent.cpp")
    assert "GetValidGreetingBriefForState(" in cog_cpp
    assert "GetValidDynamicOptionsForState(" in cog_cpp
    assert "CachedQuestStateSignature != CurrentQuestSignature" in cog_cpp

    choices_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    assert "bAncestorsValid" in choices_cpp

    snapshot_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceSnapshot.cpp")
    assert "ResolveQuestStakeHint(" in snapshot_cpp
    assert "Out.SituationComment" in snapshot_cpp

    assembler_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWTextAssembler.cpp")
    assert "RequiredTruthKey" in assembler_cpp
    assert "SpeakerRoleTag" in assembler_cpp
    assert "ConditionGroups" in assembler_cpp
    assert "EvaluatePredicateGroups(" in assembler_cpp

    expected_tabs = (
        ("全部", "UI_Cat_All"),
        ("消耗品", "UI_Cat_Consumable"),
        ("文书", "UI_Cat_Document"),
        ("证物", "UI_Cat_Evidence"),
        ("财货", "UI_Cat_Misc"),
    )
    inv_gen = source("Scripts/ui/generate_inventory_screen_wbp.py")
    inv_ctrl = code_without_comments("Source/TheCovertWeb/Private/UI/CWInventoryController.cpp")
    for label, icon_id in expected_tabs:
        assert f'("{label}", "{icon_id}")' in inv_gen, f"Tab mismatch in generate_inventory_screen_wbp.py: {label}/{icon_id}"
        assert label in inv_ctrl and icon_id in inv_ctrl, f"Tab mismatch in CWInventoryController.cpp: {label}/{icon_id}"
    assert "UniformGridPanel" not in inv_gen
    assert "ScrollBox" in inv_gen and "SlotScroll" in inv_gen and "VerticalBox" in inv_gen

    inv_h = code_without_comments("Source/TheCovertWeb/Public/UI/CWInventoryScreenWidget.h")
    assert "TObjectPtr<UVerticalBox> SlotGrid" in inv_h
    assert "TObjectPtr<UScrollBox> SlotScroll" in inv_h
    assert "UUniformGridPanel" not in inv_h

    manifest = json.loads(source("Scripts/ui/wbp_cutover_manifest.json"))
    inv_controls = [
        entry
        for widget in manifest.get("widgets", [])
        if widget.get("widget_name") == "WBP_CWInventoryScreen"
        for entry in widget.get("controls", [])
    ]
    if not inv_controls:
        raw_manifest = source("Scripts/ui/wbp_cutover_manifest.json")
        assert '"UUniformGridPanel"' not in raw_manifest
        assert '"SlotGrid"' in raw_manifest and '"UVerticalBox"' in raw_manifest
    else:
        slot_grid = next(c for c in inv_controls if c.get("name") == "SlotGrid")
        assert slot_grid.get("type") == "UVerticalBox"


def test_one_shot_causal_ripple_and_dialogue_freeze_locked() -> None:
    ripple_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceRipple.cpp"
    )
    for token in (
        "ClearAllDialogueCaches()",
        "ScheduleOrDispatchCausalRipple(",
        "CollectRippleAudience(",
        "ApplyCausalRippleJson(",
        "ApplyDeterministicCausalRipple(",
        "bSuppressEventReentrancy = true;",
        "Belief.Ripple.",
    ):
        assert token in ripple_cpp, f"Missing {token} in CWNPCStrategyServiceRipple.cpp"

    strategy_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp"
    )
    assert "ScheduleOrDispatchCausalRipple(" in strategy_cpp
    assert "ContainsInternalIdentifierToken(" in strategy_cpp
    assert 'TEXT("Q1_")' not in strategy_cpp

    snapshot_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceSnapshot.cpp"
    )
    assert "IsQuestRelatedToNPC(" in snapshot_cpp
    assert 'TEXT("Q1_")' not in snapshot_cpp

    session_h = code_without_comments(
        "Source/TheCovertWeb/Public/Dialogue/CWDialogueSession.h"
    )
    assert "SessionDealTerms" in session_h and "SessionDealProposal" in session_h

    session_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp"
    )
    ai_idx = session_cpp.index("else if (!CachedAIGreeting.IsEmpty())")
    cond_idx = session_cpp.index("else if (bMatchedConditionalGreeting")
    assert ai_idx < cond_idx, "Fresh AI emergent greeting must take precedence over static conditional fallback"

    choices_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp"
    )
    assert "SessionDealTerms" in choices_cpp
    assert "Cog->ActiveDealTerms" not in choices_cpp
    assert "Dyn_Action_BuyItem_" in choices_cpp
    assert "Dyn_Action_BuyLockpick" not in choices_cpp
    assert "Dyn_Action_OpenVent" not in choices_cpp

    actions_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp"
    )
    assert "Dyn_Action_BuyItem_" in actions_cpp
    assert "Dyn_Action_BuyLockpick" not in actions_cpp
    assert "Dyn_Action_OpenVent" not in actions_cpp

    inv_ctrl = code_without_comments(
        "Source/TheCovertWeb/Private/UI/CWInventoryController.cpp"
    )
    assert "SelectedMeta.bUsable || SelectedMeta.bReadable" in inv_ctrl
    assert "Item_SedativeVial" not in inv_ctrl

    kp_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWKnowledgePropagationSubsystem.cpp"
    )
    assert "RelationNotes" in kp_cpp
    assert "Faction.Civilian" not in kp_cpp

    setup_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Core/Scene/CWSceneSetupSubsystem.cpp"
    )
    assert "ClearAllDialogueCaches()" in setup_cpp
    assert "ClearReplayCacheForNewSession()" in setup_cpp

    quest_web_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp"
    )
    assert 'Tag.StartsWith(TEXT("Act.Zone.ControlChanged"))' in quest_web_cpp
    assert 'Tag.StartsWith(TEXT("Act.Zone."))' not in quest_web_cpp
    assert "Outcome.FailedByInvalidation" in quest_web_cpp
    assert "KeyItemDestroyed" in strategy_cpp

    arbiter_cpp = code_without_comments(
        "Source/TheCovertWeb/Private/AI/CWQuestArbiterService.cpp"
    )
    assert "HasActiveSalvageObjective" in arbiter_cpp
    assert "TryDeliverProactiveGiftOnOpen" in session_cpp
    assert "TryDeliverProactiveGiftOnOpen" in actions_cpp
    assert "SeenHookLabels" in choices_cpp
    assert "IsAnchorQuestEnded" in choices_cpp
    for cat in ("QuestResolved", "QuestFailed", "KeyItemDestroyed", "NPCKilled", "GateOpened", "ZoneControlChanged"):
        assert f'TEXT("{cat}")' in strategy_cpp or f'TEXT("{cat}")' in ripple_cpp


def test_runtime_has_no_level_specific_hardcoding_or_price_multiplier() -> None:
    forbidden_literals = (
        "黑河镇商路图",
        "黑河商路 · 当前委托",
        "商路与码头",
        "商路上都在议论",
        "Item_RoyalPass",
        "Item_StableKey",
        "Gate_StableExit",
        "Item_BlackmailReward",
        "Belief.Player.PoisonIsAconite",
        "乌头碱",
        "Truth.Vent.Unlocked",
        "Item_Lockpick_Kit",
        "ResolveZonePriceMultiplier",
        "本区计价",
    )
    scan_dirs = ("AI", "Dialogue", "Interaction", "UI")
    violations: list[str] = []
    for sub in scan_dirs:
        for path in sorted((ROOT / "Source" / "TheCovertWeb" / "Private" / sub).rglob("*")):
            if path.suffix not in {".h", ".cpp"}:
                continue
            rel = path.relative_to(ROOT).as_posix()
            txt = code_without_comments(rel)
            for token in forbidden_literals:
                if token in txt:
                    violations.append(f"{rel}: forbidden hardcoded token {token!r}")
    assert violations == [], f"Level-specific hardcoding detected in runtime C++: {violations}"


def test_all_runtime_gameplay_tags_registered_in_default_ini() -> None:
    ini_text = source("Config/DefaultGameplayTags.ini")
    assert "ImportTagsFromConfig=True" in ini_text
    assert "+GameplayTags=(" not in ini_text, (
        "UGameplayTagsSettings reads +GameplayTagList=(...), not +GameplayTags=(...)"
    )
    registered = set(re.findall(r'\+GameplayTagList=\(Tag="([^"]+)"', ini_text))
    missing: list[str] = []
    for path in sorted((ROOT / "Source" / "TheCovertWeb").rglob("*")):
        if path.suffix not in {".h", ".cpp", ".inl"}:
            continue
        rel = path.relative_to(ROOT).as_posix()
        txt = code_without_comments(rel)
        for m in re.finditer(r'RequestGameplayTag\s*\(\s*(?:FName\s*\(\s*)?TEXT\("([^"]+)"\)', txt):
            tag = m.group(1)
            if tag not in registered:
                missing.append(f"{rel}: {tag}")
    assert missing == [], f"Unregistered GameplayTags silently evaluate to EmptyTag: {missing}"


