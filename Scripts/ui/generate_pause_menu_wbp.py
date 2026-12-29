"""Generate /Game/UI/Widgets/WBP_CWPauseMenu bound to UCWPauseMenuWidget.

Run locally in UE 5.9 Editor (after compiling C++):
    UnrealEditor-Cmd.exe TheCovertWeb.uproject -run=pythonscript ^
        -script="Scripts/ui/generate_pause_menu_wbp.py" -unattended -nosplash
"""

import json
import os
import sys
import unreal

_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

import wbp_style_common as st


ASSET_FOLDER = "/Game/UI/Widgets"
ASSET_NAME = "WBP_CWPauseMenu"
ASSET_PATH = f"{ASSET_FOLDER}/{ASSET_NAME}"
PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
CATALOG_PATH = os.path.join(PROJECT_DIR, "ArtSource", "UI", "BlackRiver", "_catalog.json")

subsystem = unreal.get_editor_subsystem(unreal.WidgetBlueprintEditorSubsystem)
asset_library = unreal.EditorAssetLibrary

with open(CATALOG_PATH, "r", encoding="utf-8") as _f:
    _CATALOG_UV = {
        e["id"]: e["nine_slice"]["uv"]
        for e in json.load(_f).get("assets", [])
        if e.get("id") and e.get("nine_slice")
    }


def load_texture(path):
    texture = asset_library.load_asset(path)
    if texture is None:
        raise RuntimeError(f"Missing texture: {path}")
    return texture


def make_texture_brush(path, box=False, margin=0.25):
    texture = load_texture(path)
    brush = unreal.WidgetLibrary.make_brush_from_texture(texture, 0, 0)
    brush.set_editor_property("image_size", unreal.Vector2D(
        float(texture.blueprint_get_size_x()),
        float(texture.blueprint_get_size_y()),
    ))
    if box:
        uv = _CATALOG_UV.get(path.rsplit("/", 1)[-1])
        l, t, r, b = uv if uv else (margin, margin, margin, margin)
        brush.set_editor_property("draw_as", unreal.SlateBrushDrawType.BOX)
        brush.set_editor_property("margin", unreal.Margin(
            left=float(l), top=float(t), right=float(r), bottom=float(b)
        ))
    return brush


def flat_color(value):
    color = unreal.SlateColor()
    color.set_editor_property("specified_color", unreal.LinearColor(*value))
    return color


def set_font(widget, size):
    font = widget.get_editor_property("font")
    font.set_editor_property("size", float(size))
    widget.set_editor_property("font", font)


def set_anchors(slot, minimum, maximum, alignment, offsets):
    anchors = unreal.Anchors()
    anchors.set_editor_property("minimum", unreal.Vector2D(*minimum))
    anchors.set_editor_property("maximum", unreal.Vector2D(*maximum))
    slot.set_anchors(anchors)
    slot.set_alignment(unreal.Vector2D(*alignment))
    slot.set_offsets(unreal.Margin(
        left=offsets[0], top=offsets[1], right=offsets[2], bottom=offsets[3]
    ))


def set_pos_size(info, x, y, width, height):
    set_anchors(info.slot, (0.0, 0.0), (0.0, 0.0), (0.0, 0.0), (x, y, width, height))


def set_center_size(info, width, height):
    set_anchors(info.slot, (0.5, 0.5), (0.5, 0.5), (0.5, 0.5), (0.0, 0.0, width, height))


def set_fill(info):
    set_anchors(info.slot, (0.0, 0.0), (1.0, 1.0), (0.0, 0.0), (0.0, 0.0, 0.0, 0.0))


def style_text(widget, text, size, color, *, justify=None):
    widget.set_editor_property("text", text)
    set_font(widget, size)
    widget.set_color_and_opacity(flat_color(color))
    if justify is not None:
        widget.set_editor_property("justification", justify)


