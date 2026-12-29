"""Generate 7 cohesive HUD functional sub-WBPs under /Game/UI/Widgets/HUD/:
  - WBP_CWHUDCompass           (UCWHUDCompassWidget)
  - WBP_CWHUDCenterReticle     (UCWHUDCenterReticleWidget)
  - WBP_CWHUDInteractionPrompt (UCWHUDInteractionPromptWidget)
  - WBP_CWHUDSituation         (UCWHUDSituationWidget)
  - WBP_CWHUDVitals            (UCWHUDVitalsWidget -> composes 4x WBP_CWHUDVitalBar)
  - WBP_CWHUDCombatOverlay     (UCWHUDCombatOverlayWidget)
  - WBP_CWHUDNotificationStack (UCWHUDNotificationStackWidget)
"""

import os
import sys
import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st

HUD_FOLDER = "/Game/UI/Widgets/HUD"
VITAL_BAR_PATH = "/Game/UI/Widgets/Components/WBP_CWHUDVitalBar"


def generate_compass():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDCompass", unreal.CWHUDCompassWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "CompassHost")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    scrim_top = sub.create_and_add_widget(bp, unreal.Image, "CompassTopBackdrop", root.widget)
    st.set_canvas_slot(scrim_top, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 8.0), (680.0, 88.0))
    scrim_top.widget.set_brush(st.make_solid_brush((0.008, 0.011, 0.018, 0.42)))

    track = sub.create_and_add_widget(bp, unreal.Image, "CompassTrack", root.widget)
    st.set_canvas_slot(track, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 38.0), (600.0, 2.0))
    track.widget.set_brush(st.make_solid_brush((0.85, 0.78, 0.62, 0.55), (600.0, 2.0)))

    ptr = sub.create_and_add_widget(bp, unreal.Image, "CompassPointer", root.widget)
    st.set_canvas_slot(ptr, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 42.0), (16.0, 10.0))
    ptr.widget.set_brush(st.make_catalog_brush("UI_Compass_Pointer", tint=st.COL_GOLD))

    sample_ticks = [("N", -90.0, st.COL_VITAL_DANGER), ("NE", 0.0, st.COL_TEXT_PRIMARY), ("E", 90.0, st.COL_TEXT_PRIMARY)]
    for i in range(8):
        mark = sub.create_and_add_widget(bp, unreal.Image, f"CompassTickMark_{i}", root.widget)
        tx = sample_ticks[i][1] if i < len(sample_ticks) else 0.0
        tcol = sample_ticks[i][2] if i < len(sample_ticks) else st.COL_TEXT_PRIMARY
        st.set_canvas_slot(mark, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (tx, 22.0), (1.5, 7.0))
        mark.widget.set_brush(st.make_solid_brush(tcol, (1.5, 7.0)))
        mark.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE if i < len(sample_ticks) else unreal.SlateVisibility.COLLAPSED)

        label = sub.create_and_add_widget(bp, unreal.TextBlock, f"CompassTickLabel_{i}", root.widget)
        st.set_canvas_slot(label, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (tx, 30.0), auto_size=True)
        st.style_text(label.widget, sample_ticks[i][0] if i < len(sample_ticks) else "N", 12, tcol, outline=1)
        label.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE if i < len(sample_ticks) else unreal.SlateVisibility.COLLAPSED)

    for i in range(8):
        poi = sub.create_and_add_widget(bp, unreal.TextBlock, f"CompassPoiLabel_{i}", root.widget)
        st.set_canvas_slot(poi, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 62.0), auto_size=True)
        st.style_text(poi.widget, "黑河渡口" if i == 0 else f"POI {i}", 12, st.COL_GOLD, outline=1)
        poi.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE if i == 0 else unreal.SlateVisibility.COLLAPSED)

    return st.compile_and_save(bp, path)


