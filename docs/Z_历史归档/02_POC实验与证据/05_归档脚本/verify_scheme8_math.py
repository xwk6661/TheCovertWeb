# -*- coding: utf-8 -*-
"""
verify_scheme8_math.py - 方案8 数值模型与三区段临界博弈自动化验算脚本
验证范围：
1. SPECIAL 基础技能裸值推导 (14~50) 与三层成长结构 (0~100)
2. 主属性 x10 尺度归一化与衍生技能归一化
3. 动态门槛 T 重塑计算与 LeveragePower 筹码加权 (+15/+25/+35)
4. 三区段受控博弈成功率与筹码追加机制
5. 实战案例数值断言 (Boone 案例路径 B、守卫把柄施压案例)
6. Softmax 概率分布不确定性回退护栏判定逻辑
7. 把柄保底保护机制 (Leverage Floor Protection Guard, Delta < -20 柔性降级 PARTIAL 引导)
"""

import sys

# Windows 控制台编码安全配置
if sys.stdout.encoding and sys.stdout.encoding.lower() != 'utf-8':
    try:
        sys.stdout.reconfigure(encoding='utf-8')
    except Exception:
        pass

def calc_base_skills(s, p, e, c, i, a, l):
    return {
        "Speech": 10 + (c * 3) + (i * 1),
        "Barter": 10 + (c * 3) + (l * 1),
        "Sneak": 10 + (a * 3) + (p * 1),
        "Lockpick": 10 + (p * 2) + (a * 2),
        "Sleight": 10 + (a * 3) + (l * 1),
        "Melee": 10 + (s * 3) + (e * 1),
        "Observation": 10 + (p * 3) + (i * 1),
    }

def calc_final_skill(base, level_up_points=0, modifiers=0):
    val = base + level_up_points + modifiers
    return max(0, min(100, val))

def calc_norm_delta(player_val, threshold, is_attribute=False):
    if is_attribute:
        return (player_val - threshold) * 10
    else:
        return player_val - threshold

def calc_success_rate(norm_delta, luck=5):
    if norm_delta >= 0:
        return 1.0  # 绿色稳过区
    elif norm_delta < -10:
        return 0.0  # 红色稳败区 (<10% 或强推必败)
    else:
        # 橙色临界博弈带 [-10, 0)
        prob = 0.50 + (norm_delta * 0.04) + (luck * 0.05)
        return max(0.10, min(0.90, prob))

def check_softmax_fallback(p_decisive, p_leverage, p_partial, p_reject):
    # 核心护栏：仅当正向语义和 >= 0.45 且两项差值 < 0.20 时回退至 LEVERAGE
    sum_positive = p_decisive + p_leverage
    delta_p = abs(p_decisive - p_leverage)
    if sum_positive >= 0.45 and delta_p < 0.20:
        return "LEVERAGE"
    probs = [("DECISIVE", p_decisive), ("LEVERAGE", p_leverage), ("PARTIAL", p_partial), ("REJECT", p_reject)]
    probs.sort(key=lambda x: x[1], reverse=True)
    return probs[0][0]

def resolve_leverage_gamble(norm_delta, luck=5):
    """
    三区段博弈与把柄保底保护机制解析器
    """
    if norm_delta >= 0:
        return "GREEN_PASS", 1.0
    elif -10 <= norm_delta < 0:
        rate = calc_success_rate(norm_delta, luck)
        return "ORANGE_CRITICAL_BAND", rate
    elif -20 <= norm_delta < -10:
        return "RED_FAIL_NORMAL", 0.0
    else:
        # norm_delta < -20: 触发 Leverage Floor Protection Guard
        # 避免直接惩罚暴毙，柔性降级为 PARTIAL 引导
        return "FLOOR_PROTECTION_PARTIAL_HINT", 0.0

