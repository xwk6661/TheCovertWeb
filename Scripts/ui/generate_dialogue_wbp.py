"""Generate /Game/UI/Widgets/WBP_CWDialogueChoice and WBP_CWDialoguePanel (Cinematic Bottom Letterbox).

Modern single-column dialogue framing:
  - Upper ~62% completely open (character & 3D scene clearly visible)
  - Bottom cinematic dark scrim band with a feathered top edge
  - Centered reading column: compact 44px header (small icon + smaller speaker
    name/emotion/subtitle + utility bar as one right-aligned row in the rear half)
  - Full-width wrapped body text under a hairline divider
  - Single row of 4 equal-width choice cards spanning the column (no more left-half clamp)

Run locally in UE 5.9 Editor:
    UnrealEditor-Cmd.exe TheCovertWeb.uproject -run=pythonscript ^
        -script="Scripts/ui/generate_dialogue_wbp.py" -unattended -nosplash
"""

import json
import os
import unreal


ASSET_FOLDER = "/Game/UI/Widgets"
CHOICE_NAME = "WBP_CWDialogueChoice"
CHOICE_PATH = f"{ASSET_FOLDER}/{CHOICE_NAME}"
PANEL_NAME = "WBP_CWDialoguePanel"
PANEL_PATH = f"{ASSET_FOLDER}/{PANEL_NAME}"

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
CATALOG_PATH = os.path.join(PROJECT_DIR, "ArtSource", "UI", "BlackRiver", "_catalog.json")
COMMON_FOLDERS = {"Chrome", "Controls", "Composites", "Attributes", "Emotions", "HUD", "Status"}

subsystem = unreal.get_editor_subsystem(unreal.WidgetBlueprintEditorSubsystem)
asset_library = unreal.EditorAssetLibrary


def load_catalog_map():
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
    return mapping


CATALOG = load_catalog_map()


def load_texture(path):
    texture = asset_library.load_asset(path)
    if texture is None:
        raise RuntimeError(f"Missing texture: {path}")
    return texture


def make_catalog_brush(asset_id, *, box=False, tint=None, max_corner_px=0.0):
    info = CATALOG.get(asset_id)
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


def set_font(widget, size):
    font = widget.get_editor_property("font")
    font.set_editor_property("size", float(size))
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
    """For non-stretched anchors (pos + size), or stretched when caller passes explicit Margin."""
    set_anchors(info.slot, anchor_min, anchor_max, alignment, (pos[0], pos[1], size[0], size[1]), auto_size=auto_size)


def set_stretch(info, anchor_min, anchor_max, margin_ltrb, alignment=(0.0, 0.0)):
    """Stretched CanvasPanelSlot: margin_ltrb = (left, top, right, bottom) positive inset margins."""
    set_anchors(info.slot, anchor_min, anchor_max, alignment, margin_ltrb, auto_size=False)


def set_fill(info):
    set_stretch(info, (0.0, 0.0), (1.0, 1.0), (0.0, 0.0, 0.0, 0.0))


def fill_button_slot(child_info, padding=(0.0, 0.0, 0.0, 0.0)):
    child_info.slot.set_editor_property("horizontal_alignment", unreal.HorizontalAlignment.H_ALIGN_FILL)
    child_info.slot.set_editor_property("vertical_alignment", unreal.VerticalAlignment.V_ALIGN_FILL)
    child_info.slot.set_editor_property("padding", unreal.Margin(
        left=float(padding[0]), top=float(padding[1]), right=float(padding[2]), bottom=float(padding[3])
    ))


def style_text(widget, text, size, color, *, wrap=False, justify=None, shadow=True):
    widget.set_editor_property("text", text)
    set_font(widget, size)
    widget.set_color_and_opacity(flat_color(color))
    widget.set_editor_property("auto_wrap_text", bool(wrap))
    if justify is not None:
        widget.set_editor_property("justification", justify)
    if shadow:
        widget.set_editor_property("shadow_offset", unreal.Vector2D(1.0, 1.0))
        widget.set_editor_property("shadow_color_and_opacity", unreal.LinearColor(0.004, 0.006, 0.012, 0.90))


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


