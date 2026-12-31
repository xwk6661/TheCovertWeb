#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
audit_scene_assets.py —— TheCovertWeb 全仓架构护栏（7 门合一）

用途：把"场景资产唯一来源"三条结论 + P0 架构改造的四条工程红线，变成后来者可一键复跑的门禁。

  [1] 蓝图词表清零门            —— Source 内不得出现内容包专属 NPC/区域/派系专名
  [2] 玩家文案抽样门            —— 玩家可见文案必须来自内容包 JSON
  [3] 每帧热路径迭代器门        —— 热路径文件禁止 TActorIterator
  [4] 硬编码资产路径门          —— Runtime 内 `/Game/`、`/Engine/` 字符串字面量（棘轮：不得高于基线）
  [5] 同步资产加载门            —— ConstructorHelpers / LoadObject / StaticLoadObject（棘轮）
  [6] Runtime 编辑器资产改造门  —— Runtime 不得再出现 `#if WITH_EDITOR` 资产改造代码，
                                   TheCovertWeb.Build.cs 不得依赖 UnrealEd / AnimGraph / BlueprintGraph（硬门）
  [7] Canvas 业务绘制门         —— Runtime 内 `Canvas->Draw` 业务绘制数量（棘轮，Phase 3 归零）

棘轮（ratchet）语义：基线数字记录在 Scripts/audit/architecture_baseline.json。
  - 当前值 <= 基线：PASS；若严格小于基线，提示可以下调基线（防止债务反弹）。
  - 当前值 >  基线：FAIL（新增债务立即拦截）。
  - 首次运行或缺基线文件：自动写入基线并提示（bootstrap），不判失败。
  维护者用 `--update-baseline` 在"债务确实下降"后主动下调基线。

用法：
    python Scripts/audit/audit_scene_assets.py                 # 审查并输出结论
    python Scripts/audit/audit_scene_assets.py --strict        # 任一门失败即返回码 1
    python Scripts/audit/audit_scene_assets.py --update-baseline  # 债务下降后下调棘轮基线

