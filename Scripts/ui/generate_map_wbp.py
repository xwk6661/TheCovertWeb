"""Generate /Game/UI/Widgets/WBP_CWMap bound to UCWMapWidget.

Peer-level survey map page (shares WBP_CWDossierHeader with Inventory /
CharacterSheet / QuestLog). Every pin, label and legend row is
designer-authored so C++ only positions and tints static widgets.
"""

import os
import sys

import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st

ASSET_FOLDER = "/Game/UI/Widgets"
ASSET_NAME = "WBP_CWMap"
ASSET_PATH = f"{ASSET_FOLDER}/{ASSET_NAME}"
HEADER_WBP_PATH = "/Game/UI/Widgets/Components/WBP_CWDossierHeader"

MAX_ROWS = 10
MARKER_COLORS = [
    (1.0, 0.84, 0.36, 1.0),
    (0.42, 0.86, 1.0, 1.0),
    (1.0, 0.42, 0.38, 1.0),
    (0.52, 0.92, 0.56, 1.0),
    (0.80, 0.56, 0.96, 1.0),
]


def generate():
    sub = st.get_subsystem()
    asset_lib = st.get_asset_lib()
    header_bp = asset_lib.load_asset(HEADER_WBP_PATH)
    if header_bp is None:
        raise RuntimeError(f"Missing component WBP: {HEADER_WBP_PATH}")

    bp, path = st.recreate_wbp(ASSET_FOLDER, ASSET_NAME, unreal.CWMapWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "MapRootCanvas")

    st.add_background_blur(bp, root.widget, "MapBackdropBlur", strength=8.0)

    scrim = sub.create_and_add_widget(bp, unreal.Image, "MapScrim", root.widget)
    st.set_fill(scrim)
    scrim.widget.set_brush(st.make_solid_brush(st.COL_DOSSIER_SCRIM))

    scale_box = sub.create_and_add_widget(bp, unreal.ScaleBox, "MapScaleBox", root.widget)
    st.set_fill(scale_box)
    scale_box.widget.set_editor_property("stretch", unreal.Stretch.SCALE_TO_FIT)

    design_size = sub.create_and_add_widget(bp, unreal.SizeBox, "MapDesignSize", scale_box.widget)
    design_size.widget.set_width_override(1920.0)
    design_size.widget.set_height_override(1080.0)

    main_canvas = sub.create_and_add_widget(bp, unreal.CanvasPanel, "MainMapCanvas", design_size.widget)

    header = sub.create_and_add_widget(bp, header_bp.generated_class(), "DossierHeader", main_canvas.widget)
    st.set_anchors(header.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 0.0, 0.0, 72.0))

    # ---- Map frame ----------------------------------------------------------
    frame = sub.create_and_add_widget(bp, unreal.CanvasPanel, "MapFrame", main_canvas.widget)
    st.set_anchors(frame.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (64.0, 96.0, 1232.0, 64.0))

    frame_bg = sub.create_and_add_widget(bp, unreal.Image, "MapFrameBg", frame.widget)
    st.set_fill(frame_bg)
    frame_bg.widget.set_brush(st.make_catalog_brush("UI_Map_FrameSlot", box=True, tint=st.COL_WHITE, max_corner_px=18.0))

    viewport = sub.create_and_add_widget(bp, unreal.CanvasPanel, "MapViewport", frame.widget)
    st.set_stretch(viewport, (0.0, 0.0), (1.0, 1.0), (28.0, 28.0, 28.0, 28.0))

    viewport_bg = sub.create_and_add_widget(bp, unreal.Image, "MapViewportBg", viewport.widget)
    st.set_fill(viewport_bg)
    viewport_bg.widget.set_brush(st.make_solid_brush((0.012, 0.018, 0.027, 0.94)))

    for grid_idx in range(1, 5):
        frac = grid_idx / 5.0
        v_line = sub.create_and_add_widget(bp, unreal.Image, f"MapGridV{grid_idx}", viewport.widget)
        st.set_anchors(v_line.slot, (frac, 0.0), (frac, 1.0), (0.0, 0.0), (0.0, 0.0, 1.0, 0.0))
        v_line.widget.set_brush(st.make_solid_brush((0.42, 0.50, 0.60, 0.10)))
        h_line = sub.create_and_add_widget(bp, unreal.Image, f"MapGridH{grid_idx}", viewport.widget)
        st.set_anchors(h_line.slot, (0.0, frac), (1.0, frac), (0.0, 0.0), (0.0, 0.0, 0.0, 1.0))
        h_line.widget.set_brush(st.make_solid_brush((0.42, 0.50, 0.60, 0.10)))

    title = sub.create_and_add_widget(bp, unreal.TextBlock, "TitleText", viewport.widget)
    st.set_canvas_slot(title, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (24.0, 18.0), (520.0, 32.0))
    st.style_text(title.widget, "黑河镇商路图", 20, st.COL_GOLD)

    subtitle = sub.create_and_add_widget(bp, unreal.TextBlock, "SubtitleText", viewport.widget)
    st.set_canvas_slot(subtitle, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (24.0, 52.0), (520.0, 20.0))
    st.style_text(subtitle.widget, "BLACKRIVER SURVEY", 11, st.COL_TEXT_SECONDARY)

    north = sub.create_and_add_widget(bp, unreal.Image, "NorthArrow", viewport.widget)
    st.set_canvas_slot(north, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-20.0, 16.0), (72.0, 72.0))
    north.widget.set_brush(st.make_catalog_brush("UI_Map_NorthArrow", tint=st.COL_WHITE))

    north_label = sub.create_and_add_widget(bp, unreal.TextBlock, "NorthLabel", viewport.widget)
    st.set_canvas_slot(north_label, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-48.0, 92.0), (28.0, 18.0))
    st.style_text(north_label.widget, "N", 11, st.COL_BRASS, justify=unreal.TextJustify.CENTER)

    for row_idx in range(MAX_ROWS):
        marker = sub.create_and_add_widget(bp, unreal.Image, f"POIMarker{row_idx}", viewport.widget)
        st.set_canvas_slot(marker, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (12.0, 12.0))
        marker.widget.set_brush(st.make_solid_brush(MARKER_COLORS[row_idx % len(MARKER_COLORS)], (12.0, 12.0)))
        marker.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

        label = sub.create_and_add_widget(bp, unreal.TextBlock, f"POILabel{row_idx}", viewport.widget)
        st.set_canvas_slot(label, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (14.0, 12.0), auto_size=True)
        st.style_text(label.widget, "地标", 11, st.COL_TEXT_PRIMARY)
        label.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    route = sub.create_and_add_widget(bp, unreal.Image, "RouteArrow", viewport.widget)
    st.set_canvas_slot(route, (0.0, 0.0), (0.0, 0.0), (0.5, 0.5), (0.0, 0.0), (44.0, 22.0))
    route.widget.set_brush(st.make_catalog_brush("UI_Map_RouteArrow", tint=st.COL_WHITE))
    route.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    player_ring = sub.create_and_add_widget(bp, unreal.Image, "PlayerRing", viewport.widget)
    st.set_canvas_slot(player_ring, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (36.0, 36.0))
    player_ring.widget.set_brush(st.make_catalog_brush("UI_Map_PlayerRing", tint=st.COL_WHITE))
    player_ring.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    player_label = sub.create_and_add_widget(bp, unreal.TextBlock, "PlayerLabelText", viewport.widget)
    st.set_canvas_slot(player_label, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), auto_size=True)
    st.style_text(player_label.widget, "你", 11, st.COL_GOLD)
    player_label.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    # ---- Legend side panel --------------------------------------------------
    legend = sub.create_and_add_widget(bp, unreal.CanvasPanel, "LegendPanel", main_canvas.widget)
    st.set_anchors(legend.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (1316.0, 96.0, 540.0, 64.0))

    legend_bg = sub.create_and_add_widget(bp, unreal.Image, "LegendBg", legend.widget)
    st.set_fill(legend_bg)
    legend_bg.widget.set_brush(st.make_catalog_brush("UI_Map_LegendCard", box=True, tint=st.COL_WHITE, max_corner_px=14.0))

    legend_title = sub.create_and_add_widget(bp, unreal.TextBlock, "LegendTitleText", legend.widget)
    st.set_canvas_slot(legend_title, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (28.0, 24.0), (440.0, 30.0))
    st.style_text(legend_title.widget, "地标索引", 18, st.COL_GOLD)

    legend_sub = sub.create_and_add_widget(bp, unreal.TextBlock, "LegendSubtitleText", legend.widget)
    st.set_canvas_slot(legend_sub, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (28.0, 54.0), (440.0, 18.0))
    st.style_text(legend_sub.widget, "TRACKED LOCATIONS", 10, st.COL_TEXT_SECONDARY)

    divider = sub.create_and_add_widget(bp, unreal.Image, "LegendDivider", legend.widget)
    st.set_canvas_slot(divider, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (28.0, 78.0), (484.0, 1.0))
    divider.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    for row_idx in range(MAX_ROWS):
        row_y = 94.0 + row_idx * 44.0
        dot = sub.create_and_add_widget(bp, unreal.Image, f"LegendDot{row_idx}", legend.widget)
        st.set_canvas_slot(dot, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (30.0, row_y + 7.0), (8.0, 8.0))
        dot.widget.set_brush(st.make_solid_brush(MARKER_COLORS[row_idx % len(MARKER_COLORS)], (8.0, 8.0)))
        dot.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

        name = sub.create_and_add_widget(bp, unreal.TextBlock, f"LegendName{row_idx}", legend.widget)
        st.set_canvas_slot(name, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (48.0, row_y), (290.0, 22.0))
        st.style_text(name.widget, "地标名称", 13, st.COL_TEXT_PRIMARY)
        name.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

        dist = sub.create_and_add_widget(bp, unreal.TextBlock, f"LegendDist{row_idx}", legend.widget)
        st.set_canvas_slot(dist, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (340.0, row_y), (172.0, 22.0))
        st.style_text(dist.widget, "0 m", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)
        dist.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    legend_empty = sub.create_and_add_widget(bp, unreal.TextBlock, "LegendEmptyText", legend.widget)
    st.set_canvas_slot(legend_empty, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (28.0, 96.0), (484.0, 24.0))
    st.style_text(legend_empty.widget, "尚未记录任何地标。", 12, st.COL_TEXT_SECONDARY)
    legend_empty.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    footer = sub.create_and_add_widget(bp, unreal.TextBlock, "FooterText", main_canvas.widget)
    st.set_canvas_slot(footer, (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.0, -20.0), auto_size=True)
    st.style_text(footer.widget, "[Esc / E] 关闭地图 · 点击页签切换档案页", 12, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    st.compile_and_save(bp, path)
    print(f"[WBP] generated {ASSET_PATH}")
    return ASSET_PATH


if __name__ == "__main__":
    print("[WBP] generated", generate())