def style_button(btn, normal_id, hover_id, *, max_corner_px=12.0, transparent=False):
    style = btn.get_editor_property("widget_style")
    if transparent:
        n_b = make_solid_brush((0.0, 0.0, 0.0, 0.0))
        h_b = make_solid_brush((0.85, 0.69, 0.34, 0.10))
    else:
        n_b = make_catalog_brush(normal_id, box=True, tint=(1.0, 1.0, 1.0, 1.0), max_corner_px=max_corner_px)
        h_b = make_catalog_brush(hover_id, box=True, tint=(1.0, 1.0, 1.0, 1.0), max_corner_px=max_corner_px)
    style.set_editor_property("normal", n_b)
    style.set_editor_property("hovered", h_b)
    style.set_editor_property("pressed", h_b)
    style.set_editor_property("disabled", n_b)
    style.set_editor_property("normal_padding", unreal.Margin(left=0.0, top=0.0, right=0.0, bottom=0.0))
    style.set_editor_property("pressed_padding", unreal.Margin(left=0.0, top=0.0, right=0.0, bottom=0.0))
    btn.set_editor_property("widget_style", style)
    btn.set_background_color(unreal.LinearColor(1.0, 1.0, 1.0, 1.0))


COL_GOLD = (0.88, 0.72, 0.36, 1.0)
COL_BRASS = (0.60, 0.48, 0.26, 0.94)
COL_TEXT_PRIMARY = (0.92, 0.90, 0.86, 1.0)
COL_TEXT_SECONDARY = (0.58, 0.63, 0.70, 1.0)
COL_WHITE = (1.0, 1.0, 1.0, 1.0)


