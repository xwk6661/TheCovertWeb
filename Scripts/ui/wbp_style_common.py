"""Shared SkyUI styling, catalog loading, and UMG slot helpers for WBP generators."""

import json
import os
import unreal


PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
CATALOG_PATH = os.path.join(PROJECT_DIR, "ArtSource", "UI", "BlackRiver", "_catalog.json")
COMMON_FOLDERS = {"Chrome", "Controls", "Composites", "Attributes", "Emotions", "HUD", "Status"}

# Shared SkyUI Minimalist Palette
COL_GOLD = (0.85, 0.69, 0.34, 1.0)
COL_BRASS = (0.58, 0.46, 0.24, 0.92)
COL_TEXT_PRIMARY = (0.91, 0.89, 0.84, 1.0)
COL_TEXT_SECONDARY = (0.56, 0.61, 0.68, 1.0)
COL_SKILL_BLUE = (0.28, 0.49, 0.66, 0.95)
COL_PIP_ON = (0.80, 0.63, 0.28, 1.0)
COL_PIP_OFF = (0.18, 0.22, 0.28, 0.55)
COL_HAIRLINE = (0.34, 0.38, 0.44, 0.42)
COL_VITAL_HP = (0.72, 0.17, 0.17, 0.95)
COL_VITAL_AP = (0.24, 0.50, 0.72, 0.95)
COL_VITAL_STAMINA = (0.28, 0.60, 0.34, 0.95)
COL_VITAL_POISE = (0.78, 0.62, 0.28, 0.95)
COL_VITAL_DANGER = (0.80, 0.20, 0.16, 1.0)
COL_DOSSIER_SCRIM = (0.008, 0.011, 0.016, 0.88)
COL_WHITE = (1.0, 1.0, 1.0, 1.0)

SIDE_CARD_PADDING = (20.0, 12.0, 18.0, 12.0)

_CATALOG_CACHE = None


def get_subsystem():
    return unreal.get_editor_subsystem(unreal.WidgetBlueprintEditorSubsystem)


def get_asset_lib():
    return unreal.EditorAssetLibrary


def load_catalog_map():
    global _CATALOG_CACHE
    if _CATALOG_CACHE is not None:
        return _CATALOG_CACHE
    with open(CATALOG_PATH, "r", encoding="utf-8") as handle:
        data = json.load(handle)
    mapping = {}
    for entry in data.get("assets", []):
        aid = entry.get("id")
        folder = entry.get("folder", "")
        if not aid:
            continue
        root = "/Game/UI/Common" if folder in COMMON_FOLDERS else "/Game/UI/BlackRiver"
        mapping[aid] = {
            "path": f"{root}/{folder}/{aid}",
            "size": entry.get("size", [1, 1]),
            "nine_slice": entry.get("nine_slice"),
        }
    _CATALOG_CACHE = mapping
    return mapping


def load_texture(path):
    texture = get_asset_lib().load_asset(path)
    if texture is None:
        raise RuntimeError(f"Missing texture: {path}")
    return texture


def make_catalog_brush(asset_id, *, box=False, tint=None, max_corner_px=0.0):
    info = load_catalog_map().get(asset_id)
    if info is None:
        raise RuntimeError(f"Missing catalog entry: {asset_id}")
    texture = load_texture(info["path"])
    brush = unreal.WidgetLibrary.make_brush_from_texture(texture, 0, 0)
    tex_w = float(texture.blueprint_get_size_x())
    tex_h = float(texture.blueprint_get_size_y())
    image_w, image_h = tex_w, tex_h
    nine = info.get("nine_slice")
    if box and nine:
        px = nine["px"]
        uv = nine["uv"]
        brush.set_editor_property("draw_as", unreal.SlateBrushDrawType.BOX)
        brush.set_editor_property("margin", unreal.Margin(
            left=float(uv[0]), top=float(uv[1]), right=float(uv[2]), bottom=float(uv[3])
        ))
        max_px = float(max(px[0], px[1], px[2], px[3]))
        if max_corner_px > 0.0 and max_px > max_corner_px:
            scale = max_corner_px / max_px
            image_w = max(1.0, tex_w * scale)
            image_h = max(1.0, tex_h * scale)
    brush.set_editor_property("image_size", unreal.Vector2D(image_w, image_h))
    if tint is not None:
        brush.set_editor_property("tint_color", flat_color(tint))
    return brush


def make_solid_brush(color, size=(1.0, 1.0)):
    texture = load_texture("/Engine/EngineResources/WhiteSquareTexture")
    brush = unreal.WidgetLibrary.make_brush_from_texture(texture, 0, 0)
    brush.set_editor_property("draw_as", unreal.SlateBrushDrawType.IMAGE)
    brush.set_editor_property("image_size", unreal.Vector2D(float(size[0]), float(size[1])))
    brush.set_editor_property("tint_color", flat_color(color))
    return brush


def flat_color(value):
    color = unreal.SlateColor()
    color.set_editor_property("specified_color", unreal.LinearColor(*value))
    return color


def set_font(widget, size, outline_size=0):
    font = widget.get_editor_property("font")
    font.set_editor_property("size", float(size))
    if outline_size and int(outline_size) > 0:
        try:
            outline = font.get_editor_property("outline_settings")
            outline.set_editor_property("outline_size", int(outline_size))
            outline.set_editor_property("outline_color", unreal.LinearColor(0.004, 0.006, 0.012, 0.92))
            font.set_editor_property("outline_settings", outline)
        except Exception:
            pass
    widget.set_editor_property("font", font)


