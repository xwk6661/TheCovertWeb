"""Generate /Game/UI/Widgets/WBP_CWTrade bound to UCWTradeWidget.

FNV/Skyrim-style dual-container shop & barter panel:
  - Left column: Merchant inventory / catalog (MerchantListBox, MerchantRowBtn_0..7)
  - Right column: Player inventory (PlayerListBox, PlayerRowBtn_0..7)
  - Footer: Barter rates, live net balance summary, status feedback, Confirm / Reset / Close buttons

Run locally in UE 5.9 Editor (after compiling C++):
    UnrealEditor-Cmd.exe TheCovertWeb.uproject -run=pythonscript ^
        -script="Scripts/ui/generate_trade_wbp.py" -unattended -nosplash
"""

import json
import os
import unreal


ASSET_FOLDER = "/Game/UI/Widgets"
ASSET_NAME = "WBP_CWTrade"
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


def add_button(bp_obj, parent_widget, name, label, x, y, w, h, bg=(0.24, 0.19, 0.14, 0.94)):
    btn = subsystem.create_and_add_widget(bp_obj, unreal.Button, name, parent_widget)
    set_pos_size(btn, x, y, w, h)
    btn.widget.set_editor_property("background_color", unreal.LinearColor(*bg))
    txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{name}Label", btn.widget)
    style_text(txt.widget, label, 13, (0.95, 0.93, 0.88, 1.0), justify=unreal.TextJustify.CENTER)
    return btn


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


def add_trade_row(bp_obj, list_widget, prefix, idx, name_ph, price_ph, badge_ph):
    row_btn = subsystem.create_and_add_widget(bp_obj, unreal.Button, f"{prefix}RowBtn_{idx}", list_widget)
    row_btn.widget.set_editor_property("background_color", unreal.LinearColor(0.035, 0.045, 0.068, 0.94))
    set_slot(row_btn.slot, padding=(0.0, 0.0, 0.0, 6.0),
             halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    line = subsystem.create_and_add_widget(bp_obj, unreal.HorizontalBox, f"{prefix}RowLine_{idx}", row_btn.widget)
    set_slot(line.slot, padding=(10.0, 6.0, 10.0, 6.0),
             halign=unreal.HorizontalAlignment.H_ALIGN_FILL,
             valign=unreal.VerticalAlignment.V_ALIGN_CENTER)

    name_txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{prefix}RowName_{idx}", line.widget)
    name_txt.widget.set_editor_property("clipping", unreal.WidgetClipping.CLIP_TO_BOUNDS)
    name_txt.widget.set_auto_wrap_text(False)
    set_slot(name_txt.slot, fill=True, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(name_txt.widget, name_ph, 12, (0.92, 0.87, 0.76, 1.0))

    price_txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{prefix}RowPrice_{idx}", line.widget)
    price_txt.widget.set_editor_property("clipping", unreal.WidgetClipping.CLIP_TO_BOUNDS)
    price_txt.widget.set_auto_wrap_text(False)
    set_slot(price_txt.slot, padding=(8.0, 0.0, 8.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(price_txt.widget, price_ph, 11, (0.78, 0.74, 0.64, 1.0))

    badge_txt = subsystem.create_and_add_widget(bp_obj, unreal.TextBlock, f"{prefix}RowBadge_{idx}", line.widget)
    badge_txt.widget.set_editor_property("clipping", unreal.WidgetClipping.CLIP_TO_BOUNDS)
    badge_txt.widget.set_auto_wrap_text(False)
    set_slot(badge_txt.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(badge_txt.widget, badge_ph, 11, (0.96, 0.82, 0.45, 1.0))
    return row_btn


if asset_library.does_asset_exist(ASSET_PATH):
    asset_library.delete_asset(ASSET_PATH)

bp = subsystem.create_widget_blueprint(ASSET_FOLDER, ASSET_NAME, unreal.CWTradeWidget)
if bp is None:
    raise RuntimeError("Failed to create WBP_CWTrade")

root = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "TradeRoot")

# --- Dual-Column FNV/Skyrim Trade Panel (1040 x 620 centered) ---
trade_scale = subsystem.create_and_add_widget(bp, unreal.ScaleBox, "TradeScaleBox", root.widget)
set_fill(trade_scale)
trade_scale.widget.set_stretch(unreal.Stretch.SCALE_TO_FIT)
trade_scale.widget.set_stretch_direction(unreal.StretchDirection.DOWN_ONLY)
trade_size = subsystem.create_and_add_widget(bp, unreal.SizeBox, "TradeSizeBox", trade_scale.widget)
trade_size.widget.set_width_override(1040.0)
trade_size.widget.set_height_override(620.0)
trade_size.slot.set_horizontal_alignment(unreal.HorizontalAlignment.H_ALIGN_CENTER)
trade_size.slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
trade_panel = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "TradePanelContainer", trade_size.widget)
trade_panel.slot.set_horizontal_alignment(unreal.HorizontalAlignment.H_ALIGN_FILL)
trade_panel.slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_FILL)
trade_panel.widget.set_editor_property("clipping", unreal.WidgetClipping.CLIP_TO_BOUNDS)
trade_bg = subsystem.create_and_add_widget(bp, unreal.Image, "TradeBg", trade_panel.widget)
set_fill(trade_bg)
trade_bg.widget.set_brush(make_texture_brush("/Game/UI/Common/Chrome/UI_Panel_ModalGold", box=True, margin=0.25))

# Header
title_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "TradeTitleText", trade_panel.widget)
set_pos_size(title_txt, 32.0, 22.0, 520.0, 32.0)
style_text(title_txt.widget, "商铺交易 / 以物易物", 19, (0.96, 0.86, 0.56, 1.0))
title_txt.widget.set_auto_wrap_text(False)

rates_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "BarterRatesText", trade_panel.widget)
set_pos_size(rates_txt, 560.0, 29.0, 444.0, 24.0)
rates_txt.widget.set_editor_property("clipping", unreal.WidgetClipping.CLIP_TO_BOUNDS)
rates_txt.widget.set_auto_wrap_text(False)
style_text(rates_txt.widget, "议价 20 · 买入倍率 1.22x · 收购倍率 0.52x", 11, (0.78, 0.80, 0.84, 1.0), justify=unreal.TextJustify.RIGHT)

