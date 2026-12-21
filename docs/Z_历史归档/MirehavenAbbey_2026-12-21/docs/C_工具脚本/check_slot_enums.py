#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""五槽/七槽符号静态检查器（GDD/TDD/Step 2 一致性门禁）

用途：扫描 Markdown 文档中出现的 5-Slot [T][M][E][F][G] 与 Step 2 7-Slot [T][M][E][F][R][A][X] 符号，
      校验其取值是否落在封闭枚举内，防止新增案例再次越界。
用法：python check_slot_enums.py <file1.md> [file2.md ...]
退出码：0 = 全部合规；1 = 发现越界符号
"""
import re
import sys
from pathlib import Path

ENUMS = {
    "T": {"DECISIVE", "LEVERAGE", "PARTIAL", "REJECT", "CONTRADICTORY", "INVALID_AUTH"},
    "M": {
        "N1", "N2", "N3", "STAY",
        "Q1_GatherClue", "Q1_CaseVerdict", "Q2_LocateBox", "Q2_DeliverOrScam",
        "Q3_EscapeAbbey", "Service_General", "Node_None",
    },
    "E": {
        "CALM", "COOPERATIVE", "DEFENSIVE", "SUSPICIOUS",
        "ALERT", "FEARFUL", "PANIC", "GREED", "HOSTILE", "RAGE",
    },
    "F": {
        "FB_01", "FB_02", "FB_03", "FB_04", "FB_05", "FB_WRONG_NPC",
        "F_GRANT_ACCESS", "F_ASK_GAP", "F_BLACKMAIL_YIELD",
        "F_EXPOSE_LIE", "F_DENY_RULE", "F_REDIRECT_ALT", "F_WRONG_NPC",
    },
    "G": {
        "NONE", "MISS_IDENTITY_LINK", "MISS_LETHAL_STATE", "MISS_AUTH_SEAL",
        "REASON_RANK_FEAR", "REASON_SELF_GUILT", "REASON_NO_JURISDICTION",
    },
    "R": {
        "R_NONE", "R_MISSING_EVIDENCE_OR_ITEM", "R_UNMET_PREREQUISITE",
        "R_LOW_DISPOSITION", "R_CONTRADICTS_BELIEF", "R_INSUFFICIENT_RESOURCES",
        "R_UNAUTHORIZED_ACTION",
        "G_MISS_IDENTITY_LINK", "G_MISS_LETHAL_STATE", "G_MISS_AUTH_SEAL",
        "G_REASON_RANK_FEAR", "G_REASON_SELF_GUILT", "G_REASON_NO_JURISDICTION",
    },
    "A": {
        "Verb.None", "Verb.GrantAccess", "Verb.TransferItem",
        "Verb.InspectTarget", "Verb.DispatchMove", "Verb.ModifyRelation",
        "Verb.EngageHostile", "Verb.PerformService", "Verb.UpdateBelief",
    },
}

# 匹配 [槽:值]，兼容 [A:Verb.GrantAccess]（忽略 [R:...] 等省略号示例）
PATTERN = re.compile(r"\[([TMEFGRA]):([A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)?)")


def check(path: Path) -> int:
    bad = 0
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        # 附录 C / 评估报告中作为"反例"列举的越界写法或模板占位符行，跳过整行
        if any(k in line for k in ("均属越界", "无此项", "只能是", "表外", "<Target", "或 ")):
            continue
        for slot, value in PATTERN.findall(line):
            if value not in ENUMS[slot]:
                bad += 1
                print(f"[越界] {path.name}:{lineno}  [{slot}:{value}]  "
                      f"合法值={sorted(ENUMS[slot])}")
                print(f"        {line.strip()[:110]}")
    return bad


def main() -> int:
    files = [Path(p) for p in sys.argv[1:]]
    if not files:
        print(__doc__)
        return 1
    total = sum(check(f) for f in files)
    if total:
        print(f"\n共发现 {total} 处越界符号。")
        return 1
    print("通过：未发现越界符号，5-Slot/7-Slot 取值全部落在封闭枚举内。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
