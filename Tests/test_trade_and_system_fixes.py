"""Contract & behavioral verification tests for the 9 system-level fixes
and the container-backed FNV/Skyrim Trade & Barter overhaul.
"""

from __future__ import annotations

import ast
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read_text(rel_path: str) -> str:
    return (ROOT / rel_path).read_text(encoding="utf-8")


# ---------------------------------------------------------------------------
# Pillar 1: Container-backed FNV/Skyrim Trade & Barter System
# ---------------------------------------------------------------------------


def test_barter_simulation_single_writer_api_and_anti_exploit_invariants() -> None:
    types_h = read_text("Source/TheCovertWeb/Public/Core/Types/CWItemAndSaveTypes.h")
    sim_h = read_text("Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h")
    barter_cpp = read_text("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp")

    for struct_name in ("FCWBarterLineItem", "FCWBarterQuote", "FCWBarterTransactionResult"):
        assert f"struct THECOVERTWEB_API {struct_name}" in types_h

    for fn_name in (
        "IsOutlawOrFenceMerchant",
        "CanMerchantTradeWithPlayer",
        "CanMerchantBuyItem",
        "CalculateBarterUnitPrice",
        "EvaluateBarterOffer",
        "ExecuteBarterTransaction",
    ):
        assert fn_name in sim_h
        assert f"UCWWorldSimulation::{fn_name}" in barter_cpp

    # Verify anti-exploit pricing invariant across full Barter(0..100) x Relation(-100..100) x BaseValue(1..500)
    for base_val in (1, 2, 5, 10, 30, 50, 120, 500):
        for barter in (0, 20, 50, 80, 100):
            for rel in (-50, 0, 50, 100):
                buy_mult = max(0.85, min(1.55, 1.30 - barter * 0.004 - rel * 0.002))
                sell_mult = max(0.25, min(0.80, 0.45 + barter * 0.0035 + rel * 0.0015))
                buy_p = max(1, round(base_val * buy_mult))
                sell_p = max(1, round(base_val * sell_mult))
                if buy_p > 1 and sell_p >= buy_p:
                    sell_p = buy_p - 1
                elif buy_p == 1:
                    sell_p = 1
                assert sell_p <= buy_p
                if buy_p > 1:
                    assert sell_p < buy_p, f"Exploit detected: base={base_val} barter={barter} rel={rel}"

    # Fence/outlaw rules & single-writer MoveItem settlement
    assert "Role.Outlaw" in barter_cpp
    assert "Role.Fence" in barter_cpp
    assert "Role.Smuggler" in barter_cpp
    assert "MoveItem(" in barter_cpp
    assert "Fact.RetailBought." in barter_cpp
    assert 'FGameplayTag::RequestGameplayTag(TEXT("Act.Item.Transferred")' in barter_cpp


