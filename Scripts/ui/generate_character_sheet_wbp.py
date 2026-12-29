"""Generate modular /Game/UI/Widgets/WBP_CWCharacterSheet using shared components:
  - WBP_CWDossierHeader (top navigation bar, shared with WBP_CWInventoryScreen)
  - 7x WBP_CWAttributeRow (StatRow0..6)
  - 7x WBP_CWSkillRow (SkillRow0..6)
"""

import os
import sys
import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st

ASSET_FOLDER = "/Game/UI/Widgets"
ASSET_NAME = "WBP_CWCharacterSheet"
HEADER_WBP_PATH = "/Game/UI/Widgets/Components/WBP_CWDossierHeader"
ATTR_ROW_WBP_PATH = "/Game/UI/Widgets/Components/WBP_CWAttributeRow"
SKILL_ROW_WBP_PATH = "/Game/UI/Widgets/Components/WBP_CWSkillRow"


def load_wbp_class(asset_path):
    bp = st.get_asset_lib().load_asset(asset_path)
    if bp is None:
        raise RuntimeError(f"Missing component WBP: {asset_path}")
    return bp.generated_class()


def generate():
    sub = st.get_subsystem()
    header_cls = load_wbp_class(HEADER_WBP_PATH)
    attr_row_cls = load_wbp_class(ATTR_ROW_WBP_PATH)
    skill_row_cls = load_wbp_class(SKILL_ROW_WBP_PATH)

    bp, path = st.recreate_wbp(ASSET_FOLDER, ASSET_NAME, unreal.CWCharacterSheetPanelWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "CharacterSheetRoot")

    st.add_background_blur(bp, root.widget, "CharacterBackdropBlur", strength=8.0)

    scrim = sub.create_and_add_widget(bp, unreal.Image, "Scrim", root.widget)
    st.set_fill(scrim)
    scrim.widget.set_brush(st.make_solid_brush(st.COL_DOSSIER_SCRIM))

    scale_box = sub.create_and_add_widget(bp, unreal.ScaleBox, "CharacterSheetScaleBox", root.widget)
    st.set_fill(scale_box)
    scale_box.widget.set_editor_property("stretch", unreal.Stretch.SCALE_TO_FIT)

    design_size = sub.create_and_add_widget(bp, unreal.SizeBox, "CharacterSheetDesignSize", scale_box.widget)
    design_size.widget.set_width_override(1920.0)
    design_size.widget.set_height_override(1080.0)

    canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "DossierCanvas", design_size.widget)

    # Shared Top Navigation Header (peer-level with InventoryScreen!)
    header = sub.create_and_add_widget(bp, header_cls, "DossierHeader", canvas.widget)
    st.set_anchors(header.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 0.0, 0.0, 72.0))

    # Vertical column hairlines
    div1 = sub.create_and_add_widget(bp, unreal.Image, "ColDividerLeft", canvas.widget)
    st.set_anchors(div1.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (540.0, 96.0, 1.0, 64.0))
    div1.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    div2 = sub.create_and_add_widget(bp, unreal.Image, "ColDividerRight", canvas.widget)
    st.set_anchors(div2.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (1240.0, 96.0, 1.0, 64.0))
    div2.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    # LEFT COLUMN (x=64, w=440)
    left_col = sub.create_and_add_widget(bp, unreal.CanvasPanel, "LeftDossierColumn", canvas.widget)
    st.set_anchors(left_col.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (64.0, 96.0, 440.0, 64.0))

    portrait_frame = sub.create_and_add_widget(bp, unreal.Border, "PortraitFrameBorder", left_col.widget)
    st.set_canvas_slot(portrait_frame, (0.5, 0.0), (0.5, 0.0), (0.5, 0.0), (0.0, 8.0), (156.0, 156.0))
    portrait_frame.widget.set_editor_property("background", st.make_catalog_brush("UI_Frame_Portrait", box=True, tint=st.COL_WHITE, max_corner_px=14.0))
    portrait_frame.widget.set_editor_property("padding", unreal.Margin(left=8.0, top=8.0, right=8.0, bottom=8.0))
    portrait_img = sub.create_and_add_widget(bp, unreal.Image, "PortraitImage", portrait_frame.widget)
    portrait_img.widget.set_brush(st.make_catalog_brush("Portrait_Player", tint=st.COL_WHITE))

    name_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "NameText", left_col.widget)
    st.set_anchors(name_txt.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 176.0, 0.0, 28.0))
    st.style_text(name_txt.widget, "黑河行者", 20, st.COL_GOLD, justify=unreal.TextJustify.CENTER)

    level_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "LevelText", left_col.widget)
    st.set_anchors(level_txt.slot, (0.0, 0.0), (0.5, 0.0), (0.0, 0.0), (0.0, 208.0, 6.0, 20.0))
    st.style_text(level_txt.widget, "等级 1", 11, st.COL_BRASS, justify=unreal.TextJustify.RIGHT)

    class_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "ClassText", left_col.widget)
    st.set_anchors(class_txt.slot, (0.5, 0.0), (1.0, 0.0), (0.0, 0.0), (8.0, 208.0, 0.0, 20.0))
    st.style_text(class_txt.widget, "调查行商", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.LEFT)

    rep_title = sub.create_and_add_widget(bp, unreal.TextBlock, "ReputationTitleText", left_col.widget)
    st.set_anchors(rep_title.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 252.0, 36.0, 22.0))
    st.style_text(rep_title.widget, "阵营声望 // FACTION REPUTATION", 14, st.COL_TEXT_PRIMARY)

    faction_icon = sub.create_and_add_widget(bp, unreal.Image, "FactionIcon", left_col.widget)
    st.set_canvas_slot(faction_icon, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (0.0, 250.0), (22.0, 22.0))
    faction_icon.widget.set_brush(st.make_catalog_brush("UI_Fac_Neutral", tint=st.COL_WHITE))

    rep_line = sub.create_and_add_widget(bp, unreal.Image, "ReputationHairline", left_col.widget)
    st.set_anchors(rep_line.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 278.0, 0.0, 1.0))
    rep_line.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    rep_body = sub.create_and_add_widget(bp, unreal.TextBlock, "ReputationBodyText", left_col.widget)
    st.set_anchors(rep_body.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 286.0, 0.0, 56.0))
    st.style_text(rep_body.widget, "河帮商行：中立  |  黑河哨卫：守法", 12, st.COL_TEXT_PRIMARY, wrap=True)

    attr_title = sub.create_and_add_widget(bp, unreal.TextBlock, "AttributesSectionTitle", left_col.widget)
    st.set_anchors(attr_title.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 354.0, 0.0, 22.0))
    st.style_text(attr_title.widget, "基础属性 // ATTRIBUTES", 14, st.COL_TEXT_PRIMARY)

    attr_line = sub.create_and_add_widget(bp, unreal.Image, "AttributesHairline", left_col.widget)
    st.set_anchors(attr_line.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 380.0, 0.0, 1.0))
    attr_line.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    attr_box = sub.create_and_add_widget(bp, unreal.VerticalBox, "AttributeListBox", left_col.widget)
    st.set_stretch(attr_box, (0.0, 0.0), (1.0, 1.0), (0.0, 392.0, 0.0, 0.0))
    attr_pts = sub.create_and_add_widget(bp, unreal.TextBlock, "AttributePointsText", left_col.widget)
    st.set_canvas_slot(attr_pts, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (0.0, 366.0), (220.0, 22.0))
    st.style_text(attr_pts.widget, "剩余属性点：0", 12, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)
    for row_idx in range(7):
        row = sub.create_and_add_widget(bp, attr_row_cls, f"StatRow{row_idx}", attr_box.widget)
        st.set_box_slot(row.slot, padding=(0.0, 0.0, 0.0, 4.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)

    # MIDDLE COLUMN (x=590, w=590)
    mid_col = sub.create_and_add_widget(bp, unreal.CanvasPanel, "MiddleSkillsColumn", canvas.widget)
    st.set_anchors(mid_col.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (590.0, 96.0, 590.0, 64.0))

    skill_title = sub.create_and_add_widget(bp, unreal.TextBlock, "SkillsSectionTitle", mid_col.widget)
    st.set_anchors(skill_title.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 8.0, 0.0, 26.0))
    st.style_text(skill_title.widget, "核心技能 // CORE SKILLS", 14, st.COL_TEXT_PRIMARY)
    skill_pts = sub.create_and_add_widget(bp, unreal.TextBlock, "SkillPointsText", mid_col.widget)
    st.set_canvas_slot(skill_pts, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (0.0, 8.0), (220.0, 24.0))
    st.style_text(skill_pts.widget, "剩余技能点：0", 12, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)

    skill_line = sub.create_and_add_widget(bp, unreal.Image, "SkillsHairline", mid_col.widget)
    st.set_anchors(skill_line.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 40.0, 0.0, 1.0))
    skill_line.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    skill_box = sub.create_and_add_widget(bp, unreal.VerticalBox, "SkillListBox", mid_col.widget)
    st.set_stretch(skill_box, (0.0, 0.0), (1.0, 1.0), (0.0, 62.0, 0.0, 0.0))
    for row_idx in range(7):
        row = sub.create_and_add_widget(bp, skill_row_cls, f"SkillRow{row_idx}", skill_box.widget)
        st.set_box_slot(row.slot, padding=(0.0, 0.0, 0.0, 14.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)

    # RIGHT COLUMN (x=1290 .. right margin 64)
    right_col = sub.create_and_add_widget(bp, unreal.CanvasPanel, "RightTraitsColumn", canvas.widget)
    st.set_stretch(right_col, (0.0, 0.0), (1.0, 1.0), (1290.0, 96.0, 64.0, 64.0))

    trait_title = sub.create_and_add_widget(bp, unreal.TextBlock, "TraitsSectionTitle", right_col.widget)
    st.set_anchors(trait_title.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 8.0, 0.0, 26.0))
    st.style_text(trait_title.widget, "特性与状态 // ACTIVE TRAITS & STANDING", 14, st.COL_TEXT_PRIMARY)

    trait_line = sub.create_and_add_widget(bp, unreal.Image, "TraitsHairline", right_col.widget)
    st.set_anchors(trait_line.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 40.0, 0.0, 1.0))
    trait_line.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    trait_watermark = sub.create_and_add_widget(bp, unreal.Image, "TraitsWatermark", right_col.widget)
    st.set_canvas_slot(trait_watermark, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, 260.0), (300.0, 300.0))
    trait_watermark.widget.set_brush(st.make_catalog_brush("UI_Compass_Rose", tint=(0.85, 0.69, 0.34, 0.045)))

    trait_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "TraitText", right_col.widget)
    st.set_stretch(trait_txt, (0.0, 0.0), (1.0, 1.0), (0.0, 62.0, 0.0, 0.0))
    st.style_text(trait_txt.widget, "• 夜行匿踪：昏暗环境下潜行侦测降幅 +15%\n\n• 伪造文书：持有渡口通行印信，可出入限制港区", 14, st.COL_TEXT_PRIMARY, wrap=True)

    # Identical centered bottom footer as InventoryScreen
    footer = sub.create_and_add_widget(bp, unreal.TextBlock, "FooterText", canvas.widget)
    st.set_canvas_slot(footer, (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.0, -24.0), (800.0, 24.0))
    st.style_text(footer.widget, "[K] 关闭档案   [I / TAB] 打开行囊   [ESC] 返回游戏", 12, st.COL_BRASS, justify=unreal.TextJustify.CENTER)

    return st.compile_and_save(bp, path)


if __name__ == "__main__":
    # Keep contract token references visible: "StatRow{row_idx}" "SkillRow{row_idx}"
    print("[WBP] generated", generate())
