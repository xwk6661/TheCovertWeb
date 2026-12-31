"""Static contract tests locking v2 Phase 1 transport, ledger, and save foundations."""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def code_without_comments(rel_path: str) -> str:
    content = (ROOT / rel_path).read_text(encoding="utf-8")
    content = re.sub(r"/\*.*?\*/", "", content, flags=re.S)
    return re.sub(r"//.*", "", content)


def test_phase1_transport_json_schema_retry_and_concurrency_pool() -> None:
    transport_h = code_without_comments("Source/TheCovertWeb/Public/Dialogue/CWLLMTransportClient.h")
    transport_cpp = code_without_comments("Source/TheCovertWeb/Private/Dialogue/CWLLMTransportClient.cpp")

    for token in (
        "struct THECOVERTWEB_API FCWLLMCompletionOptions",
        "ResponseJsonSchema",
        "MakeEnumStringSchema(",
        "BuildRequestBodyJson(",
        "IsRetryableHttpCode(",
        "ComputeRetryDelaySeconds(",
        "MaxConcurrentRequests",
        "PendingRetryHandles",
        "SendChatCompletionWithOptionsAsync(",
    ):
        assert token in transport_h, f"CWLLMTransportClient.h missing {token}"

    for token in (
        'TEXT("response_format")',
        'TEXT("json_schema")',
        "FTSTicker::GetCoreTicker().AddTicker",
        "FTSTicker::GetCoreTicker().RemoveTicker",
        'GetHeader(TEXT("Retry-After"))',
        "HttpCode == 429",
        "HttpCode == 503",
        "PumpRequestQueue()",
    ):
        assert token in transport_cpp, f"CWLLMTransportClient.cpp missing {token}"


def test_phase1_ledger_player_knowledge_and_delayed_witness_queue() -> None:
    core_types_h = code_without_comments("Source/TheCovertWeb/Public/Core/Types/CWCoreGameplayTypes.h")
    assert "enum class ECWEventVisibility" in core_types_h
    assert "TArray<FName> WitnessNPCIDs;" in core_types_h

    ws_h = code_without_comments("Source/TheCovertWeb/Public/Simulation/CWWorldState.h")
    for token in (
        "enum class ECWPlayerKnowledgeState",
        "struct THECOVERTWEB_API FCWPlayerKnowledgeEntry",
        "struct THECOVERTWEB_API FCWPlayerKnowledgeSlice",
        "struct THECOVERTWEB_API FCWPendingWitnessReport",
        "FCWPlayerKnowledgeSlice PlayerKnowledge;",
        "TArray<FCWPendingWitnessReport> PendingWitnessReports;",
    ):
        assert token in ws_h, f"CWWorldState.h missing {token}"

    sim_h = code_without_comments("Source/TheCovertWeb/Public/Simulation/CWWorldSimulation.h")
    sim_cpp = code_without_comments("Source/TheCovertWeb/Private/Simulation/CWWorldSimulation.cpp")
    for token in (
        "UpsertPlayerKnowledge(",
        "SetPlayerKnowledgeState(",
        "EnqueuePendingWitnessReport(",
        "CancelPendingWitnessReportsByWitness(",
        "FlushDueWitnessReports(",
        "EmitEventWithWitnesses(",
    ):
        assert token in sim_h, f"CWWorldSimulation.h missing {token}"
        assert token in sim_cpp, f"CWWorldSimulation.cpp missing {token}"
    assert sim_cpp.count("CancelPendingWitnessReportsByWitness(TargetID);") >= 2


def test_phase1_save_missing_key_reset_and_micro_tree_slot_order() -> None:
    ws_ser = code_without_comments("Source/TheCovertWeb/Private/Simulation/CWWorldStateSerializer.cpp")
    assert 'TEXT("PlayerKnowledge")' in ws_ser
    assert 'TEXT("PendingWitnessReports")' in ws_ser
    assert "State->PlayerKnowledge = MoveTemp(S.TempPlayerKnowledge);" in ws_ser
    assert "State->PendingWitnessReports = MoveTemp(S.TempPendingWitnessReports);" in ws_ser
    assert "if (bHasContainers)" not in ws_ser, "ImportDeltaSave must unconditionally replace containers so missing keys reset"

    save_ser = code_without_comments("Source/TheCovertWeb/Private/Core/CWSaveSerializer.cpp")
    assert 'PayloadObj->SetObjectField(TEXT("DialogueMicroTrees"), MicroTreesObj);' in save_ser
    reset_pos = save_ser.index("CogComp->ResetRuntimeStateForLoad();")
    restore_pos = save_ser.index('TryGetObjectField(TEXT("DialogueMicroTrees")')
    assert restore_pos > reset_pos, "Payload.DialogueMicroTrees must restore AFTER ResetRuntimeStateForLoad()"