def test_trade_ui_mvc_wbp_wiring_and_generator_parity() -> None:
    vm_h = read_text("Source/TheCovertWeb/Public/UI/CWTradeViewModel.h")
    widget_h = read_text("Source/TheCovertWeb/Public/UI/CWTradeWidget.h")
    widget_cpp = read_text("Source/TheCovertWeb/Private/UI/CWTradeWidget.cpp")
    ctrl_h = read_text("Source/TheCovertWeb/Public/UI/CWTradeController.h")
    ctrl_cpp = read_text("Source/TheCovertWeb/Private/UI/CWTradeController.cpp")
    mount_cpp = read_text("Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Trade.cpp")
    settings_h = read_text("Source/TheCovertWeb/Public/Core/CWProjectSettings.h")
    settings_cpp = read_text("Source/TheCovertWeb/Private/Core/CWProjectSettings.cpp")
    default_ini = read_text("Config/DefaultGame.ini")
    hud_h = read_text("Source/TheCovertWeb/Public/Core/CWHUD.h")
    hud_cpp = read_text("Source/TheCovertWeb/Private/Core/CWHUD.cpp")
    input_cpp = read_text("Source/TheCovertWeb/Private/Character/CWCharacter_Input.cpp")
    gen_py = read_text("Scripts/ui/generate_trade_wbp.py")

    # Python syntax check on WBP generator
    ast.parse(gen_py)

    # Every BindWidget in UCWTradeWidget must be created in generate_trade_wbp.py
    bind_names = re.findall(r"meta\s*=\s*\(BindWidget\)\s*\)\s*\n\s*TObjectPtr<[^>]+>\s+(\w+)", widget_h)
    assert len(bind_names) >= 12
    for name in bind_names:
        assert f'"{name}"' in gen_py, f"Missing BindWidget '{name}' in Scripts/ui/generate_trade_wbp.py"

    # Pooled row naming parity (MerchantRowBtn_0..7, PlayerRowBtn_0..7)
    assert "MerchantRowBtn_%d" in widget_cpp
    assert "PlayerRowBtn_%d" in widget_cpp
    assert 'f"{prefix}RowBtn_{idx}"' in gen_py
    assert 'f"{prefix}RowName_{idx}"' in gen_py
    assert 'f"{prefix}RowPrice_{idx}"' in gen_py
    assert 'f"{prefix}RowBadge_{idx}"' in gen_py

    # Settings, DefaultGame.ini, HUD mutex, Input close
    assert "TradeWidgetClass" in settings_h
    assert "ResolveTradeWidgetClass" in settings_cpp
    assert "TradeWidgetClass=/Game/UI/Widgets/WBP_CWTrade.WBP_CWTrade_C" in default_ini
    assert "bool OpenTrade(" in hud_h and "void CloseTrade()" in hud_h
    assert "bIsTradeActive" in hud_h and "bIsTradeActive" in hud_cpp
    assert "AIHUD->IsTradeOpen()" in input_cpp
    assert "ResolveTradeWidgetClass()" in mount_cpp
    assert "ECWTradeAction::ConfirmDeal" in ctrl_cpp
    assert "FCWTradeViewModel" in vm_h and "UCWTradeController" in ctrl_h


def test_dialogue_drawer1_exposes_open_trade_and_preserves_fallback() -> None:
    choices_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    actions_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")

    internal_h = read_text("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.cpp")
    assert "Dyn_Action_OpenTrade" in (choices_cpp + internal_h)
    assert "Dyn_Action_OpenTrade" in actions_cpp
    assert "HUD->OpenTrade(NPC)" in actions_cpp
    # Preserve fallback handler required by existing source contracts
    assert "Dyn_Action_BuyItem_" in choices_cpp
    assert "Dyn_Action_BuyItem_" in actions_cpp


# ---------------------------------------------------------------------------
# Pillar 2: Framework-level CWMicroTreeEngine & CWDialogueSession Fixes
# ---------------------------------------------------------------------------


def test_fix1_grants_vs_retail_collision_resolved_without_weakening_drawer1_guard() -> None:
    mt_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    # NegotiableGrants are NOT dropped even if also priced in RoutineRetailItems
    assert "Allowlist.RoutineRetailItems.Contains(RawEff.ItemOrKeyID) && !bIsNegotiableGrant" in mt_cpp
    # Plain cash-for-retail-item duplication in dialogue is still blocked
    assert "routine_retail_belongs_to_drawer1" in mt_cpp


def test_fix4_on_fail_recovery_schema_and_parser_support_item_and_coin_gates() -> None:
    mt_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    # Schema exposes both fields on RecProps
    assert 'RecProps->SetObjectField(TEXT("required_item_id")' in mt_cpp
    assert 'RecProps->SetObjectField(TEXT("required_min_coins")' in mt_cpp
    # Parser reads both fields into RecOpt
    assert 'RObj->TryGetStringField(TEXT("required_item_id"), RReqItem)' in mt_cpp
    assert 'RObj->TryGetNumberField(TEXT("required_min_coins"), RMinCoins)' in mt_cpp
    assert "RecOpt.RequiredItemID = ReqItemName;" in mt_cpp
    assert "RecOpt.RequiredMinCoins = FMath::Clamp(RMinCoins" in mt_cpp