返回码：0 = 全门通过；1 = 存在命中/超基线（--strict 生效时）
"""
import argparse
import datetime
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "Source" / "TheCovertWeb"
EDITOR_SRC = ROOT / "Source" / "TheCovertWebEditor"
BASELINE_PATH = ROOT / "Scripts" / "audit" / "architecture_baseline.json"

# ---- 1) 蓝图词表清零门（排除基准套件与归档场景构建器） ----
WORDLIST = re.compile(
    r"Mirehaven|Abbey|Vael|Corvus|Nera|Dorn|Kunesh|Radim|Fritz|Greg|Hans|Alena"
    r"|CipherBox|NorthGate|MirehavenEscaped"
)
WORDLIST_EXEMPT = ("/Benchmark/", "CWTownSceneBuilder", "CWArenaSceneBuilder")

# ---- 2) 玩家可见文案抽样（R4 收口后应零命中） ----
TEXT_SAMPLE = re.compile(
    r"探索者|现场调查|销毁物证|起身离开|仔细勘验周边与细节痕迹|北门哨卡 · 城镇动向"
    r"|全城戒严|修道院壁炉|修道院设施|地窖的私酒账|失窃的纯银烛台|北门防卫军戒严通告"
    r"|城镇区域|调查北门关卡|哨卡放行|翻检随身遗物与行囊|打开箱子查看内部物品|将【%s】投入烈火彻底焚毁"
)
TEXT_EXEMPT = ("/Benchmark/", "CWTownSceneBuilder", "CWArenaSceneBuilder", "CWVisualProbeSubsystem",
               # TheCovertWeb.cpp 的 AddTag 第二参数是 GameplayTag 的开发期说明文字（非玩家 UI 文案）
               "Private/TheCovertWeb.cpp")

# ---- 3) 每帧热路径迭代器门（这些文件必须 0 命中） ----
HOT_FILES = (
    "CWUIManagerSubsystem_Modals.cpp",
    "CWDialogueInteractionService.cpp",
    "CWLootingInteractionService.cpp",
    "CWNPCPerceptionComponent.cpp",
    "CWLocomotionComponent.cpp",
    "CWKnowledgePropagationSubsystem.cpp",
    "CWHUD.cpp",
    "CWTargetingComponent.cpp",
    "CWInteractionComponent.cpp",
)

# ---- 4) 豁免登记（仅报告，不计入失败） ----
EXEMPT_FILES = {
    "CWCombatComponent.cpp": "调试可视化（对齐 CWVisualProbeSubsystem 豁免口径）",
    "CWSaveSerializer.cpp": "存读档一次性扫描",
    "CWTownSceneBuilder.cpp": "场景构建期一次性扫描",
    "CWArenaSceneBuilder.cpp": "场景构建期一次性扫描",
    "CWSceneSetupSubsystem.cpp": "场景装配期一次性扫描",
    "CWGameModeBase.cpp": "调试探针路径",
    "CWSpatialRegistrySubsystem.cpp": "注册表自身遍历",
}

# ---- P0 架构护栏：模式与豁免 ----
# 资产路径字面量：只匹配双引号字面量内部的 /Game/ 或 /Engine/ 前缀
ASSET_PATH_RE = re.compile(r'"(?:/Game/|/Engine/)[^"\n]*"')
ASSET_PATH_EXEMPT = ("/Benchmark/",)  # 基准与探针套件允许硬编码测试资产路径（方案 §9.1 明文豁免）

# 同步资产加载：ConstructorHelpers / LoadObject / StaticLoadObject / FObjectFinder / FClassFinder
SYNC_LOAD_RE = re.compile(
    r"ConstructorHelpers\s*::"
    r"|\bLoadObject\s*<"
    r"|\bStaticLoadObject\s*\("
    r"|\bFObjectFinder\s*<"
    r"|\bFClassFinder\s*<"
)
SYNC_LOAD_EXEMPT = ("/Benchmark/",)

# 软引用同步加载棘轮（防止新增 LoadSynchronous / TryLoad 回归；保持现有 sync_asset_loads=0 不变）
SOFT_SYNC_LOAD_RE = re.compile(
    r"\bLoadSynchronous\s*\("
    r"|\bTryLoad(?:Class)?\s*\("
    r"|\bStaticLoadClass\s*\("
    r"|\bLoadClass\s*<"
    r"|\bLoadPackage\s*\("
    r"|\bRequestSyncLoad\s*\("
)

# Runtime 内 WITH_EDITOR 资产改造：白名单仅保留"非资产改造"的编辑器标签读取
EDITOR_BLOCK_RE = re.compile(r"^\s*#\s*if\s+WITH_EDITOR")
EDITOR_BLOCK_ALLOW = {
    "CWSceneSetupSubsystem.cpp": "AActor::GetActorLabel 仅编辑器可用的标签读取，不修改任何资产",
}

# Build.cs 结构红线：Runtime 模块不得再依赖编辑器图谱模块
BUILDCS_PATH = SRC / "TheCovertWeb.Build.cs"
BUILDCS_FORBIDDEN_MODULES = ("UnrealEd", "AnimGraph", "AnimGraphRuntime", "BlueprintGraph")

# Canvas / HUD 立即模式绘制：Canvas->Draw* 与 HUD->Draw*(Line/Text/Rect/...) 汇总（Phase 3 目标 0）
CANVAS_RE = re.compile(r"\b(?:Canvas|HUD)->Draw")
CANVAS_EXEMPT = ("/Benchmark/",)


def iter_cpp(root=None):
    base = root or SRC
    for p in sorted(base.rglob("*.cpp")):
        yield p
    for p in sorted(base.rglob("*.h")):
        yield p


def strip_comment_lines(line: str) -> bool:
    s = line.strip()
    return s.startswith("//") or s.startswith("*") or s.startswith("/*")


def scan(pattern, exempt_paths=(), skip_comments=True, root=None):
    hits = []
    for path in iter_cpp(root):
        posix = path.as_posix()
        if any(tok in posix for tok in exempt_paths):
            continue
        try:
            lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
        except OSError:
            continue
        for no, line in enumerate(lines, 1):
            if skip_comments and strip_comment_lines(line):
                continue
            if pattern.search(line):
                hits.append((path.relative_to(ROOT).as_posix(), no, line.strip()))
    return hits


def load_baseline() -> dict:
    if not BASELINE_PATH.exists():
        return {}
    try:
        return json.loads(BASELINE_PATH.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}


def save_baseline(metrics: dict) -> None:
    BASELINE_PATH.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "note": "P0 架构护栏棘轮基线。只允许下降，不允许反弹；下降后运行 --update-baseline 主动收紧。",
        "generated_at": datetime.date.today().isoformat(),
        "gates": metrics,
    }
    BASELINE_PATH.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def ratchet_gate(title: str, key: str, current: int, baseline: dict, notes: str):
    """按棘轮语义评估一个计数门，返回 (是否失败, 基线值, 附加提示)"""
    gate_base = (baseline.get("gates") or {}).get(key)
    base_count = None if gate_base is None else int(gate_base.get("count", 0))
    if base_count is None:
        print(f"{title}: {current} 处（暂无基线，本次写入基线）")
        return False, current, "bootstrap"
    print(f"{title}: {current} 处（基线 {base_count}）{'  ' + notes if notes else ''}")
    if current > base_count:
        print(f"    ✗ 超出基线 {current - base_count} 处 —— 新增架构债务，必须清零后重跑")
        return True, base_count, f"over:{current - base_count}"
    if current < base_count:
        print(f"    ✓ 低于基线 {base_count - current} 处，建议 --update-baseline 收紧")
        return False, base_count, f"under:{base_count - current}"
    return False, base_count, "equal"


def check_runtime_editor_gate():
    """[6] 硬门：Runtime 不得出现 WITH_EDITOR 资产改造代码；Build.cs 不得依赖编辑器图谱模块"""
    offenders = []
    for path in iter_cpp():
        try:
            lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
        except OSError:
            continue
        for no, line in enumerate(lines, 1):
            if EDITOR_BLOCK_RE.match(line):
                name = path.name
                if name in EDITOR_BLOCK_ALLOW:
                    continue
                offenders.append((path.relative_to(ROOT).as_posix(), no, line.strip()))

    buildcs_offenders = []
    if BUILDCS_PATH.exists():
        for no, line in enumerate(BUILDCS_PATH.read_text(encoding="utf-8", errors="ignore").splitlines(), 1):
            if strip_comment_lines(line):
                continue
            for mod in BUILDCS_FORBIDDEN_MODULES:
                if f'"{mod}"' in line:
                    buildcs_offenders.append(
                        (BUILDCS_PATH.relative_to(ROOT).as_posix(), no, line.strip()))
    return offenders, buildcs_offenders


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--strict", action="store_true", help="存在命中/超基线时返回码 1")
    ap.add_argument("--update-baseline", action="store_true", help="用当前实测值重写棘轮基线")
    args = ap.parse_args()

    print("=" * 76)
    print("  TheCovertWeb 全仓架构护栏（11 门：7 既有门 + HUD解耦 / RootWidget / Dev隔离 / 头文件洁净）")
    print("=" * 76)

    failures = 0

    # ---------------- 门 1-3：既有三合一自检 ----------------
    g1 = scan(WORDLIST, WORDLIST_EXEMPT)
    print(f"[1] 蓝图词表清零门: {len(g1)} 命中（期望 0）")
    for f, n, l in g1[:10]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += len(g1)

    g2 = scan(TEXT_SAMPLE, TEXT_EXEMPT)
    print(f"[2] 玩家文案抽样: {len(g2)} 命中（期望 0）")
    for f, n, l in g2[:10]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += len(g2)

    g3 = []
    for name in HOT_FILES:
        path = SRC / "Private" / name
        if not path.exists():
            for cand in SRC.rglob(name):
                path = cand
                break
        if not path.exists():
            print(f"[3] 跳过（未找到）: {name}")
            continue
        lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
        for no, line in enumerate(lines, 1):
            if "TActorIterator" in line and not strip_comment_lines(line):
                g3.append((path.relative_to(ROOT).as_posix(), no, line.strip()))
    print(f"[3] 每帧热路径迭代器: {len(g3)} 命中（期望 0）")
    for f, n, l in g3[:10]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += len(g3)

    # ---------------- 门 4-7：P0 架构护栏（棘轮） ----------------
    baseline = load_baseline()
    g4 = scan(ASSET_PATH_RE, ASSET_PATH_EXEMPT)
    g5 = scan(SYNC_LOAD_RE, SYNC_LOAD_EXEMPT)
    g5b = scan(SOFT_SYNC_LOAD_RE, SYNC_LOAD_EXEMPT)
    g7 = scan(CANVAS_RE, CANVAS_EXEMPT)
    g6_runtime, g6_buildcs = check_runtime_editor_gate()

    print(f"[4] 硬编码资产路径门（Runtime `/Game/`·`/Engine/` 字面量）")
    g4_fail, g4_base, _ = ratchet_gate("    实测", "hardcoded_asset_paths", len(g4), baseline, "")
    for f, n, l in g4[:8]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += 1 if g4_fail else 0

    print(f"[5] 同步资产加载门（ConstructorHelpers / LoadObject / StaticLoadObject）")
    g5_fail, g5_base, _ = ratchet_gate("    实测", "sync_asset_loads", len(g5), baseline, "")
    for f, n, l in g5[:8]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += 1 if g5_fail else 0

    print(f"[5b] 软引用同步加载棘轮门（LoadSynchronous / TryLoad / LoadPackage）")
    g5b_fail, g5b_base, _ = ratchet_gate("    实测", "soft_sync_loads", len(g5b), baseline, "")
    for f, n, l in g5b[:5]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += 1 if g5b_fail else 0

    print("[6] Runtime 编辑器资产改造门（硬门：期望 0）")
    print(f"    Runtime `#if WITH_EDITOR` 资产改造块: {len(g6_runtime)}（期望 0）")
    for f, n, l in g6_runtime[:8]:
        print(f"    {f}:{n}  {l[:100]}")
    print(f"    Runtime Build.cs 编辑器图谱依赖: {len(g6_buildcs)}（期望 0）")
    for f, n, l in g6_buildcs[:8]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += len(g6_runtime) + len(g6_buildcs)
    if EDITOR_SRC.exists():
        editor_cpp = sum(1 for _ in iter_cpp(EDITOR_SRC))
        print(f"    独立编辑器模块 TheCovertWebEditor: 已就位（{editor_cpp} 个源文件承载编辑器期工具）")
    else:
        print("    ✗ 未找到 Source/TheCovertWebEditor，编辑器期工具无处承载")
        failures += 1

    print("[7] Canvas / HUD 立即模式绘制门（Phase 3 目标 0，当前棘轮冻结）")
    g7_fail, g7_base, _ = ratchet_gate("    实测", "immediate_mode_draws", len(g7), baseline, "")
    for f, n, l in g7[:5]:
        print(f"    {f}:{n}  {l[:100]}")
    failures += 1 if g7_fail else 0

    # ---------------- 门 8-11：架构重构防回归硬门（全部期望 0） ----------------
    dev_src = ROOT / "Source" / "TheCovertWebDev"

    # [8] ACWHUD 上帝类防回归门
    hud_h = SRC / "Public" / "Core" / "CWHUD.h"
    hud_friends = [
        line.strip()
        for line in hud_h.read_text(encoding="utf-8", errors="ignore").splitlines()
        if "friend class" in line and not strip_comment_lines(line)
    ] if hud_h.exists() else ["CWHUD.h missing"]
    legacy_hud_dir = SRC / "Private" / "Core" / "HUD"
    legacy_hud_files = list(legacy_hud_dir.rglob("*")) if legacy_hud_dir.exists() else []
    g8_fail = len(hud_friends) + len(legacy_hud_files)
    print(f"[8] ACWHUD 解耦门（0 friend class / 0 遗留 Overlay）: friend={len(hud_friends)}, legacy_hud={len(legacy_hud_files)}（期望 0）")
    failures += g8_fail

    # [9] UCWHUDRootWidget 纯 WBP 门
    root_forbidden = ("EnsureProgrammaticWidgetTree", "RefreshFromHUD", "bProgrammaticTreeBuilt")
    g9_hits = []
    for cand in list((SRC / "Public" / "UI").glob("CWHUDRootWidget*")) + list((SRC / "Private" / "UI").glob("CWHUDRootWidget*")):
        for no, line in enumerate(cand.read_text(encoding="utf-8", errors="ignore").splitlines(), 1):
            if strip_comment_lines(line):
                continue
            for tok in root_forbidden:
                if tok in line:
                    g9_hits.append((cand.relative_to(ROOT).as_posix(), no, tok))
    print(f"[9] UCWHUDRootWidget 纯 WBP 门: {len(g9_hits)} 命中（期望 0）")
    for f, n, tok in g9_hits[:5]:
        print(f"    {f}:{n}  {tok}")
    failures += len(g9_hits)

    # [10] Runtime / TheCovertWebDev 模块隔离门
    g10_hits = []
    if not dev_src.exists():
        g10_hits.append("Source/TheCovertWebDev 目录缺失")
    for p_file in SRC.rglob("*"):
        if not p_file.is_file():
            continue
        rel = p_file.relative_to(SRC).as_posix()
        if any(k in rel for k in ("Benchmark", "CWLivePlaytestSubsystem", "CWVisualProbeSubsystem", "Stage2Probe", "Stage3Probe", "PanelProbes")):
            g10_hits.append(f"Dev 文件滞留 Runtime: {rel}")
        if p_file.suffix in (".h", ".cpp", ".cs"):
            for no, line in enumerate(p_file.read_text(encoding="utf-8", errors="ignore").splitlines(), 1):
                if strip_comment_lines(line):
                    continue
                if "TheCovertWebDev" in line or "THECOVERTWEBDEV_API" in line:
                    g10_hits.append(f"Runtime 反向引用 TheCovertWebDev: {rel}:{no}")
    print(f"[10] Runtime / TheCovertWebDev 隔离门: {len(g10_hits)} 命中（期望 0）")
    for item in g10_hits[:8]:
        print(f"    {item}")
    failures += len(g10_hits)

    # [11] CWDialogueSessionInternal.h 头文件洁净门
    dlg_int_h = SRC / "Private" / "Dialogue" / "CWDialogueSessionInternal.h"
    g11_hits = []
    if dlg_int_h.exists():
        dlg_lines = dlg_int_h.read_text(encoding="utf-8", errors="ignore").splitlines()
        if len(dlg_lines) > 250:
            g11_hits.append(f"CWDialogueSessionInternal.h 行数超限: {len(dlg_lines)} > 250")
        for no, line in enumerate(dlg_lines, 1):
            if not strip_comment_lines(line) and re.search(r"\binline\s+", line):
                g11_hits.append(f"L{no}: {line.strip()[:80]}")
    else:
        g11_hits.append("CWDialogueSessionInternal.h missing")
    print(f"[11] CWDialogueSessionInternal.h 头文件洁净门: {len(g11_hits)} 命中（期望 0）")
    for item in g11_hits[:5]:
        print(f"    {item}")
    failures += len(g11_hits)

    # ---------------- 基线维护 ----------------
    current_metrics = {
        "hardcoded_asset_paths": {"count": len(g4), "target": 0, "phase": "P1"},
        "sync_asset_loads": {"count": len(g5), "target": 0, "phase": "P1"},
        "soft_sync_loads": {"count": len(g5b), "target": 0, "phase": "P2"},
        "immediate_mode_draws": {"count": len(g7), "target": 0, "phase": "P3"},
    }
    if args.update_baseline:
        save_baseline(current_metrics)
        print(f"-- 棘轮基线已更新：{BASELINE_PATH.relative_to(ROOT).as_posix()}")
    elif not baseline.get("gates"):
        save_baseline(current_metrics)
        print(f"-- 首次运行，已写入棘轮基线：{BASELINE_PATH.relative_to(ROOT).as_posix()}")

    print("-" * 76)
    print("豁免登记（TActorIterator 不计入失败，仅提示）：")
    for name, why in EXEMPT_FILES.items():
        cnt = 0
        for path in SRC.rglob(name):
            lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
            cnt += sum(1 for line in lines
                       if "TActorIterator" in line and not strip_comment_lines(line))
        print(f"    {name:<34} {cnt:>2} 处  {why}")

    print("-" * 76)
    print("豁免登记（P0 护栏，不计入失败）：")
    for name, why in EDITOR_BLOCK_ALLOW.items():
        print(f"    {name:<34} #if WITH_EDITOR  {why}")

    print("-" * 76)
    print(f"结论: {'PASS (0 命中 / 全门达标)' if failures == 0 else 'FAIL (%d 项未达标)' % failures}")
    print("=" * 76)
    return 1 if (args.strict and failures) else 0


if __name__ == "__main__":
    sys.exit(main())