def generate_center_reticle():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDCenterReticle", unreal.CWHUDCenterReticleWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "CenterReticleRoot")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    crosshair = sub.create_and_add_widget(bp, unreal.CanvasPanel, "CrosshairCanvas", root.widget)
    st.set_canvas_slot(crosshair, (0.5, 0.5), (0.5, 0.5), (0.0, 0.0), (0.0, 0.0), (0.0, 0.0))

    crosshair_tex = sub.create_and_add_widget(bp, unreal.Image, "CrosshairTexture", crosshair.widget)
    st.set_canvas_slot(crosshair_tex, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (-12.0, -12.0), (24.0, 24.0))
    crosshair_tex.widget.set_brush(st.make_catalog_brush("UI_Crosshair_Reticle", tint=st.COL_TEXT_PRIMARY))

    line_pos = [(-10.0, -1.0), (4.0, -1.0), (-1.0, -10.0), (-1.0, 4.0)]
    line_size = [(6.0, 2.0), (6.0, 2.0), (2.0, 6.0), (2.0, 6.0)]
    for i in range(4):
        line = sub.create_and_add_widget(bp, unreal.Image, f"CrosshairLine_{i}", crosshair.widget)
        st.set_canvas_slot(line, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), line_pos[i], line_size[i])
        line.widget.set_brush(st.make_solid_brush(st.COL_TEXT_PRIMARY, line_size[i]))
        line.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    stealth_border = sub.create_and_add_widget(bp, unreal.Border, "StealthBorder", root.widget)
    st.set_canvas_slot(stealth_border, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, -76.0), auto_size=True)
    st.set_border_style(stealth_border.widget, None, (0.0, 0.0, 0.0, 0.0))

    stealth_col = sub.create_and_add_widget(bp, unreal.VerticalBox, "StealthRow", stealth_border.widget)
    stealth_icon_box = sub.create_and_add_widget(bp, unreal.SizeBox, "StealthIconBox", stealth_col.widget)
    stealth_icon_box.widget.set_width_override(32.0)
    stealth_icon_box.widget.set_height_override(32.0)
    st.set_box_slot(stealth_icon_box.slot, padding=(0.0, 0.0, 0.0, 3.0), halign=unreal.HorizontalAlignment.H_ALIGN_CENTER)
    stealth_icon = sub.create_and_add_widget(bp, unreal.Image, "StealthIcon", stealth_icon_box.widget)
    stealth_icon.widget.set_brush(st.make_catalog_brush("UI_Stealth_Hidden", tint=st.COL_WHITE))
    stealth_text = sub.create_and_add_widget(bp, unreal.TextBlock, "StealthText", stealth_col.widget)
    st.set_box_slot(stealth_text.slot, halign=unreal.HorizontalAlignment.H_ALIGN_CENTER)
    st.style_text(stealth_text.widget, "隐匿", 11, st.COL_GOLD)

    return st.compile_and_save(bp, path)