def generate_choice_wbp():
    if asset_library.does_asset_exist(CHOICE_PATH):
        asset_library.delete_asset(CHOICE_PATH)

    bp = subsystem.create_widget_blueprint(ASSET_FOLDER, CHOICE_NAME, unreal.CWDialogueChoiceWidget)
    if bp is None:
        raise RuntimeError(f"Failed to create {CHOICE_NAME}")

    size_box = subsystem.create_and_add_widget(bp, unreal.SizeBox, "ChoiceRootSizeBox")
    size_box.widget.set_height_override(40.0)

    btn = subsystem.create_and_add_widget(bp, unreal.Button, "ChoiceButton", size_box.widget)
    style_button(btn.widget, "UI_Card_DialogueNormal", "UI_Card_DialogueHover", max_corner_px=10.0)

    row = subsystem.create_and_add_widget(bp, unreal.HorizontalBox, "ChoiceContentRow", btn.widget)
    fill_button_slot(row, (0.0, 0.0, 10.0, 0.0))

    accent_box = subsystem.create_and_add_widget(bp, unreal.SizeBox, "AccentBox", row.widget)
    accent_box.widget.set_width_override(3.0)
    set_box_slot(accent_box.slot, padding=(0.0, 4.0, 10.0, 4.0), valign=unreal.VerticalAlignment.V_ALIGN_FILL)
    accent = subsystem.create_and_add_widget(bp, unreal.Image, "AccentBar", accent_box.widget)
    accent.widget.set_brush(make_solid_brush(COL_GOLD))

    hotkey_box = subsystem.create_and_add_widget(bp, unreal.Overlay, "HotkeyOverlay", row.widget)
    set_box_slot(hotkey_box.slot, padding=(0.0, 0.0, 10.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)

    hotkey_size = subsystem.create_and_add_widget(bp, unreal.SizeBox, "HotkeySize", hotkey_box.widget)
    hotkey_size.widget.set_width_override(24.0)
    hotkey_size.widget.set_height_override(24.0)
    hotkey_bg = subsystem.create_and_add_widget(bp, unreal.Image, "HotkeyBg", hotkey_size.widget)
    hotkey_bg.widget.set_brush(make_catalog_brush("UI_Badge_HotkeySquare", box=True, tint=COL_WHITE, max_corner_px=8.0))

    hotkey_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "HotkeyText", hotkey_box.widget)
    hotkey_txt.slot.set_horizontal_alignment(unreal.HorizontalAlignment.H_ALIGN_CENTER)
    hotkey_txt.slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(hotkey_txt.widget, "1", 12, COL_GOLD, justify=unreal.TextJustify.CENTER)

    tag_pill = subsystem.create_and_add_widget(bp, unreal.Border, "TagPill", row.widget)
    set_box_slot(tag_pill.slot, padding=(0.0, 0.0, 8.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    tag_pill.widget.set_editor_property("background", make_solid_brush((0.18, 0.14, 0.06, 0.65)))
    tag_pill.widget.set_editor_property("padding", unreal.Margin(left=6.0, top=2.0, right=6.0, bottom=2.0))
    tag_pill.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    tag_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "TagText", tag_pill.widget)
    style_text(tag_txt.widget, "[话术]", 11, COL_GOLD)

    choice_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "ChoiceText", row.widget)
    set_box_slot(choice_txt.slot, fill=True, padding=(0.0, 0.0, 10.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(choice_txt.widget, "表明来意并递上渡口货单", 14, COL_TEXT_PRIMARY, wrap=True)

    if not subsystem.compile_widget_blueprint(bp):
        raise RuntimeError(f"{CHOICE_NAME} compile failed")
    if not asset_library.save_asset(CHOICE_PATH):
        raise RuntimeError(f"{CHOICE_NAME} save failed")
    return bp


def generate_panel_wbp(choice_bp):
    if asset_library.does_asset_exist(PANEL_PATH):
        asset_library.delete_asset(PANEL_PATH)

    bp = subsystem.create_widget_blueprint(ASSET_FOLDER, PANEL_NAME, unreal.CWDialogueWidget)
    if bp is None:
        raise RuntimeError(f"Failed to create {PANEL_NAME}")

    root = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "DialogueRootCanvas")
    root.widget.set_visibility(unreal.SlateVisibility.SELF_HIT_TEST_INVISIBLE)

    # Bottom cinematic dark translucent band pinned flush to screen bottom.
    # The extra top strip is reserved for a smooth multi-step alpha feather into the 3D scene.
    BAND_CONTENT_H = 500.0
    FEATHER_H = 104.0
    FEATHER_STEPS = 36
    BAND_TOTAL_H = BAND_CONTENT_H + FEATHER_H
    FEATHER_FRAC = FEATHER_H / BAND_TOTAL_H
    COLUMN_W = 1500.0
    DECK_W = 1616.0
    band = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "DialogueBottomBand", root.widget)
    set_anchors(band.slot, (0.0, 1.0), (1.0, 1.0), (0.0, 1.0), (0.0, 0.0, 0.0, BAND_TOTAL_H), auto_size=False)

    for i in range(FEATHER_STEPS):
        t0 = i / float(FEATHER_STEPS)
        t1 = (i + 1) / float(FEATHER_STEPS)
        step_alpha = 0.90 * (t1 ** 1.35)
        strip = subsystem.create_and_add_widget(bp, unreal.Image, f"BottomBandFeather{i:02d}", band.widget)
        set_anchors(
            strip.slot,
            (0.0, FEATHER_FRAC * t0),
            (1.0, FEATHER_FRAC * t1),
            (0.0, 0.0),
            (0.0, 0.0, 0.0, 0.0),
            auto_size=False,
        )
        strip.widget.set_brush(make_solid_brush((0.008, 0.011, 0.017, step_alpha)))

    band_bg = subsystem.create_and_add_widget(bp, unreal.Image, "BottomBandScrim", band.widget)
    set_anchors(
        band_bg.slot,
        (0.0, FEATHER_FRAC),
        (1.0, 1.0),
        (0.0, 0.0),
        (0.0, 0.0, 0.0, 0.0),
        auto_size=False,
    )
    band_bg.widget.set_brush(make_solid_brush((0.008, 0.011, 0.017, 0.90)))

    top_hairline = subsystem.create_and_add_widget(bp, unreal.Image, "BottomBandTopLine", band.widget)
    set_anchors(top_hairline.slot, (0.0, FEATHER_FRAC), (1.0, FEATHER_FRAC), (0.0, 0.0), (0.0, 0.0, 0.0, 1.0), auto_size=False)
    top_hairline.widget.set_brush(make_solid_brush((0.58, 0.46, 0.24, 0.32)))

    # Floating conversation deck: anchors the wider reading column instead of
    # leaving dialogue weight clamped to one side of the full-width letterbox.
    deck = subsystem.create_and_add_widget(bp, unreal.Image, "DialogueDeck", band.widget)
    set_anchors(
        deck.slot,
        (0.5, FEATHER_FRAC),
        (0.5, 1.0),
        (0.5, 0.0),
        (0.0, 6.0, DECK_W, 4.0),
        auto_size=False,
    )
    deck.widget.set_brush(make_catalog_brush("UI_Panel_SideCard", box=True, tint=COL_WHITE, max_corner_px=18.0))

    # Centered reading column (single source of truth for header / body / choices).
    content_col = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "DialogueContentColumn", band.widget)
    set_anchors(
        content_col.slot,
        (0.5, FEATHER_FRAC),
        (0.5, 1.0),
        (0.5, 0.0),
        (0.0, 20.0, COLUMN_W, 14.0),
        auto_size=False,
    )

    # Compact 44px header: the whole speaker identity cluster (small icon + smaller
    # gold name + emotion/subtitle + utility actions) is one right-aligned row in
    # the rear half of the reading column. Together with the taller content band,
    # the wrapped speech region below gains about three 1080p lines instead of one.
    # The left half of the header stays open letterbox.
    HEADER_H = 44.0
    identity_bar = subsystem.create_and_add_widget(bp, unreal.HorizontalBox, "DialogueHeaderIdentity", content_col.widget)
    set_canvas_slot(identity_bar, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-6.0, 2.0), auto_size=True)

    icon_box = subsystem.create_and_add_widget(bp, unreal.SizeBox, "IdentityIconBox", identity_bar.widget)
    icon_box.widget.set_width_override(40.0)
    icon_box.widget.set_height_override(40.0)
    set_box_slot(icon_box.slot, padding=(0.0, 0.0, 10.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    icon_overlay = subsystem.create_and_add_widget(bp, unreal.Overlay, "IdentityIconOverlay", icon_box.widget)

    portrait = subsystem.create_and_add_widget(bp, unreal.Image, "PortraitImage", icon_overlay.widget)
    portrait.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)
    portrait_frame = subsystem.create_and_add_widget(bp, unreal.Image, "PortraitFrameImage", icon_overlay.widget)
    portrait_frame.widget.set_brush(make_catalog_brush("UI_Frame_Portrait", box=True, tint=COL_WHITE, max_corner_px=14.0))
    portrait_frame.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    crest = subsystem.create_and_add_widget(bp, unreal.Image, "CrestImage", icon_overlay.widget)
    crest.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    badge_border = subsystem.create_and_add_widget(bp, unreal.Border, "HeaderBadgeBorder", icon_overlay.widget)
    badge_border.slot.set_editor_property("horizontal_alignment", unreal.HorizontalAlignment.H_ALIGN_CENTER)
    badge_border.slot.set_editor_property("vertical_alignment", unreal.VerticalAlignment.V_ALIGN_CENTER)
    badge_border.widget.set_editor_property("background", make_solid_brush((0.10, 0.08, 0.04, 0.72)))
    badge_border.widget.set_editor_property("padding", unreal.Margin(
        left=8.0, top=4.0, right=8.0, bottom=4.0))
    badge_border.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)
    badge_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "HeaderBadgeText", badge_border.widget)
    style_text(badge_txt.widget, "NPC", 11, COL_GOLD, justify=unreal.TextJustify.CENTER)

    title = subsystem.create_and_add_widget(bp, unreal.TextBlock, "TitleText", identity_bar.widget)
    set_box_slot(title.slot, padding=(0.0, 0.0, 12.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(title.widget, "渡口管事 · 维恩", 15, COL_GOLD, justify=unreal.TextJustify.RIGHT)

    meta_row = subsystem.create_and_add_widget(bp, unreal.HorizontalBox, "HeaderMetaRow", identity_bar.widget)
    set_box_slot(meta_row.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)

    emo_size = subsystem.create_and_add_widget(bp, unreal.SizeBox, "EmotionIconSize", meta_row.widget)
    emo_size.widget.set_width_override(14.0)
    emo_size.widget.set_height_override(14.0)
    set_box_slot(emo_size.slot, padding=(0.0, 0.0, 6.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)

    emo_icon = subsystem.create_and_add_widget(bp, unreal.Image, "EmotionIcon", emo_size.widget)
    emo_icon.widget.set_brush(make_catalog_brush("UI_Emo_Suspicious", tint=COL_WHITE))

    subtitle = subsystem.create_and_add_widget(bp, unreal.TextBlock, "SubtitleText", meta_row.widget)
    set_box_slot(subtitle.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(subtitle.widget, "黑河船帮 · 神色戒备", 11, COL_BRASS)

    speaker_div = subsystem.create_and_add_widget(bp, unreal.Image, "SpeechAccentBar", content_col.widget)
    set_anchors(speaker_div.slot, (0.0, 0.0), (1.0, 0.0), (0.0, 0.0), (0.0, HEADER_H, 0.0, 1.5))
    speaker_div.widget.set_brush(make_solid_brush((0.58, 0.46, 0.24, 0.48)))

    speech_btn = subsystem.create_and_add_widget(bp, unreal.Button, "SpeechSkipButton", content_col.widget)
    set_stretch(speech_btn, (0.0, 0.0), (1.0, 1.0), (0.0, HEADER_H + 6.0, 0.0, 282.0))
    style_button(speech_btn.widget, None, None, transparent=True)

    speech_box = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "SpeechContentBox", speech_btn.widget)
    fill_button_slot(speech_box)

    cue = subsystem.create_and_add_widget(bp, unreal.TextBlock, "CueText", speech_box.widget)
    set_box_slot(cue.slot, padding=(0.0, 0.0, 0.0, 4.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    style_text(cue.widget, "【对方打量着你的货箱】", 12, COL_BRASS, wrap=True)
    cue.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    body = subsystem.create_and_add_widget(bp, unreal.TextBlock, "BodyText", speech_box.widget)
    set_box_slot(body.slot, halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
    style_text(body.widget, "货单上写的是橡港谷物，可你的船吃水深得像铅块……说说看，你到底往黑河码头运了什么？", 19, COL_TEXT_PRIMARY, wrap=True)

    skip_hint = subsystem.create_and_add_widget(bp, unreal.TextBlock, "SkipHintText", content_col.widget)
    set_canvas_slot(skip_hint, (1.0, 1.0), (1.0, 1.0), (1.0, 1.0), (0.0, -2.0), auto_size=True)
    style_text(skip_hint.widget, "[点击或按空格] 跳过逐字显示", 10, COL_TEXT_SECONDARY)
    skip_hint.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    util_row = subsystem.create_and_add_widget(bp, unreal.HorizontalBox, "DialogueUtilityBar", identity_bar.widget)
    set_box_slot(util_row.slot, padding=(18.0, 0.0, 0.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)

    scroll_up = subsystem.create_and_add_widget(bp, unreal.Button, "ScrollUpButton", util_row.widget)
    set_box_slot(scroll_up.slot, padding=(0.0, 0.0, 6.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_button(scroll_up.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=8.0)
    scroll_up_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "ScrollUpText", scroll_up.widget)
    style_text(scroll_up_txt.widget, "▲", 10, COL_TEXT_PRIMARY, justify=unreal.TextJustify.CENTER)
    scroll_up.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    scroll_down = subsystem.create_and_add_widget(bp, unreal.Button, "ScrollDownButton", util_row.widget)
    set_box_slot(scroll_down.slot, padding=(0.0, 0.0, 6.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_button(scroll_down.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=8.0)
    scroll_down_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "ScrollDownText", scroll_down.widget)
    style_text(scroll_down_txt.widget, "▼", 10, COL_TEXT_PRIMARY, justify=unreal.TextJustify.CENTER)
    scroll_down.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    scroll_hint = subsystem.create_and_add_widget(bp, unreal.TextBlock, "ScrollHintText", util_row.widget)
    set_box_slot(scroll_hint.slot, padding=(0.0, 0.0, 10.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_text(scroll_hint.widget, "滚动正文", 10, COL_TEXT_SECONDARY)
    scroll_hint.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    hist_btn = subsystem.create_and_add_widget(bp, unreal.Button, "HistoryToggleButton", util_row.widget)
    set_box_slot(hist_btn.slot, padding=(0.0, 0.0, 8.0, 0.0), valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_button(hist_btn.widget, None, None, transparent=True)
    hist_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "HistoryToggleText", hist_btn.widget)
    fill_button_slot(hist_txt, (10.0, 3.0, 10.0, 3.0))
    style_text(hist_txt.widget, "记录 (0)", 11, COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    close_btn = subsystem.create_and_add_widget(bp, unreal.Button, "CloseButton", util_row.widget)
    set_box_slot(close_btn.slot, valign=unreal.VerticalAlignment.V_ALIGN_CENTER)
    style_button(close_btn.widget, None, None, transparent=True)
    close_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "CloseButtonText", close_btn.widget)
    fill_button_slot(close_txt, (10.0, 3.0, 10.0, 3.0))
    style_text(close_txt.widget, "离开 [Esc]", 11, COL_TEXT_PRIMARY, justify=unreal.TextJustify.CENTER)

    # FNV-style single-column vertical dialogue list: subtle brass divider above
    # 6 full-width choice rows so long Chinese prompts read naturally without 2x2 cramping.
    choices_div = subsystem.create_and_add_widget(bp, unreal.Image, "ChoicesTopDivider", content_col.widget)
    set_anchors(choices_div.slot, (0.0, 1.0), (1.0, 1.0), (0.0, 1.0), (0.0, -276.0, 0.0, 1.0), auto_size=False)
    choices_div.widget.set_brush(make_solid_brush((0.58, 0.46, 0.24, 0.34)))

    choices_box = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "ChoicesContainer", content_col.widget)
    set_anchors(choices_box.slot, (0.0, 1.0), (1.0, 1.0), (0.0, 1.0), (0.0, -8.0, 0.0, 264.0), auto_size=False)

    choice_cls = choice_bp.generated_class()
    for i in range(6):
        slot_w = subsystem.create_and_add_widget(bp, choice_cls, f"ChoiceSlot{i}", choices_box.widget)
        set_box_slot(
            slot_w.slot,
            padding=(0.0, 0.0, 0.0, 0.0 if i == 5 else 4.0),
            halign=unreal.HorizontalAlignment.H_ALIGN_FILL,
            valign=unreal.VerticalAlignment.V_ALIGN_TOP,
        )

    # Collapsible History Drawer above bottom-right band
    hist_panel = subsystem.create_and_add_widget(bp, unreal.Border, "HistoryPanel", root.widget)
    set_anchors(
        hist_panel.slot,
        (0.5, 1.0),
        (0.5, 1.0),
        (1.0, 1.0),
        (COLUMN_W * 0.5, -390.0, 620.0, 420.0),
        auto_size=False,
    )
    hist_panel.widget.set_editor_property("background", make_catalog_brush("UI_Panel_ModalBlue", box=True, tint=COL_WHITE, max_corner_px=12.0))
    hist_panel.widget.set_editor_property("padding", unreal.Margin(left=18.0, top=14.0, right=18.0, bottom=14.0))
    hist_panel.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    hist_inner = subsystem.create_and_add_widget(bp, unreal.CanvasPanel, "HistoryInnerCanvas", hist_panel.widget)
    hist_up = subsystem.create_and_add_widget(bp, unreal.Button, "HistoryUpButton", hist_inner.widget)
    set_canvas_slot(hist_up, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (-42.0, 0.0), (36.0, 24.0))
    style_button(hist_up.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=8.0)
    hist_up_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "HistoryUpText", hist_up.widget)
    style_text(hist_up_txt.widget, "▲", 10, COL_TEXT_PRIMARY, justify=unreal.TextJustify.CENTER)

    hist_dn = subsystem.create_and_add_widget(bp, unreal.Button, "HistoryDownButton", hist_inner.widget)
    set_canvas_slot(hist_dn, (1.0, 0.0), (1.0, 0.0), (1.0, 0.0), (0.0, 0.0), (36.0, 24.0))
    style_button(hist_dn.widget, "UI_Btn_PrimaryNormal", "UI_Btn_PrimaryHover", max_corner_px=8.0)
    hist_dn_txt = subsystem.create_and_add_widget(bp, unreal.TextBlock, "HistoryDownText", hist_dn.widget)
    style_text(hist_dn_txt.widget, "▼", 10, COL_TEXT_PRIMARY, justify=unreal.TextJustify.CENTER)

    hist_list = subsystem.create_and_add_widget(bp, unreal.VerticalBox, "HistoryListContainer", hist_inner.widget)
    set_stretch(hist_list, (0.0, 0.0), (1.0, 1.0), (0.0, 32.0, 0.0, 0.0))
    for i in range(6):
        entry = subsystem.create_and_add_widget(bp, unreal.TextBlock, f"DialogueHistoryEntry_{i}", hist_list.widget)
        set_box_slot(entry.slot, padding=(0.0, 0.0, 0.0, 6.0), halign=unreal.HorizontalAlignment.H_ALIGN_FILL)
        style_text(entry.widget, f"历史记录 {i + 1}", 12, COL_TEXT_PRIMARY, wrap=True)
        entry.widget.set_visibility(unreal.SlateVisibility.COLLAPSED)

    hist_empty = subsystem.create_and_add_widget(bp, unreal.TextBlock, "HistoryEmptyText", hist_inner.widget)
    set_anchors(hist_empty.slot, (0.0, 0.5), (1.0, 0.5), (0.0, 0.5), (0.0, 0.0, 0.0, 28.0))
    style_text(hist_empty.widget, "暂无对话记录", 12, COL_TEXT_SECONDARY, justify=unreal.TextJustify.CENTER)

    if not subsystem.compile_widget_blueprint(bp):
        raise RuntimeError(f"{PANEL_NAME} compile failed")
    if not asset_library.save_asset(PANEL_PATH):
        raise RuntimeError(f"{PANEL_NAME} save failed")
    return PANEL_PATH


def generate():
    choice_bp = generate_choice_wbp()
    return generate_panel_wbp(choice_bp)


if __name__ == "__main__":
    print("[WBP] generated", generate())
