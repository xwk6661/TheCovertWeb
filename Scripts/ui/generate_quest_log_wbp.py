"""Generate /Game/UI/Widgets/WBP_CWQuestLog bound to UCWQuestLogWidget.

Peer-level Dossier page: shares WBP_CWDossierHeader with Inventory /
CharacterSheet / Map so all four top tabs navigate between each other.

Run locally in UE 5.9 Editor (after compiling C++):
    UnrealEditor-Cmd.exe TheCovertWeb.uproject -run=pythonscript ^
        -script="Scripts/ui/generate_quest_log_wbp.py" -unattended -nosplash
"""

import os
import sys

import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st

ASSET_FOLDER = "/Game/UI/Widgets"
ASSET_NAME = "WBP_CWQuestLog"
ASSET_PATH = f"{ASSET_FOLDER}/{ASSET_NAME}"
HEADER_WBP_PATH = "/Game/UI/Widgets/Components/WBP_CWDossierHeader"


def add_quest_card(bp_obj, list_widget, card_idx):
    card_name = f"QuestCard{card_idx}"
    card = st.get_subsystem().create_and_add_widget(bp_obj, unreal.Border, card_name, list_widget)
    st.set_box_slot(card.slot, padding=(0.0, 0.0, 0.0, 10.0),
                    halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    st.set_border_style(card.widget, "UI_Row_ListCard", (18.0, 12.0, 18.0, 12.0), max_corner_px=10.0)

    body = st.get_subsystem().create_and_add_widget(bp_obj, unreal.VerticalBox, f"{card_name}Body", card.widget)
    header = st.get_subsystem().create_and_add_widget(bp_obj, unreal.HorizontalBox, f"{card_name}Header", body.widget)
    st.set_box_slot(header.slot, halign=unreal.HorizontalAlignment.H_ALIGN_FILL)

    title = st.get_subsystem().create_and_add_widget(bp_obj, unreal.TextBlock, f"{card_name}Title", header.widget)
    st.set_box_slot(title.slot, fill=True, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    st.style_text(title.widget, f"任务标题 {card_idx + 1}", 15, st.COL_GOLD)

    lifecycle = st.get_subsystem().create_and_add_widget(bp_obj, unreal.TextBlock, f"{card_name}Lifecycle", header.widget)
    st.set_box_slot(lifecycle.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    st.style_text(lifecycle.widget, "进行中", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)

    epoch = st.get_subsystem().create_and_add_widget(bp_obj, unreal.TextBlock, f"{card_name}Epoch", body.widget)
    st.set_box_slot(epoch.slot, padding=(0.0, 2.0, 0.0, 4.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    st.style_text(epoch.widget, "Epoch 1", 10, st.COL_TEXT_SECONDARY)

    for obj_idx in range(4):
        obj = st.get_subsystem().create_and_add_widget(
            bp_obj, unreal.TextBlock, f"{card_name}Obj{obj_idx}", body.widget)
        st.set_box_slot(obj.slot, padding=(14.0, 2.0, 0.0, 0.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
        st.style_text(obj.widget, f"○ 目标 {obj_idx + 1}", 12, st.COL_TEXT_PRIMARY, wrap=True)
    return card


def generate():
    sub = st.get_subsystem()
    asset_lib = st.get_asset_lib()
    header_bp = asset_lib.load_asset(HEADER_WBP_PATH)
    if header_bp is None:
        raise RuntimeError(f"Missing component WBP: {HEADER_WBP_PATH}")

    bp, path = st.recreate_wbp(ASSET_FOLDER, ASSET_NAME, unreal.CWQuestLogWidget)

    root = sub.create_and_add_widget(bp, unreal.CanvasPanel, "QuestLogRoot")

    st.add_background_blur(bp, root.widget, "QuestLogBackdropBlur", strength=8.0)

    scrim = sub.create_and_add_widget(bp, unreal.Image, "Scrim", root.widget)
    st.set_fill(scrim)
    scrim.widget.set_brush(st.make_solid_brush(st.COL_DOSSIER_SCRIM))

    scale_box = sub.create_and_add_widget(bp, unreal.ScaleBox, "QuestLogScaleBox", root.widget)
    st.set_fill(scale_box)
    scale_box.widget.set_editor_property("stretch", unreal.Stretch.SCALE_TO_FIT)

    design_size = sub.create_and_add_widget(bp, unreal.SizeBox, "QuestLogDesignSize", scale_box.widget)
    design_size.widget.set_width_override(1920.0)
    design_size.widget.set_height_override(1080.0)

    page = sub.create_and_add_widget(bp, unreal.CanvasPanel, "QuestLogCanvas", design_size.widget)

    header = sub.create_and_add_widget(bp, header_bp.generated_class(), "DossierHeader", page.widget)
    st.set_anchors(header.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, 0.0, 0.0, 72.0))

    panel = sub.create_and_add_widget(bp, unreal.CanvasPanel, "QuestLogPanel", page.widget)
    st.set_anchors(panel.slot, (0.0, 0.0), (0.0, 1.0), (0.0, 0.0), (64.0, 96.0, 1792.0, 64.0))

    panel_bg = sub.create_and_add_widget(bp, unreal.Image, "PanelBgImage", panel.widget)
    st.set_fill(panel_bg)
    panel_bg.widget.set_brush(st.make_catalog_brush("UI_Panel_ModalGold", box=True, tint=st.COL_WHITE, max_corner_px=12.0))

    header_bg = sub.create_and_add_widget(bp, unreal.Image, "HeaderBgImage", panel.widget)
    st.set_anchors(header_bg.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (24.0, 20.0, 24.0, 60.0))
    header_bg.widget.set_brush(st.make_catalog_brush("UI_Panel_HeaderBanner", box=True, tint=st.COL_WHITE, max_corner_px=10.0))

    title = sub.create_and_add_widget(bp, unreal.TextBlock, "TitleText", panel.widget)
    st.set_canvas_slot(title, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (48.0, 34.0), (560.0, 34.0))
    st.style_text(title.widget, "因果任务图谱", 24, st.COL_GOLD)

    subtitle = sub.create_and_add_widget(bp, unreal.TextBlock, "SubtitleText", panel.widget)
    st.set_canvas_slot(subtitle, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-44.0, 42.0), auto_size=True)
    st.style_text(subtitle.widget, "DYNAMIC QUEST WEB", 11, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.RIGHT)

    divider = sub.create_and_add_widget(bp, unreal.Image, "HeaderDivider", panel.widget)
    st.set_anchors(divider.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (32.0, 90.0, 32.0, 1.0))
    divider.widget.set_brush(st.make_solid_brush(st.COL_HAIRLINE))

    scroll = sub.create_and_add_widget(bp, unreal.ScrollBox, "QuestListScroll", panel.widget)
    st.set_stretch(scroll, (0.0, 0.0), (1.0, 1.0), (28.0, 106.0, 28.0, 52.0))
    scroll.widget.set_editor_property("scroll_bar_visibility", unreal.SlateVisibility.VISIBLE)

    quest_list = sub.create_and_add_widget(bp, unreal.VerticalBox, "QuestListBox", scroll.widget)
    for card_idx in range(12):
        add_quest_card(bp, quest_list.widget, card_idx)

    empty = sub.create_and_add_widget(bp, unreal.TextBlock, "EmptyText", panel.widget)
    st.set_canvas_slot(empty, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, 0.0), (720.0, 32.0))
    st.style_text(empty.widget, "当前没有可追踪的任务。", 14, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)
    empty.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    footer = sub.create_and_add_widget(bp, unreal.TextBlock, "FooterText", panel.widget)
    st.set_canvas_slot(footer, (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.0, -18.0), auto_size=True)
    st.style_text(footer.widget, "[J / Esc] 关闭任务日志", 12, st.COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    st.compile_and_save(bp, path)
    print(f"[WBP] generated {ASSET_PATH}")
    return ASSET_PATH


if __name__ == "__main__":
    print("[WBP] generated", generate())
