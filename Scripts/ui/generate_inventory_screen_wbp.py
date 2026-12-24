"""Generate /Game/UI/Widgets/WBP_CWInventorySlot and unified peer-level
/Game/UI/Widgets/WBP_CWInventoryScreen using shared WBP_CWDossierHeader.

Matches WBP_CWCharacterSheet peer-page shell:
  - Full-screen dark translucent SkyUI scrim (COL_DOSSIER_SCRIM)
  - Shared top WBP_CWDossierHeader (active tab: 行囊)
  - Left ledger panel (X=64, W=832) + Right open-air showcase (X=936..1856)
  - Shared bottom centered footer
"""

import os
import sys
import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st

ASSET_FOLDER = "/Game/UI/Widgets"
SLOT_NAME = "WBP_CWInventorySlot"
SLOT_PATH = f"{ASSET_FOLDER}/{SLOT_NAME}"
SCREEN_NAME = "WBP_CWInventoryScreen"
HEADER_WBP_PATH = "/Game/UI/Widgets/Components/WBP_CWDossierHeader"


def generate_slot_wbp():
    sub = st.get_subsystem()
    bp, path = st.recreate_wbp(ASSET_FOLDER, SLOT_NAME, unreal.CWInventorySlotWidget)

    root = sub.create_and_add_widget(bp, unreal.SizeBox, "SlotSizeBox")
    root.widget.set_height_override(44.0)

    btn = sub.create_and_add_widget(bp, unreal.Button, "SlotButton", root.widget)
    st.style_button(btn.widget, "UI_Row_ListCard", "UI_Btn_PrimaryHover", max_corner_px=6.0)

    canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "SlotCanvas", btn.widget)
    st.fill_button_slot(canvas)

    accent = sub.create_and_add_widget(bp, unreal.Image, "SelectedHighlight", canvas.widget)
    st.set_anchors(accent.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (0.0, 4.0, 2.5, 4.0))
    accent.widget.set_brush(st.make_solid_brush(st.COL_GOLD, (2.5, 36.0)))

    icon = sub.create_and_add_widget(bp, unreal.Image, "SlotIcon", canvas.widget)
    st.set_canvas_slot(icon, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (12.0, 0.0), (24.0, 24.0))
    icon.widget.set_brush(st.make_catalog_brush("Item_CaravanLedger", tint=st.COL_WHITE))

    name = sub.create_and_add_widget(bp, unreal.TextBlock, "SlotName", canvas.widget)
    st.set_anchors(name.slot, (0.0, 0.5), (1.0, 0.5), (0.0, 0.5), (46.0, -10.0, 96.0, 20.0))
    st.style_text(name.widget, "黑河商队秘账", 12, st.COL_TEXT_PRIMARY)

    stolen = sub.create_and_add_widget(bp, unreal.TextBlock, "StolenTag", canvas.widget)
    st.set_canvas_slot(stolen, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (-48.0, 0.0), (40.0, 16.0))
    st.style_text(stolen.widget, "赃物", 10, st.COL_VITAL_DANGER, justify=unreal.TextJustify.CENTER)

    qty = sub.create_and_add_widget(bp, unreal.TextBlock, "SlotCount", canvas.widget)
    st.set_canvas_slot(qty, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (-12.0, 0.0), (32.0, 18.0))
    st.style_text(qty.widget, "x1", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)

    st.compile_and_save(bp, path)
    return bp