def set_anchors(slot, minimum, maximum, alignment, offsets, auto_size=False):
    anchors = unreal.Anchors()
    anchors.set_editor_property("minimum", unreal.Vector2D(*minimum))
    anchors.set_editor_property("maximum", unreal.Vector2D(*maximum))
    slot.set_anchors(anchors)
    slot.set_alignment(unreal.Vector2D(*alignment))
    slot.set_offsets(unreal.Margin(
        left=float(offsets[0]), top=float(offsets[1]), right=float(offsets[2]), bottom=float(offsets[3])
    ))
    slot.set_auto_size(bool(auto_size))


def set_canvas_slot(info, anchor_min, anchor_max, alignment, pos, size=(0.0, 0.0), auto_size=False):
    set_anchors(info.slot, anchor_min, anchor_max, alignment, (pos[0], pos[1], size[0], size[1]), auto_size=auto_size)


def set_stretch(info, anchor_min, anchor_max, margin_ltrb, alignment=(0.0, 0.0)):
    set_anchors(info.slot, anchor_min, anchor_max, alignment, margin_ltrb, auto_size=False)


def set_fill(info):
    set_stretch(info, (0.0, 0.0), (1.0, 1.0), (0.0, 0.0, 0.0, 0.0))


def fill_button_slot(child_info, padding=(0.0, 0.0, 0.0, 0.0)):
    child_info.slot.set_editor_property("horizontal_alignment", unreal.HorizontalAlignment.H_ALIGN_FILL)
    child_info.slot.set_editor_property("vertical_alignment", unreal.VerticalAlignment.V_ALIGN_FILL)
    child_info.slot.set_editor_property("padding", unreal.Margin(
        left=float(padding[0]), top=float(padding[1]), right=float(padding[2]), bottom=float(padding[3])
    ))


def style_text(widget, text, size, color, *, wrap=False, justify=None, shadow=True, outline=0):
    widget.set_editor_property("text", text)
    set_font(widget, size, outline_size=outline)
    widget.set_color_and_opacity(flat_color(color))
    widget.set_editor_property("auto_wrap_text", bool(wrap))
    if justify is not None:
        widget.set_editor_property("justification", justify)
    if shadow:
        off = 1.5 if outline > 0 else 1.0
        widget.set_editor_property("shadow_offset", unreal.Vector2D(off, off))
        widget.set_editor_property("shadow_color_and_opacity", unreal.LinearColor(0.004, 0.006, 0.012, 0.92))


def add_background_blur(bp, parent_widget, name="BackdropBlur", strength=8.0):
    sub = get_subsystem()
    blur = sub.create_and_add_widget(bp, unreal.BackgroundBlur, name, parent_widget)
    set_fill(blur)
    blur.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)
    try:
        blur.widget.set_editor_property("blur_strength", float(strength))
    except Exception:
        pass
    return blur


def set_box_slot(slot, *, padding=None, fill=False, halign=None, valign=None):
    if padding is not None:
        slot.set_editor_property("padding", unreal.Margin(
            left=float(padding[0]), top=float(padding[1]), right=float(padding[2]), bottom=float(padding[3])
        ))
    if fill:
        size = unreal.SlateChildSize()
        size.set_editor_property("size_rule", unreal.SlateSizeRule.FILL)
        size.set_editor_property("value", 1.0)
        slot.set_editor_property("size", size)
    if halign is not None:
        slot.set_editor_property("horizontal_alignment", halign)
    if valign is not None:
        slot.set_editor_property("vertical_alignment", valign)


def style_button(btn, normal_id, hover_id, *, max_corner_px=10.0, transparent=False):
    style = btn.get_editor_property("widget_style")
    if transparent:
        n_b = make_solid_brush((0.0, 0.0, 0.0, 0.0))
        h_b = make_solid_brush((0.85, 0.69, 0.34, 0.14))
    else:
        n_b = make_catalog_brush(normal_id, box=True, tint=COL_WHITE, max_corner_px=max_corner_px)
        h_b = make_catalog_brush(hover_id, box=True, tint=COL_WHITE, max_corner_px=max_corner_px)
    style.set_editor_property("normal", n_b)
    style.set_editor_property("hovered", h_b)
    style.set_editor_property("pressed", h_b)
    style.set_editor_property("disabled", n_b)
    style.set_editor_property("normal_padding", unreal.Margin(left=0.0, top=0.0, right=0.0, bottom=0.0))
    style.set_editor_property("pressed_padding", unreal.Margin(left=0.0, top=0.0, right=0.0, bottom=0.0))
    btn.set_editor_property("widget_style", style)
    btn.set_background_color(unreal.LinearColor(1.0, 1.0, 1.0, 1.0))


def set_border_style(border, asset_id, padding, *, tint=None, max_corner_px=16.0):
    if asset_id is None:
        border.set_editor_property("background", make_solid_brush((0.0, 0.0, 0.0, 0.0)))
    else:
        border.set_editor_property("background", make_catalog_brush(
            asset_id, box=True, tint=tint, max_corner_px=max_corner_px
        ))
    border.set_editor_property("padding", unreal.Margin(
        left=float(padding[0]), top=float(padding[1]), right=float(padding[2]), bottom=float(padding[3])
    ))


def recreate_wbp(folder, name, parent_class):
    asset_lib = get_asset_lib()
    sub = get_subsystem()
    path = f"{folder}/{name}"
    if asset_lib.does_asset_exist(path):
        asset_lib.delete_asset(path)
    bp = sub.create_widget_blueprint(folder, name, parent_class)
    if bp is None:
        raise RuntimeError(f"Failed to create {path}")
    return bp, path


def compile_and_save(bp, path):
    sub = get_subsystem()
    asset_lib = get_asset_lib()
    if not sub.compile_widget_blueprint(bp):
        raise RuntimeError(f"Compile failed: {path}")
    if not asset_lib.save_asset(path):
        raise RuntimeError(f"Save failed: {path}")
    print(f"[WBP] generated {path}")
    return path