def test_all():
    print("=== [1] 验证 SPECIAL 初始技能基线范围 (14 ~ 50) ===")
    min_skills = calc_base_skills(1, 1, 1, 1, 1, 1, 1)
    max_skills = calc_base_skills(10, 10, 10, 10, 10, 10, 10)
    for k in min_skills:
        assert min_skills[k] == 14, f"{k} min skill expected 14, got {min_skills[k]}"
        assert max_skills[k] == 50, f"{k} max skill expected 50, got {max_skills[k]}"
    print("✔ 所有衍生技能裸值区间严格为 [14, 50]，断言通过。")

    print("\n=== [2] 验证三层技能成长 (Base + LevelUp + Modifier) ===")
    final_skill = calc_final_skill(base=41, level_up_points=25, modifiers=15)
    assert final_skill == 81
    clamped_skill = calc_final_skill(base=50, level_up_points=35, modifiers=25)
    assert clamped_skill == 100
    print(f"✔ 技能成长合成正常 (41+25+15={final_skill}, 50+35+25 clamped to {clamped_skill})，断言通过。")

    print("\n=== [3] 验证《One for My Baby》案例路径 B (双旁证合流博弈) ===")
    t_base = 75
    leverage_power = 25  # 双旁证重大把柄 LeveragePower (+25)
    t_final = t_base - leverage_power
    assert t_final == 50, f"Expected 50, got {t_final}"

    player_speech = 45
    delta = calc_norm_delta(player_speech, t_final, is_attribute=False)
    assert delta == -5, f"Expected delta -5, got {delta}"
    assert -10 <= delta < 0, "Should fall in critical band [-10, 0)"

    luck = 5
    p_succ = calc_success_rate(delta, luck=luck)
    assert abs(p_succ - 0.55) < 1e-6, f"Expected 55% success rate, got {p_succ * 100}%"
    print(f"✔ 鲍恩案例路径 B: 门槛 75->50, 口才 45, 差值 -5, 胜率 {p_succ*100:.1f}%，与文档 100% 吻合！")

    # 追加小额筹码测试 (10 金币提供 +5 技能加成)
    delta_with_chip = delta + 5
    assert delta_with_chip >= 0
    p_succ_chip = calc_success_rate(delta_with_chip, luck=luck)
    assert p_succ_chip == 1.0
    print("✔ 追加 10 金币筹码 (+5) 后，差值转为 0，胜率 100% 稳过，断言通过。")

    print("\n=== [4] 验证巡逻守卫把柄施压案例 (越级忌惮减免) ===")
    guard_t_base = 45
    guard_leverage_power = 15  # 越级把柄标准旁证 LeveragePower (+15)
    guard_t_final = guard_t_base - guard_leverage_power
    assert guard_t_final == 30

    guard_speech = 32
    guard_delta = calc_norm_delta(guard_speech, guard_t_final, is_attribute=False)
    assert guard_delta == +2
    assert guard_delta >= 0
    guard_succ = calc_success_rate(guard_delta)
    assert guard_succ == 1.0
    print(f"✔ 巡逻守卫案例: 门槛 45->30, 口才 32, 差值 +2, 胜率 100% 绿色稳过，断言通过。")

    print("\n=== [5] 验证主属性 x10 尺度归一化 ===")
    attr_c = 4
    t_attr = 7
    norm_attr_delta = calc_norm_delta(attr_c, t_attr, is_attribute=True)
    assert norm_attr_delta == -30, f"Expected -30, got {norm_attr_delta}"
    assert norm_attr_delta < -10
    assert calc_success_rate(norm_attr_delta) == 0.0
    print("✔ 魅力 4 vs 门槛 7: 归一化差值 -30，准确落入绝对稳败区，断言通过。")

    print("\n=== [6] 验证 Softmax 不确定性回退护栏 ===")
    # 案例 A: DECISIVE 与 LEVERAGE 势均力敌 (0.28, 0.25) -> 和 0.53 >= 0.45 且差 0.03 < 0.20 -> 回退 LEVERAGE
    fb_res1 = check_softmax_fallback(0.28, 0.25, 0.35, 0.12)
    assert fb_res1 == "LEVERAGE", f"Expected LEVERAGE fallback, got {fb_res1}"

    # 案例 B: 绝对高置信度 DECISIVE (0.80, 0.10) -> 差值 0.70 >= 0.20 -> 保持 DECISIVE
    fb_res2 = check_softmax_fallback(0.80, 0.10, 0.05, 0.05)
    assert fb_res2 == "DECISIVE", f"Expected DECISIVE, got {fb_res2}"

    # 案例 C: 乱塞垃圾引起小模型混乱 (REJECT 0.60, PARTIAL 0.30, LEVERAGE 0.05, DECISIVE 0.05)
    # 和 0.10 < 0.45 -> 不触发 LEVERAGE 护栏，维持 REJECT
    fb_res3 = check_softmax_fallback(0.05, 0.05, 0.30, 0.60)
    assert fb_res3 == "REJECT", f"Expected REJECT, got {fb_res3}"
    print("✔ Softmax 回退护栏: 模糊边界准确回退 LEVERAGE，乱塞垃圾严格保持 REJECT，断言通过。")

    print("\n=== [7] 验证把柄保底保护机制 (Leverage Floor Protection Guard) ===")
    # 场景 1: 玩家技能极低 (15)，面对死穴门槛 (80)，仅提交标准旁证 (+15) -> 门槛 65，差值 -50 < -20
    # 触发 Floor Protection 柔性降级为 PARTIAL 引导
    status1, rate1 = resolve_leverage_gamble(norm_delta=-50)
    assert status1 == "FLOOR_PROTECTION_PARTIAL_HINT"
    assert rate1 == 0.0
    print("✔ 极低属性与弱筹码差值 (-50 < -20) 触发保底保护，降级为 PARTIAL 引导，不触发敌对惩罚。")

    # 场景 2: 差值在普通失败区 [-20, -10) -> 普通交涉僵局
    status2, rate2 = resolve_leverage_gamble(norm_delta=-15)
    assert status2 == "RED_FAIL_NORMAL"
    print("✔ 普通失败区差值 (-15) 保持普通僵局反馈。")

    # 场景 3: 差值在临界带 [-10, 0) -> 正常博弈
    status3, rate3 = resolve_leverage_gamble(norm_delta=-5, luck=5)
    assert status3 == "ORANGE_CRITICAL_BAND"
    assert rate3 == 0.55
    print("✔ 临界博弈带差值 (-5) 正常计算胜率 (55%)。")

    print("\n========================================================")
    print("🎉 ALL 7 TEST SUITES PASSED! 数值系统 100% 严密自洽，0 人工误差！")
    print("========================================================")

if __name__ == "__main__":
    test_all()