# Left Column: Merchant Inventory
merchant_coins = subsystem.create_and_add_widget(bp, unreal.TextBlock, "MerchantCoinsText", trade_panel.widget)
set_pos_size(merchant_coins, 32.0, 66.0, 476.0, 24.0)
style_text(merchant_coins.widget, "商人银币：0", 13, (0.92, 0.82, 0.54, 1.0))

merchant_scroll = subsystem.create_and_add_widget(bp, unreal.ScrollBox, "MerchantScroll", trade_panel.widget)
set_pos_size(merchant_scroll, 32.0, 98.0, 476.0, 368.0)
merchant_list = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "MerchantListBox", merchant_scroll.widget)
for row_idx in range(8):
    add_trade_row(bp, merchant_list.widget, "Merchant", row_idx, "商人货物", "买价 0 银币 · 库存 0", "点击加入")

# Right Column: Player Inventory
player_coins = subsystem.create_and_add_widget(bp, unreal.TextBlock, "PlayerCoinsText", trade_panel.widget)
set_pos_size(player_coins, 532.0, 66.0, 476.0, 24.0)
style_text(player_coins.widget, "你的银币：0", 13, (0.92, 0.82, 0.54, 1.0))

player_scroll = subsystem.create_and_add_widget(bp, unreal.ScrollBox, "PlayerScroll", trade_panel.widget)
set_pos_size(player_scroll, 532.0, 98.0, 476.0, 368.0)
player_list = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "PlayerListBox", player_scroll.widget)
for row_idx in range(8):
    add_trade_row(bp, player_list.widget, "Player", row_idx, "背包物品", "收购 0 银币 · 持有 0", "点击出货")

# Footer Summary & Feedback
balance_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "BalanceSummaryText", trade_panel.widget)
set_pos_size(balance_txt, 32.0, 482.0, 976.0, 28.0)
style_text(balance_txt.widget, "点击左右物品栏增减数量，支持以物易物折抵差价", 14, (0.96, 0.90, 0.72, 1.0), justify=unreal.TextJustify.CENTER)

feedback_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "StatusFeedbackText", trade_panel.widget)
set_pos_size(feedback_txt, 32.0, 514.0, 976.0, 24.0)
style_text(feedback_txt.widget, "", 12, (0.86, 0.72, 0.52, 1.0), justify=unreal.TextJustify.CENTER)

# Action Buttons
add_button(bp, trade_panel.widget, "TradeConfirmButton", "确认成交", 240.0, 554.0, 180.0, 40.0, bg=(0.20, 0.34, 0.18, 0.95))
add_button(bp, trade_panel.widget, "TradeResetButton", "清空清单", 435.0, 554.0, 170.0, 40.0, bg=(0.24, 0.19, 0.14, 0.94))
add_button(bp, trade_panel.widget, "TradeCloseButton", "关闭 [Esc]", 620.0, 554.0, 180.0, 40.0, bg=(0.30, 0.15, 0.14, 0.94))

if not subsystem.compile_widget_blueprint(bp):
    raise RuntimeError("WBP_CWTrade compile failed")
bind_requirements = subsystem.get_bind_widget_requirements(bp)
unbound = [
    requirement.property_name
    for requirement in bind_requirements
    if not requirement.is_optional
    and (not requirement.is_bound or not requirement.is_correct_class)
]
if unbound:
    raise RuntimeError(f"WBP_CWTrade has unbound required widgets: {unbound}")
if not asset_library.save_asset(ASSET_PATH):
    raise RuntimeError("WBP_CWTrade save failed")

print(f"[WBP] generated {ASSET_PATH}")