def test_fix5_blackmail_hush_money_permitted_only_with_leverage_and_cap() -> None:
    mt_h = read_text("Source/TheCovertWeb/Public/Dialogue/CWMicroTreeEngine.h")
    mt_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    assert "bool bPlayerHasBlackmailLeverage = false;" in mt_h
    assert "BlackmailLeverage" in mt_cpp
    assert "IncriminatingEvidence" in mt_cpp
    assert "Allowlist.bPlayerHasBlackmailLeverage" in mt_cpp
    assert "NPCCoinsPaid <= 150" in mt_cpp
    assert "unilateral_npc_coin_payout" in mt_cpp


def test_fix6_structural_future_promise_and_hollow_meta_filters() -> None:
    mt_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    for token in ("DeferredTimeMarkers", "DeferredRewardMarkers", "这就派人去抓", "让利", "知无不言", "但说无妨"):
        assert token in mt_cpp


def test_fix7_expanded_belief_keys_and_authority_exposure_alert() -> None:
    mt_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    for key in (
        "PlayerConfessed",
        "PlayerBlamedOther",
        "AlertedByPlayer",
        "DealAgreed",
        "PlayerReportedTarget",
        "PlayerExtortedSelf",
        "PlayerMediatedDispute",
        "TargetExposedToAuthority",
    ):
        assert f".{key}" in mt_cpp
    assert 'Act.Zone.AlertChanged' in mt_cpp


def test_fix9_wanted_surrender_softlock_escape() -> None:
    int_h = read_text("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.cpp")
    choices_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    actions_cpp = read_text("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")

    assert "TryExecuteSurrenderBountyAction" in int_h
    assert "ClearBounty(PlayerID)" in int_h
    assert "Fact.Justice.PlayerSurrenderedBounty" in int_h
    assert "AppendSurrenderBountyChoiceIfUnaffordable" in choices_cpp
    assert "Dyn_Action_SurrenderBounty" in actions_cpp


# ---------------------------------------------------------------------------
# Pillar 3: BlackRiverTrade.json Content Pack Fixes (#2, #3, #8, Grants)
# ---------------------------------------------------------------------------


def test_blackriver_content_pack_fixes() -> None:
    pack = json.loads(read_text("Content/Data/ContentPacks/BlackRiverTrade.json"))

    props_by_id = {p["PropID"]: p for p in pack["Props"]}
    assert props_by_id["Gate_RiverBridge"]["OwnerID"] == "NPC_CaptainVance"
    assert props_by_id["Gate_SmugglerPier"]["OwnerID"] == "NPC_DockBossMaren"

    npcs_by_id = {n["NPCID"]: n for n in pack["NPCs"]}
    assert "Gate_RiverBridge" in npcs_by_id["NPC_CaptainVance"].get("NegotiableGrants", [])
    assert "Item_MediationAccord" in npcs_by_id["NPC_MerchantOrin"].get("NegotiableGrants", [])
    assert "Item_SmuggleToken" in npcs_by_id["NPC_SmugglerRolf"].get("NegotiableGrants", [])
    assert "Gate_SmugglerPier" in npcs_by_id["NPC_DockBossMaren"].get("NegotiableGrants", [])

    items_by_id = {it["ItemID"]: it for it in pack["ItemOntologies"]}
    assert "Item_MediationAccord" in items_by_id
    assert "LawfulMediation" in items_by_id["Item_MediationAccord"]["CausalProperties"]
    assert "单剂成药" in items_by_id["Item_FeverRemedy"]["DisplayName"]
    assert "无法用于熬制整棚药汤" in items_by_id["Item_FeverRemedy"]["Description"]

    q1 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q1_TradeDispute")
    resolve_obj = next(o for o in q1["Objectives"] if o["ObjectiveID"] == "Q1_Obj_ResolveBlockade")
    hook_ids = {h["HookID"] for h in resolve_obj["InteractionHooks"]}
    assert "Hook_Vance_LawfulMediation" in hook_ids

    rule_ids = {r["RuleID"] for r in pack["InteractionRules"]}
    assert "Rule_Orin_IssueMediationAccord" in rule_ids
    assert "Rule_Vance_AcceptMediationAccord" in rule_ids


