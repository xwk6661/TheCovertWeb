"""Static contract tests locking v2 Phase 2 dual-channel micro-tree, four-drawer dialogue, and unified propagation."""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def code_without_comments(rel_path: str) -> str:
    content = (ROOT / rel_path).read_text(encoding="utf-8")
    content = re.sub(r"/\*.*?\*/", "", content, flags=re.S)
    return re.sub(r"//.*", "", content)


def test_phase2_dual_channel_micro_tree_engine_and_physical_isolation() -> None:
    mt_types = code_without_comments("Source/TheCovertWeb/Public/Dialogue/CWDialogueMicroTreeTypes.h")
    for token in (
        "enum class ECWMicroTreeNodeKind",
        "enum class ECWMicroTreePrimitiveOp",
        "TransferItem",
        "WriteBelief",
        "ModifyTrust",
        "SetEntityOrGateState",
        "SetHostilityOrBounty",
        "struct THECOVERTWEB_API FCWDialogueMicroTree",
        "OnFailRecoveryOptions",
    ):
        assert token in mt_types, f"CWDialogueMicroTreeTypes.h missing {token}"

    mt_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    for token in (
        "BuildChannel1OpeningRequest(",
        "VerifyChannel1OpeningResponse(",
        "BuildChannel2MicroTreeRequest(",
        "VerifyAndCompileMicroTree(",
        "ExecuteMicroTreeEffects(",
        "CollectRelevantPlayerItems(",
        "ComputeChannel2RelevantStateHash(",
        "ContainsForbiddenFuturePromise(",
        "MakeEnumStringSchema(",
    ):
        assert token in mt_cpp, f"CWMicroTreeEngine.cpp missing {token}"

    # Verify Channel 1 function body does not read PlayerKnowledge
    ch1_body = mt_cpp.split("BuildChannel1OpeningRequest(", 1)[1].split("VerifyChannel1OpeningResponse(", 1)[0]
    assert "GetPlayerKnowledge" not in ch1_body, "Channel 1 must physically exclude PlayerKnowledge"


def test_phase2_four_drawer_menu_stack_and_retired_blocking_dialogue() -> None:
    sess_h = code_without_comments("Source/TheCovertWeb/Public/Dialogue/CWDialogueSession.h")
    sess_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    choices_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    actions_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Actions.cpp")

    assert "TArray<FName> MenuStack;" in sess_h
    assert "PopMenuLevel(" in sess_h
    assert "PushMenuLevel(" in sess_h
    for retired in ("RequestLiveDialogueResponse", "AIDyn_", "Dyn_ClaimCandidate", "Truth.ItemPlanted."):
        assert retired not in sess_h, f"{retired} must be retired from CWDialogueSession.h"
        assert retired not in sess_cpp, f"{retired} must be retired from CWDialogueSession.cpp"
        assert retired not in choices_cpp, f"{retired} must be retired from CWDialogueSession_Choices.cpp"
        assert retired not in actions_cpp, f"{retired} must be retired from CWDialogueSession_Actions.cpp"

    assert "CollectActiveTopicsForNPC(" in choices_cpp
    assert "BuildRecoveryChoices(" in choices_cpp
    assert "bHostileLocked" in choices_cpp
    assert "RequiredAliveEntityID" in sess_cpp


def test_phase2_unified_propagation_and_lazy_dirty_debounce() -> None:
    kp_h = code_without_comments("Source/TheCovertWeb/Public/AI/CWKnowledgePropagationSubsystem.h")
    kp_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWKnowledgePropagationSubsystem.cpp")
    assert "DispatchRumorWithPolicy(" in kp_h
    assert "TickDelayedWitnessReports(" in kp_h
    assert "EnqueuePendingWitnessReport(" in kp_cpp
    assert "FlushDueWitnessReports(" in kp_cpp

    strat_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    assert "TargetCog->MarkDialogueDirty();" in strat_cpp
    assert "SourceStateHash == CurrentStateHash" in strat_cpp
    assert "PerNPCMicroTreeCooldownSec" in strat_cpp