def generate_interaction_prompt():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDInteractionPrompt", unreal.CWHUDInteractionPromptWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "InteractionPromptRoot")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    prompt_border = sub.create_and_add_widget(bp, unreal.Border, "PromptBorder", root.widget)
    st.set_canvas_slot(prompt_border, (0.0, 0.0), (0.0, 0.0), (0.5, 1.0), (960.0, 660.0), auto_size=True)
    st.set_border_style(prompt_border.widget, "UI_Prompt_FloatingBar", (14.0, 5.0, 16.0, 5.0), tint=st.COL_WHITE, max_corner_px=12.0)
    prompt_border.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    prompt_row = sub.create_and_add_widget(bp, unreal.HorizontalBox, "PromptRow", prompt_border.widget)
    prompt_keycap_box = sub.create_and_add_widget(bp, unreal.SizeBox, "PromptKeycapBox", prompt_row.widget)
    prompt_keycap_box.widget.set_width_override(20.0)
    prompt_keycap_box.widget.set_height_override(20.0)
    st.set_box_slot(prompt_keycap_box.slot, padding=(0.0, 0.0, 8.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    prompt_keycap = sub.create_and_add_widget(bp, unreal.Image, "PromptKeycap", prompt_keycap_box.widget)
    prompt_keycap.widget.set_brush(st.make_catalog_brush("UI_Key_E", tint=st.COL_WHITE))
    prompt_text = sub.create_and_add_widget(bp, unreal.TextBlock, "PromptText", prompt_row.widget)
    st.set_box_slot(prompt_text.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    st.style_text(prompt_text.widget, "交谈", 14, st.COL_TEXT_PRIMARY, outline=1)

    prompt_anchor = sub.create_and_add_widget(bp, unreal.TextBlock, "PromptAnchorGlyph", root.widget)
    st.set_canvas_slot(prompt_anchor, (0.0, 0.0), (0.0, 0.0), (0.5, 0.5), (960.0, 676.0), auto_size=True)
    st.style_text(prompt_anchor.widget, "◆", 12, st.COL_GOLD, shadow=False)
    prompt_anchor.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    prompt_sub_border = sub.create_and_add_widget(bp, unreal.Border, "PromptSubBorder", root.widget)
    st.set_canvas_slot(prompt_sub_border, (0.0, 0.0), (0.0, 0.0), (0.5, 0.0), (960.0, 688.0), auto_size=True)
    prompt_sub_border.widget.set_editor_property("background", st.make_solid_brush((0.012, 0.016, 0.022, 0.78)))
    prompt_sub_border.widget.set_editor_property("padding", unreal.Margin(left=8.0, top=2.0, right=8.0, bottom=2.0))
    prompt_sub_border.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)
    prompt_sub_text = sub.create_and_add_widget(bp, unreal.TextBlock, "PromptSubText", prompt_sub_border.widget)
    st.style_text(prompt_sub_text.widget, "无人目击", 11, st.COL_TEXT_PRIMARY)

    return st.compile_and_save(bp, path)


def generate_situation():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDSituation", unreal.CWHUDSituationWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "SituationRoot")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    sit_border = sub.create_and_add_widget(bp, unreal.Border, "SituationBorder", root.widget)
    st.set_canvas_slot(sit_border, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-28.0, 28.0), auto_size=True)
    sit_border.widget.set_editor_property("background", st.make_solid_brush((0.010, 0.014, 0.022, 0.72)))
    sit_border.widget.set_editor_property("padding", unreal.Margin(left=0.0, top=10.0, right=16.0, bottom=10.0))

    sit_row = sub.create_and_add_widget(bp, unreal.HorizontalBox, "SituationAccentRow", sit_border.widget)
    sit_bar_box = sub.create_and_add_widget(bp, unreal.SizeBox, "SituationGoldBarBox", sit_row.widget)
    sit_bar_box.widget.set_width_override(3.0)
    st.set_box_slot(sit_bar_box.slot, padding=(0.0, 2.0, 14.0, 2.0), valign=unreal.VerticalAlignment.V_ALIGN_FILL)
    sit_bar = sub.create_and_add_widget(bp, unreal.Image, "SituationGoldBar", sit_bar_box.widget)
    sit_bar.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (3.0, 80.0)))

    sit_size = sub.create_and_add_widget(bp, unreal.SizeBox, "SituationSizeBox", sit_row.widget)
    sit_size.widget.set_width_override(320.0)
    sit_vbox = sub.create_and_add_widget(bp, unreal.VerticalBox, "SituationVBox", sit_size.widget)

    sit_title = sub.create_and_add_widget(bp, unreal.TextBlock, "SituationTitle", sit_vbox.widget)
    st.set_box_slot(sit_title.slot, padding=(0.0, 0.0, 0.0, 2.0))
    st.style_text(sit_title.widget, "黑河商路 · 当前局势", 15, st.COL_GOLD, wrap=True)

    sit_div_box = sub.create_and_add_widget(bp, unreal.SizeBox, "SituationDividerBox", sit_vbox.widget)
    sit_div_box.widget.set_height_override(4.0)
    st.set_box_slot(sit_div_box.slot, padding=(0.0, 2.0, 0.0, 6.0))
    sit_div = sub.create_and_add_widget(bp, unreal.Image, "SituationDivider", sit_div_box.widget)
    sit_div.widget.set_brush(st.make_catalog_brush("UI_Divider_Gold", box=True, tint=st.COL_BRASS, max_corner_px=4.0))

    sit_body = sub.create_and_add_widget(bp, unreal.VerticalBox, "SituationBodyBox", sit_vbox.widget)
    preview_lines = [
        "• 向渡口管事核实货船扣押原因",
        "• 避开码头夜间巡逻守卫",
        "• 从石桥暗桩方向潜入仓库",
    ]
    for i in range(6):
        line = sub.create_and_add_widget(bp, unreal.TextBlock, f"SituationLine_{i}", sit_body.widget)
        st.set_box_slot(line.slot, padding=(0.0, 0.0, 0.0, 3.0))
        st.style_text(line.widget, preview_lines[i] if i < len(preview_lines) else "", 13, st.COL_TEXT_PRIMARY, wrap=True, outline=1)
        line.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE if i < len(preview_lines) else unreal.SlateVisibility.COLLAPSED)

    sit_footer = sub.create_and_add_widget(bp, unreal.TextBlock, "SituationFooter", sit_vbox.widget)
    st.set_box_slot(sit_footer.slot, padding=(0.0, 6.0, 0.0, 0.0))
    st.style_text(sit_footer.widget, "[H] 操作指南  [J] 任务日志  [I] 行囊", 10, st.COL_TEXT_SECONDARY, wrap=True)

    leg_border = sub.create_and_add_widget(bp, unreal.Border, "PerceptionLegendBorder", root.widget)
    st.set_canvas_slot(leg_border, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-28.0, 210.0), auto_size=True)
    st.set_border_style(leg_border.widget, "UI_Panel_SideCard", st.SIDE_CARD_PADDING, tint=st.COL_WHITE, max_corner_px=12.0)
    leg_border.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    leg_size = sub.create_and_add_widget(bp, unreal.SizeBox, "PerceptionLegendSizeBox", leg_border.widget)
    leg_size.widget.set_width_override(330.0)
    leg_vbox = sub.create_and_add_widget(bp, unreal.VerticalBox, "PerceptionLegendVBox", leg_size.widget)
    leg_title = sub.create_and_add_widget(bp, unreal.TextBlock, "PerceptionLegendTitle", leg_vbox.widget)
    st.style_text(leg_title.widget, "NPC 感知视野图例 [N 开关]", 14, st.COL_GOLD)

    legend_lines = [
        "青色扇区：135° 视野 (8.5m)",
        "黄色圆圈：听觉警戒圈 (3.5m)",
        "绿线可见 / 红线遮挡 / 蓝线守卫联防",
        "金色警觉 / 红色拔剑迎战",
    ]
    for i, text in enumerate(legend_lines):
        line = sub.create_and_add_widget(bp, unreal.TextBlock, f"PerceptionLegendLine_{i}", leg_vbox.widget)
        st.set_box_slot(line.slot, padding=(0.0, 3.0, 0.0, 0.0))
        st.style_text(line.widget, text, 11, st.COL_TEXT_SECONDARY)

    return st.compile_and_save(bp, path)