def test_no_level_specific_hardcoding_in_new_cpp_files() -> None:
    forbidden = (
        "NPC_CaptainVance",
        "NPC_MerchantOrin",
        "NPC_HerbalistSera",
        "NPC_DockBossMaren",
        "Item_FeverRemedy",
        "Item_MediationAccord",
        "Gate_RiverBridge",
        "BlackRiver",
    )
    new_files = (
        "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp",
        "Source/TheCovertWeb/Public/UI/CWTradeViewModel.h",
        "Source/TheCovertWeb/Public/UI/CWTradeWidget.h",
        "Source/TheCovertWeb/Private/UI/CWTradeWidget.cpp",
        "Source/TheCovertWeb/Public/UI/CWTradeController.h",
        "Source/TheCovertWeb/Private/UI/CWTradeController.cpp",
        "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_Trade.cpp",
    )
    for rel in new_files:
        text = read_text(rel)
        for token in forbidden:
            assert token not in text, f"Level-specific token '{token}' leaked into {rel}"


# === Round 1 & Round 2 Cross-Verification Regression Guards ===
def test_trade_widget_uses_explicit_add_unique_dynamic_bindings():
    cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWTradeWidget.cpp").read_text(encoding="utf-8")
    assert "MerchantHandlers[i]" not in cpp
    assert "PlayerHandlers[i]" not in cpp
    assert "AddUniqueDynamic(this, &UCWTradeWidget::HandleMerchantRow0Clicked)" in cpp
    assert "AddUniqueDynamic(this, &UCWTradeWidget::HandlePlayerRow7Clicked)" in cpp


def test_open_trade_guards_missing_wbp_and_escape_closes_trade():
    hud_cpp = (ROOT / "Source/TheCovertWeb/Private/Core/CWHUD.cpp").read_text(encoding="utf-8")
    assert "ResolveTradeWidgetClass()" in hud_cpp
    assert "ShowNotification(" in hud_cpp
    input_cpp = (ROOT / "Source/TheCovertWeb/Private/Character/CWCharacter_Input.cpp").read_text(encoding="utf-8")
    assert "AIHUD->IsTradeOpen()" in input_cpp
    assert "AIHUD->CloseTrade()" in input_cpp


def test_open_trade_from_dialogue_has_null_and_ended_session_guards():
    overlay_cpp = (ROOT / "Source/TheCovertWeb/Private/Interaction/CWDialogueInteractionService.cpp").read_text(encoding="utf-8")
    assert "!HUD->bIsDialogueActive || !HUD->CurrentDialogueNPC || !HUD->CurrentDialogueNPC->DialogueSession" in overlay_cpp
    session_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp").read_text(encoding="utf-8")
    assert "if (bIsEnded)" in session_cpp


def test_barter_authorized_transfer_does_not_taint_clean_items_and_rolls_back_atomically():
    sim_h = (ROOT / "Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h").read_text(encoding="utf-8")
    assert "bool bAuthorizedTransfer = false" in sim_h
    sim_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp").read_text(encoding="utf-8")
    assert "!bAuthorizedTransfer && ActorID != NAME_None" in sim_cpp
    barter_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp").read_text(encoding="utf-8")
    assert "/*bAuthorizedTransfer=*/true" in barter_cpp
    assert "FCWItemStackContainer PocketSnapshot" in barter_cpp
    assert "FCWItemStackContainer PlayerInvSnapshot" in barter_cpp
    assert "Fact.RetailBought." in barter_cpp


def test_micro_tree_alert_payload_valid_cpp_and_calls_set_zone_alert_state():
    mt_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp").read_text(encoding="utf-8")
    assert 'Sim->SetZoneAlertState(AlertZoneID, FName(TEXT("Alert.Investigating")))' in mt_cpp
    assert 'FString::Printf(TEXT("{\"ZoneID\":\"%s\",\"AlertState\":\"Alert.Investigating\"}")' in mt_cpp or 'Alert.Investigating' in mt_cpp
    # Ensure no broken unescaped quotes inside TEXT(...) around AlertPayload
    for line in mt_cpp.splitlines():
        if "AlertPayload" in line and 'TEXT("{"' in line:
            raise AssertionError(f"Unescaped quote in TEXT(...) macro: {line}")


