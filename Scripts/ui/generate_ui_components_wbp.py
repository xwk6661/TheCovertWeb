"""Generate reusable UI building-block WBPs under /Game/UI/Widgets/Components/:
  - WBP_CWHUDVitalBar   (UCWHUDVitalBarWidget)
  - WBP_CWDossierHeader (UCWDossierHeaderWidget)
  - WBP_CWAttributeRow  (UCWAttributeRowWidget)
  - WBP_CWSkillRow      (UCWSkillRowWidget)
"""

import os
import sys
import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st

COMP_FOLDER = "/Game/UI/Widgets/Components"


def generate_hud_vital_bar():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(COMP_FOLDER, "WBP_CWHUDVitalBar", unreal.CWHUDVitalBarWidget)

    root = sub.create_and_add_widget(bp, unreal.SizeBox, "VitalBarSizeBox")
    root.widget.set_width_override(352.0)
    root.widget.set_height_override(23.0)

    canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "VitalBarCanvas", root.widget)

    icon = sub.create_and_add_widget(bp, unreal.Image, "VitalIcon", canvas.widget)
    st.set_canvas_slot(icon, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (0.0, 0.0), (20.0, 20.0))
    icon.widget.set_brush(st.make_catalog_brush("UI_Vital_HP", tint=st.COL_WHITE))

    # Optional label (collapsed by default to match minimalist SkyUI 01_HUD.jpg)
    lbl = sub.create_and_add_widget(bp, unreal.TextBlock, "VitalLabel", canvas.widget)
    st.set_canvas_slot(lbl, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (0.0, 0.0), (1.0, 1.0))
    st.style_text(lbl.widget, "生命值", 10, st.COL_TEXT_PRIMARY)
    lbl.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    bar_h = 11.0
    inset_x = 3.0
    inset_y = 1.5
    bar_bg = sub.create_and_add_widget(bp, unreal.Image, "BarBg", canvas.widget)
    st.set_canvas_slot(bar_bg, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (30.0, 0.0), (210.0, bar_h))
    bar_bg.widget.set_brush(st.make_solid_brush((0.015, 0.020, 0.030, 0.88), (210.0, bar_h)))

    bar_fill = sub.create_and_add_widget(bp, unreal.Image, "BarFill", canvas.widget)
    st.set_canvas_slot(bar_fill, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (30.0 + inset_x, 0.0), (210.0 - inset_x * 2.0, bar_h - inset_y * 2.0))
    bar_fill.widget.set_brush(st.make_catalog_brush("UI_Bar_FillSegment", box=True, tint=st.COL_WHITE, max_corner_px=4.0))
    bar_fill.widget.set_color_and_opacity(unreal.LinearColor(*st.COL_VITAL_HP))

    val = sub.create_and_add_widget(bp, unreal.TextBlock, "VitalValue", canvas.widget)
    st.set_canvas_slot(val, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (250.0, 0.0), (98.0, 18.0))
    st.style_text(val.widget, "168 / 220", 13, st.COL_TEXT_PRIMARY, justify=unreal.TextJustify.LEFT, outline=1)

    return st.compile_and_save(bp, path)


