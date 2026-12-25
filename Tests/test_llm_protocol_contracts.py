"""Contract tests for v9 fixes: gameplay exploits, crime enforcement, zero hardcoding, streaming ratchet, and LLM protocol."""

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_q2_herb_shortage_no_fever_remedy_buy_exploit() -> None:
    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    q2 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q2_HerbShortage")
    for group in q2["ResolutionPredicateGroups"]:
        for pred in group.get("Predicates", []):
            assert not (
                pred.get("Op") == "ContainerHasItem" and pred.get("TagOrKey") == "Item_FeverRemedy"
            ), "Q2_HerbShortage must NOT resolve merely by buying/holding Item_FeverRemedy"


def test_secret_evidence_items_marked_concealed() -> None:
    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    by_id = {it["ItemID"]: it for it in pack["ItemOntologies"]}
    for secret_id in ("Item_CaravanLedger", "Item_DockBribeNote", "Item_TaxSealCopy"):
        assert "Concealed" in by_id[secret_id].get("CausalProperties", []), f"{secret_id} must be Concealed"
    assert "Concealed" not in by_id["Item_SmuggledHerbs"].get("CausalProperties", [])


def test_economic_anti_deadlock_hale_extortion_rule_and_hook() -> None:
    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    rules = {r["RuleID"]: r for r in pack["InteractionRules"]}
    assert "Rule_Hale_ExtortCharter" in rules
    effects = rules["Rule_Hale_ExtortCharter"]["Effects"]
    assert any(e["EffectType"] == "AddItem" and e["TargetID"] == "Item_PlayerCoins" and e["IntValue"] >= 20 for e in effects)
    assert any(e["EffectType"] == "AddItem" and e["TargetID"] == "Item_TradeCharter" for e in effects)


def test_bake_script_uses_updated_data_content_packs_path() -> None:
    bake = (ROOT / "Scripts/bake/bake_blackriver_trade.py").read_text(encoding="utf-8")
    assert '"Content", "Data", "ContentPacks", "BlackRiverTrade.json"' in bake
    assert '"Content", "ContentPacks"' not in bake


def test_zero_level_hardcoding_in_uikit_table_and_visual_probe() -> None:
    uikit_table = (ROOT / "Source/TheCovertWeb/Private/UI/CWUIKitTable.inl").read_text(encoding="utf-8")
    for banned in ("Portrait_NPC_CaptainVance", "UI_Quest_Q1_TradeDispute", "UI_Logo_BlackRiver_Crest"):
        assert banned not in uikit_table, f"CWUIKitTable.inl still hardcodes {banned}"
    assert 'TEXT("UI_Icon_EmptyPouch")' in uikit_table, "Generic UI_Icon_EmptyPouch must remain registered"

    probe = (ROOT / "Source/TheCovertWeb/Private/Core/Scene/CWVisualProbeSubsystem.cpp").read_text(encoding="utf-8")
    for banned in ("NPC_CaptainVance", "NPC_GuardBram", "NPC_HerbalistSera"):
        assert banned not in probe, f"CWVisualProbeSubsystem.cpp still hardcodes {banned}"
    assert "14 机位" in probe


def test_soft_sync_loads_ratchet_reduced_to_single_gateway() -> None:
    baseline = json.loads((ROOT / "Scripts/audit/architecture_baseline.json").read_text(encoding="utf-8"))
    assert baseline["gates"]["soft_sync_loads"]["count"] <= 1


def test_causal_ripple_hostile_filter_empty_summary_and_wanted_gate_contracts() -> None:
    ripple = (ROOT / "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceRipple.cpp").read_text(encoding="utf-8")
    assert "RelVal < 0 || RevRelVal < 0" in ripple
    assert "AffectedParty" in ripple
    assert "Deal.Summary.IsEmpty() && Deal.NPCOffers.Num() > 0" in ripple

    strategy = (ROOT / "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp").read_text(encoding="utf-8")
    assert "Fact.Crime.MurderWitnessed" in strategy

    gate = (ROOT / "Source/TheCovertWeb/Private/Interaction/CWInteractableActor.cpp").read_text(encoding="utf-8")
    assert "Fact.Crime.MurderWitnessed" in gate
    assert "Interact.Gate.WantedBlocked" in gate

    bench = (ROOT / "Source/TheCovertWeb/Private/Core/Benchmark/CWBenchmarkBlackRiverSuite.cpp").read_text(encoding="utf-8")
    assert "bQ4Resolved" in bench
    assert "BR-08_ExploitAndCrimeContracts" in bench