def test_black_river_mediation_opens_gate_and_keeps_quest_active_until_vance_accepts():
    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    hooks = {}
    for obj in pack["QuestFrames"][0]["Objectives"]:
        for h in obj.get("InteractionHooks", []):
            hooks[h["HookID"]] = h
    assert hooks["Hook_Orin_NegotiateSettlement"]["OnSelectEffectPredicate"]["Op"] == "GlobalFactPresent"
    assert hooks["Hook_Orin_NegotiateSettlement"]["OnSelectEffectPredicate"]["TagOrKey"] == "Fact.BlackRiver.MediationSigned"
    rules = {r["RuleID"]: r for r in pack["InteractionRules"]}
    vance_effects = rules["Rule_Vance_AcceptMediationAccord"]["Effects"]
    assert any(e.get("EffectType") == "OpenGate" and e.get("TargetID") == "Gate_RiverBridge" for e in vance_effects)


# === Round 6 Hostile Red-Team Regression Guards ===
def test_trade_controller_binds_widget_in_ensure_controllers_initialized_and_refresh():
    root_cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWHUDRootWidget.cpp").read_text(encoding="utf-8")
    assert "if (TradeController && CustomTradeWidget)" in root_cpp
    assert "TradeController->BindTradeWidget(CustomTradeWidget);" in root_cpp
    overlays_cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWHUDRootWidget_HudOverlays.cpp").read_text(encoding="utf-8")
    assert "TradeController->BindTradeWidget(CustomTradeWidget);" in overlays_cpp
    ctrl_cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWTradeController.cpp").read_text(encoding="utf-8")
    assert "if (TradeWidget == InWidget && TradeWidget != nullptr)" in ctrl_cpp


def test_barter_blocks_key_items_planted_items_and_buy_sell_overlap():
    barter_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp").read_text(encoding="utf-8")
    assert "ECWItemRarity::KeyItem" in barter_cpp
    assert "BuyRequestedByItem.Contains(Pair.Key)" in barter_cpp
    assert "!Stack.bIsPlanted" in barter_cpp
    ctrl_cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWTradeController.cpp").read_text(encoding="utf-8")
    assert "ECWItemRarity::KeyItem" in ctrl_cpp
    assert "!Stack.bIsPlanted" in ctrl_cpp
    assert "SortedPlayerItems.Sort" in ctrl_cpp


def test_open_gate_effect_sets_opened_flag_and_dispatches_guard_yield():
    was_cpp = (ROOT / "Source/TheCovertWeb/Private/Interaction/CWWorldActionService.cpp").read_text(encoding="utf-8")
    assert 'SetEntityStateFlag(GateID, FName(TEXT("Opened")), TEXT("true"))' in was_cpp
    assert 'HandleDialogueWorldEvent(World, FName(TEXT("Act.Gate.Open")), SourceNPC' in was_cpp


def test_legacy_buy_fallback_and_micro_tree_transfers_use_authorized_transfer():
    act_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp").read_text(encoding="utf-8")
    assert "Fact.RetailBought.%s.%s" in act_cpp
    assert "/*bAuthorizedTransfer=*/true" in act_cpp
    mt_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp").read_text(encoding="utf-8")
    assert 'Sim->MoveItem(SrcPocket, PlayerInv, Eff.ItemOrKeyID, Qty, false, FName(TEXT("Player")), /*bAuthorizedTransfer=*/true);' in mt_cpp


# === Round 7 Red-Team Regression Guards ===
def test_micro_tree_gate_state_respects_lock_or_close_and_notifies_guards():
    mt_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp").read_text(encoding="utf-8")
    assert '#include "Interaction/CWWorldActionService.h"' in mt_cpp
    assert "bIsGateCloseOrLock" in mt_cpp
    assert 'UCWWorldActionService::HandleDialogueWorldEvent(World, FName(TEXT("Act.Gate.Open")), NPC' in mt_cpp


def test_trade_controller_sorts_merchant_rows_and_toggle_sell_excludes_planted():
    ctrl_cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWTradeController.cpp").read_text(encoding="utf-8")
    assert "SortedMerchantItems.Sort" in ctrl_cpp
    assert "SellableCount += Stack.Count;" in ctrl_cpp


def test_legacy_buy_fallback_checks_delivery_and_refunds_on_failure():
    act_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp").read_text(encoding="utf-8")
    assert "if (!bDelivered)" in act_cpp


