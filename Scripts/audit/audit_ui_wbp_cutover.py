#!/usr/bin/env python3
"""Audit UI single-track WBP cutover status against Scripts/ui/wbp_cutover_manifest.json.

Usage:
    python Scripts/audit/audit_ui_wbp_cutover.py
    python Scripts/audit/audit_ui_wbp_cutover.py --strict
    python Scripts/audit/audit_ui_wbp_cutover.py --verify-probe Saved/umg_wbp_cutover_audit.json
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = ROOT / "Scripts" / "ui" / "wbp_cutover_manifest.json"
DEFAULT_GAME_INI = ROOT / "Config" / "DefaultGame.ini"


def check_uasset_bindings(uasset_path: Path, required_names: list[str]) -> list[str]:
    if not uasset_path.exists():
        return list(required_names)
    raw = uasset_path.read_bytes()
    missing = []
    for name in required_names:
        if name.encode("ascii") not in raw and name.encode("utf-16le") not in raw:
            missing.append(name)
    return missing


def read_probe_json_text(probe_path: Path) -> str:
    raw = probe_path.read_bytes()
    if raw.startswith((b"\xff\xfe", b"\xfe\xff")):
        return raw.decode("utf-16")
    if raw.startswith(b"\xef\xbb\xbf"):
        return raw.decode("utf-8-sig")
    return raw.decode("utf-8")


def verify_probe_json(probe_path: Path, panels: list[dict]) -> int:
    if not probe_path.exists():
        print(f"[FAIL] Probe JSON not found: {probe_path}")
        return 1
    data = json.loads(read_probe_json_text(probe_path))
    failures = []
    for panel in panels:
        flag = panel.get("probe_wbp_flag")
        if not flag:
            continue
        val = data.get(flag)
        status = "OK" if val is True else "FAIL"
        print(f"  [{status:4s}] {panel['panel']:16s} | {flag} = {val}")
        if val is not True:
            failures.append(flag)
    all_flag = data.get("all_modal_wbp_active")
    print(f"  [{'OK' if all_flag is True else 'FAIL':4s}] all_modal_wbp_active = {all_flag}")
    if failures or all_flag is not True:
        print(f"[FAIL] Runtime probe check failed for: {failures or ['all_modal_wbp_active']}")
        return 1
    print("[PASS] Runtime MCP probe confirms 100% modal WBP cutover!")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Audit UI WBP single-track cutover.")
    parser.add_argument("--strict", action="store_true", help="Exit 1 unless all panels are cut over and verified.")
    parser.add_argument("--verify-probe", type=str, default="", help="Verify runtime Saved/umg_wbp_cutover_audit.json.")
    args = parser.parse_args()

    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    panels = manifest["panels"]

    if args.verify_probe:
        return verify_probe_json(Path(args.verify_probe), panels)

    ini_text = DEFAULT_GAME_INI.read_text(encoding="utf-8") if DEFAULT_GAME_INI.exists() else ""
    ready_count = 0
    issues: list[str] = []

    print("=" * 78)
    print("  TheCovertWeb UI WBP 单轨收口审计（对照 Scripts/ui/wbp_cutover_manifest.json）")
    print("=" * 78)
    support_issues: list[str] = []
    supporting_assets = manifest.get("supporting_assets", [])
    for asset in supporting_assets:
        uasset = ROOT / asset["uasset_relpath"]
        exists = uasset.exists()
        static_names = asset.get("required_static_widgets", [])
        missing = check_uasset_bindings(uasset, static_names) if exists else static_names
        ok = exists and not missing
        tag = "READY" if ok else "PENDING"
        print(
            f"  [{tag:7s}] {asset['wbp_name']:24s} | uasset={'Y' if exists else 'N'} "
            f"| designer={len(static_names) - len(missing)}/{len(static_names)} (support)"
        )
        if not ok:
            detail = []
            if not exists:
                detail.append("missing .uasset")
            if exists and missing:
                detail.append(f"missing static designer widgets: {missing}")
            support_issues.append(f"{asset['wbp_name']}: {', '.join(detail)}")
    if supporting_assets:
        print("-" * 78)
    for panel in panels:
        uasset = ROOT / panel["uasset_relpath"]
        exists = uasset.exists()
        ini_entry = f"{panel['default_game_ini_key']}={panel['default_game_ini_value']}"
        configured = ini_entry in ini_text
        req_names = [item["name"] for item in panel["required_bind_widgets"]]
        missing_bindings = check_uasset_bindings(uasset, req_names) if exists else req_names
        static_names = panel.get("required_static_widgets", [])
        missing_static = check_uasset_bindings(uasset, static_names) if exists else static_names

        ok = exists and configured and not missing_bindings and not missing_static
        if ok:
            ready_count += 1
        tag = "READY" if ok else "PENDING"
        static_summary = (
            f" | designer={len(static_names) - len(missing_static)}/{len(static_names)}"
            if static_names else ""
        )
        print(
            f"  [{tag:7s}] {panel['wbp_name']:24s} | uasset={'Y' if exists else 'N'} "
            f"| ini={'Y' if configured else 'N'} | bind={len(req_names) - len(missing_bindings)}/{len(req_names)}"
            f"{static_summary}"
        )
        if not ok:
            detail = []
            if not exists:
                detail.append("missing .uasset")
            if not configured:
                detail.append(f"missing {panel['default_game_ini_key']} in DefaultGame.ini")
            if exists and missing_bindings:
                detail.append(f"missing BindWidget: {missing_bindings}")
            if exists and missing_static:
                detail.append(f"missing static row widgets: {missing_static}")
            issues.append(f"{panel['wbp_name']}: {', '.join(detail)}")

    issues.extend(support_issues)
    print("-" * 78)
    print(f"进度: {ready_count}/{len(panels)} 面板已完成 WBP 单轨就绪")
    if issues:
        print("待收口项:")
        for item in issues:
            print(f"  - {item}")
    else:
        print(f"结论: 全部 {len(panels)} 个 WBP 已就绪，可安全执行 CWHUDRootWidget 程序化回退清理。")
    print("=" * 78)

    if args.strict and issues:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