def generate_vitals():
    sub = st.get_subsystem()
    asset_lib = st.get_asset_lib()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDVitals", unreal.CWHUDVitalsWidget)

    vital_bar_bp = asset_lib.load_asset(VITAL_BAR_PATH)
    if vital_bar_bp is None:
        raise RuntimeError(f"Missing component WBP: {VITAL_BAR_PATH}")
    vital_bar_cls = vital_bar_bp.generated_class()

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "VitalsRoot")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    combat_border = sub.create_and_add_widget(bp, unreal.Border, "CombatBorder", root.widget)
    st.set_canvas_slot(combat_border, (0.0, 1.0), (0.0, 1.0), (0.0, 1.0), (24.0, -24.0), (368.0, 122.0))
    combat_border.widget.set_editor_property("background", st.make_solid_brush((0.008, 0.011, 0.018, 0.52)))
    combat_border.widget.set_editor_property("padding", unreal.Margin(left=10.0, top=8.0, right=10.0, bottom=8.0))

    vitals_vbox = sub.create_and_add_widget(bp, unreal.VerticalBox, "VitalsStackBox", combat_border.widget)
    vital_icons = ["UI_Vital_HP", "UI_Vital_AP", "UI_Vital_Stamina", "UI_Vital_Poise"]
    for i in range(4):
        bar = sub.create_and_add_widget(bp, vital_bar_cls, f"VitalBar_{i}", vitals_vbox.widget)
        bar.widget.set_editor_property("default_icon_asset_id", vital_icons[i])
        st.set_box_slot(bar.slot, padding=(0.0, 0.0, 0.0, 3.0))

    combat_state = sub.create_and_add_widget(bp, unreal.Border, "CombatStateBorder", root.widget)
    st.set_canvas_slot(combat_state, (0.0, 1.0), (0.0, 1.0), (0.0, 1.0), (28.0, -142.0), auto_size=True)
    st.set_border_style(combat_state.widget, "UI_Prompt_FloatingBar", (10.0, 3.0, 10.0, 3.0), tint=st.COL_WHITE, max_corner_px=10.0)
    combat_state.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)
    combat_state_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "CombatStateText", combat_state.widget)
    st.style_text(combat_state_txt.widget, "举盾防御", 11, st.COL_TEXT_PRIMARY)

    ctrl_border = sub.create_and_add_widget(bp, unreal.Border, "ControlsHelpBorder", root.widget)
    st.set_canvas_slot(ctrl_border, (0.0, 1.0), (0.0, 1.0), (0.0, 1.0), (28.0, -148.0), (435.0, 228.0))
    st.set_border_style(ctrl_border.widget, "UI_Panel_SideCard", st.SIDE_CARD_PADDING, tint=st.COL_WHITE, max_corner_px=12.0)
    ctrl_border.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    ctrl_vbox = sub.create_and_add_widget(bp, unreal.VerticalBox, "ControlsHelpVBox", ctrl_border.widget)
    ctrl_lines = [
        "◆ 类魂战斗操作指南 (Souls-Like Combat)",
        "• [Q / 鼠标中键] 类魂锁定敌对目标 | 鼠标左右微滑切锁",
        "• [鼠标左键] 轻攻击连招 (三段) | [X] 重攻击蓄力劈砍",
        "• [鼠标右键 按住] 举盾防御 (免伤85%) | [F] 完美招架弹反",
        "• [V] 武器专属战技 (Weapon Art) | [Z] 切换武器库",
        "• [空格 Space / Alt] 战术翻滚闪避 (0.35s 无敌帧)",
        "• [W/A/S/D] 角色移动 | [CapsLock] 步行/慢跑 | [ [ / ] ] 微调移速",
        "• [C] 潜行下蹲绕背扒窃 | [E] 拾取/交涉 | [K] 角色属性 | [I/Tab] 行囊",
        "• [G] 慢放模式 (0.2x/0.05x) | [B] 碰撞箱可视化 | [N] 感知图例",
    ]
    for i, text in enumerate(ctrl_lines):
        b_header = (i == 0)
        line = sub.create_and_add_widget(bp, unreal.TextBlock, f"ControlsHelpLine_{i}", ctrl_vbox.widget)
        st.set_box_slot(line.slot, padding=(0.0, 0.0 if b_header else 2.0, 0.0, 0.0))
        st.style_text(line.widget, text, 13 if b_header else 11, st.COL_GOLD if b_header else st.COL_TEXT_PRIMARY, wrap=True)

    return st.compile_and_save(bp, path)