def test_offline_live_llm_eval_harness_passes() -> None:
    proc = subprocess.run(
        [sys.executable, str(ROOT / "Scripts/audit/eval_live_llm_contracts.py")],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, f"eval_live_llm_contracts failed:\n{proc.stdout}\n{proc.stderr}"
    assert "[PASS] LLM-01_PositiveRippleEmptySummaryTolerance" in proc.stdout
    assert "[PASS] LLM-02_RemoteKeyItemDestroyedAffectedParty" in proc.stdout
    assert "[PASS] LLM-03_RejectInternalIDLeakAndIllegalGift" in proc.stdout
    assert "[PASS] LLM-04_CovertDealRejectsReward" in proc.stdout
    assert "[PASS] LLM-05_RejectOwnedUniqueGrantAndOutOfScopeBelief" in proc.stdout
    assert "duplicate_unique_grant:NPC_ClerkHale.Item_TradeCharter" in proc.stdout
    assert "out_of_scope_clear_belief:NPC_ClerkHale.Belief.Hale.BribedByMaren" in proc.stdout


def test_blackbox_framework_hardening_contracts() -> None:
    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    by_id = {it["ItemID"]: it for it in pack["ItemOntologies"]}
    assert "Concealed" in by_id["Item_SmuggleToken"].get("CausalProperties", [])
    meta = pack.get("MetadataStrings", {})
    assert "Dialogue.Wanted.AuthorityStatus" in meta
    assert "Dialogue.Wanted.PayBounty" in meta
    rolf = next(n for n in pack["NPCs"] if n["NPCID"] == "NPC_SmugglerRolf")
    assert "暗桩" not in rolf["DisplayName"]
    assert "暗桩" not in pack["EntityDisplayNames"]["NPC_SmugglerRolf"]
    q3 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q3_SmugglerUndercurrent")
    maren_hook = next(
        h for o in q3["Objectives"] for h in o.get("InteractionHooks", []) if h["HookID"] == "Hook_Maren_BuyPassage"
    )
    assert "40" in maren_hook["PlayerOptionLabel"]

    ripple = (ROOT / "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceRipple.cpp").read_text(encoding="utf-8")
    assert "PeerSpec->RelationNotes.Find(DirectPrimary)" in ripple
    assert "CandSpec->RelationNotes.FindRef(SourceID)" in ripple or "CandSpec->RelationNotes.Contains(SourceID)" in ripple
    assert "bAllowPositiveOutcome" in ripple
    assert "bUniqueOwned" in ripple
    assert "AllowedClearKeys" in ripple
    assert "resolution_method" in ripple
    assert "culprit_visibility" in ripple
    assert "bHighPriorityEvt" in ripple

    strategy = (ROOT / "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp").read_text(encoding="utf-8")
    assert "bCovertDeal" in strategy
    assert "bHasReportingWitness" in strategy
    assert "bVictimProtected" in strategy

    sim = (ROOT / "Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp").read_text(encoding="utf-8")
    assert "ClearBounty" in sim and "Fact.Crime.MurderWitnessed" in sim

    handoff = (ROOT / "Source/TheCovertWeb/Public/Dialogue/CWDialogueHandoffHelper.h").read_text(encoding="utf-8")
    assert "IsPlayerWanted" in handoff and "IsNPCAuthorityRole" in handoff

    dlg = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp").read_text(encoding="utf-8")
    assert "bWantedAuthority" in dlg and "bHighPriorityEvent" in dlg and "ECWQuestLifecycle::Latent" in dlg

    choices = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp").read_text(encoding="utf-8")
    assert "Dyn_Action_PayBounty" in choices

    guide = (ROOT / "docs/BLACKBOX_SIM_TEST_GUIDE.md").read_text(encoding="utf-8")
    assert "antigravity" not in guide.lower()
    assert "claude" not in guide.lower()
    assert "cursor" not in guide.lower()
    assert "默认不执行" in guide
    assert "传统门禁式安全测试" in guide


def test_round2_framework_and_data_contracts() -> None:
    pack = json.loads((ROOT / "Content/Data/ContentPacks/BlackRiverTrade.json").read_text(encoding="utf-8"))
    desk = next(pr for pr in pack["Props"] if pr["PropID"] == "Desk_CheckLedger")
    assert "暗桩" not in desk["DisplayName"]
    assert "暗桩" not in pack.get("EntityDisplayNames", {}).get("Desk_CheckLedger", "")
    caravan = next(f for f in pack["Factions"] if f["FactionID"] == "Faction.Caravan")
    assert caravan.get("ProtectedClass") is True
    board = next(pr for pr in pack["Props"] if pr["PropID"] == "Board_BlackRiverDecree")
    assert "黑河四岸" in board["DocumentBody"]

    orin = next(n for n in pack["NPCs"] if n["NPCID"] == "NPC_MerchantOrin")
    orin_cargo = next(a for a in orin["KeyAnchors"] if a["AnchorID"] == "Anchor_Orin_AskCargo")
    assert orin_cargo.get("RelatedQuestID") == "Q1_TradeDispute"
    porter = next(n for n in pack["NPCs"] if n["NPCID"] == "NPC_CaravanPorter")
    porter_anchor = next(a for a in porter["KeyAnchors"] if a["AnchorID"] == "Anchor_Porter_AskCrates")
    assert "暗桩" not in porter_anchor["PlayerOptionLabel"]

    q3 = next(q for q in pack["QuestFrames"] if q["QuestID"] == "Q3_SmugglerUndercurrent")
    q3_choose = next(o for o in q3["Objectives"] if o["ObjectiveID"] == "Q3_Obj_ChooseUndercurrentSide")
    assert len(q3_choose["InvalidationPredicateGroups"]) == 1
    assert len(q3_choose["InvalidationPredicateGroups"][0]["Predicates"]) == 2

    handoff = (ROOT / "Source/TheCovertWeb/Public/Dialogue/CWDialogueHandoffHelper.h").read_text(encoding="utf-8")
    assert "bSpeakerIsAdverseToHandoff" in handoff
    assert "IsSpeakerAdverseToItemHandoff" in handoff
    assert "const FCWSceneItemSpec& Extra : Prop.ExtraItems" in handoff

    strategy = (ROOT / "Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp").read_text(encoding="utf-8")
    assert "bMidQuestTick && TargetCog->IsHighPriorityEventGreeting()" in strategy
    assert "OutcomeFacts" in strategy
    assert "QSpec->Title" in strategy

    ripple = (ROOT / "Source/TheCovertWeb/Private/AI/CWNPCStrategyServiceRipple.cpp").read_text(encoding="utf-8")
    assert "outcome_facts" in ripple
    assert "related_quest_title" in ripple
    assert "relation_target_name" in ripple
    assert "1-4 connected NPCs" in ripple

    eval_py = (ROOT / "Scripts/audit/eval_live_llm_contracts.py").read_text(encoding="utf-8")
    assert "outcome_facts" in eval_py
    assert "relation_target_name" in eval_py
    assert "1-4 connected NPCs" in eval_py

    dlg_internal = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.h").read_text(encoding="utf-8")
    for helper_name in (
        "FilterLocalBeliefForLiveDialogue",
        "ShouldSuppressDuplicateAIOption",
        "ShouldShowInPresentSubmenu",
        "BuildSubmenuEntryLabel",
    ):
        assert helper_name in dlg_internal

    choices = (ROOT / "Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp").read_text(encoding="utf-8")
    assert "bWantedAuthTop" in choices
    assert "bCrisisTop" in choices

    theft = (ROOT / "Source/TheCovertWeb/Private/Simulation/Quest/CWPreemptiveFactTracker.cpp").read_text(encoding="utf-8")
    assert "bVictimProtected" in theft
    assert "PushRecentPerceivedEvent" in theft
