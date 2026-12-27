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