def add_menu_button(bp_obj, parent_widget, name, label, x, y, w=280.0, h=40.0,
                    variant="primary", label_color=None):
    btn = subsystem.create_and_add_widget(bp_obj, unreal.Button, name, parent_widget)
    set_pos_size(btn, x, y, w, h)
    if variant == "danger":
        st.style_button(btn.widget, "UI_Btn_DangerNormal", "UI_Btn_DangerHover", max_corner_px=10.0)
    else:
        st.style_button(btn.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=10.0)
    txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{name}Label", btn.widget)
    txt.slot.set_horizontal_alignment(unreal.HorizontalAlignment.H_ALIGN_CENTER)
    txt.slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    color = label_color if label_color is not None else (0.95, 0.93, 0.88, 1.0)
    style_text(txt.widget, label, 14, color, justify=unreal.TextJustify.CENTER)
    return btn


def add_section_rule(bp_obj, parent_widget, name, y, x=80.0, w=280.0):
    rule = subsystem.create_and_add_widget(bp_obj, unreal.Image, name, parent_widget)
    set_pos_size(rule, x, y, w, 8.0)
    rule.widget.set_brush(st.make_catalog_brush(
        "UI_Divider_Gold",
        tint=(1.0, 1.0, 1.0, 0.62),
    ))
    return rule


def set_slot(slot, *, padding=None, fill=False, halign=None, valign=None):
    if padding is not None:
        slot.set_editor_property("padding", unreal.Margin(
            left=padding[0], top=padding[1], right=padding[2], bottom=padding[3]))
    if fill:
        size = unreal.SlateChildSize()
        size.set_editor_property("size_rule", unreal.SlateSizeRule.FILL)
        size.set_editor_property("value", 1.0)
        slot.set_editor_property("size", size)
    if halign is not None:
        slot.set_editor_property("horizontal_alignment", halign)
    if valign is not None:
        slot.set_editor_property("vertical_alignment", valign)


def add_row_texts(bp_obj, parent_widget, prefix, name_placeholder, time_placeholder):
    line = subsystem.create_and_add_widget(bp_obj, unreal.HorizontalBox, f"{prefix}Line", parent_widget)
    set_slot(line.slot, padding=(10.0, 4.0, 10.0, 4.0),
             halign=unreal.HorizontalAlignment.H_ALIGN_FILL,
             valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    name_txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{prefix}Name", line.widget)
    set_slot(name_txt.slot, fill=True, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(name_txt.widget, name_placeholder, 13, (0.84, 0.78, 0.66, 1.0))
    time_txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{prefix}Time", line.widget)
    set_slot(time_txt.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(time_txt.widget, time_placeholder, 11, (0.22, 0.26, 0.33, 0.95))
    return line


if asset_library.does_asset_exist(ASSET_PATH):
    asset_library.delete_asset(ASSET_PATH)

bp = subsystem.create_widget_blueprint(
    ASSET_FOLDER,
    ASSET_NAME,
    unreal.CWPauseMenuWidget,
)
if bp is None:
    raise RuntimeError("Failed to create WBP_CWPauseMenu")

root = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "PauseRoot")

blur = subsystem.create_and_add_widget(bp, unreal.BackgroundBlur, "PauseBackdropBlur", root.widget)
set_fill(blur)
blur.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)
try:
    blur.widget.set_editor_property("blur_strength", 8.0)
except Exception:
    pass

scrim = subsystem.create_and_add_widget(bp, unreal.Image, "Scrim", root.widget)
set_fill(scrim)
scrim.widget.set_brush(make_texture_brush("/Engine/EngineResources/WhiteSquareTexture"))
scrim.widget.set_color_and_opacity(unreal.LinearColor(0.006, 0.009, 0.015, 0.72))

# --- Main Page ---
main_page = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "MainPageContainer", root.widget)
set_center_size(main_page, 440.0, 560.0)