def generate_screen_wbp(slot_bp):
    sub = st.get_subsystem()
    asset_lib = st.get_asset_lib()
    header_bp = asset_lib.load_asset(HEADER_WBP_PATH)
    if header_bp is None:
        raise RuntimeError(f"Missing component WBP: {HEADER_WBP_PATH}")

    bp, path = st.recreate_wbp(ASSET_FOLDER, SCREEN_NAME, unreal.CWInventoryScreenWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "InventoryRootCanvas")

    st.add_background_blur(bp, root.widget, "InventoryBackdropBlur", strength=8.0)

    scrim = sub.create_and_add_widget(bp, unreal.Image, "InventoryScrim", root.widget)
    st.set_fill(scrim)
    scrim.widget.set_brush(st.make_solid_brush(st.COL_DOSSIER_SCRIM))

    scale_box = sub.create_and_add_widget(bp, unreal.ScaleBox, "InventoryScaleBox", root.widget)
    st.set_fill(scale_box)
    scale_box.widget.set_editor_property("stretch", unreal.Stretch.SCALE_TO_FIT)

    design_size = sub.create_and_add_widget(bp, unreal.SizeBox, "InventoryDesignSize", scale_box.widget)
    design_size.widget.set_width_override(1920.0)
    design_size.widget.set_height_override(1080.0)

    main_canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "MainSplitCanvas", design_size.widget)

    # Shared Top Navigation Header (peer-level with CharacterSheet!)
    header = sub.create_and_add_widget(bp, header_bp.generated_class(), "DossierHeader", main_canvas.widget)
    st.set_anchors(header.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 0.0, 0.0, 72.0))

    # LEFT LEDGER PANEL (x=64, w=832, aligned to Dossier header margins)
    left_panel = sub.create_and_add_widget(bp, unreal.CanvasPanel, "LeftLedgerFrame", main_canvas.widget)
    st.set_anchors(left_panel.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (64.0, 96.0, 832.0, 64.0))

    left_bg = sub.create_and_add_widget(bp, unreal.Image, "LeftLedgerBg", left_panel.widget)
    st.set_fill(left_bg)
    left_bg.widget.set_brush(st.make_catalog_brush("UI_Panel_ModalGold", box=True, tint=st.COL_WHITE, max_corner_px=12.0))

    left_canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "LeftLedgerCanvas", left_panel.widget)
    st.set_stretch(left_canvas, (0.0, 0.0), (1.0, 1.0), (24.0, 20.0, 24.0, 20.0))

    # 5 Icon-Topped Category Filter Tabs (UI_Cat_*)
    cat_row = sub.create_and_add_widget(bp, unreal.HorizontalBox, "CategoryFilterBar", left_canvas.widget)
    st.set_anchors(cat_row.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 0.0, 0.0, 62.0))

    cats = [
        ("全部", "UI_Cat_All"),
        ("消耗品", "UI_Cat_Consumable"),
        ("文书", "UI_Cat_Document"),
        ("证物", "UI_Cat_Evidence"),
        ("财货", "UI_Cat_Misc"),
    ]
    for idx, (label_txt, icon_id) in enumerate(cats):
        fbtn = sub.create_and_add_widget(bp, unreal.Button, f"FilterButton{idx}", cat_row.widget)
        st.set_box_slot(fbtn.slot, fill=True, padding=(4.0, 0.0, 4.0, 0.0))
        st.style_button(fbtn.widget, "UI_Tab_NavInactive", "UI_Tab_FilterSelected", max_corner_px=8.0)

        fvbox = sub.create_and_add_widget(bp, unreal.VerticalBox, f"FilterVBox{idx}", fbtn.widget)
        st.fill_button_slot(fvbox)
        ficon_box = sub.create_and_add_widget(bp, unreal.SizeBox, f"FilterIconBox{idx}", fvbox.widget)
        ficon_box.widget.set_width_override(26.0)
        ficon_box.widget.set_height_override(26.0)
        st.set_box_slot(ficon_box.slot, padding=(0.0, 4.0, 0.0, 2.0), halign=unreal.HorizontalAlignment.H_ALIGN_CENTER)
        ficon = sub.create_and_add_widget(bp, unreal.Image, f"FilterIcon{idx}", ficon_box.widget)
        ficon.widget.set_brush(st.make_catalog_brush(icon_id, tint=st.COL_WHITE))

        ftxt = sub.create_and_add_widget(bp, unreal.TextBlock, f"FilterText{idx}", fvbox.widget)
        st.set_box_slot(ftxt.slot, padding=(0.0, 0.0, 0.0, 4.0), halign=unreal.HorizontalAlignment.H_ALIGN_CENTER)
        st.style_text(ftxt.widget, label_txt, 11, st.COL_GOLD if idx == 0 else st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    cat_line = sub.create_and_add_widget(bp, unreal.Image, "CategoryHairline", left_canvas.widget)
    st.set_anchors(cat_line.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 72.0, 0.0, 1.0))
    cat_line.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    col_hdr = sub.create_and_add_widget(bp, unreal.CanvasPanel, "LedgerColumnHeader", left_canvas.widget)
    st.set_anchors(col_hdr.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 80.0, 0.0, 24.0))
    hdr_name = sub.create_and_add_widget(bp, unreal.TextBlock, "HeaderColName", col_hdr.widget)
    st.set_canvas_slot(hdr_name, (0.0, 0.5), (0.0, 0.5), (0.0, 0.5), (14.0, 0.0), (240.0, 18.0))
    st.style_text(hdr_name.widget, "名称  NAME", 11, st.COL_TEXT_SECONDARY)
    hdr_status = sub.create_and_add_widget(bp, unreal.TextBlock, "HeaderColStatus", col_hdr.widget)
    st.set_canvas_slot(hdr_status, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (-58.0, 0.0), (80.0, 18.0))
    st.style_text(hdr_status.widget, "状态", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)
    hdr_qty = sub.create_and_add_widget(bp, unreal.TextBlock, "HeaderColQty", col_hdr.widget)
    st.set_canvas_slot(hdr_qty, (1.0, 0.5), (1.0, 0.5), (1.0, 0.5), (-12.0, 0.0), (42.0, 18.0))
    st.style_text(hdr_qty.widget, "数量", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)

    hdr_line = sub.create_and_add_widget(bp, unreal.Image, "LedgerHeaderHairline", left_canvas.widget)
    st.set_anchors(hdr_line.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 106.0, 0.0, 1.0))
    hdr_line.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    watermark = sub.create_and_add_widget(bp, unreal.Image, "LedgerWatermark", left_canvas.widget)
    st.set_canvas_slot(watermark, (0.5, 0.62), (0.5, 0.62), (0.5, 0.5), (0.0, 0.0), (340.0, 340.0))
    watermark.widget.set_brush(st.make_catalog_brush("UI_Compass_Rose", tint=(0.85, 0.69, 0.34, 0.05)))

    scroll = sub.create_and_add_widget(bp, unreal.ScrollBox, "SlotScroll", left_canvas.widget)
    st.set_stretch(scroll, (0.0, 0.0), (1.0, 1.0), (0.0, 114.0, 0.0, 0.0))
    scroll.widget.set_editor_property("scroll_bar_visibility", unreal.SlateVisibility.VISIBLE)

    grid = sub.create_and_add_widget(bp, unreal.VerticalBox, "SlotGrid", scroll.widget)
    st.set_box_slot(
        grid.slot,
        padding=(0.0, 0.0, 0.0, 0.0),
        halign=unreal.HorizontalAlignment.H_ALIGN_FILL,
        valign=unreal.VerticalAlignment.V_ALIGN_TOP,
    )

    slot_cls = slot_bp.generated_class()
    for idx in range(20):
        slot_w = sub.create_and_add_widget(bp, slot_cls, f"InventorySlot{idx}", grid.widget)
        st.set_box_slot(
            slot_w.slot,
            padding=(0.0, 2.0, 0.0, 2.0),
            fill=False,
            halign=unreal.HorizontalAlignment.H_ALIGN_FILL,
            valign=unreal.VerticalAlignment.V_ALIGN_TOP,
        )

    # Vertical divider between left ledger and right showcase (matches CharacterSheet column rhythm)
    col_div = sub.create_and_add_widget(bp, unreal.Image, "ColDividerShowcase", main_canvas.widget)
    st.set_anchors(col_div.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (922.0, 96.0, 1.0, 64.0))
    col_div.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    # RIGHT OPEN-AIR ITEM SHOWCASE (x=948 .. right margin 64)
    right_panel = sub.create_and_add_widget(bp, unreal.CanvasPanel, "RightShowcasePanel", main_canvas.widget)
    st.set_stretch(right_panel, (0.0, 0.0), (1.0, 1.0), (948.0, 96.0, 64.0, 64.0))

    reticle = sub.create_and_add_widget(bp, unreal.Image, "ShowcaseReticleBg", right_panel.widget)
    st.set_canvas_slot(reticle, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, -172.0), (340.0, 340.0))
    reticle.widget.set_brush(st.make_catalog_brush("UI_Compass_Rose", tint=(0.85, 0.69, 0.34, 0.28)))

    insp_icon = sub.create_and_add_widget(bp, unreal.Image, "InspectorIcon", right_panel.widget)
    st.set_canvas_slot(insp_icon, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, -172.0), (210.0, 210.0))
    insp_icon.widget.set_brush(st.make_catalog_brush("Item_CaravanLedger", tint=st.COL_WHITE))

    insp_name = sub.create_and_add_widget(bp, unreal.TextBlock, "InspectorName", right_panel.widget)
    st.set_canvas_slot(insp_name, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 4.0), (680.0, 34.0))
    st.style_text(insp_name.widget, "黑河商队秘账", 24, st.COL_GOLD, justify=unreal.TextJustify.CENTER)

    insp_meta = sub.create_and_add_widget(bp, unreal.TextBlock, "InspectorMeta", right_panel.widget)
    st.set_canvas_slot(insp_meta, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 42.0), (680.0, 22.0))
    st.style_text(insp_meta.widget, "文书  •  重要证物  •  重量 1.5", 12, st.COL_BRASS, justify=unreal.TextJustify.CENTER)

    insp_stolen = sub.create_and_add_widget(bp, unreal.TextBlock, "InspectorStolen", right_panel.widget)
    st.set_canvas_slot(insp_stolen, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 66.0), (680.0, 20.0))
    st.style_text(insp_stolen.widget, "违禁品 · 偷窃所得", 12, st.COL_VITAL_DANGER, justify=unreal.TextJustify.CENTER)
    insp_stolen.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    insp_line = sub.create_and_add_widget(bp, unreal.Image, "InspectorDivider", right_panel.widget)
    st.set_canvas_slot(insp_line, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 90.0), (540.0, 4.0))
    insp_line.widget.set_brush(st.make_solid_brush(st.COL_BRASS, (540.0, 1.5)))

    insp_desc_title = sub.create_and_add_widget(bp, unreal.TextBlock, "InspectorDescTitle", right_panel.widget)
    st.set_canvas_slot(insp_desc_title, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 104.0), (580.0, 18.0))
    st.style_text(insp_desc_title.widget, "物品详情", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    insp_desc = sub.create_and_add_widget(bp, unreal.TextBlock, "InspectorDesc", right_panel.widget)
    st.set_canvas_slot(insp_desc, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 128.0), (580.0, 96.0))
    st.style_text(insp_desc.widget, "一本厚重耐磨的猪皮账簿，记录了黑河东岸码头的私货往来与受贿名录。", 13, st.COL_TEXT_PRIMARY, wrap=True, justify=unreal.TextJustify.CENTER)

    insp_stats = sub.create_and_add_widget(bp, unreal.TextBlock, "InspectorStats", right_panel.widget)
    st.set_canvas_slot(insp_stats, (0.5, 0.5), (0.5, 0.5), (0.5, 0.0), (0.0, 232.0), (580.0, 140.0))
    st.style_text(insp_stats.widget, "重量: 1.5  |  估值: 320 文", 12, st.COL_BRASS, wrap=True, justify=unreal.TextJustify.CENTER)

    action_bar = sub.create_and_add_widget(bp, unreal.HorizontalBox, "InventoryActionBar", right_panel.widget)
    st.set_canvas_slot(action_bar, (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.0, -52.0), auto_size=True)

    use_btn = sub.create_and_add_widget(bp, unreal.Button, "UseButton", action_bar.widget)
    st.set_box_slot(use_btn.slot, padding=(0.0, 0.0, 14.0, 0.0))
    st.style_button(use_btn.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=10.0)
    use_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "UseButtonText", use_btn.widget)
    st.fill_button_slot(use_txt, (16.0, 6.0, 16.0, 6.0))
    st.style_text(use_txt.widget, "[E] 查阅 / 使用", 13, st.COL_GOLD, justify=unreal.TextJustify.CENTER)

    drop_btn = sub.create_and_add_widget(bp, unreal.Button, "DropButton", action_bar.widget)
    st.style_button(drop_btn.widget, "UI_Btn_DangerNormal", "UI_Btn_DangerHover", max_corner_px=10.0)
    drop_txt = sub.create_and_add_widget(bp, unreal.TextBlock, "DropButtonText", drop_btn.widget)
    st.fill_button_slot(drop_txt, (16.0, 6.0, 16.0, 6.0))
    st.style_text(drop_txt.widget, "[R] 丢弃", 13, st.COL_TEXT_PRIMARY, justify=unreal.TextJustify.CENTER)

    # Identical centered bottom footer as CharacterSheet
    footer = sub.create_and_add_widget(bp, unreal.TextBlock, "FooterText", main_canvas.widget)
    st.set_canvas_slot(footer, (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.0, -24.0), (800.0, 24.0))
    st.style_text(footer.widget, "[TAB / I] 关闭行囊   [K] 角色档案   [ESC] 返回游戏", 12, st.COL_BRASS, justify=unreal.TextJustify.CENTER)

    return st.compile_and_save(bp, path)


def generate():
    slot_bp = generate_slot_wbp()
    return generate_screen_wbp(slot_bp)


if __name__ == "__main__":
    print("[WBP] generated", generate())