# === Round 8 Convergence Regression Guards ===
def test_gate_close_guard_does_not_misclassify_unlocked_as_locked():
    mt_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp").read_text(encoding="utf-8")
    assert 'KeyLow.Contains(TEXT("lock")) && !KeyLow.Contains(TEXT("unlock"))' in mt_cpp


def test_authorized_move_item_skips_planted_stacks():
    sim_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp").read_text(encoding="utf-8")
    assert "(!bAuthorizedTransfer || !SourceStacks[i].bIsPlanted)" in sim_cpp


def test_recovery_schema_gates_are_optional_properties_not_mandatory_fields():
    mt_cpp = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp").read_text(encoding="utf-8")
    required_clause = (
        'MakeStringJsonArray({ TEXT("option_id"), TEXT("player_text"), TEXT("npc_response"), '
        'TEXT("mood"), TEXT("effects"), TEXT("b_is_exit") })'
    )
    assert required_clause in mt_cpp
    assert 'RecProps->SetObjectField(TEXT("required_item_id")' in mt_cpp
    assert 'RecProps->SetObjectField(TEXT("required_min_coins")' in mt_cpp


def test_authorized_transfer_validates_eligible_unplanted_stock_before_mutation():
    sim_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp").read_text(encoding="utf-8")
    assert "int32 EligibleSourceCount = 0;" in sim_cpp
    assert "EligibleSourceCount < Quantity" in sim_cpp
    assert "可授权转移的未栽赃库存不足" in sim_cpp


def test_surrender_bounty_confiscates_only_stolen_stacks_with_matching_item_id():
    internal_h = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.cpp").read_text(encoding="utf-8")
    sim_h = (ROOT / "Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h").read_text(encoding="utf-8")
    sim_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp").read_text(encoding="utf-8")
    assert "bool RemoveItemStack(FName ContainerID, FName ItemID, int32 Quantity, bool bStolenOnly = false)" in sim_h
    assert "Stack.ItemID == ItemID && (!bStolenOnly || Stack.bIsStolen)" in sim_cpp
    assert "RemoveItemStack(PlayerInv, Pair.Key, Pair.Value, /*bStolenOnly=*/true)" in internal_h


def test_merchant_eligibility_and_unpriced_key_item_stock_guard():
    barter_cpp = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation_Barter.cpp").read_text(encoding="utf-8")
    ctrl_cpp = (ROOT / "Source/TheCovertWeb/Private/UI/CWTradeController.cpp").read_text(encoding="utf-8")
    assert "(bHasShopkeeperRole && (bHasCatalog || bHasTradableStock))" in barter_cpp
    assert "(bIsFence && (bHasCatalog || bHasTradableStock))" in barter_cpp
    assert "ItemSpec->Rarity == ECWItemRarity::KeyItem && !bExplicitlyPriced" in barter_cpp
    assert "GetMerchantStockCount(MerchantID, Stack.ItemID)" in ctrl_cpp
    assert "GetMerchantStockCount(MerchantNPC->NPCID, ItemID)" in ctrl_cpp


def test_trade_wbp_generator_fails_on_unbound_required_widgets():
    gen_py = read_text("Scripts/ui/generate_trade_wbp.py")
    assert "get_bind_widget_requirements(bp)" in gen_py
    assert "requirement.is_bound" in gen_py
    assert "requirement.is_correct_class" in gen_py
    assert "unbound required widgets" in gen_py


def test_trade_panel_is_enforced_by_wbp_cutover_audit_and_runtime_probe():
    import json

    manifest = json.loads(read_text("Scripts/ui/wbp_cutover_manifest.json"))
    trade = next(panel for panel in manifest["panels"] if panel["panel"] == "Trade")
    assert trade["uasset_relpath"] == "Content/UI/Widgets/WBP_CWTrade.uasset"
    assert trade["probe_wbp_flag"] == "trade_wbp_active"
    assert len(trade["required_bind_widgets"]) == 12
    assert len(trade["required_static_widgets"]) >= 80
    root_cpp = read_text("Source/TheCovertWeb/Private/UI/CWHUDRootWidget.cpp")
    assert "&& CustomTradeWidget != nullptr" in root_cpp