def generate_dossier_header():
    """Shared top navigation bar for peer-level full-screen Dossier pages (Inventory & CharacterSheet)."""
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(COMP_FOLDER, "WBP_CWDossierHeader", unreal.CWDossierHeaderWidget)

    root = sub.create_and_add_widget(bp, unreal.SizeBox, "DossierHeaderSize")
    root.widget.set_height_override(72.0)

    canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "DossierHeaderCanvas", root.widget)

    brand = sub.create_and_add_widget(bp, unreal.TextBlock, "BrandHeaderText", canvas.widget)
    st.set_canvas_slot(brand, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (64.0, 0.0), auto_size=True)
    st.style_text(brand.widget, "THE COVERT WEB // 档案", 12, st.COL_TEXT_SECONDARY)

    nav_row = sub.create_and_add_widget(bp, unreal.HorizontalBox, "TopNavTabs", canvas.widget)
    st.set_canvas_slot(nav_row, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, 0.0), auto_size=True)

    # Inventory Tab
    inv_btn = sub.create_and_add_widget(bp, unreal.Button, "InventoryTabButton", nav_row.widget)
    st.set_box_slot(inv_btn.slot, padding=(0.0, 0.0, 28.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    st.style_button(inv_btn.widget, None, None, transparent=True)
    inv_col = sub.create_and_add_widget(bp, unreal.VerticalBox, "InventoryTabCol", inv_btn.widget)
    st.fill_button_slot(inv_col, (12.0, 4.0, 12.0, 2.0))
    inv_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "InventoryTabText", inv_col.widget)
    st.style_text(inv_txt.widget, "行囊", 16, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)
    inv_ul = sub.create_and_add_widget(bp, unreal.Image, "InventoryTabUnderline", inv_col.widget)
    st.set_box_slot(inv_ul.slot, padding=(0.0, 4.0, 0.0, 0.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    inv_ul.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (72.0, 2.0)))
    inv_ul.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    # Character Tab
    char_btn = sub.create_and_add_widget(bp, unreal.Button, "CharacterTabButton", nav_row.widget)
    st.set_box_slot(char_btn.slot, padding=(0.0, 0.0, 0.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    st.style_button(char_btn.widget, None, None, transparent=True)
    char_col = sub.create_and_add_widget(bp, unreal.VerticalBox, "CharacterTabCol", char_btn.widget)
    st.fill_button_slot(char_col, (12.0, 4.0, 12.0, 2.0))
    char_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "CharacterTabText", char_col.widget)
    st.style_text(char_txt.widget, "角色", 16, st.COL_GOLD, justify=unreal.TextJustify.CENTER)
    char_ul = sub.create_and_add_widget(bp, unreal.Image, "CharacterTabUnderline", char_col.widget)
    st.set_box_slot(char_ul.slot, padding=(0.0, 4.0, 0.0, 0.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    char_ul.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (72.0, 2.0)))

    # Peer tabs (Quests & Map) — real buttons with underline, same affordance as Inventory/Character.
    for tab_key, tab_label, pad_right in [("QuestsTab", "任务", 28.0), ("MapTab", "地图", 0.0)]:
        tab_btn = sub.create_and_add_widget(bp, unreal.Button, f"{tab_key}Button", nav_row.widget)
        st.set_box_slot(tab_btn.slot, padding=(0.0, 0.0, pad_right, 0.0),
                        valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
        st.style_button(tab_btn.widget, None, None, transparent=True)
        tab_col = sub.create_and_add_widget(bp, unreal.VerticalBox, f"{tab_key}Col", tab_btn.widget)
        st.fill_button_slot(tab_col, (12.0, 4.0, 12.0, 2.0))
        t_txt = sub.create_and_add_widget(bp, unreal.TextBlock, f"{tab_key}Text", tab_col.widget)
        st.style_text(t_txt.widget, tab_label, 16, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)
        t_ul = sub.create_and_add_widget(bp, unreal.Image, f"{tab_key}Underline", tab_col.widget)
        st.set_box_slot(t_ul.slot, padding=(0.0, 4.0, 0.0, 0.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
        t_ul.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (72.0, 2.0)))
        t_ul.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    status = sub.create_and_add_widget(bp, unreal.TextBlock, "StatusSummaryText", canvas.widget)
    st.set_canvas_slot(status, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (-154.0, 0.0), auto_size=True)
    st.style_text(status.widget, "银币 40  •  负重 0.4 / 210.0 kg", 13, st.COL_GOLD, justify=unreal.TextJustify.RIGHT)

    close_btn = sub.create_and_add_widget(bp, unreal.Button, "CloseButton", canvas.widget)
    st.set_canvas_slot(close_btn, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (-64.0, 0.0), (76.0, 28.0))
    st.style_button(close_btn.widget, None, None, transparent=True)
    close_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "CloseButtonText", close_btn.widget)
    st.fill_button_slot(close_txt)
    st.style_text(close_txt.widget, "✕ 关闭", 12, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    hairline = sub.create_and_add_widget(bp, unreal.Image, "HeaderHairline", canvas.widget)
    st.set_anchors(hairline.slot, (0.0, 1.0), (1.0, 1.0), (0.0, 1.0), (64.0, 0.0, 64.0, 1.0))
    hairline.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    return st.compile_and_save(bp, path)


def generate_attribute_row():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(COMP_FOLDER, "WBP_CWAttributeRow", unreal.CWAttributeRowWidget)

    root = sub.create_and_add_widget(bp, unreal.SizeBox, "AttributeRowSize")
    root.widget.set_height_override(32.0)

    canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "AttributeRowCanvas", root.widget)

    icon = sub.create_and_add_widget(bp, unreal.Image, "RowIcon", canvas.widget)
    st.set_canvas_slot(icon, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (0.0, 0.0), (18.0, 18.0))
    icon.widget.set_brush(st.make_catalog_brush("UI_Attr_Strength", tint=st.COL_TEXT_PRIMARY))

    label = sub.create_and_add_widget(bp, unreal.TextBlock, "RowLabel", canvas.widget)
    st.set_canvas_slot(label, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (26.0, 0.0), (144.0, 20.0))
    st.style_text(label.widget, "力量", 12, st.COL_TEXT_PRIMARY)

    val_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "RowValue", canvas.widget)
    st.set_canvas_slot(val_txt, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (174.0, 0.0), (26.0, 20.0))
    st.style_text(val_txt.widget, "6", 12, st.COL_TEXT_PRIMARY, justify=unreal.TextJustify.RIGHT)

    br_l = sub.create_and_add_widget(bp, unreal.TextBlock, "PipBracketLeft", canvas.widget)
    st.set_canvas_slot(br_l, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (206.0, -1.0), (10.0, 18.0))
    st.style_text(br_l.widget, "[", 12, st.COL_TEXT_SECONDARY, shadow=False)

    for pip_idx in range(10):
        pip = sub.create_and_add_widget(bp, unreal.Image, f"Pip{pip_idx}", canvas.widget)
        st.set_canvas_slot(pip, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (218.0 + pip_idx * 13.0, 0.0), (9.0, 9.0))
        pip.widget.set_brush(st.make_solid_brush(st.COL_WHITE, (9.0, 9.0)))
        pip.widget.set_color_and_opacity(unreal.LinearColor(*(st.COL_PIP_ON if pip_idx < 6 else st.COL_PIP_OFF)))

    br_r = sub.create_and_add_widget(bp, unreal.TextBlock, "PipBracketRight", canvas.widget)
    st.set_canvas_slot(br_r, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (349.0, -1.0), (10.0, 18.0))
    st.style_text(br_r.widget, "]", 12, st.COL_TEXT_SECONDARY, shadow=False)

    plus_btn = sub.create_and_add_widget(bp, unreal.Button, "PlusButton", canvas.widget)
    plus_btn.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)
    st.set_canvas_slot(plus_btn, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (0.0, 0.0), (26.0, 22.0))
    st.style_button(plus_btn.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=6.0)
    plus_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "PlusButtonText", plus_btn.widget)
    st.fill_button_slot(plus_txt)
    st.style_text(plus_txt.widget, "+", 12, st.COL_GOLD, justify=unreal.TextJustify.CENTER)

    return st.compile_and_save(bp, path)