main_bg = subsystem.create_and_add_widget(bp, unreal.Image, "MainBg", main_page.widget)
set_fill(main_bg)
main_bg.widget.set_brush(make_texture_brush("/Game/UI/Common/Chrome/UI_Panel_ModalGold", box=True, margin=0.25))

pause_title = subsystem.create_and_add_widget(bp, unreal.TextBlock, "PauseTitleText", main_page.widget)
set_pos_size(pause_title, 32.0, 20.0, 376.0, 26.0)
style_text(pause_title.widget, "THE COVERT WEB // 暂停", 16, (0.85, 0.69, 0.34, 1.0), justify=unreal.TextJustify.CENTER)

pause_div = subsystem.create_and_add_widget(bp, unreal.Image, "PauseTitleDivider", main_page.widget)
set_pos_size(pause_div, 48.0, 48.0, 344.0, 12.0)
pause_div.widget.set_brush(st.make_catalog_brush("UI_Divider_Gold", tint=st.COL_WHITE))

summary = subsystem.create_and_add_widget(bp, unreal.TextBlock, "SummaryText", main_page.widget)
set_pos_size(summary, 32.0, 66.0, 376.0, 26.0)
style_text(summary.widget, "游戏已暂停", 12.5, (0.80, 0.82, 0.86, 1.0), justify=unreal.TextJustify.CENTER)

button_layout = [
    (104.0, "ResumeButton", "继续游戏", "primary", (0.90, 0.74, 0.38, 1.0)),
    (150.0, "CharacterSheetButton", "角色档案", "primary", None),
    (196.0, "InventoryButton", "背包物品", "primary", None),
    (256.0, "SaveBrowserButton", "保存游戏", "primary", None),
    (302.0, "LoadBrowserButton", "读取存档", "primary", None),
    (348.0, "QuickSaveButton", "快速保存  [F5]", "primary", None),
    (394.0, "QuickLoadButton", "快速读档  [F9]", "primary", None),
    (394.0, "RestartLevelButton", "重新开始本关", "primary", (0.96, 0.80, 0.42, 1.0)),
    (454.0, "QuitButton", "退出游戏", "danger", (0.96, 0.72, 0.68, 1.0)),
]
add_section_rule(bp, main_page.widget, "PauseRuleGroupTop", 242.0)
add_section_rule(bp, main_page.widget, "PauseRuleGroupBottom", 440.0)
for y, btn_name, btn_label, variant, label_color in button_layout:
    btn = add_menu_button(bp, main_page.widget, btn_name, btn_label, 80.0, y, variant=variant,
                          label_color=label_color)
    if btn_name == "RestartLevelButton" and btn is not None:
        btn.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

pause_hint = subsystem.create_and_add_widget(bp, unreal.TextBlock, "PauseFooterHint", main_page.widget)
set_pos_size(pause_hint, 80.0, 516.0, 280.0, 18.0)
style_text(pause_hint.widget, "ESC 返回游戏", 10.5, (0.55, 0.46, 0.29, 0.95), justify=unreal.TextJustify.CENTER)

# --- Save Page ---
save_page = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "SavePageContainer", root.widget)
set_center_size(save_page, 680.0, 500.0)
save_page.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

save_bg = subsystem.create_and_add_widget(bp, unreal.Image, "SaveBg", save_page.widget)
set_fill(save_bg)
save_bg.widget.set_brush(make_texture_brush("/Game/UI/Common/Chrome/UI_Panel_ModalBlue", box=True, margin=0.25))

save_scroll = subsystem.create_and_add_widget(bp, unreal.ScrollBox, "SaveScroll", save_page.widget)
set_pos_size(save_scroll, 32.0, 72.0, 616.0, 340.0)
save_list = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "SaveListBox", save_scroll.widget)