def generate_combat_overlay():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDCombatOverlay", unreal.CWHUDCombatOverlayWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "CombatOverlayRoot")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    enemy_canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "EnemyBarCanvas", root.widget)
    st.set_canvas_slot(enemy_canvas, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 126.0), (280.0, 40.0))
    enemy_canvas.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    enemy_hp_bg = sub.create_and_add_widget(bp, unreal.Image, "EnemyHpBg", enemy_canvas.widget)
    st.set_canvas_slot(enemy_hp_bg, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (280.0, 12.0))
    enemy_hp_bg.widget.set_brush(st.make_catalog_brush("UI_Bar_TrackFrame", box=True, tint=st.COL_WHITE, max_corner_px=5.0))

    enemy_hp_fill = sub.create_and_add_widget(bp, unreal.Image, "EnemyHpFill", enemy_canvas.widget)
    st.set_canvas_slot(enemy_hp_fill, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (2.0, 2.0), (276.0, 8.0))
    enemy_hp_fill.widget.set_brush(st.make_catalog_brush("UI_Bar_FillSegment", box=True, tint=st.COL_WHITE, max_corner_px=4.0))
    enemy_hp_fill.widget.set_color_and_opacity(unreal.LinearColor(0.82, 0.22, 0.20, 0.95))

    enemy_text = sub.create_and_add_widget(bp, unreal.TextBlock, "EnemyText", enemy_canvas.widget)
    st.set_canvas_slot(enemy_text, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (6.0, -18.0), (268.0, 16.0))
    st.style_text(enemy_text.widget, "敌对目标", 12, st.COL_TEXT_PRIMARY, outline=1)

    enemy_poise_bg = sub.create_and_add_widget(bp, unreal.Image, "EnemyPoiseBg", enemy_canvas.widget)
    st.set_canvas_slot(enemy_poise_bg, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 14.0), (280.0, 6.0))
    enemy_poise_bg.widget.set_brush(st.make_catalog_brush("UI_Bar_TrackFrame", box=True, tint=st.COL_WHITE, max_corner_px=3.0))

    enemy_poise_fill = sub.create_and_add_widget(bp, unreal.Image, "EnemyPoiseFill", enemy_canvas.widget)
    st.set_canvas_slot(enemy_poise_fill, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (2.0, 15.0), (276.0, 4.0))
    enemy_poise_fill.widget.set_brush(st.make_catalog_brush("UI_Bar_FillSegment", box=True, tint=st.COL_WHITE, max_corner_px=3.0))
    enemy_poise_fill.widget.set_color_and_opacity(unreal.LinearColor(0.85, 0.68, 0.28, 0.95))

    lock_canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "LockOnCanvas", root.widget)
    st.set_canvas_slot(lock_canvas, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (910.0, 510.0), (100.0, 60.0))
    lock_canvas.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    lock_img = sub.create_and_add_widget(bp, unreal.Image, "LockOnImage", lock_canvas.widget)
    st.set_canvas_slot(lock_img, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (38.0, 22.0), (24.0, 24.0))
    lock_img.widget.set_brush(st.make_catalog_brush("UI_LockOn", tint=st.COL_GOLD))

    lock_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "LockOnText", lock_canvas.widget)
    st.set_canvas_slot(lock_txt, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 2.0), (100.0, 16.0))
    st.style_text(lock_txt.widget, "◆ 锁定", 11, st.COL_GOLD, justify=unreal.TextJustify.CENTER)

    for i in range(8):
        dmg = sub.create_and_add_widget(bp, unreal.TextBlock, f"FloatingDamage_{i}", root.widget)
        st.set_canvas_slot(dmg, (0.0, 0.0), (0.0, 0.0), (0.5, 0.5), (960.0, 460.0), auto_size=True)
        st.style_text(dmg.widget, "-24", 16, st.COL_VITAL_DANGER, outline=1)
        dmg.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    return st.compile_and_save(bp, path)