def test_phase2_micro_tree_token_budget_decoupled_cache_and_proximity_prewarm() -> None:
    strat_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    sess_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    transport_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWLLMTransportClient.cpp")

    # Channel 2 budget must be >= 1536 (768 caused mid-JSON truncation with thinking models)
    m_ch2 = re.search(r"Opts2\.MaxTokensOverride\s*=\s*(\d+)", strat_cpp)
    assert m_ch2 and int(m_ch2.group(1)) >= 1536, "Channel 2 MaxTokensOverride must be >= 1536 to prevent JSON truncation"
    m_ch1 = re.search(r"Opts1\.MaxTokensOverride\s*=\s*(\d+)", strat_cpp)
    assert m_ch1 and int(m_ch1.group(1)) >= 384, "Channel 1 MaxTokensOverride must leave headroom for thinking models"

    # Channel 1 must cache independently of Channel 2, hot-refresh open cold dialogue, and proximity prewarm must exist
    assert "SetCachedMicroTreeOpening(" in strat_cpp
    assert "TryRefreshFromLiveMicroTree(" in strat_cpp
    assert "TryRefreshFromLiveMicroTree(" in sess_cpp
    assert "TickProximityMicroTreePrewarm(" in strat_cpp
    assert "finish_reason" in transport_cpp


def test_phase2_framework_anti_fake_shop_grounded_context_and_check_feedback() -> None:
    mt_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWMicroTreeEngine.cpp")
    handoff_h = code_without_comments("Source/TheCovertWeb/Public/Dialogue/CWDialogueHandoffHelper.h")
    sess_mt = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_MicroTree.cpp")
    ctrl_cpp = code_without_comments("Source/TheCovertWeb/Private/UI/CWDialogueController.cpp")

    # Drawer 1 retail vs Drawer 3/4 narrative separation + anti-circularity ownership guard
    assert "IsRoutineRetailItemOfNPC(" in handoff_h
    assert "IsPlayerOwnedRetailPurchaseFromSpeakerOrFaction(" in handoff_h
    assert "routine_retail_belongs_to_drawer1" in mt_cpp
    assert "circular_retail_giveback" in mt_cpp
    assert "unilateral_npc_coin_payout" in mt_cpp
    assert "fake_shop_no_item_delivered" in mt_cpp
    assert "required_coins_not_deducted" in mt_cpp
    assert "ContainsHollowMetaReply(" in mt_cpp

    # Grounded perspective context in both channels (NPCActiveStakes + ZoneSituation + readable beliefs + SkillScaleHint)
    assert "AppendNPCGroundedPerspectiveContext(" in mt_cpp
    assert "NPCActiveStakes" in mt_cpp
    assert "ZoneSituation" in mt_cpp
    assert "PlayerSkillScaleHint" in mt_cpp

    # Explicit skill-check banner + atomic settlement receipt + live skill score/DC badge
    assert "OutSettlementSummary" in mt_cpp
    assert "账本结算" in sess_mt
    assert "检定" in sess_mt
    assert "EvaluateDialogueSkillScore(" in ctrl_cpp

    # v1/v2 menu dedup, trade fallback protection, mid-dialogue overwrite guard, and state-based convergence
    choices_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession_Choices.cpp")
    internal_h = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSessionInternal.cpp")
    sess_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWDialogueSession.cpp")
    strat_cpp = code_without_comments("Source/TheCovertWeb/Private/AI/CWNPCStrategyService.cpp")
    qweb_cpp = code_without_comments("Source/TheCovertWeb/Private/Simulation/Quest/CWQuestWebSubsystem.cpp")

    assert "MicroCommitCoveredItems" in choices_cpp
    assert "if (!bHasLiveMicroTree && Reg && !bHostileLocked)" in choices_cpp
    assert "bAllowGenericFallback && FallbackLine.IsEmpty()" in internal_h
    assert "PostQuestConverged" in sess_cpp
    assert "bSessionHasLiveNodes" in strat_cpp
    assert "bInActiveDialogue" in strat_cpp
    assert "BoundSimulation->SetZoneFlag(P.SubjectID, P.TagOrKey, P.ExpectedValue);" in qweb_cpp