row_bg = unreal.LinearColor(0.026, 0.036, 0.055, 0.94)
for row_idx in range(5):
    row_name = f"SaveRow{row_idx}"
    row_btn = subsystem.create_and_add_widget(bp, unreal.Button, row_name, save_list.widget)
    st.style_button(row_btn.widget, "UI_Row_ListCard", "UI_Btn_PrimaryHover", max_corner_px=8.0)
    set_slot(row_btn.slot, padding=(0.0, 0.0, 0.0, 6.0),
             halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    add_row_texts(bp, row_btn.widget, row_name,
                  f"存档槽 {row_idx + 1}", "2026-12-18 --:--")

save_empty = subsystem.create_and_add_widget(bp, unreal.TextBlock, "SaveEmptyText", save_page.widget)
set_pos_size(save_empty, 32.0, 220.0, 616.0, 28.0)
style_text(save_empty.widget, "暂无存档记录", 13, (0.68, 0.66, 0.62, 1.0), justify=unreal.TextJustify.CENTER)

add_menu_button(bp, save_page.widget, "SaveNewButton", "新建存档", 120.0, 430.0, 200.0, 40.0)
add_menu_button(bp, save_page.widget, "SaveBackButton", "返回菜单", 360.0, 430.0, 200.0, 40.0)

# --- Load Page ---
load_page = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "LoadPageContainer", root.widget)
set_center_size(load_page, 680.0, 500.0)
load_page.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

load_bg = subsystem.create_and_add_widget(bp, unreal.Image, "LoadBg", load_page.widget)
set_fill(load_bg)
load_bg.widget.set_brush(make_texture_brush("/Game/UI/Common/Chrome/UI_Panel_ModalBlue", box=True, margin=0.25))

load_scroll = subsystem.create_and_add_widget(bp, unreal.ScrollBox, "LoadScroll", load_page.widget)
set_pos_size(load_scroll, 32.0, 72.0, 616.0, 340.0)
load_list = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "LoadListBox", load_scroll.widget)

for row_idx in range(6):
    row_name = f"LoadRow{row_idx}"
    row_box = subsystem.create_and_add_widget(bp, unreal.HorizontalBox, row_name, load_list.widget)
    set_slot(row_box.slot, padding=(0.0, 0.0, 0.0, 6.0),
             halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    load_btn = subsystem.create_and_add_widget(bp, unreal.Button, f"{row_name}Button", row_box.widget)
    st.style_button(load_btn.widget, "UI_Row_ListCard", "UI_Btn_PrimaryHover", max_corner_px=8.0)
    set_slot(load_btn.slot, fill=True, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    add_row_texts(bp, load_btn.widget, row_name,
                  f"读取槽 {row_idx + 1}", "2026-12-18 --:--")
    del_btn = subsystem.create_and_add_widget(bp, unreal.Button, f"{row_name}Delete", row_box.widget)
    st.style_button(del_btn.widget, "UI_Btn_DangerNormal", "UI_Btn_DangerHover", max_corner_px=8.0)
    set_slot(del_btn.slot, padding=(6.0, 0.0, 0.0, 0.0),
             valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    del_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, f"{row_name}DeleteLabel", del_btn.widget)
    style_text(del_txt.widget, "删除", 12, (1.0, 1.0, 1.0, 1.0), justify=unreal.TextJustify.CENTER)

load_empty = subsystem.create_and_add_widget(bp, unreal.TextBlock, "LoadEmptyText", load_page.widget)
set_pos_size(load_empty, 32.0, 220.0, 616.0, 28.0)
style_text(load_empty.widget, "暂无可读取存档", 13, (0.68, 0.66, 0.62, 1.0), justify=unreal.TextJustify.CENTER)

add_menu_button(bp, load_page.widget, "LoadBackButton", "返回菜单", 240.0, 430.0, 200.0, 40.0)

if not subsystem.compile_widget_blueprint(bp):
    raise RuntimeError("WBP_CWPauseMenu compile failed")
if not asset_library.save_asset(ASSET_PATH):
    raise RuntimeError("WBP_CWPauseMenu save failed")

print(f"[WBP] generated {ASSET_PATH}")