def generate_notification_stack():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(HUD_FOLDER, "WBP_CWHUDNotificationStack", unreal.CWHUDNotificationStackWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "NotificationStackRoot")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    notify_vbox = sub.create_and_add_widget(bp, unreal.VerticalBox, "NotificationVBox", root.widget)
    st.set_canvas_slot(notify_vbox, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 176.0), auto_size=True)

    for i in range(4):
        nb = sub.create_and_add_widget(bp, unreal.Border, f"NotificationBorder_{i}", notify_vbox.widget)
        st.set_box_slot(nb.slot, padding=(0.0, 0.0, 0.0, 6.0), halign=unreal.HorizontalAlignment.H_ALIGN_CENTER)
        st.set_border_style(nb.widget, "UI_Toast_Notification", (0.0, 0.0, 0.0, 0.0), tint=st.COL_WHITE, max_corner_px=12.0)
        nb.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

        nrow = sub.create_and_add_widget(bp, unreal.HorizontalBox, f"NotificationRow_{i}", nb.widget)
        sbox = sub.create_and_add_widget(bp, unreal.SizeBox, f"NotificationStripBox_{i}", nrow.widget)
        sbox.widget.set_width_override(4.0)
        sbox.widget.set_height_override(24.0)
        st.set_box_slot(sbox.slot, padding=(12.0, 6.0, 0.0, 6.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
        strip = sub.create_and_add_widget(bp, unreal.Image, f"NotificationStrip_{i}", sbox.widget)
        strip.widget.set_brush(st.make_solid_brush(st.COL_VITAL_STAMINA, (4.0, 24.0)))

        tbox = sub.create_and_add_widget(bp, unreal.SizeBox, f"NotificationTextBox_{i}", nrow.widget)
        tbox.widget.set_width_override(460.0)
        st.set_box_slot(tbox.slot, padding=(12.0, 6.0, 16.0, 6.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
        ntxt = sub.create_and_add_widget(bp, unreal.TextBlock, f"NotificationText_{i}", tbox.widget)
        st.style_text(ntxt.widget, "收到新的线索更新", 13, st.COL_TEXT_PRIMARY, wrap=True)

    return st.compile_and_save(bp, path)


def generate_all():
    return [
        generate_compass(),
        generate_center_reticle(),
        generate_interaction_prompt(),
        generate_situation(),
        generate_vitals(),
        generate_combat_overlay(),
        generate_notification_stack(),
    ]


if __name__ == "__main__":
    print("[WBP] HUD sub-widgets generated:", generate_all())