def generate_skill_row():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(COMP_FOLDER, "WBP_CWSkillRow", unreal.CWSkillRowWidget)

    root = sub.create_and_add_widget(bp, unreal.SizeBox, "SkillRowSize")
    root.widget.set_height_override(58.0)

    canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "SkillRowCanvas", root.widget)

    bullet = sub.create_and_add_widget(bp, unreal.Image, "Bullet", canvas.widget)
    st.set_canvas_slot(bullet, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 9.0), (4.0, 4.0))
    bullet.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (4.0, 4.0)))

    label = sub.create_and_add_widget(bp, unreal.TextBlock, "RowLabel", canvas.widget)
    st.set_canvas_slot(label, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (14.0, 0.0), (320.0, 22.0))
    st.style_text(label.widget, "口才交涉", 13, st.COL_TEXT_PRIMARY)

    val_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "RowValue", canvas.widget)
    st.set_canvas_slot(val_txt, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-36.0, 0.0), (96.0, 22.0))
    st.style_text(val_txt.widget, "64 / 100", 13, st.COL_TEXT_PRIMARY, justify=unreal.TextJustify.RIGHT)

    plus_btn = sub.create_and_add_widget(bp, unreal.Button, "PlusButton", canvas.widget)
    plus_btn.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)
    st.set_canvas_slot(plus_btn, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (0.0, 0.0), (26.0, 22.0))
    st.style_button(plus_btn.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=6.0)
    plus_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "PlusButtonText", plus_btn.widget)
    st.fill_button_slot(plus_txt)
    st.style_text(plus_txt.widget, "+", 12, st.COL_GOLD, justify=unreal.TextJustify.CENTER)

    bar_w = 590.0
    bar_bg = sub.create_and_add_widget(bp, unreal.Image, "BarBg", canvas.widget)
    st.set_canvas_slot(bar_bg, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 32.0), (bar_w, 10.0))
    bar_bg.widget.set_brush(st.make_solid_brush((0.015, 0.020, 0.030, 0.88), (bar_w, 10.0)))

    fill_w = bar_w * 0.64
    bar_fill = sub.create_and_add_widget(bp, unreal.Image, "BarFill", canvas.widget)
    st.set_canvas_slot(bar_fill, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (2.0, 34.0), (fill_w, 6.0))
    bar_fill.widget.set_brush(st.make_catalog_brush("UI_Bar_FillSegment", box=True, tint=st.COL_WHITE, max_corner_px=3.0))
    bar_fill.widget.set_color_and_opacity(unreal.LinearColor(*st.COL_SKILL_BLUE))

    bar_cap = sub.create_and_add_widget(bp, unreal.Image, "BarCap", canvas.widget)
    st.set_canvas_slot(bar_cap, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (2.0 + fill_w, 30.0), (2.5, 14.0))
    bar_cap.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (2.5, 14.0)))

    return st.compile_and_save(bp, path)


def generate_all():
    return [
        generate_hud_vital_bar(),
        generate_dossier_header(),
        generate_attribute_row(),
        generate_skill_row(),
    ]


if __name__ == "__main__":
    print("[WBP] components generated:", generate_all())
