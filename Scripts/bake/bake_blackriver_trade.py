"""Bake /Game/World/Maps/L_BlackRiverTrade from Data/ContentPacks/BlackRiverTrade.json.

The content pack stays the single source of truth for NPC / prop / player-start
coordinates; this script authors the surrounding whitebox environment and
spawns static instances that the runtime Find-Or-Spawn pass will re-bind.

The level is deliberately built as a river-crossing settlement rather than a
single floor plane:
  * a raised central trade plateau (Z=0) with five functional zones;
  * a broad north channel, east channel and south harbour carved below it;
  * stepped / stone-quayed banks, reeds, rocks and water ripples;
  * a bridge across the north channel and a working pier in the south harbour.

All decorative geometry is baked here; runtime C++ only re-binds interactables
and NPCs by ID, so no per-level C++ scene builder is required.
"""

import json
import math
import os
import random

import unreal


MAP_PATH = "/Game/World/Maps/L_BlackRiverTrade"
PROJECT_ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
PACK_PATH = os.path.join(PROJECT_ROOT, "Content", "Data", "ContentPacks", "BlackRiverTrade.json")

CUBE = "/Engine/BasicShapes/Cube"
CYLINDER = "/Engine/BasicShapes/Cylinder"
SPHERE = "/Engine/BasicShapes/Sphere"
CONE = "/Engine/BasicShapes/Cone"

# Final low-poly "BlackRiverDeal" art set (imported by
# Scripts/bake/import_blackriver_deal_assets.py).  Each SM_* asset carries its
# own palette material instance, so scene placement passes mat_key=None.
DEAL_MESH_ROOT = "/Game/World/Environments/BlackRiverDeal/Meshes"

# Bounds centre of each Deal mesh relative to its pivot (cm), copied from
# Saved/BlackRiverDeal/import_report.json.  Models rest on Z=0; placements that
# must line up with gameplay volumes pass ``center=`` so the bounds centre
# lands on the requested spot.
DEAL_ORIGIN_CM = {
    "SM_Board_BlackRiverDecree": (0.7, 0.1),
    "SM_Chest_SmugglerCrate": (0.5, 0.0),
    "SM_Desk_CheckLedger": (0.0, -6.1),
    "SM_ENV_Tree_Oak": (0.4, -5.2),
    "SM_ENV_Tree_Pine": (-0.0, 0.0),
    "SM_ENV_Tree_Willow": (-4.0, 0.1),
    "SM_Gate_RiverBridge": (0.1, 0.5),
    "SM_Gate_SmugglerPier": (-2.2, 1.4),
    "SM_INT_Dock_CargoShelf": (0.3, -3.8),
    "SM_INT_Guard_WeaponRack": (-0.9, 0.2),
    "SM_INT_Herb_ApothecaryCabinet": (-1.1, -3.6),
    "SM_INT_Inn_WineRack": (-0.7, 0.0),
    "SM_KIT_Camp_OpenTent": (0.4, 0.0),
    "SM_KIT_Camp_WatchPlatform": (-6.2, -0.1),
    "SM_KIT_Dock_Crane": (0.0, -12.5),
    "SM_KIT_Dock_WaterGateTower": (-0.3, 0.0),
    "SM_KIT_Herb_OpenPavilion": (0.9, -0.0),
    "SM_KIT_Herb_StillFurnace": (2.3, -1.6),
    "SM_KIT_Lord_BridgeDeck": (-3.7, -0.0),
    "SM_KIT_Mkt_FabricStall": (2.8, 0.1),
    "SM_KIT_Mkt_InnRoofCap": (-2.3, -1.3),
    # Split single-prop parts of the two SM_PACK_* deliverables (built by
    # Scripts/bake/split_blackriver_deal_packs.py + import_blackriver_deal_parts.py):
    # InnBed / InnBench / RoundTable / RoadSignpost / StreetLamp / MooringBollard.
    # The lamp pivot is the post foot, so its bounds centre sits 10.85 cm to +Y.
    "SM_PROP_InnBed": (0.0, 0.0),
    "SM_PROP_InnBench": (0.0, 0.0),
    "SM_PROP_MooringBollard": (0.0, 0.0),
    "SM_PROP_RoadSignpost": (0.0, 0.0),
    "SM_PROP_RoundTable": (0.0, 0.0),
    "SM_PROP_StreetLamp": (0.0, 10.85),
    "SM_PROP_BarrelCoverCluster": (-0.9, 6.5),
    "SM_PROP_CargoCoverStack": (-0.8, 1.4),
    "SM_PROP_HerbDryingRack": (0.1, 0.5),
    "SM_PROP_StoneWell": (1.8, -7.3),
    "SM_Prop_CampBrazier": (0.4, -0.1),
    "SM_Station_HerbalistTable": (-1.1, -3.6),
    "SM_Station_MarketCounter": (6.2, -7.4),
    "SM_VEH_CaravanWagon": (-10.0, 0.0),
    "SM_VEH_FlatbedCart": (-18.6, 0.0),
    "SM_VEH_SmugglerSkiff": (-4.6, 1.3),
    "SM_WPN_GuardLongsword+LordKiteShield": (0.4, -1.4),
    "SM_WPN_SmugglerCutlass+GreatSword": (-7.7, -0.0),
}

# Generic props whose old whitebox table visual is replaced by a Deal station
# mesh: PropID -> (mesh, scale, bounds-centre dx, bounds-centre dy).
DEAL_STATIONS = {
    # Station_MarketCounter shares the inn's east veranda line (posts at x=-120,
    # y=-120/45); the counter is pulled south to sit between veranda posts 0/1
    # and clear of the plaza sign-post mast at (0,0) and of Innkeeper Toma.
    "Station_MarketCounter": ("SM_Station_MarketCounter", 1.65, 0.0, -57.0),
    "Station_HerbalistTable": ("SM_Station_HerbalistTable", 1.35, 0.0, 0.0),
    "Desk_TaxOffice": ("SM_Desk_CheckLedger", 1.25, 0.0, 0.0),
}

# Chest interactables skinned by SM_Chest_SmugglerCrate.  The Deal chest
# (half extents 25.6 x 42.1 x 34.9 cm; at scale 1.7 -> 87 x 143 x 119 cm)
# fully encloses the DT "Chest" whitebox (bounds X[-37,41] Y[-55,55] Z[-1,59] cm),
# so the gameplay actor is untouched.  Values: (mesh, scale, dx_cm, dy_cm) where
# dx/dy shift the shell centre away from the prop pivot:
#   Chest_SmugglerCrate at (2240,460)  -> centre (2242,460) on the whitebox centre;
#   Chest_DockBribeBox sits in the warehouse doorway: centre (758,-2248) keeps
#   the shell 4 cm clear of the wall-corner trim post (y >= -2172.5) and only
#   ~1.5 cm proud of the inner wall face at x=800 (the whitebox reaches x=801).
DEAL_CHEST_SHELLS = {
    "Chest_SmugglerCrate": ("SM_Chest_SmugglerCrate", 1.7, 2.0, 0.0),
    "Chest_DockBribeBox": ("SM_Chest_SmugglerCrate", 1.7, -2.0, -8.0),
}

DEAL_FIREPLACES = {
    "Prop_CampBrazier": ("SM_Prop_CampBrazier", 2.0, 0.0, 0.0),
}

# SM_PROP_StreetLamp at DEAL_STREET_LAMP_SCALE: 3.24 m tall timber lamp post,
# 1.37 m arm reach, hanging lantern ~2.1-3.1 m up.  The lantern head centre
# relative to the post-foot pivot (native mesh cm, see
# ArtSource/Models/BlackRiverDeal/Parts/split_report.json lantern_offset_cm);
# at yaw 0 the arm points +Y, yaw -90 points +X (east), yaw 90 -> -X, 180 -> -Y.
DEAL_STREET_LAMP_SCALE = 4.0
DEAL_STREET_LAMP_LANTERN_CM = (0.6, 22.8, 66.8)

# Tree kind -> (Deal mesh, base actor scale).  Original tree_positions scales
# (0.70-1.60) multiply the base, matching the old whitebox canopy heights.
DEAL_TREES = {
    "broadleaf": ("SM_ENV_Tree_Oak", 4.6),
    "conifer": ("SM_ENV_Tree_Pine", 5.0),
    "willow": ("SM_ENV_Tree_Willow", 5.6),
}

INTERACTABLE_TYPES = {
    "Generic": "GENERIC",
    "Chest": "CHEST",
    "NoticeBoard": "NOTICE_BOARD",
    "Gate": "GATE",
    "Fireplace": "FIREPLACE",
    "Corpse": "CORPSE",
    "WoodDoor": "WOOD_DOOR",
    "VentHatch": "VENT_HATCH",
}

RNG = random.Random(20261209)


def rot(pitch=0.0, yaw=0.0, roll=0.0):
    return unreal.Rotator(float(roll), float(pitch), float(yaw))


def vec(values):
    return unreal.Vector(float(values[0]), float(values[1]), float(values[2]))


def load_pack():
    with open(PACK_PATH, "r", encoding="utf-8-sig") as handle:
        return json.load(handle)


PROP_MATERIAL_DIR = "/Game/World/Materials/Instances/BlackRiver"
PROP_MASTER_DIR = "/Game/World/Materials/Master"


def srgb_lin(hex_rgb):
    """sRGB hex -> linear LinearColor (the palette below is authored in sRGB)."""
    raw = hex_rgb.lstrip("#")
    out = []
    for i in (0, 2, 4):
        c = int(raw[i:i + 2], 16) / 255.0
        out.append(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)
    return unreal.LinearColor(out[0], out[1], out[2], 1.0)


def ensure_prop_material(mat_name, base_color, roughness=0.8, metallic=0.0):
    """Create / update the canonical flat single-colour ``MI_BlackRiver_*``.

    Every legacy (non-Deal) box, cylinder and sphere in the level is painted
    from this flat palette so the remaining whitebox shell reads as one
    low-poly art style next to the BlackRiverDeal set. The instance always
    lives in ``/Game/World/Materials/Instances/BlackRiver`` and is re-parented
    to ``M_FlatCol`` with an explicit ``Base Color`` on every bake: the old
    seamless-texture pass (bind_blackriver_materials.py) is obsolete and its
    tiled textures made leftover walls clash with the flat Deal palette.
    """
    if not unreal.EditorAssetLibrary.does_directory_exist(PROP_MATERIAL_DIR):
        unreal.EditorAssetLibrary.make_directory(PROP_MATERIAL_DIR)
    mat_path = f"{PROP_MATERIAL_DIR}/{mat_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(mat_path):
        mic = unreal.EditorAssetLibrary.load_asset(mat_path)
    else:
        mic = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            mat_name, PROP_MATERIAL_DIR, unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew())
    if not mic:
        return None

    parent_mat = None
    for cand in (
        f"{PROP_MASTER_DIR}/M_FlatCol",
        "/Game/World/Environments/Materials/M_FlatCol",
        "/Engine/BasicShapes/BasicShapeMaterial",
        "/Engine/EngineMaterials/DefaultMaterial",
    ):
        if unreal.EditorAssetLibrary.does_asset_exist(cand):
            parent_mat = unreal.EditorAssetLibrary.load_asset(cand)
            if parent_mat:
                break
    if not parent_mat:
        return None

    MEL = unreal.MaterialEditingLibrary
    mic.set_editor_property("parent", parent_mat)
    for param_name in ("Base Color", "BaseColor", "Color"):
        try:
            MEL.set_material_instance_vector_parameter_value(mic, param_name, base_color)
        except Exception:
            pass
    for param_name, value in (("Roughness", roughness), ("Metallic", metallic)):
        try:
            MEL.set_material_instance_scalar_parameter_value(mic, param_name, value)
        except Exception:
            pass
    try:
        MEL.update_material_instance(mic)
    except Exception:
        pass
    unreal.EditorAssetLibrary.save_asset(mat_path)
    return mic


def main():
    pack = load_pack()

    if not unreal.EditorAssetLibrary.does_directory_exist("/Game/World/Maps"):
        unreal.EditorAssetLibrary.make_directory("/Game/World/Maps")

    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.EditorLevelLibrary.load_level(MAP_PATH)
    else:
        unreal.EditorLevelLibrary.new_level(MAP_PATH)

    world = unreal.EditorLevelLibrary.get_editor_world()
    if not world:
        raise RuntimeError("Failed to get editor world")

    ws = world.get_world_settings()
    if ws:
        ws.set_editor_property("default_game_mode", unreal.CWGameModeBase.static_class())

    for actor in unreal.EditorLevelLibrary.get_all_level_actors():
        if actor and actor.get_class().get_name() not in ("WorldSettings", "Brush"):
            unreal.EditorLevelLibrary.destroy_actor(actor)

    cube_mesh = unreal.EditorAssetLibrary.load_asset(CUBE)
    cyl_mesh = unreal.EditorAssetLibrary.load_asset(CYLINDER)
    sphere_mesh = unreal.EditorAssetLibrary.load_asset(SPHERE)
    cone_mesh = unreal.EditorAssetLibrary.load_asset(CONE)

    # Flat-colour palette for every legacy (non-Deal) surface. Hues are sampled
    # from the BlackRiverDeal palette sheets (Saved/BlackRiverDeal/palettes):
    # warm earth, cream canvas, golden thatch, warm-grey stone, muted greens,
    # so the leftover shell and the Deal assets share one low-poly look.
    mats = {
        # Ground / terrain
        "dirt": ensure_prop_material("MI_BlackRiver_Mud", srgb_lin("b89a73"), 0.96),
        "dirt_dark": ensure_prop_material("MI_BlackRiver_MudDark", srgb_lin("927557"), 0.97),
        "mud_wet": ensure_prop_material("MI_BlackRiver_MudWet", srgb_lin("7b6a55"), 0.92),
        "sand": ensure_prop_material("MI_BlackRiver_Sand", srgb_lin("c9ad7e"), 0.95),
        "grass": ensure_prop_material("MI_BlackRiver_Grass", srgb_lin("7c9a4e"), 0.96),
        "grass_dark": ensure_prop_material("MI_BlackRiver_GrassDark", srgb_lin("5c7b3c"), 0.97),
        "road": ensure_prop_material("MI_BlackRiver_Road", srgb_lin("a9845c"), 0.95),
        "road_dark": ensure_prop_material("MI_BlackRiver_RoadDark", srgb_lin("8a6a48"), 0.95),
        "cobble": ensure_prop_material("MI_BlackRiver_Cobble", srgb_lin("97928a"), 0.90),
        # Stone / timber / cloth
        "stone": ensure_prop_material("MI_BlackRiver_Stone", srgb_lin("8d8b85"), 0.88),
        "stone_light": ensure_prop_material("MI_BlackRiver_StoneLight", srgb_lin("aaa69d"), 0.86),
        "stone_dark": ensure_prop_material("MI_BlackRiver_StoneDark", srgb_lin("64615c"), 0.90),
        "plaster": ensure_prop_material("MI_BlackRiver_Plaster", srgb_lin("d6c3a0"), 0.94),
        "rock": ensure_prop_material("MI_BlackRiver_Rock", srgb_lin("85837d"), 0.92),
        "rock_dark": ensure_prop_material("MI_BlackRiver_RockDark", srgb_lin("5c5b59"), 0.92),
        "timber": ensure_prop_material("MI_BlackRiver_Timber", srgb_lin("8a5a36"), 0.82),
        "timber_dark": ensure_prop_material("MI_BlackRiver_TimberDark", srgb_lin("4d3222"), 0.85),
        "wood_pale": ensure_prop_material("MI_BlackRiver_WoodPale", srgb_lin("b28358"), 0.80),
        "canvas": ensure_prop_material("MI_BlackRiver_Canvas", srgb_lin("d9ccb4"), 0.90),
        "cloth_blue": ensure_prop_material("MI_BlackRiver_ClothBlue", srgb_lin("405e88"), 0.88),
        "cloth_amber": ensure_prop_material("MI_BlackRiver_ClothAmber", srgb_lin("c58a3f"), 0.88),
        "cloth_red": ensure_prop_material("MI_BlackRiver_ClothRed", srgb_lin("a5483c"), 0.88),
        "cloth_green": ensure_prop_material("MI_BlackRiver_ClothGreen", srgb_lin("4d7750"), 0.88),
        "herb": ensure_prop_material("MI_BlackRiver_HerbGreen", srgb_lin("64914a"), 0.92),
        "leaf": ensure_prop_material("MI_BlackRiver_Leaf", srgb_lin("5c8f3a"), 0.94),
        "leaf_dark": ensure_prop_material("MI_BlackRiver_LeafDark", srgb_lin("3d682d"), 0.95),
        "leaf_light": ensure_prop_material("MI_BlackRiver_LeafLight", srgb_lin("7fae4c"), 0.94),
        "grass_light": ensure_prop_material("MI_BlackRiver_GrassLight", srgb_lin("97ad60"), 0.95),
        # Water / metal / light
        "water": ensure_prop_material("MI_BlackRiver_Water", srgb_lin("2f7e8e"), 0.12, 0.05),
        "water_shallow": ensure_prop_material("MI_BlackRiver_WaterShallow", srgb_lin("4ba3a2"), 0.18, 0.0),
        "water_foam": ensure_prop_material("MI_BlackRiver_WaterFoam", srgb_lin("d9ebe6"), 0.32, 0.0),
        "iron": ensure_prop_material("MI_BlackRiver_Iron", srgb_lin("4f5259"), 0.42, 0.75),
        "ember": ensure_prop_material("MI_BlackRiver_Ember", srgb_lin("ff7b30"), 0.28),
        "thatch": ensure_prop_material("MI_BlackRiver_Thatch", srgb_lin("c69a58"), 0.94),
        "rope": ensure_prop_material("MI_BlackRiver_Rope", srgb_lin("a8895f"), 0.95),
    }

    stats = {"boxes": 0, "npcs": 0, "props": 0, "trees": 0, "rocks": 0,
             "reeds": 0, "shrubs": 0, "deal": 0}
    deal_meshes = {}

    def deal_mesh(name):
        if name not in deal_meshes:
            mesh = unreal.EditorAssetLibrary.load_asset(f"{DEAL_MESH_ROOT}/{name}")
            if not mesh:
                raise RuntimeError(f"Missing BlackRiverDeal mesh: {DEAL_MESH_ROOT}/{name}")
            deal_meshes[name] = mesh
        return deal_meshes[name]
    npc_points = []
    for spec in pack.get("NPCs", []):
        loc = spec.get("Location", [0, 0, 0])
        npc_points.append((float(loc[0]), float(loc[1]), spec.get("NPCID", "")))

    def near_npc(x, y, radius=120.0):
        for nx, ny, _ in npc_points:
            if (float(x) - nx) ** 2 + (float(y) - ny) ** 2 < radius ** 2:
                return True
        return False

    spawn_loc = pack.get("PlayerStart", {}).get("Location", [0.0, -900.0, 100.0])

    def near_spawn(x, y, radius=420.0):
        return ((float(x) - float(spawn_loc[0])) ** 2 +
                (float(y) - float(spawn_loc[1])) ** 2) < radius ** 2

    # Ground surfaces and building footprints. Vegetation and bank props use
    # these to stay off roads, plazas, floors and bridge/pier decks.
    GROUND_RECTS = (
        (-180.0, 180.0, -2660.0, 2560.0),      # Road_NS
        (-2780.0, -260.0, 120.0, 480.0),       # Road_EW_West
        (170.0, 2970.0, 120.0, 480.0),         # Road_EW_East
        (440.0, 760.0, -1760.0, -240.0),       # Road_ToDock
        (1590.0, 1910.0, -1060.0, -740.0),     # Road_RiverWalk
        (-660.0, 660.0, -560.0, 560.0),        # Plaza_Market
        (-660.0, 660.0, 1790.0, 2610.0),       # Plaza_Checkpoint
        (1440.0, 2760.0, -310.0, 910.0),       # Plaza_CampYard
        (-2635.0, -1565.0, -235.0, 835.0),     # Plaza_HerbalistYard
        (90.0, 1410.0, -2615.0, -1745.0),      # Plaza_Dock
        (-180.0, 260.0, -1200.0, -900.0),      # Spawn_Apron
        (-620.0, -80.0, -200.0, 510.0),        # Inn footprint
        (-2380.0, -1820.0, 130.0, 550.0),      # Herbalist shed
        (-2570.0, -2330.0, -30.0, 150.0),      # Herb plot west
        (-1900.0, -1660.0, -30.0, 150.0),      # Herb plot east
        (-2640.0, -2500.0, 300.0, 530.0),      # Drying racks
        (790.0, 1510.0, -2530.0, -1970.0),     # Warehouse
        (-1250.0, -610.0, 2060.0, 2580.0),     # Guard house
        (80.0, 480.0, 2005.0, 2230.0),         # Tax pavilion
        (680.0, 960.0, 2240.0, 2520.0),        # Watchtower
        (2010.0, 2390.0, 40.0, 430.0),         # Camp check desk
        (1430.0, 2770.0, 985.0, 1015.0),       # Camp north fence
        (1435.0, 1465.0, -310.0, 1010.0),      # Camp west fence
        (2735.0, 2765.0, -310.0, 1010.0),      # Camp east fence
        (1430.0, 2770.0, -315.0, -285.0),      # Camp south fence
        (-1360.0, 1360.0, 2660.0, 2700.0),     # Checkpoint wall
        (-220.0, 220.0, 2770.0, 3650.0),       # Bridge deck
        (330.0, 870.0, -3500.0, -2760.0),      # Pier deck
        (470.0, 730.0, -2660.0, -2580.0),      # Pier gate
    )

    FAR_BANK_RECTS = (
        (-3660.0, 3660.0, 3690.0, 3760.0),     # North far bank
        (3700.0, 3890.0, -2720.0, 2720.0),     # East far bank
        (-3660.0, 3660.0, -3890.0, -3650.0),   # South far bank
    )

    def rect_hit(x, y, rect, margin=0.0):
        x0, x1, y0, y1 = rect
        return (x0 - margin <= x <= x1 + margin and
                y0 - margin <= y <= y1 + margin)

    def on_far_bank(x, y):
        return any(rect_hit(x, y, rect) for rect in FAR_BANK_RECTS)

    def blocked_ground(x, y, margin=40.0):
        if not (-3880.0 <= x <= 2930.0 and -2780.0 <= y <= 2780.0):
            return True
        return any(rect_hit(x, y, rect, margin) for rect in GROUND_RECTS)

    def clear_planting(x, y, margin=60.0):
        if on_far_bank(x, y):
            return True
        if not (-3880.0 <= x <= 2930.0 and -2780.0 <= y <= 2780.0):
            return False
        return not any(rect_hit(x, y, rect, margin) for rect in GROUND_RECTS)

    def spawn_box(folder, label, loc, scale, mat_key, yaw=0.0, pitch=0.0, roll=0.0,
                  mesh=None, collision=True, tags=None, cast_shadow=True):
        sma = unreal.EditorLevelLibrary.spawn_actor_from_class(
            unreal.StaticMeshActor, vec(loc), rot(pitch, yaw, roll))
        if not sma:
            return None
        sma.set_actor_label(label)
        sma.set_folder_path(folder)
        sma.set_actor_scale3d(vec(scale))
        if tags:
            existing = list(sma.tags)
            for tag in tags:
                existing.append(unreal.Name(tag))
            sma.tags = existing
        smc = sma.static_mesh_component
        if smc:
            smc.set_static_mesh(mesh or cube_mesh)
            if mats.get(mat_key):
                smc.set_material(0, mats[mat_key])
            if collision:
                try:
                    smc.set_collision_profile_name("BlockAll")
                except Exception:
                    smc.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)
            else:
                smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            if not cast_shadow:
                smc.set_cast_shadow(False)
        stats["boxes"] += 1
        return sma

    def spawn_deal(folder, label, name, loc, yaw=0.0, scale=1.0, center=None,
                   collision=True, cast_shadow=True):
        """Spawn an imported BlackRiverDeal mesh with its palette material.

        ``loc`` is the pivot position (cm).  When ``center=(cx, cy)`` is given
        the actor pivot is placed so the mesh bounds centre lands exactly on
        ``center`` instead (``loc`` is then ignored for XY; helps shells/station
        swaps line up with gameplay volumes).  Anisotropic ``scale=(sx, sy, sz)``
        is allowed for kit pieces that must match legacy footprints.
        """
        sx, sy, sz = (scale, scale, scale) if isinstance(scale, (int, float)) else scale
        x, y, z = float(loc[0]), float(loc[1]), float(loc[2])
        if center is not None:
            # ``center`` is the desired world XY for the mesh bounds centre; the
            # pivot is pulled back by the rotated bounds-centre offset so the
            # visible mesh lands on that spot.
            x, y = float(center[0]), float(center[1])
            ox, oy = DEAL_ORIGIN_CM.get(name, (0.0, 0.0))
            rad = math.radians(yaw)
            wx = ox * sx * math.cos(rad) - oy * sy * math.sin(rad)
            wy = ox * sx * math.sin(rad) + oy * sy * math.cos(rad)
            x -= wx
            y -= wy
        actor = spawn_box(folder, label, (x, y, z), (sx, sy, sz), None, yaw=yaw,
                          mesh=deal_mesh(name), collision=collision,
                          cast_shadow=cast_shadow)
        if actor:
            stats["deal"] += 1
        return actor

    def spawn_roof(folder, prefix, cx, cy, base_z, width, depth, rise, mat_key,
                   thickness=10.0):
        """Pitched roof, ridge along X. Two slabs meet at the ridge."""
        half_depth = depth * 0.5
        angle = math.degrees(math.atan2(rise, half_depth))
        slab_len = math.hypot(half_depth, rise)
        for sign in (-1.0, 1.0):
            spawn_box(
                folder, f"{prefix}_Slope{'S' if sign < 0 else 'N'}",
                (cx, cy + sign * depth * 0.25, base_z + rise * 0.5),
                (width / 100.0, slab_len / 100.0, thickness / 100.0),
                mat_key, roll=sign * angle)
            if mat_key in ("thatch", "timber", "wood_pale"):
                for rafter_i, x_factor in enumerate((-0.36, 0.0, 0.36)):
                    spawn_box(
                        folder, f"{prefix}_Rafter_{'S' if sign < 0 else 'N'}_{rafter_i}",
                        (cx + width * x_factor,
                         cy + sign * depth * 0.25,
                         base_z + rise * 0.5 + thickness * 0.72),
                        (0.055, slab_len / 100.0, 0.07),
                        "timber_dark", roll=sign * angle, collision=False,
                        cast_shadow=False)
            spawn_box(
                folder, f"{prefix}_Eave_{'S' if sign < 0 else 'N'}",
                (cx, cy + sign * (depth * 0.5), base_z),
                ((width + 18.0) / 100.0, 0.10, 0.11), "timber_dark",
                collision=True, cast_shadow=True)
        # Close east/west triangular gable ends smoothly so roofs never show stair-step blocks
        gable_steps = 10
        for x_sign in (-1.0, 1.0):
            gx = cx + x_sign * (width * 0.5 - 6.0)
            for gi in range(gable_steps):
                frac = (gi + 0.5) / gable_steps
                band_z = base_z + frac * rise
                band_depth = max(16.0, depth * (1.0 - frac))
                band_h = max(6.0, (rise / gable_steps) + 4.0)
                spawn_box(
                    folder, f"{prefix}_Gable_{'E' if x_sign > 0 else 'W'}_{gi}",
                    (gx, cy, band_z),
                    (0.14, band_depth / 100.0, band_h / 100.0),
                    mat_key, collision=False, cast_shadow=True)
        spawn_box(folder, f"{prefix}_Ridge", (cx, cy, base_z + rise + 4.0),
                  (width / 100.0, 0.12, 0.10), "timber_dark", collision=False)

    def spawn_wall_trim(folder, prefix, cx, cy, length, height, thickness,
                        axis="x", mat="timber_dark", sides=(-1.0, 1.0),
                        base_z=0.0):
        """Expose timber posts and rails on one or both faces of a wall box."""
        face_offset = thickness * 50.0 + 2.0
        count = max(2, int(length / 175.0) + 1)
        for side in sides:
            for rail_i, height_factor in enumerate((0.10, 0.54, 0.88)):
                rail_z = base_z + height * height_factor
                if axis == "x":
                    spawn_box(folder, f"{prefix}_Rail_{'A' if side > 0 else 'B'}_{rail_i}",
                              (cx, cy + side * face_offset, rail_z),
                              (length / 100.0, 0.10, 0.11), mat,
                              collision=False, cast_shadow=False)
                else:
                    spawn_box(folder, f"{prefix}_Rail_{'A' if side > 0 else 'B'}_{rail_i}",
                              (cx + side * face_offset, cy, rail_z),
                              (0.10, length / 100.0, 0.11), mat,
                              collision=False, cast_shadow=False)
            for i in range(count):
                t = i / (count - 1)
                along = -length * 0.5 + length * t
                if axis == "x":
                    spawn_box(folder, f"{prefix}_Post_{'A' if side > 0 else 'B'}_{i}",
                              (cx + along, cy + side * face_offset, base_z + height * 0.5),
                              (0.15, 0.11, height / 100.0), mat,
                              collision=False, cast_shadow=False)
                else:
                    spawn_box(folder, f"{prefix}_Post_{'A' if side > 0 else 'B'}_{i}",
                              (cx + side * face_offset, cy + along, base_z + height * 0.5),
                              (0.11, 0.15, height / 100.0), mat,
                              collision=False, cast_shadow=False)
        spawn_box(folder, f"{prefix}_Plinth",
                  (cx, cy, base_z + 15.0),
                  (length / 100.0 + 0.10, thickness + 0.16, 0.30)
                  if axis == "x" else
                  (thickness + 0.16, length / 100.0 + 0.10, 0.30),
                  "stone_dark", collision=False)

    def spawn_fence_line(folder, prefix, x0, y0, x1, y1, height=110.0,
                         spacing=180.0, mat_post="timber_dark", mat_rail="timber",
                         skip_ranges=None):
        skip_ranges = skip_ranges or []
        dx, dy = x1 - x0, y1 - y0
        length = math.hypot(dx, dy)
        if length <= 1.0:
            return
        count = max(2, int(length / spacing) + 1)
        post_scale = (0.14, 0.14, height / 100.0)
        for i in range(count):
            t = i / (count - 1)
            px, py = x0 + dx * t, y0 + dy * t
            skip = False
            for a, b in skip_ranges:
                if a <= t <= b:
                    skip = True
                    break
            if skip:
                continue
            spawn_box(folder, f"{prefix}_Post_{i}", (px, py, height * 0.5),
                      post_scale, mat_post, mesh=cyl_mesh)
        for rail_i, rail_z in enumerate((height * 0.16, height * 0.48, height * 0.84)):
            mx, my = x0 + dx * 0.5, y0 + dy * 0.5
            yaw = math.degrees(math.atan2(dy, dx))
            spawn_box(folder, f"{prefix}_Rail_{rail_i}", (mx, my, rail_z),
                      (length / 100.0, 0.075, 0.12 if rail_i == 0 else 0.095), mat_rail, yaw=yaw,
                      collision=True)

    def spawn_tree(folder, label, x, y, scale=1.0, kind="broadleaf"):
        """Place a Deal tree mesh.  Keeps the original clear-planting / NPC /
        player-start guards and scale clamp of the old whitebox tree spawner."""
        if not clear_planting(x, y, 70.0) or near_npc(x, y, 230.0) or near_spawn(x, y, 420.0):
            return
        s = max(0.7, min(1.6, scale))
        mesh_name, base_scale = DEAL_TREES.get(kind, DEAL_TREES["broadleaf"])
        # Deterministic per-tree yaw (golden-angle spread) so the forest does
        # not look stamped; does not touch the shared RNG sequence.
        tree_index = int(label.rsplit("_", 1)[-1]) if label.rsplit("_", 1)[-1].isdigit() else 0
        yaw = (tree_index * 137.5 + {"broadleaf": 17.0, "conifer": 43.0, "willow": 78.0}.get(kind, 0.0)) % 360.0
        actor = spawn_deal(folder, f"{label}_DealTree", mesh_name, (x, y, 0.0),
                           yaw=yaw, scale=base_scale * s)
        if actor:
            stats["trees"] += 1

    placed_rocks = []

    def spawn_rock(folder, label, x, y, z, sx, sy, sz, mat_key="rock", collision=True):
        if (330.0 <= x <= 870.0 and -3500.0 <= y <= -2760.0) or \
           (abs(x) <= 240.0 and 2770.0 <= y <= 3650.0):
            return
        for rx, ry, rz, rsx, rsy, rsz in placed_rocks:
            if ((x - rx) ** 2 + (y - ry) ** 2) < (0.95 * 50.0 * (sx + rsx)) ** 2 and \
               abs(z - rz) < 0.60 * 50.0 * (sz + rsz):
                return
        yaw = RNG.uniform(0.0, 360.0)
        spawn_box(folder, label, (x, y, z), (sx, sy, sz), mat_key,
                  yaw=yaw, mesh=sphere_mesh, collision=collision,
                  cast_shadow=collision)
        placed_rocks.append((x, y, z, sx, sy, sz))
        stats["rocks"] += 1

    def spawn_reeds(folder, prefix, x, y, count=7, spread=150.0, height=110.0,
                    base_z=0.0):
        for i in range(count):
            ox = RNG.uniform(-spread, spread) * 0.5
            oy = RNG.uniform(-spread, spread) * 0.5
            stems = 2 if i % 3 else 3
            for stem_i in range(stems):
                h = height * RNG.uniform(0.55, 1.20)
                px = x + ox + RNG.uniform(-9.0, 9.0)
                py = y + oy + RNG.uniform(-9.0, 9.0)
                spawn_box(folder, f"{prefix}_Reed_{i}_{stem_i}",
                          (px, py, base_z + h * 0.5),
                          (RNG.uniform(0.035, 0.070), RNG.uniform(0.035, 0.070), h / 100.0),
                          RNG.choice(("herb", "grass_dark", "grass_light")),
                          yaw=RNG.uniform(-24.0, 24.0),
                          pitch=RNG.uniform(-5.0, 5.0), roll=RNG.uniform(-5.0, 5.0),
                          collision=False, cast_shadow=False)
                if stem_i == 0:
                    spawn_box(folder, f"{prefix}_ReedHead_{i}",
                              (px, py, base_z + h * 0.92),
                              (0.075, 0.075, 0.24), "rope",
                              mesh=cyl_mesh, collision=False, cast_shadow=False)
        stats["reeds"] += 1

    def spawn_grass(folder, prefix, x, y, count=5, spread=100.0, height=35.0,
                    lush=False):
        spawn_box(folder, f"{prefix}_Rosette", (x, y, 4.8),
                  (0.30, 0.26, 0.035), "grass_dark",
                  yaw=RNG.uniform(0.0, 360.0), mesh=sphere_mesh,
                  collision=False, cast_shadow=False)
        for i in range(count):
            ox = RNG.uniform(-spread, spread) * 0.5
            oy = RNG.uniform(-spread, spread) * 0.5
            px, py = x + ox, y + oy
            if blocked_ground(px, py, 12.0):
                continue
            blades = (6 if lush else 5) if i % 2 == 0 else 4
            for blade_i in range(blades):
                ang = RNG.uniform(0.0, 360.0)
                lean = RNG.uniform(3.0, 14.0)
                bx = px + math.cos(math.radians(ang)) * RNG.uniform(2.0, 10.0)
                by = py + math.sin(math.radians(ang)) * RNG.uniform(2.0, 10.0)
                h = height * RNG.uniform(0.55, 1.42 if lush else 1.30) + blade_i * 2.5
                spawn_box(folder, f"{prefix}_Grass_{i}_{blade_i}",
                          (bx, by, h * 0.5),
                          (RNG.uniform(0.022, 0.045), RNG.uniform(0.022, 0.045), h / 100.0),
                          RNG.choice(("grass", "grass_dark", "grass_light", "herb")),
                          yaw=ang, pitch=RNG.uniform(-lean, lean),
                          roll=RNG.uniform(-lean, lean), collision=False,
                          cast_shadow=False)
            if lush and i % 2 == 0:
                spawn_box(folder, f"{prefix}_Seed_{i}",
                          (px, py, height * 0.92),
                          (0.045, 0.045, 0.30), "grass_light",
                          mesh=cyl_mesh, collision=False, cast_shadow=False)

    def spawn_fern(folder, prefix, x, y, scale=1.0, spread=95.0):
        if blocked_ground(x, y, 18.0):
            return
        s = max(0.65, min(1.30, scale))
        for frond_i in range(7):
            ang = 360.0 * frond_i / 7.0 + RNG.uniform(-8.0, 8.0)
            rad = math.radians(ang)
            reach = RNG.uniform(0.55, 0.95) * spread * s
            base_x = x + math.cos(rad) * reach * 0.32
            base_y = y + math.sin(rad) * reach * 0.32
            tip_x = x + math.cos(rad) * reach
            tip_y = y + math.sin(rad) * reach
            spawn_box(folder, f"{prefix}_FrondStem_{frond_i}",
                      ((base_x + tip_x) * 0.5, (base_y + tip_y) * 0.5,
                       24.0 * s),
                      (reach / 100.0, 0.040 * s, 0.048 * s), "grass_dark",
                      yaw=ang, pitch=-18.0, collision=False, cast_shadow=False)
            for leaf_i, t in enumerate((0.48, 0.72, 0.94)):
                lx = base_x + (tip_x - base_x) * t
                ly = base_y + (tip_y - base_y) * t
                spawn_box(folder, f"{prefix}_FrondLeaf_{frond_i}_{leaf_i}",
                          (lx, ly, (34.0 - leaf_i * 5.0) * s),
                          (RNG.uniform(0.16, 0.24) * s, 0.055 * s,
                           RNG.uniform(0.055, 0.090) * s),
                          "grass" if leaf_i % 2 else "leaf_light",
                          yaw=ang + 90.0, pitch=-22.0, roll=RNG.uniform(-10.0, 10.0),
                          mesh=sphere_mesh, collision=False, cast_shadow=False)
        spawn_box(folder, f"{prefix}_Heart", (x, y, 8.0 * s),
                  (0.20 * s, 0.18 * s, 0.08 * s), "leaf_dark",
                  mesh=sphere_mesh, collision=False, cast_shadow=False)

    def spawn_shrub(folder, label, x, y, scale=1.0):
        if not clear_planting(x, y, 45.0) or near_npc(x, y, 160.0) or near_spawn(x, y, 260.0):
            return
        s = max(0.55, min(1.25, scale))
        for shrub_i, (ox, oy, oz, sr, mat) in enumerate((
            (0.0, 0.0, 24.0, 0.95, "leaf"),
            (-42.0, 18.0, 18.0, 0.72, "leaf_dark"),
            (38.0, -24.0, 20.0, 0.70, "leaf_light"),
            (10.0, 42.0, 16.0, 0.62, "herb"),
            (-18.0, -38.0, 14.0, 0.58, "leaf"),
            (54.0, 20.0, 12.0, 0.44, "leaf_dark"),
        )):
            spawn_box(folder, f"{label}_Leaf_{shrub_i}",
                      (x + ox * s, y + oy * s, oz * s),
                      (sr * s, sr * 0.88 * s, sr * 0.62 * s), mat,
                      mesh=sphere_mesh, collision=False, cast_shadow=(shrub_i == 0))
        for tip_i, ang in enumerate((25.0, 145.0, 265.0)):
            rad = math.radians(ang)
            spawn_box(folder, f"{label}_Tip_{tip_i}",
                      (x + math.cos(rad) * 78.0 * s, y + math.sin(rad) * 70.0 * s,
                       34.0 * s),
                      (0.20 * s, 0.18 * s, 0.15 * s), "leaf_light",
                      mesh=sphere_mesh, collision=False, cast_shadow=False)
        stats["shrubs"] += 1

    def spawn_barrel(folder, label, x, y, z=0.0, r=0.55, h=0.95):
        spawn_box(folder, f"{label}_Body", (x, y, z + h * 50.0),
                  (r, r, h), "timber", mesh=cyl_mesh)
        for ring_i, ring_z in enumerate((z + h * 30.0, z + h * 72.0)):
            spawn_box(folder, f"{label}_Ring_{ring_i}", (x, y, ring_z),
                      (r * 1.05, r * 1.05, 0.06), "iron", mesh=cyl_mesh,
                      collision=False)

    def spawn_crate(folder, label, x, y, z=0.0, sx=1.0, sy=1.0, sz=0.9,
                    yaw=0.0, mat_key="timber"):
        spawn_box(folder, f"{label}_Box", (x, y, z + sz * 50.0), (sx, sy, sz),
                  mat_key, yaw=yaw)
        yaw_rad = math.radians(yaw)
        for edge_i, (ox, oy, tx, ty) in enumerate((
            (-sx * 50.0, 0.0, 0.06, sy + 0.04),
            (sx * 50.0, 0.0, 0.06, sy + 0.04),
            (0.0, -sy * 50.0, sx + 0.04, 0.06),
            (0.0, sy * 50.0, sx + 0.04, 0.06),
        )):
            rx = ox * math.cos(yaw_rad) - oy * math.sin(yaw_rad)
            ry = ox * math.sin(yaw_rad) + oy * math.cos(yaw_rad)
            spawn_box(folder, f"{label}_Trim_{edge_i}",
                      (x + rx, y + ry, z + sz * 50.0),
                      (tx, ty, sz + 0.06), "timber_dark", yaw=yaw,
                      collision=False)

    def spawn_street_lamp(folder, label, x, y, z=0.0, yaw=0.0, warm_light=False):
        """Deal street-lamp prop (timber post, arm, hanging lantern cage).

        The split mesh pivot is the centre of the post foot, so (x, y) is the
        ground spot and yaw swings the arm: 0 -> +Y, -90 -> +X, 90 -> -X,
        180 -> -Y.  ``warm_light`` adds the point light the old whitebox
        lantern carried, placed on the hanging lantern head.
        """
        scale = DEAL_STREET_LAMP_SCALE
        spawn_deal(folder, label, "SM_PROP_StreetLamp", (x, y, z), yaw=yaw, scale=scale)
        if warm_light:
            rad = math.radians(yaw)
            ox, oy, oz = DEAL_STREET_LAMP_LANTERN_CM
            lx = x + scale * (ox * math.cos(rad) - oy * math.sin(rad))
            ly = y + scale * (ox * math.sin(rad) + oy * math.cos(rad))
            lz = z + scale * oz
            pl = unreal.EditorLevelLibrary.spawn_actor_from_class(
                unreal.PointLight, unreal.Vector(lx, ly, lz), rot())
            if pl:
                pl.set_actor_label(f"Light_{label}")
                pl.set_folder_path("0_Lighting")
                plc = pl.point_light_component
                if plc:
                    plc.set_intensity(5.0)
                    plc.set_light_color(unreal.LinearColor(1.0, 0.62, 0.28, 1.0))
                    plc.set_attenuation_radius(520.0)

    def spawn_table_visual(folder, label, x, y, z, yaw):
        """Build a readable table/counter around an invisible interaction volume."""
        cy = math.radians(yaw)

        def local(ox, oy):
            return (x + math.cos(cy) * ox - math.sin(cy) * oy,
                    y + math.sin(cy) * ox + math.cos(cy) * oy)

        spawn_box(folder, f"{label}_Top", (x, y, z + 92.0),
                  (2.0, 0.82, 0.10), "wood_pale", yaw=yaw)
        for i, (ox, oy) in enumerate((
            (-78.0, -30.0), (78.0, -30.0), (-78.0, 30.0), (78.0, 30.0)
        )):
            lx, ly = local(ox, oy)
            spawn_box(folder, f"{label}_Leg_{i}", (lx, ly, z + 45.0),
                      (0.10, 0.10, 0.86), "timber_dark", yaw=yaw,
                      collision=False)
        px, py = local(0.0, 36.0)
        spawn_box(folder, f"{label}_Panel", (px, py, z + 48.0),
                  (1.85, 0.06, 0.82), "timber", yaw=yaw, collision=False)
        spawn_box(folder, f"{label}_Shelf", (x, y, z + 42.0),
                  (1.55, 0.48, 0.05), "timber", yaw=yaw, collision=False)
        for i, (ox, oy, h, mat) in enumerate((
            (-50.0, 15.0, 0.24, "iron"),
            (10.0, -12.0, 0.18, "canvas"),
            (55.0, 18.0, 0.28, "herb"),
        )):
            lx, ly = local(ox, oy)
            spawn_box(folder, f"{label}_Prop_{i}", (lx, ly, z + 112.0),
                      (0.10, 0.10, h), mat, yaw=yaw,
                      collision=False, cast_shadow=False)

    def spawn_boat(folder, label, x, y, z=-112.0, yaw=0.0):
        spawn_box(folder, f"{label}_Hull", (x, y, z + 16.0),
                  (2.6, 0.92, 0.28), "timber_dark", yaw=yaw)
        for side in (-1.0, 1.0):
            spawn_box(folder, f"{label}_Side{int(side)}", (x, y + side * 42.0, z + 32.0),
                      (2.35, 0.10, 0.36), "timber", yaw=yaw)
        spawn_box(folder, f"{label}_Bow", (x + 132.0, y, z + 26.0),
                  (0.75, 0.95, 0.24), "timber", yaw=yaw + 45.0)
        spawn_box(folder, f"{label}_SeatA", (x - 55.0, y, z + 38.0),
                  (0.20, 0.86, 0.08), "wood_pale", yaw=yaw, collision=False)
        spawn_box(folder, f"{label}_SeatB", (x + 45.0, y, z + 38.0),
                  (0.20, 0.86, 0.08), "wood_pale", yaw=yaw, collision=False)
        spawn_box(folder, f"{label}_Oar", (x, y + 85.0, z + 38.0),
                  (2.0, 0.06, 0.06), "wood_pale", yaw=yaw + 18.0, collision=False)

    # =========================================================================
    # 1. Terrain plateaus, river channel and far banks
    # =========================================================================
    floor_tags = ["BlackRiverFloor", "ContentFloor"]

    spawn_box("1_Architecture", "Terrain_TradePlateau", (-475.0, 0.0, -150.0),
              (68.5, 56.0, 3.0), "dirt", tags=floor_tags)

    spawn_box("1_Architecture", "Riverbed_North", (0.0, 3175.0, -270.0),
              (78.0, 7.5, 0.6), "mud_wet", tags=["BlackRiverRiverbed"])
    spawn_box("1_Architecture", "Riverbed_East", (3325.0, 0.0, -270.0),
              (7.5, 56.0, 0.6), "mud_wet", tags=["BlackRiverRiverbed"])
    spawn_box("1_Architecture", "Riverbed_South", (-100.0, -3225.0, -270.0),
              (76.0, 8.5, 0.6), "mud_wet", tags=["BlackRiverRiverbed"])
    spawn_box("1_Architecture", "Riverbed_West", (-4275.0, 0.0, -270.0),
              (7.5, 68.0, 0.6), "mud_wet", tags=["BlackRiverRiverbed"])

    spawn_box("1_Architecture", "FarBank_North", (0.0, 4125.0, -150.0),
              (120.0, 12.0, 3.0), "grass_dark", tags=floor_tags)
    spawn_box("1_Architecture", "FarBank_East", (4400.0, -50.0, -150.0),
              (14.0, 110.0, 3.0), "grass_dark", tags=floor_tags)
    spawn_box("1_Architecture", "FarBank_South", (-100.0, -4175.0, -150.0),
              (120.0, 11.0, 3.0), "grass_dark", tags=floor_tags)
    spawn_box("1_Architecture", "FarBank_West", (-5250.0, 0.0, -150.0),
              (14.0, 120.0, 3.0), "grass_dark", tags=floor_tags)
    # Distant rolling horizon skirts + continuous outer water plane (eliminates blue void cutoff & sharp cyan edges)
    spawn_box("1_Architecture", "Water_Horizon", (-200.0, 0.0, -125.0),
              (340.0, 340.0, 0.04), "water", collision=False, cast_shadow=False)
    for skirt_label, sloc, sscale in (
        ("FarSkirt_North", (0.0, 7400.0, -152.0), (260.0, 56.0, 3.0)),
        ("FarSkirt_South", (0.0, -7600.0, -152.0), (260.0, 58.0, 3.0)),
        ("FarSkirt_East", (7600.0, 0.0, -152.0), (54.0, 240.0, 3.0)),
        ("FarSkirt_West", (-8200.0, 0.0, -152.0), (56.0, 240.0, 3.0)),
    ):
        spawn_box("1_Architecture", skirt_label, sloc, sscale, "grass_dark",
                  collision=False, cast_shadow=False)

    spawn_box("1_Architecture", "Water_North", (0.0, 3175.0, -122.0),
              (84.0, 9.0, 0.04), "water", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "Water_East", (3325.0, 0.0, -122.0),
              (9.0, 68.0, 0.04), "water", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "Water_South", (-100.0, -3225.0, -122.0),
              (84.0, 9.5, 0.04), "water", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "Water_West", (-4275.0, 0.0, -122.0),
              (9.5, 76.0, 0.04), "water", collision=False, cast_shadow=False)

    spawn_box("1_Architecture", "WaterShallow_NorthNear", (0.0, 2910.0, -118.0),
              (78.0, 2.2, 0.03), "water_shallow", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "WaterShallow_EastNear", (3060.0, 0.0, -118.0),
              (2.2, 56.0, 0.03), "water_shallow", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "WaterShallow_SouthNear", (-100.0, -2910.0, -118.0),
              (76.0, 2.2, 0.03), "water_shallow", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "WaterShallow_NorthFar", (0.0, 3460.0, -118.0),
              (78.0, 1.8, 0.03), "water_shallow", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "WaterShallow_EastFar", (3600.0, 0.0, -118.0),
              (1.8, 56.0, 0.03), "water_shallow", collision=False, cast_shadow=False)
    spawn_box("1_Architecture", "WaterShallow_SouthFar", (-100.0, -3560.0, -118.0),
              (76.0, 1.8, 0.03), "water_shallow", collision=False, cast_shadow=False)

    for i in range(18):
        wx = RNG.uniform(-3600.0, 3600.0)
        wy = RNG.uniform(2880.0, 3420.0)
        wl = RNG.uniform(110.0, 380.0)
        spawn_box("11_RiverDetail", f"Ripple_North_{i}", (wx, wy, -114.0),
                  (wl / 100.0, RNG.uniform(0.035, 0.07), 0.02),
                  "water_foam", yaw=RNG.uniform(-8.0, 8.0),
                  collision=False, cast_shadow=False)
    for i in range(16):
        wx = RNG.uniform(3050.0, 3550.0)
        wy = RNG.uniform(-2650.0, 2650.0)
        wl = RNG.uniform(110.0, 360.0)
        spawn_box("11_RiverDetail", f"Ripple_East_{i}", (wx, wy, -114.0),
                  (RNG.uniform(0.035, 0.07), wl / 100.0, 0.02),
                  "water_foam", yaw=RNG.uniform(-8.0, 8.0),
                  collision=False, cast_shadow=False)
    for i in range(18):
        wx = RNG.uniform(-3600.0, 3500.0)
        wy = RNG.uniform(-3530.0, -2960.0)
        wl = RNG.uniform(120.0, 420.0)
        spawn_box("11_RiverDetail", f"Ripple_South_{i}", (wx, wy, -114.0),
                  (wl / 100.0, RNG.uniform(0.035, 0.07), 0.02),
                  "water_foam", yaw=RNG.uniform(-8.0, 8.0),
                  collision=False, cast_shadow=False)

    # Stepped natural banks: visible terraces from the plateau down to the water.
    def bank_steps_x(x0, x1, prefix, south_side=False):
        width = x1 - x0
        cx = (x0 + x1) * 0.5
        y_values = (-2860.0, -2980.0, -3100.0) if south_side else (2860.0, 2980.0, 3100.0)
        for i, (y_center, top_z, thickness) in enumerate((
            (y_values[0], -28.0, 2.72),
            (y_values[1], -86.0, 2.14),
            (y_values[2], -144.0, 1.56),
        )):
            spawn_box("1_Architecture", f"{prefix}_Step_{i}",
                      (cx, y_center, top_z - thickness * 50.0),
                      (width / 100.0, 1.20, thickness),
                      "mud_wet" if i < 2 else "dirt_dark", collision=True)

    def bank_steps_y(y0, y1, prefix):
        depth = y1 - y0
        cy = (y0 + y1) * 0.5
        for i, (x_center, top_z, thickness) in enumerate((
            (3010.0, -28.0, 2.72),
            (3130.0, -86.0, 2.14),
            (3250.0, -144.0, 1.56),
        )):
            spawn_box("1_Architecture", f"{prefix}_Step_{i}",
                      (x_center, cy, top_z - thickness * 50.0),
                      (1.20, depth / 100.0, thickness),
                      "mud_wet" if i < 2 else "dirt_dark", collision=True)

    bank_steps_x(-3900.0, -900.0, "BankNorth_West")
    bank_steps_x(900.0, 2950.0, "BankNorth_East")
    bank_steps_x(-3900.0, -800.0, "BankSouth_West", south_side=True)
    bank_steps_x(1700.0, 3700.0, "BankSouth_East", south_side=True)
    bank_steps_y(-2800.0, -600.0, "BankEast_South")
    bank_steps_y(600.0, 2800.0, "BankEast_North")

    def quay_wall_x(x0, x1, y, label, gap_ranges=None):
        gap_ranges = gap_ranges or []
        segments = [(x0, x1)]
        for g0, g1 in gap_ranges:
            next_segments = []
            for a, b in segments:
                if g1 <= a or g0 >= b:
                    next_segments.append((a, b))
                else:
                    if g0 > a:
                        next_segments.append((a, g0))
                    if g1 < b:
                        next_segments.append((g1, b))
            segments = next_segments
        for i, (a, b) in enumerate(segments):
            if b - a < 10.0:
                continue
            cx = (a + b) * 0.5
            spawn_box("1_Architecture", f"{label}_Wall_{i}", (cx, y, -120.0),
                      ((b - a) / 100.0, 0.65, 2.4), "stone")
            spawn_box("1_Architecture", f"{label}_Cap_{i}", (cx, y, 6.0),
                      ((b - a) / 100.0, 0.85, 0.14), "stone_light", collision=False)
            for k in range(int((b - a) / 320.0) + 1):
                bx = a + 120.0 + k * 320.0
                if bx < b - 40.0:
                    spawn_box("1_Architecture", f"{label}_Bollard_{i}_{k}",
                              (bx, y - 18.0, 42.0), (0.14, 0.14, 0.80),
                              "timber_dark", mesh=cyl_mesh)

    def quay_wall_y(y0, y1, x, label, gap_ranges=None):
        gap_ranges = gap_ranges or []
        segments = [(y0, y1)]
        for g0, g1 in gap_ranges:
            next_segments = []
            for a, b in segments:
                if g1 <= a or g0 >= b:
                    next_segments.append((a, b))
                else:
                    if g0 > a:
                        next_segments.append((a, g0))
                    if g1 < b:
                        next_segments.append((g1, b))
            segments = next_segments
        for i, (a, b) in enumerate(segments):
            if b - a < 10.0:
                continue
            cy = (a + b) * 0.5
            spawn_box("1_Architecture", f"{label}_Wall_{i}", (x, cy, -120.0),
                      (0.65, (b - a) / 100.0, 2.4), "stone")
            spawn_box("1_Architecture", f"{label}_Cap_{i}", (x, cy, 6.0),
                      (0.85, (b - a) / 100.0, 0.14), "stone_light", collision=False)
            for k in range(int((b - a) / 320.0) + 1):
                by = a + 120.0 + k * 320.0
                if by < b - 40.0:
                    spawn_box("1_Architecture", f"{label}_Bollard_{i}_{k}",
                              (x - 18.0, by, 42.0), (0.14, 0.14, 0.80),
                              "timber_dark", mesh=cyl_mesh)

    quay_wall_x(-900.0, 900.0, 2800.0, "QuayNorth", gap_ranges=[(-300.0, 300.0)])
    quay_wall_x(-800.0, 1700.0, -2800.0, "QuaySouth", gap_ranges=[(300.0, 900.0)])
    quay_wall_y(-600.0, 600.0, 2950.0, "QuayEast", gap_ranges=[(-120.0, 120.0)])

    spawn_fence_line("1_Architecture", "RailNorth_West", -3800.0, 2820.0, -930.0, 2820.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailNorth_East", 930.0, 2820.0, 2920.0, 2820.0,
                     height=105.0, spacing=260.0)
    # East bank safety return stair/ramp near y=-1400 so nobody is ever stranded on the low east embankment (R6-P0-01)
    for ri, (rx, top_z) in enumerate(((2945.0, -14.0), (3010.0, -42.0), (3075.0, -72.0))):
        spawn_box("1_Architecture", f"EastSouthEmbankment_Step_{ri}",
                  (rx, -1400.0, top_z - 25.0), (0.68, 2.6, 0.50), "stone")
    spawn_fence_line("1_Architecture", "RailEast_South", 2970.0, -2780.0, 2970.0, -1530.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailEast_SouthB", 2970.0, -1270.0, 2970.0, -620.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailEast_North", 2970.0, 620.0, 2970.0, 2780.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailSouth_West", -3800.0, -2820.0, -830.0, -2820.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailSouth_Mid", -770.0, -2820.0, 280.0, -2820.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailSouth_East", 920.0, -2820.0, 1680.0, -2820.0,
                     height=105.0, spacing=260.0)
    spawn_fence_line("1_Architecture", "RailSouth_FarEast", 1720.0, -2820.0, 3680.0, -2820.0,
                     height=105.0, spacing=260.0)

    # East water gate: a readable stair descent and low-water landing through
    # the quay opening, so the river reads as a navigable level rather than a
    # painted strip below a single flat plane.
    for i, (sx, top_z) in enumerate(((2960.0, -16.0), (3025.0, -44.0),
                                      (3090.0, -72.0), (3155.0, -100.0))):
        spawn_box("1_Architecture", f"EastWaterGate_Stair_{i}",
                  (sx, 0.0, top_z - 25.0), (0.65, 3.3, 0.50),
                  "stone" if i < 2 else "stone_dark")
    spawn_box("1_Architecture", "EastWaterGate_Landing", (3240.0, 0.0, -108.0),
              (2.2, 4.4, 0.16), "timber")
    for i, py in enumerate((-185.0, -80.0, 80.0, 185.0)):
        for side, px in (("N", 3160.0), ("S", 3320.0)):
            spawn_box("1_Architecture", f"EastWaterGate_Pile_{side}_{i}",
                      (px, py, -142.0), (0.16, 0.16, 1.10),
                      "timber_dark", mesh=cyl_mesh)
    for side, py in (("N", -210.0), ("S", 210.0)):
        spawn_box("1_Architecture", f"EastWaterGate_Rail_{side}", (3240.0, py, 0.0),
                  (2.15, 0.08, 0.10), "timber_dark", collision=False)
        for i, px in enumerate((3160.0, 3240.0, 3320.0)):
            spawn_box("1_Architecture", f"EastWaterGate_RailPost_{side}_{i}",
                      (px, py, -45.0), (0.10, 0.10, 0.90),
                      "timber_dark", mesh=cyl_mesh)
    # Deal water-gate watchtowers (stone foot + timber turret + pennant).  The
    # model is 1.03 m tall at scale 1 and its roof plate sits at ~70 % height, so
    # the timber lintel is lowered from Z=338 to Z=235 to rest on the two roofs.
    for side, py in (("N", -270.0), ("S", 270.0)):
        spawn_deal("1_Architecture", f"EastWaterGate_Tower_{side}_Deal",
                   "SM_KIT_Dock_WaterGateTower", (2905.0, py, 0.0),
                   yaw=0.0, scale=3.3)
    spawn_box("1_Architecture", "EastWaterGate_Lintel", (2935.0, 0.0, 235.0),
              (0.42, 6.4, 0.36), "timber_dark")
    spawn_box("1_Architecture", "EastWaterGate_Banner", (2935.0, 0.0, 190.0),
              (0.06, 1.65, 0.55), "cloth_blue", collision=False,
              cast_shadow=False)
    spawn_boat("11_RiverDetail", "Boat_EastFerry", 3410.0, 0.0, -112.0, yaw=90.0)

    # =========================================================================
    # 2. Roads, plazas and zone surfaces
    # =========================================================================
    spawn_box("1_Architecture", "Road_NS", (0.0, -50.0, 1.6),
              (3.4, 52.0, 0.03), "road", collision=False)
    spawn_box("1_Architecture", "Road_EW_West", (-1520.0, 300.0, 1.6),
              (25.0, 3.4, 0.03), "road", collision=False)
    spawn_box("1_Architecture", "Road_EW_East", (1570.0, 300.0, 1.6),
              (27.8, 3.4, 0.03), "road", collision=False)
    spawn_box("1_Architecture", "Road_ToDock", (600.0, -1005.0, 1.8),
              (3.1, 15.0, 0.035), "road", collision=False)
    spawn_box("1_Architecture", "Road_RiverWalk", (1750.0, -900.0, 1.7),
              (3.0, 3.0, 0.03), "road", collision=False)

    for side in (-1.0, 1.0):
        spawn_box("1_Architecture", f"Road_NS_Edge_{int(side)}",
                  (side * 178.0, -50.0, 4.0), (0.08, 52.0, 0.06), "stone_light",
                  collision=False)
        spawn_box("1_Architecture", f"Road_EW_West_Edge_{int(side)}",
                  (-1520.0, 300.0 + side * 178.0, 4.0), (25.0, 0.08, 0.06),
                  "stone_light", collision=False)
        spawn_box("1_Architecture", f"Road_EW_East_Edge_{int(side)}",
                  (1570.0, 300.0 + side * 178.0, 4.0), (27.8, 0.08, 0.06),
                  "stone_light", collision=False)

    spawn_box("1_Architecture", "Plaza_Checkpoint", (0.0, 2200.0, 3.0),
              (13.0, 8.0, 0.06), "cobble", collision=False)
    spawn_box("1_Architecture", "Plaza_CampYard", (2100.0, 300.0, 2.8),
              (13.0, 12.0, 0.055), "dirt_dark", collision=False)
    spawn_box("1_Architecture", "Plaza_HerbalistYard", (-2100.0, 300.0, 2.8),
              (10.5, 10.5, 0.055), "dirt", collision=False)
    spawn_box("1_Architecture", "Plaza_Market", (0.0, 0.0, 3.4),
              (13.0, 11.0, 0.06), "cobble", collision=False)
    spawn_box("1_Architecture", "Plaza_Dock", (750.0, -2180.0, 2.8),
              (13.0, 8.5, 0.055), "dirt_dark", collision=False)
    spawn_box("1_Architecture", "Spawn_Apron", (40.0, -1050.0, 3.2),
              (4.2, 2.8, 0.05), "cobble", collision=False)
    for i, (px, py) in enumerate(((-190.0, -1080.0), (270.0, -1080.0))):
        spawn_box("1_Architecture", f"Spawn_Waystone_{i}", (px, py, 55.0),
                  (0.30, 0.30, 1.10), "stone")
    spawn_street_lamp("1_Architecture", "Spawn_Lantern_W", -240.0, -1090.0, 0.0, -90.0, True)
    spawn_street_lamp("1_Architecture", "Spawn_Lantern_E", 320.0, -1090.0, 0.0, 90.0, True)

    # =========================================================================
    # 3. North: lord's checkpoint, wall, gatehouse and bridge
    # =========================================================================
    for side, x0, x1 in (("W", -980.0, -330.0), ("E", 330.0, 980.0)):
        length = x1 - x0
        cx = (x0 + x1) * 0.5
        spawn_box("5_Props_Checkpoint", f"Checkpoint_Wall_{side}", (cx, 2680.0, 175.0),
                  (length / 100.0, 0.75, 3.5), "stone")
        spawn_box("5_Props_Checkpoint", f"Checkpoint_Plinth_{side}", (cx, 2680.0, 18.0),
                  (length / 100.0 + 0.15, 0.95, 0.36), "stone_light")
        n = int(length / 130.0) + 1
        for i in range(n):
            bx = x0 + 60.0 + i * 130.0
            if bx < x1 - 30.0:
                spawn_box("5_Props_Checkpoint", f"Checkpoint_Crenel_{side}_{i}",
                          (bx, 2680.0, 382.0), (0.70, 0.95, 0.64), "stone")
        spawn_box("5_Props_Checkpoint", f"Checkpoint_Hoarding_{side}",
                  (cx, 2605.0, 330.0), (length / 100.0, 1.0, 0.10), "timber",
                  collision=False)
        spawn_box("5_Props_Checkpoint", f"Checkpoint_HoardingRail_{side}",
                  (cx, 2558.0, 380.0), (length / 100.0, 0.08, 0.10), "timber_dark",
                  collision=False)
        brace_n = max(2, int(length / 220.0))
        for bi in range(brace_n):
            bx = x0 + 90.0 + bi * ((length - 180.0) / max(1, brace_n - 1))
            spawn_box("5_Props_Checkpoint", f"Checkpoint_HoardingBrace_{side}_{bi}",
                      (bx, 2602.0, 285.0), (0.12, 0.12, 1.08), "timber_dark",
                      pitch=42.0, collision=False, cast_shadow=False)

    for side, x0, x1 in (("W", -2450.0, -980.0), ("E", 980.0, 2450.0)):
        mid = (x0 + x1) * 0.5
        spawn_fence_line("5_Props_Checkpoint", f"Palisade_{side}_A", x0, 2680.0, mid, 2680.0,
                         height=240.0, spacing=125.0, mat_post="timber_dark", mat_rail="timber")
        spawn_fence_line("5_Props_Checkpoint", f"Palisade_{side}_B", mid, 2680.0, x1, 2680.0,
                         height=240.0, spacing=125.0, mat_post="timber_dark", mat_rail="timber")

    for side, tx in (("L", -330.0), ("R", 330.0)):
        spawn_box("5_Props_Checkpoint", f"GateTower_{side}_Base", (tx, 2740.0, 260.0),
                  (2.1, 2.1, 5.2), "stone")
        spawn_box("5_Props_Checkpoint", f"GateTower_{side}_Plinth", (tx, 2740.0, 24.0),
                  (2.45, 2.45, 0.48), "stone_light")
        spawn_box("5_Props_Checkpoint", f"GateTower_{side}_Battlement", (tx, 2740.0, 535.0),
                  (2.35, 2.35, 0.42), "stone_dark")
        for i, (ox, oy) in enumerate(((-86.0, -86.0), (86.0, -86.0), (-86.0, 86.0), (86.0, 86.0))):
            spawn_box("5_Props_Checkpoint", f"GateTower_{side}_Crenel_{i}",
                      (tx + ox, 2740.0 + oy, 570.0), (0.62, 0.62, 0.62), "stone")
        spawn_box("5_Props_Checkpoint", f"GateTower_{side}_Slit", (tx, 2630.0, 330.0),
                  (0.18, 0.05, 1.10), "stone_dark", collision=False)
        for band_i, band_z in enumerate((95.0, 205.0, 315.0, 425.0)):
            spawn_box("5_Props_Checkpoint", f"GateTower_{side}_Band_{band_i}",
                      (tx, 2740.0, band_z), (2.18, 2.18, 0.12),
                      "stone_light", collision=False, cast_shadow=False)

    for i, bx in enumerate((-905.0, -650.0, 650.0, 905.0)):
        spawn_box("5_Props_Checkpoint", f"Checkpoint_Buttress_{i}",
                  (bx, 2615.0, 135.0), (0.38, 0.72, 2.70),
                  "stone_light")

    spawn_box("5_Props_Checkpoint", "Gate_Gallery", (0.0, 2740.0, 420.0),
              (6.4, 1.1, 0.22), "timber")
    spawn_box("5_Props_Checkpoint", "Gate_GalleryRail", (0.0, 2635.0, 470.0),
              (6.4, 0.08, 0.10), "timber_dark", collision=False)
    spawn_roof("5_Props_Checkpoint", "Gate_Roof", 0.0, 2740.0, 440.0, 620.0, 260.0, 105.0,
               "thatch", thickness=12.0)
    spawn_box("5_Props_Checkpoint", "Gate_RoofCeiling", (0.0, 2740.0, 437.0),
              (6.0, 2.4, 0.06), "wood_pale", collision=False, cast_shadow=False)
    spawn_box("5_Props_Checkpoint", "Gate_RoofChimney", (-230.0, 2780.0, 520.0),
              (0.46, 0.46, 1.2), "stone_dark")

    spawn_box("5_Props_Checkpoint", "Bridge_Deck", (0.0, 3205.0, 4.0),
              (4.4, 8.4, 0.16), "timber")
    for i in range(11):
        by = 2810.0 + i * 76.0
        spawn_box("5_Props_Checkpoint", f"Bridge_Plank_{i}", (0.0, by, 13.0),
                  (4.2, 0.66, 0.04), "wood_pale" if i % 2 else "timber",
                  collision=False)
    for side, px in (("L", -205.0), ("R", 205.0)):
        for j, py in enumerate((2860.0, 3060.0, 3260.0, 3460.0)):
            spawn_box("5_Props_Checkpoint", f"Bridge_RailPost_{side}_{j}", (px, py, 65.0),
                      (0.14, 0.14, 1.20), "timber_dark", mesh=cyl_mesh)
        spawn_box("5_Props_Checkpoint", f"Bridge_RailBeam_{side}", (px, 3160.0, 105.0),
                  (0.10, 7.6, 0.10), "timber")
        spawn_box("5_Props_Checkpoint", f"Bridge_RailBeamLow_{side}", (px, 3160.0, 55.0),
                  (0.08, 7.6, 0.08), "timber", collision=False)
    for i, py in enumerate((3010.0, 3380.0)):
        for px in (-150.0, 150.0):
            spawn_box("5_Props_Checkpoint", f"Bridge_Pier_{i}_{int(px)}", (px, py, -118.0),
                      (0.52, 0.52, 2.36), "stone")
        spawn_box("5_Props_Checkpoint", f"Bridge_PierCap_{i}", (0.0, py, 8.0),
                  (3.6, 0.72, 0.20), "stone_light")
    for i, py in enumerate((3010.0, 3380.0)):
        for px in (-150.0, 150.0):
            spawn_box("11_RiverDetail", f"Bridge_Foam_{i}_{int(px)}", (px, py, -113.0),
                      (1.2, 1.1, 0.02), "water_foam", mesh=cyl_mesh,
                      collision=False, cast_shadow=False)

    # Deal river-bridge stone arch surround framing Gate_RiverBridge at (0, 2750, 0) (visual-only, pawn blocking stays on GateDoorMesh).
    spawn_deal("5_Props_Checkpoint", "Bridge_RiverGateArch_Deal", "SM_Gate_RiverBridge",
               (0.0, 2750.0, 0.0), yaw=90.0, scale=4.2, collision=False)

    spawn_box("5_Props_Checkpoint", "GuardHouse_Floor", (-930.0, 2320.0, 6.0),
              (6.0, 4.8, 0.12), "stone_light", collision=False)
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_S", (-930.0, 2080.0, 145.0),
              (6.0, 0.35, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_N", (-930.0, 2560.0, 145.0),
              (6.0, 0.35, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_W", (-1230.0, 2320.0, 145.0),
              (0.35, 4.8, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_E_A", (-630.0, 2185.0, 145.0),
              (0.35, 2.1, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_E_B", (-630.0, 2455.0, 145.0),
              (0.35, 2.1, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_DoorLintel", (-630.0, 2320.0, 255.0),
              (0.40, 1.30, 0.70), "timber_dark")
    spawn_roof("5_Props_Checkpoint", "GuardHouse_Roof", -930.0, 2320.0, 290.0, 640.0, 520.0, 115.0,
               "thatch", thickness=12.0)
    spawn_box("5_Props_Checkpoint", "GuardHouse_Chimney", (-1120.0, 2480.0, 360.0),
              (0.42, 0.42, 1.40), "stone_dark")
    # Street lamp beside the guard-house east door: the 58 cm base plinth spans
    # x -598.8..-541.2 / y 2208.6..2265.3, 14 cm off the wall face (x -612.5)
    # and 31 cm east of the floor slab; arm reaches south (yaw 180) so the
    # lantern (y 2128..2171, z 211..314) hangs beside the corner instead of in
    # front of the doorway (y 2290..2350) or the door lintel (x -650..-610).
    spawn_street_lamp("5_Props_Checkpoint", "Checkpoint_GuardLantern", -570.0, 2240.0, 0.0, 180.0, True)

    for i, (px, py) in enumerate(((100.0, 1840.0), (460.0, 1840.0),
                                   (100.0, 2210.0), (460.0, 2210.0))):
        spawn_box("5_Props_Checkpoint", f"TaxPavilion_Post_{i}", (px, py, 140.0),
                  (0.16, 0.16, 2.8), "timber")
    spawn_roof("5_Props_Checkpoint", "TaxPavilion_Roof", 280.0, 2025.0, 285.0,
               420.0, 420.0, 72.0, "thatch", thickness=10.0)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_Ceiling", (280.0, 2025.0, 281.0),
              (4.08, 4.08, 0.05), "wood_pale", collision=False,
              cast_shadow=False)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_BackScreen", (280.0, 2210.0, 140.0),
              (3.8, 0.12, 2.6), "plaster", collision=True)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_SideScreen_W", (100.0, 2025.0, 57.5),
              (0.12, 3.7, 1.15), "plaster", collision=True)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_SideScreen_E", (460.0, 2025.0, 57.5),
              (0.12, 3.7, 1.15), "plaster", collision=True)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_Notice", (455.0, 2025.0, 180.0),
              (0.06, 1.0, 0.9), "canvas", collision=False)
    tax_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.PointLight, unreal.Vector(280.0, 2000.0, 215.0), rot())
    if tax_light:
        tax_light.set_actor_label("Light_TaxPavilion_Interior")
        tax_light.set_folder_path("0_Lighting")
        if tax_light.point_light_component:
            tax_light.point_light_component.set_intensity(4.5)
            tax_light.point_light_component.set_light_color(unreal.LinearColor(1.0, 0.78, 0.45, 1.0))
            tax_light.point_light_component.set_attenuation_radius(420.0)

    # Deal camp watch platform (ladder on its -X face, matching the old ladder side).
    # Kept clear of the east checkpoint wall-walk ("Checkpoint_Hoarding_E" plank
    # at y>=2460, rail at y>=2456) by standing 40 cm further south than the old tower.
    spawn_deal("5_Props_Checkpoint", "Watchtower_Deal", "SM_KIT_Camp_WatchPlatform",
               (850.0, 2290.0, 0.0), yaw=0.0, scale=5.4)

    # Deal iron brazier warms the checkpoint forecourt east of the tax pavilion
    # and 1.5 m south of the watch platform base: footprint x 508..642,
    # y 1848..1982 (clears the pavilion roof eave x <= 503 and the tower
    # y >= 2132).
    spawn_deal("5_Props_Checkpoint", "Checkpoint_Brazier_Deal", "SM_Prop_CampBrazier",
               (575.0, 1915.0, 0.0), yaw=0.0, scale=1.9)

    # Deal guard-house interior: weapon rack + lord's longsword & kite shield.
    spawn_deal("5_Props_Checkpoint", "GuardHouse_WeaponRack_Deal", "SM_INT_Guard_WeaponRack",
               (-1137.0, 2210.0, 0.0), yaw=90.0, scale=2.0)
    spawn_deal("5_Props_Checkpoint", "GuardHouse_GuardArms_Deal", "SM_WPN_GuardLongsword+LordKiteShield",
               (-1197.0, 2400.0, 0.0), yaw=90.0, scale=1.7)

    spawn_crate("5_Props_Checkpoint", "Checkpoint_Crate_A", -520.0, 2450.0, 0.0, 1.2, 1.1, 0.95, 18.0)
    spawn_crate("5_Props_Checkpoint", "Checkpoint_Crate_B", -400.0, 2380.0, 0.0, 0.85, 0.85, 0.7, -12.0)
    spawn_barrel("5_Props_Checkpoint", "Checkpoint_Barrel_A", -1080.0, 2430.0)
    spawn_barrel("5_Props_Checkpoint", "Checkpoint_Barrel_B", -1150.0, 2350.0, r=0.48, h=0.82)
    # Gate lamps stand on the plaza in front of the flanking gate towers, arms
    # toward the gateway opening so the lanterns hang under the gate roof
    # (eave z 432).  y 2584 keeps the 58 cm base plinths (y 2555.2..2612.8)
    # 4.7 cm clear of the tower plinths (y >= 2617.5); the lanterns
    # (y 2562..2601.6) clear the tower slits (y >= 2627.5) by 25 cm.
    spawn_street_lamp("5_Props_Checkpoint", "Checkpoint_GateLantern_L", -380.0, 2584.0, 0.0, -90.0, False)
    spawn_street_lamp("5_Props_Checkpoint", "Checkpoint_GateLantern_R", 380.0, 2584.0, 0.0, 90.0, False)

    for i, bx in enumerate((-760.0, 760.0)):
        spawn_box("5_Props_Checkpoint", f"BannerPole_{i}", (bx, 2490.0, 230.0),
                  (0.10, 0.10, 4.6), "timber_dark", mesh=cyl_mesh)
        spawn_box("5_Props_Checkpoint", f"BannerCloth_{i}", (bx + 42.0, 2490.0, 380.0),
                  (0.92, 0.04, 1.6), "cloth_blue", collision=False, cast_shadow=False)
        spawn_box("5_Props_Checkpoint", f"BannerTrim_{i}", (bx + 42.0, 2487.0, 299.0),
                  (0.98, 0.05, 0.10), "cloth_amber", collision=False, cast_shadow=False)

    # =========================================================================
    # 4. East: caravan camp
    # =========================================================================
    spawn_fence_line("6_Props_Camp", "CampFence_West_S", 1450.0, -300.0, 1450.0, 190.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_West_N", 1450.0, 410.0, 1450.0, 1000.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_North", 1450.0, 1000.0, 2750.0, 1000.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_East", 2750.0, -300.0, 2750.0, 1000.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_South_W", 1450.0, -300.0, 1980.0, -300.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_South_E", 2220.0, -300.0, 2750.0, -300.0,
                     height=235.0, spacing=120.0)

    spawn_box("6_Props_Camp", "CampGate_Post_S", (1420.0, 185.0, 185.0),
              (0.45, 0.45, 3.7), "timber")
    spawn_box("6_Props_Camp", "CampGate_Post_N", (1420.0, 415.0, 185.0),
              (0.45, 0.45, 3.7), "timber")
    spawn_box("6_Props_Camp", "CampGate_Lintel", (1420.0, 300.0, 388.0),
              (0.50, 3.1, 0.55), "timber_dark")
    spawn_box("6_Props_Camp", "CampGate_Sign", (1420.0, 300.0, 315.0),
              (0.08, 1.6, 0.62), "cloth_amber", collision=False)
    # Street lamp beside the camp gate, south of the east-west road (kerb strip
    # at y 118..126): the 58 cm base plinth (y 58.7..115.4) stops 2.6 cm short
    # of the kerb and keeps the 2.1 m gateway opening free; the arm reaches
    # north (yaw 0) so the lantern (x 1342..1382, y 153..196, z 211..314)
    # hangs beside the south gate post (x >= 1397.5, 15 cm clear).
    spawn_street_lamp("6_Props_Camp", "CampGate_Lantern", 1360.0, 84.0, 0.0, 0.0, True)

    # Deal canvas tents: each opening (model front) turned toward the camp fire.
    # Tent 03 is pulled west to (2600,-140) so its footprint clears the plaza's
    # east-west road (y <= 130) by 1.4 m; Tent 02 stays 18 cm off the east fence.
    for label, cx, cy, yaw in (
        ("Tent_Canvas_01", 2250.0, 800.0, 335.0),
        ("Tent_Canvas_02", 2562.0, 790.0, 315.0),
        ("Tent_Canvas_03", 2600.0, -140.0, 266.0),
        ("Tent_Canvas_04", 1760.0, -110.0, 145.0),
    ):
        spawn_deal("6_Props_Camp", f"{label}_DealTent", "SM_KIT_Camp_OpenTent",
                   (cx, cy, 0.0), yaw=yaw, scale=3.5)
        # Solid core blocker keeps players from clipping straight through canvas tent walls (R6-P1-07)
        rad = math.radians(yaw)
        blocker = spawn_box("6_Props_Camp", f"{label}_BackBlocker",
                            (cx - math.cos(rad) * 70.0, cy - math.sin(rad) * 70.0, 95.0),
                            (0.45, 1.9, 1.9), "canvas", yaw=yaw, collision=True, cast_shadow=False)
        if blocker:
            blocker.set_actor_hidden_in_game(True)

    # Split Deal beds (1.54 x 0.84 m at scale 3.2; 1.44 x 0.79 m at 3.0), one
    # per tent on the floor inside the 2.38 m tent walls, clear of the doorway.
    for label, bx, by, bscale in (
        ("Tent_Canvas_01", 2265.0, 798.0, 3.2),
        ("Tent_Canvas_02", 2578.0, 802.0, 3.2),
        ("Tent_Canvas_03", 2580.0, -165.0, 3.2),
        ("Tent_Canvas_04", 1760.0, -150.0, 3.0),
    ):
        spawn_deal("6_Props_Camp", f"{label}_Bed_Deal", "SM_PROP_InnBed",
                   (bx, by, 0.0), yaw=0.0, scale=bscale)

    # Deal caravan wagon (covered wagon, tail shafts to -X).
    spawn_deal("6_Props_Camp", "Wagon_Deal", "SM_VEH_CaravanWagon",
               (1680.0, 820.0, 0.0), yaw=0.0, scale=3.3)

    for i, (px, py) in enumerate(((2070.0, 360.0), (2445.0, 360.0), (2445.0, 110.0), (2445.0, 300.0))):
        spawn_box("6_Props_Camp", f"CheckDesk_Post_{i}", (px, py, 130.0),
                  (0.14, 0.14, 2.6), "timber")
    spawn_roof("6_Props_Camp", "CheckDesk_Roof", 2258.0, 235.0, 260.0,
               440.0, 380.0, 65.0, "canvas", thickness=8.0)
    spawn_box("6_Props_Camp", "CheckDesk_Ceiling", (2258.0, 235.0, 256.0),
              (4.3, 3.7, 0.05), "wood_pale", collision=False, cast_shadow=False)
    spawn_box("6_Props_Camp", "CheckDesk_BackScreen", (2445.0, 235.0, 135.0),
              (0.08, 3.6, 2.5), "canvas", collision=False)
    spawn_wall_trim("6_Props_Camp", "CheckDesk_Frame", 2258.0, 235.0,
                    410.0, 230.0, 0.08, axis="x", sides=(-1.0,))

    for i in range(10):
        ang = i * 36.0
        rad = math.radians(ang)
        spawn_box("6_Props_Camp", f"Campfire_Stone_{i}",
                  (1950.0 + math.cos(rad) * 112.0, 160.0 + math.sin(rad) * 112.0, 7.0),
                  (0.30, 0.24, 0.14), "stone_dark", yaw=ang, mesh=sphere_mesh)
    # Split Deal benches (1.08 x 0.36 m, 41 cm tall at scale 2.5).  Only the
    # south side of the fire ring is open ground: the east-west road slab runs
    # through the yard at y 118..482 and Tent 04 fills the west side.  Bench 1
    # sits south of the ring facing the fire (37 cm off the stones, 25 cm
    # clear of the road kerb); bench 0 waits inside the camp gate along the
    # west fence (4 cm south of the kerb, 50 cm east of the fence rail);
    # bench 2 faces the fire from the road's north edge (60 cm north of the
    # kerb, 80 cm from CaravanGuard Gareth at 1980,470).
    for i, (bx, by, yaw) in enumerate(((1522.0, 60.0, 90.0), (1950.0, -14.0, 0.0), (1890.0, 560.0, 180.0))):
        spawn_deal("6_Props_Camp", f"CampBench_{i}_Deal", "SM_PROP_InnBench",
                   (bx, by, 0.0), yaw=yaw, scale=2.5)

    # Cargo crates unloaded beside the check desk: a tidy stack on the yard
    # south of the desk (was jammed against the east fence and the road).
    for i, (cx, cy, cz, sx, sy, sz, yaw) in enumerate((
        (2090.0, -90.0, 0.0, 1.25, 1.05, 0.95, 8.0),
        (2095.0, -215.0, 0.0, 1.05, 0.95, 0.75, -6.0),
        (2245.0, -110.0, 0.0, 1.40, 1.05, 1.10, 0.0),
        (2260.0, -128.0, 1.10, 0.95, 0.85, 0.70, 24.0),
    )):
        spawn_crate("6_Props_Camp", f"CargoStack_{i}", cx, cy, cz, sx, sy, sz, yaw)
    spawn_barrel("6_Props_Camp", "Camp_Barrel_A", 1525.0, 545.0)
    spawn_barrel("6_Props_Camp", "Camp_Barrel_B", 1595.0, 525.0, r=0.46, h=0.82)
    spawn_barrel("6_Props_Camp", "Camp_Barrel_C", 2420.0, 500.0, r=0.52, h=0.88)
    # Street lamps: centre lamp stands south-east of the fire ring in the open
    # yard south of the check desk.  Its 58 cm base plinth (2028-2210 x,
    # -25..33 y) clears CargoStack_0 (y <= -26.9) by 2 cm and the desk roof
    # eave (y >= 35) by 2 cm, while the lantern (z 211..314) hangs 9 cm south
    # of the eave and 18 cm clear of the roof slope.  North lamp east of the
    # wagon with its arm over the tent-row approach.
    spawn_street_lamp("6_Props_Camp", "Camp_Lantern_Center", 2185.0, 4.0, 0.0, 90.0, True)
    spawn_street_lamp("6_Props_Camp", "Camp_Lantern_North", 1915.0, 960.0, 0.0, -90.0, False)

    # =========================================================================
    # 5. West: herbalist shed and garden
    # =========================================================================
    spawn_box("7_Props_Herbalist", "Shed_Floor", (-2100.0, 335.0, 6.0),
              (5.2, 4.1, 0.12), "stone_light", collision=False)
    spawn_box("7_Props_Herbalist", "Shed_BackWall", (-2100.0, 150.0, 145.0),
              (5.2, 0.32, 2.9), "timber")
    spawn_box("7_Props_Herbalist", "Shed_SideWall_W", (-2350.0, 335.0, 145.0),
              (0.30, 3.8, 2.9), "timber")
    spawn_box("7_Props_Herbalist", "Shed_SideWall_E", (-1850.0, 335.0, 145.0),
              (0.30, 3.8, 2.9), "timber")
    spawn_wall_trim("7_Props_Herbalist", "Shed_BackTrim", -2100.0, 150.0,
                    500.0, 270.0, 0.32, axis="x", sides=(-1.0, 1.0))
    spawn_wall_trim("7_Props_Herbalist", "Shed_SideTrim_W", -2350.0, 335.0,
                    360.0, 270.0, 0.30, axis="y", sides=(-1.0, 1.0))
    spawn_wall_trim("7_Props_Herbalist", "Shed_SideTrim_E", -1850.0, 335.0,
                    360.0, 270.0, 0.30, axis="y", sides=(-1.0, 1.0))
    for i, wy in enumerate((245.0, 410.0)):
        spawn_box("7_Props_Herbalist", f"Shed_Window_E_{i}", (-1832.0, wy, 188.0),
                  (0.08, 0.92, 0.78), "stone_dark", collision=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_E_{i}_Bar", (-1825.0, wy, 188.0),
                  (0.05, 0.08, 0.86), "timber_dark", collision=False,
                  cast_shadow=False)
    spawn_box("7_Props_Herbalist", "Shed_FrontValance", (-2100.0, 520.0, 270.0),
              (5.05, 0.10, 0.34), "timber_dark", collision=False)
    for i, (px, py) in enumerate(((-2350.0, 520.0), (-1850.0, 520.0))):
        spawn_box("7_Props_Herbalist", f"Shed_FrontPost_{i}", (px, py, 140.0),
                  (0.22, 0.22, 2.8), "timber")
    spawn_box("7_Props_Herbalist", "Shed_FrontBeam", (-2100.0, 520.0, 280.0),
              (5.2, 0.18, 0.20), "timber")
    spawn_roof("7_Props_Herbalist", "Shed_Roof", -2100.0, 335.0, 282.0, 560.0, 460.0, 100.0,
               "thatch", thickness=10.0)
    spawn_box("7_Props_Herbalist", "Shed_RoofCeiling", (-2100.0, 335.0, 284.0),
              (5.0, 3.7, 0.06), "wood_pale", collision=False, cast_shadow=False)
    spawn_box("7_Props_Herbalist", "Shed_RoofBeam_A", (-2100.0, 150.0, 291.0),
              (5.0, 0.10, 0.12), "timber_dark", collision=False)
    spawn_box("7_Props_Herbalist", "Shed_RoofBeam_B", (-2100.0, 520.0, 291.0),
              (5.0, 0.10, 0.12), "timber_dark", collision=False)

    spawn_box("7_Props_Herbalist", "Shed_ShelfUpper", (-2100.0, 175.0, 215.0),
              (4.2, 0.45, 0.10), "timber")
    for i in range(8):
        bx = -2320.0 + i * 62.0
        spawn_box("7_Props_Herbalist", f"Shed_Bottle_{i}", (bx, 176.0, 237.0),
                  (0.11, 0.11, 0.28), "timber_dark" if i % 2 else "herb", mesh=cyl_mesh,
                  collision=False, cast_shadow=False)
    spawn_box("7_Props_Herbalist", "Shed_HerbBeam", (-2100.0, 420.0, 272.0),
              (5.0, 0.12, 0.12), "timber_dark", collision=False)
    for i, hx in enumerate((-2290.0, -2190.0, -1990.0, -1890.0)):
        spawn_box("7_Props_Herbalist", f"Shed_HerbRope_{i}", (hx, 420.0, 264.0),
                  (0.025, 0.025, 0.28), "timber", collision=False, cast_shadow=False)
        spawn_box("7_Props_Herbalist", f"Shed_HangingHerb_{i}", (hx, 420.0, 240.0),
                  (0.16, 0.14, 0.26), "herb", mesh=sphere_mesh, collision=False, cast_shadow=False)
    for i, (gx, gy) in enumerate(((-2450.0, 60.0), (-1780.0, 60.0))):
        spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_Soil", (gx, gy, 5.0),
                  (2.0, 1.6, 0.08), "dirt_dark", collision=False)
        for edge_i, (ox, oy, lx, ly) in enumerate((
            (0.0, -0.74, 2.18, 0.10), (0.0, 0.74, 2.18, 0.10),
            (-1.02, 0.0, 0.10, 1.56), (1.02, 0.0, 0.10, 1.56),
        )):
            spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_Border_{edge_i}",
                      (gx + ox * 100.0, gy + oy * 100.0, 11.0),
                      (lx, ly, 0.22), "stone_dark", collision=False)
        for row in range(4):
            for col in range(5):
                spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_{row}_{col}",
                          (gx - 70.0 + col * 35.0, gy - 50.0 + row * 33.0, 18.0),
                          (0.07, 0.07, 0.28), "herb",
                          collision=False, cast_shadow=False)
        spawn_fence_line("7_Props_Herbalist", f"HerbPlot_{i}_FenceS", gx - 100.0, gy - 82.0,
                         gx + 100.0, gy - 82.0, height=55.0, spacing=100.0,
                         mat_post="timber", mat_rail="timber")
        spawn_fence_line("7_Props_Herbalist", f"HerbPlot_{i}_FenceN", gx - 100.0, gy + 82.0,
                         gx + 100.0, gy + 82.0, height=55.0, spacing=100.0,
                         mat_post="timber", mat_rail="timber")

    # Deal herb-garden dressing: drying racks where the whitebox poles stood
    # (their tops stay below the oak crown foliage at ~180 cm), the still furnace
    # at the yard's north edge clear of the oak crown (x <= -2423) and the shed
    # north eave (y <= 575), the open pavilion south of the shed between the two
    # herb plots, and the apothecary cabinet inside the shed.
    for i, rx in enumerate((-2610.0, -2510.0)):
        spawn_deal("7_Props_Herbalist", f"DryingRack_{i}_Deal", "SM_PROP_HerbDryingRack",
                   (rx, 415.0, 0.0), yaw=0.0, scale=2.0, center=(rx, 415.0))
    spawn_deal("7_Props_Herbalist", "Herbalist_StillFurnace_Deal", "SM_KIT_Herb_StillFurnace",
               (-2320.0, 700.0, 0.0), yaw=90.0, scale=2.4)
    spawn_deal("7_Props_Herbalist", "Herbalist_OpenPavilion_Deal", "SM_KIT_Herb_OpenPavilion",
               (-2050.0, -90.0, 0.0), yaw=0.0, scale=4.0)
    spawn_deal("7_Props_Herbalist", "Herbalist_ApothecaryCabinet_Deal", "SM_INT_Herb_ApothecaryCabinet",
               (-2280.0, 300.0, 0.0), yaw=90.0, scale=1.9)
    spawn_barrel("7_Props_Herbalist", "Herbalist_WaterBarrel", -1750.0, 700.0, r=0.52, h=0.92)
    # Deal sickbed inside the open herb pavilion (the whitebox SickBed_0/1 and
    # their pillows in the shed are retired: 1 bed fits the 2.7 m pavilion, the
    # shed keeps its floor clear for the herbalist table, cabinet and shelves).
    # The pavilion walls span x -2183..-1910, y -227..47; the 1.54 x 0.84 m bed
    # at (-2050,-90) sits 56-95 cm inside them.  The pavilion ships its own
    # raised floor slab (mesh top surface at 5.8 cm, x4 scale, base z -1.1),
    # so the bed rests on the deck at z 24.0 instead of sinking into it.
    spawn_deal("7_Props_Herbalist", "Herbalist_PavilionBed_Deal", "SM_PROP_InnBed",
               (-2050.0, -90.0, 24.0), yaw=0.0, scale=3.2)
    # Street lamp east of the shed's front corner, clear of the roof overhang
    # (slope x <= -1820, eave x <= -1807) and of the east-west road kerb strip
    # north of the yard (y 474..482): base plinth x -1800.3..-1743.6,
    # y 487.2..544.8 (20 cm off the slope, 5 cm north of the kerb); arm
    # reaches east so the lantern (x -1706..-1663) lights the yard.
    spawn_street_lamp("7_Props_Herbalist", "Herbalist_Lantern", -1775.0, 516.0, 0.0, -90.0, True)

    # =========================================================================
    # 6. Center: crossroad market / inn / stalls / well
    # =========================================================================
    spawn_box("8_Props_Market", "Inn_Floor", (-340.0, 155.0, 5.0),
              (5.2, 6.3, 0.10), "stone_light", collision=False)
    spawn_box("8_Props_Market", "Inn_Wall_N_A", (-475.0, 470.0, 155.0),
              (2.5, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_N_B", (-205.0, 470.0, 155.0),
              (1.5, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_A", (-535.0, -160.0, 155.0),
              (1.3, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_B", (-175.0, -160.0, 155.0),
              (2.1, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_W", (-600.0, 155.0, 155.0),
              (0.35, 6.3, 3.1), "plaster")
    spawn_wall_trim("8_Props_Market", "Inn_NW_Frame", -475.0, 470.0,
                    250.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_NE_Frame", -205.0, 470.0,
                    150.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_SW_Frame", -535.0, -160.0,
                    130.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_SE_Frame", -175.0, -160.0,
                    210.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_W_Frame", -600.0, 155.0,
                    610.0, 290.0, 0.35, axis="y")
    spawn_box("8_Props_Market", "Inn_Wall_N_Lintel", (-315.0, 470.0, 280.0),
              (0.9, 0.35, 0.6), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_N_Sill", (-315.0, 470.0, 80.0),
              (0.9, 0.35, 1.6), "plaster")
    spawn_box("8_Props_Market", "Inn_N_Window", (-340.0, 470.0, 205.0),
              (0.95, 0.44, 0.95), "cloth_amber", collision=False)
    spawn_box("8_Props_Market", "Inn_Wall_S_Lintel", (-375.0, -160.0, 274.0),
              (2.0, 0.35, 0.72), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_FillW", (-440.0, -160.0, 120.0),
              (0.65, 0.35, 2.4), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_FillE", (-286.0, -160.0, 120.0),
              (0.18, 0.35, 2.4), "plaster")
    spawn_box("8_Props_Market", "Inn_S_Door", (-350.0, -160.0, 120.0),
              (1.15, 0.44, 2.35), "timber", collision=False)
    for i, px in enumerate((-415.0, -285.0)):
        spawn_box("8_Props_Market", f"Inn_DoorFrame_{i}", (px, -182.0, 140.0),
                  (0.14, 0.14, 2.80), "timber_dark", collision=False)
    spawn_box("8_Props_Market", "Inn_DoorFrame_Top", (-350.0, -182.0, 275.0),
              (1.55, 0.14, 0.16), "timber_dark", collision=False)
    for i, (wx, wy) in enumerate(((-525.0, -185.0), (-215.0, -185.0),
                                   (-455.0, 495.0), (-205.0, 495.0))):
        spawn_box("8_Props_Market", f"Inn_Window_{i}", (wx, wy, 205.0),
                  (0.78, 0.08, 0.86), "cloth_amber", collision=False)
        spawn_box("8_Props_Market", f"Inn_Window_{i}_Bar", (wx, wy - 3.0, 205.0),
                  (0.07, 0.05, 0.92), "timber_dark", collision=False,
                  cast_shadow=False)
    for i, px in enumerate((-470.0, -230.0)):
        spawn_box("8_Props_Market", f"Inn_PorchPost_{i}", (px, -300.0, 130.0),
                  (0.16, 0.16, 2.6), "timber")
    spawn_roof("8_Props_Market", "Inn_PorchAwning", -350.0, -235.0, 250.0,
               300.0, 170.0, 42.0, "thatch", thickness=7.0)
    spawn_box("8_Props_Market", "Inn_PorchAwning_Ceiling", (-350.0, -235.0, 247.0),
              (2.92, 1.62, 0.05), "wood_pale", collision=False,
              cast_shadow=False)
    for i, (px, py) in enumerate(((-120.0, -120.0), (-120.0, 45.0),
                                   (-120.0, 240.0), (-120.0, 290.0),
                                   (-135.0, 455.0))):
        spawn_box("8_Props_Market", f"Inn_VerandaPost_{i}", (px, py, 150.0),
                  (0.18, 0.18, 3.0), "timber")
    spawn_box("8_Props_Market", "Inn_VerandaBeam", (-120.0, 155.0, 295.0),
              (0.18, 6.2, 0.22), "timber")
    # Drop Inn roof/cap slightly below the 310 cm wall plate to seal the horizontal eave light leak.
    spawn_roof("8_Props_Market", "Inn_Roof", -340.0, 155.0, 308.0, 580.0, 660.0, 150.0,
               "thatch", thickness=12.0)
    spawn_deal("8_Props_Market", "Inn_RoofCap_Deal", "SM_KIT_Mkt_InnRoofCap",
               (-321.0, 163.0, 306.0), yaw=0.0, scale=(7.6, 8.1, 3.6))
    spawn_box("8_Props_Market", "Inn_HangingSign_Arm", (-110.0, 500.0, 260.0),
              (0.8, 0.10, 0.10), "timber_dark", collision=False)
    spawn_box("8_Props_Market", "Inn_HangingSign", (-60.0, 500.0, 205.0),
              (0.08, 0.8, 0.6), "cloth_amber", collision=False)
    # Split Deal round tables (0.96 m top, 69 cm tall at scale 2.8) with one
    # backless Deal bench each (1.08 x 0.36 m, 41 cm tall at 2.5), set 72 cm
    # south of the table centre so the bench front clears the table edge by
    # ~6 cm.  All six pieces stand on the inn floor slab (top z 10), not on
    # the terrain under it.  The old whitebox tabletops/legs/benches are retired.
    INN_FLOOR_Z = 10.0
    for i, (tx, ty, by) in enumerate(((-430.0, 250.0, 178.0), (-240.0, 250.0, 178.0), (-430.0, 40.0, -32.0))):
        spawn_deal("8_Props_Market", f"Inn_Table_{i}_Deal", "SM_PROP_RoundTable",
                   (tx, ty, INN_FLOOR_Z), yaw=0.0, scale=2.8)
        spawn_deal("8_Props_Market", f"Inn_Bench_{i}_Deal", "SM_PROP_InnBench",
                   (tx, by, INN_FLOOR_Z), yaw=0.0, scale=2.5)
    spawn_box("8_Props_Market", "Inn_Barrel", (-535.0, 60.0, 42.0),
              (0.48, 0.48, 0.84), "timber_dark", mesh=cyl_mesh)
    # Deal wine rack against the west wall, north of the barrel and tables
    # (x=-535 keeps a ~5 cm gap to the wall plinth / rails and the table tops).
    spawn_deal("8_Props_Market", "Inn_WineRack_Deal", "SM_INT_Inn_WineRack",
               (-535.0, 370.0, 0.0), yaw=90.0, scale=1.9)

    # Deal fabric stalls replace the old whitebox stalls.  Front (serving side)
    # faces west toward the north-south road; both stalls stand in one tidy
    # column along the east edge of the south-east market quadrant, off the
    # east-west road (y >= 130) and clear of the Deal stone well
    # (x max 337): stall 0 at (505,20) bounds x 382..628, y -55..95 (35 cm to
    # the road, 45 cm to the well); stall 1 at (505,-170) bounds x 382..628,
    # y -245..-95 (40 cm to stall 0, 10 cm clear of the dock road at y -255).
    for i, (sx, sy) in enumerate(((505.0, 20.0), (505.0, -170.0))):
        spawn_deal("8_Props_Market", f"Stall{i}_Deal", "SM_KIT_Mkt_FabricStall",
                   (sx, sy, 0.0), yaw=270.0, scale=3.0, center=(sx, sy))

    # Deal stone well (roofed, bucket) centred on the old whitebox well.
    spawn_deal("8_Props_Market", "Well_Deal", "SM_PROP_StoneWell",
               (250.0, -260.0, 0.0), yaw=0.0, scale=2.4, center=(250.0, -260.0))

    # The old whitebox market-counter canopy block (posts/canopy/ceiling/sign/
    # lantern) is retired: Station_MarketCounter is now dressed by the Deal
    # counter station, and the big whitebox canopy would cut through the Deal
    # inn roof eaves that overhang this spot.
    # The whitebox centre-junction signpost mast (mast/arms/texts at 0,0, which
    # stood in the middle of the crossroads) is retired in favour of the split
    # Deal road signpost (three boards on a timber post, 0.87 x 1.14 x 1.91 m
    # at scale 3.2) on the open plaza corner 26 cm west of the main road at
    # (-260,-640), beside the south entry of the market.
    spawn_deal("8_Props_Market", "Market_Signpost_Deal", "SM_PROP_RoadSignpost",
               (-260.0, -640.0, 0.0), yaw=25.0, scale=3.2)
    # The NoticeBoard interactable keeps its own whitebox (posts, board, placard);
    # the Deal thatched decree board (2.21 x 1.15 x 2.28 m at scale 2.75) fully
    # encloses it in place, so the shell is visual-only (no collision, never
    # intercepts interaction traces).  The old platform/posts/cap are removed.
    # Centre y=-246 and a 200 cm width (sy=2.5) keep the shell's back (y max
    # -191.7) clear of the inn south wall, corner plinth (y>=-185.5) and window
    # bar (y>=-190), and its west edge (x min -220) clear of the porch post at
    # (-230,-300); the DT board spans x -217.5..-22.5, y -245..-195, z 0..220.
    spawn_deal("3_Interactables", "Board_BlackRiverDecree_DealShell", "SM_Board_BlackRiverDecree",
               (-120.0, -246.0, 0.0), yaw=90.0, scale=(2.6, 2.5, 2.78),
               center=(-120.0, -246.0), collision=False)

    # Deal street lamps on the plaza edges (no longer the old combined signs pack).
    # West lamp: the pole stands 1 m west of the inn's west wall frame
    # (x >= -625.5), so its arm points north (yaw 0, lantern x -737.6..-698,
    # y 29..72) instead of reaching east into the wall top rail (z 250..261).
    # East lamp: pole at the plaza's east rim; arm points east (yaw -90,
    # lantern x 769..812) so the lantern (z 211..314) clears Stall0_Deal
    # (x <= 628, top z 233.5) by 141 cm instead of hanging over its corner.
    spawn_street_lamp("8_Props_Market", "Market_Lantern_West", -720.0, -40.0, 0.0, 0.0, True)
    spawn_street_lamp("8_Props_Market", "Market_Lantern_East", 700.0, 80.0, 0.0, -90.0, True)
    # Barrels stacked beside the dock-road mouth, 33 cm east of the road edge.
    spawn_barrel("8_Props_Market", "Market_Barrel_A", 815.0, -330.0)
    spawn_barrel("8_Props_Market", "Market_Barrel_B", 885.0, -285.0, r=0.45, h=0.82)
    spawn_crate("8_Props_Market", "Market_Crate_A", -760.0, 520.0, 0.0, 0.9, 0.9, 0.8, 20.0)
    spawn_crate("8_Props_Market", "Market_Crate_B", -680.0, 580.0, 0.0, 0.65, 0.65, 0.6, -15.0)

    # =========================================================================
    # 7. South: smuggler dock, quay, warehouse and pier
    # =========================================================================
    for i in range(8):
        spawn_box("9_Props_Dock", f"QuayBlock_South_{i}",
                  (-760.0 + i * 310.0, -2805.0, -45.0),
                  (2.9, 0.22, 0.55), "stone_dark", collision=False)

    spawn_box("9_Props_Dock", "Warehouse_Floor", (1150.0, -2250.0, 5.0),
              (6.6, 5.2, 0.10), "stone_light", collision=False)
    spawn_box("9_Props_Dock", "Warehouse_Wall_W_A", (820.0, -2410.0, 160.0),
              (0.40, 1.6, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_W_B", (820.0, -2090.0, 160.0),
              (0.40, 1.6, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_W_Header", (820.0, -2250.0, 280.0),
              (0.40, 1.4, 0.8), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_E", (1480.0, -2250.0, 160.0),
              (0.40, 5.2, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_N", (1150.0, -1990.0, 160.0),
              (6.6, 0.40, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_S", (1150.0, -2510.0, 160.0),
              (6.6, 0.40, 3.2), "timber")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_E", 1480.0, -2250.0,
                    500.0, 300.0, 0.40, axis="y")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_N", 1150.0, -1990.0,
                    640.0, 300.0, 0.40, axis="x")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_S", 1150.0, -2510.0,
                    640.0, 300.0, 0.40, axis="x")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_WA", 820.0, -2410.0,
                    150.0, 300.0, 0.40, axis="y")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_WB", 820.0, -2090.0,
                    150.0, 300.0, 0.40, axis="y")
    for i, py in enumerate((-2415.0, -2085.0)):
        spawn_box("9_Props_Dock", f"Warehouse_DoorPost_{i}", (800.0, py, 154.0),
                  (0.18, 0.18, 3.04), "timber_dark")
    spawn_box("9_Props_Dock", "Warehouse_DoorLintel", (800.0, -2250.0, 296.0),
              (0.18, 1.65, 0.20), "timber_dark")
    for i, (wx, wy) in enumerate(((827.0, -2410.0), (827.0, -2090.0),
                                   (1487.0, -2250.0))):
        spawn_box("9_Props_Dock", f"Warehouse_Window_{i}", (wx, wy, 220.0),
                  (0.07, 0.92, 0.82), "stone_dark", collision=False)
    spawn_roof("9_Props_Dock", "Warehouse_Roof", 1150.0, -2250.0, 320.0, 700.0, 560.0, 120.0,
               "thatch", thickness=12.0)
    spawn_box("9_Props_Dock", "Warehouse_Awning", (800.0, -2250.0, 275.0),
              (1.4, 4.0, 0.12), "canvas", collision=False)
    for i, py in enumerate((-2390.0, -2110.0)):
        spawn_box("9_Props_Dock", f"Warehouse_AwningPost_{i}", (735.0, py, 130.0),
                  (0.14, 0.14, 2.6), "timber")
    # Street lamp west of the dock bribe chest shell (x >= 714.5): base plinth
    # spans x 643.2..700.8 (14 cm clear of the shell, 30+ cm east of
    # DockBoss Maren at 620,-2140), arm points south (yaw 180) so the lantern
    # (x 650..690, y -2362..-2319.2, z 211..314) hangs below the shell top
    # (z 118.6) and clear of the warehouse awning (x >= 730, z 269..281) and
    # awning post at (735,-2390).
    # Shifted south-west of the warehouse facade to keep Chest_DockBribeBox doorway fully clear (R4-P1-01).
    spawn_street_lamp("9_Props_Dock", "Warehouse_Lantern", 665.0, -2465.0, 0.0, 180.0, True)

    spawn_box("9_Props_Dock", "Pier_Deck", (600.0, -3130.0, 2.0),
              (4.8, 7.0, 0.14), "timber")
    for i in range(9):
        py = -2790.0 - i * 88.0
        spawn_box("9_Props_Dock", f"Pier_Plank_{i}", (600.0, py, 10.0),
                  (4.5, 0.72, 0.04), "wood_pale" if i % 2 else "timber",
                  collision=False)
    for i, py in enumerate((-2830.0, -3030.0, -3230.0, -3450.0)):
        for side, px in (("L", 380.0), ("R", 820.0)):
            spawn_box("9_Props_Dock", f"Pier_Pile_{i}_{side}", (px, py, -112.0),
                      (0.24, 0.24, 2.28), "timber_dark", mesh=cyl_mesh)
        spawn_box("9_Props_Dock", f"Pier_CrossBeam_{i}", (600.0, py, -12.0),
                  (4.4, 0.20, 0.18), "timber_dark", collision=False)
    for side, px in (("L", 365.0), ("R", 835.0)):
        for j, py in enumerate((-2830.0, -3030.0, -3230.0, -3430.0)):
            spawn_box("9_Props_Dock", f"Pier_RailPost_{side}_{j}", (px, py, 60.0),
                      (0.12, 0.12, 1.10), "timber_dark", mesh=cyl_mesh)
        spawn_box("9_Props_Dock", f"Pier_RailBeam_{side}", (px, -3130.0, 102.0),
                  (0.08, 6.5, 0.08), "timber")
    # Split Deal mooring bollards replace the old whitebox mooring posts+ropes,
    # which floated mid-air above the river (z 0..170 over water at z -120).
    # At scale 3.0 each bollard is a 56.7 x 51.7 x 91.5 cm stone post (AABB
    # centre XY, bottom at pivot z).  They stand on solid decking, axis
    # aligned with the planks/rails so every corner stays on the walking
    # surface:
    #   0: west quay cap top z 13, between the south rail (y <= -2816.2) and
    #      the cap's north edge (-2757.5): footprint x 201.7..258.4,
    #      y -2812.8..-2761.2 (3.4 / 3.7 cm margins);
    #   1: pier head east side on plank 0 (y -2826..-2754, top z 12):
    #      footprint x 751.7..808.4, y -2817.8..-2766.2, 22 cm inside the
    #      east rail beam (x >= 831) and 80 cm north of Dock_Crate_A;
    #   2: pier west side on plank 7 (y -3442..-3370, top z 12) north of the
    #      landing stage (y <= -3433) and 65 cm clear of the overhanging
    #      willow canopy (Tree_34 bbox y >= -3496.9): footprint
    #      x 391.7..448.4, y -3431.8..-3380.2.
    for i, (px, py, pz) in enumerate((
        (230.0, -2787.0, 13.0),
        (780.0, -2792.0, 12.0),
        (420.0, -3406.0, 12.0),
    )):
        spawn_deal("9_Props_Dock", f"MooringBollard_{i}_Deal", "SM_PROP_MooringBollard",
                   (px, py, pz), yaw=0.0, scale=3.0)

    spawn_crate("9_Props_Dock", "Dock_Crate_A", 730.0, -2950.0, 12.0, 0.9, 0.85, 0.8, 16.0)
    spawn_crate("9_Props_Dock", "Dock_Crate_B", 760.0, -3060.0, 12.0, 0.7, 0.7, 0.6, -10.0)
    spawn_barrel("9_Props_Dock", "Dock_Barrel_A", 455.0, -3020.0, 8.0)
    spawn_barrel("9_Props_Dock", "Dock_Barrel_B", 470.0, -3120.0, 8.0, r=0.46, h=0.82)

    # Deal dock dressing: cargo cover stack + cargo shelf + smuggler arms inside
    # the warehouse, flatbed cart on the dock road, barrel cover cluster at the
    # quay-west corner of the dock plaza.
    spawn_deal("9_Props_Dock", "Warehouse_CargoCover_Deal", "SM_PROP_CargoCoverStack",
               (1180.0, -2350.0, 0.0), yaw=0.0, scale=2.2)
    spawn_deal("9_Props_Dock", "Warehouse_CargoShelf_Deal", "SM_INT_Dock_CargoShelf",
               (1372.0, -2180.0, 0.0), yaw=270.0, scale=2.2)
    spawn_deal("9_Props_Dock", "Warehouse_SmugglerArms_Deal", "SM_WPN_SmugglerCutlass+GreatSword",
               (1300.0, -2075.0, 0.0), yaw=0.0, scale=1.8)
    # Flatbed cart pulled 45 cm further east (bounds x 196..501) so it no longer
    # overlaps the north-south road edge (x 170); the crane mast likewise sits
    # at x 394 (bounds x 189..495) instead of clipping the road by 31 cm.
    # Parked along north edge of dock plaza to leave >220cm clear corridor to Chest_DockBribeBox (R4-P1-01).
    spawn_deal("9_Props_Dock", "Dock_FlatbedCart_Deal", "SM_VEH_FlatbedCart",
               (260.0, -1870.0, 0.0), yaw=0.0, scale=2.6)
    # Barrel cover cluster moved off the dock-road mouth (was at 185,-2635 on
    # the road corner): stacked on the open bank 17 cm west of the road end,
    # bounds x -383..-187, y -2640..-2450.
    spawn_deal("9_Props_Dock", "Dock_BarrelCluster_Deal", "SM_PROP_BarrelCoverCluster",
               (-285.0, -2545.0, 0.0), yaw=0.0, scale=2.0)

    # Deal dock crane: pivot placed so the mast lands near the old 260,-2360 spot
    # and the jib + hook reach east over the quay (bounds x 189..495).
    spawn_deal("9_Props_Dock", "Crane_Deal", "SM_KIT_Dock_Crane",
               (394.0, -2360.0, 0.0), yaw=270.0, scale=4.2)

    # Deal smuggler-pier timber gateway (double doors shown open) replaces the
    # whitebox posts/lintel/sign; the WoodDoor interactable frame + swinging leaf
    # stay inside its 1.7 m opening.  The lantern stands 64 cm west of the gate
    # footprint so its arm/glow never enters the open door leaves.
    spawn_deal("9_Props_Dock", "PierGate_DealGate", "SM_Gate_SmugglerPier",
               (600.0, -2620.0, 0.0), yaw=90.0, scale=4.0)
    # Street lamp 62 cm west of the gate footprint, arm pointing north (+Y) so
    # the lantern hangs over the quay walkway, never into the open door leaves.
    spawn_street_lamp("9_Props_Dock", "PierGate_Lantern", 360.0, -2620.0, 0.0, 0.0, True)

    # Deal smuggler skiff moored east of the pier (pier edge / piles reach x=840;
    # the skiff bounds start at x~851), same yaw and water level as the old boat.
    spawn_deal("11_RiverDetail", "Boat_Smuggler_Deal", "SM_VEH_SmugglerSkiff",
               (1045.0, -3220.0, -112.0), yaw=8.0, scale=3.0)

    # Deal roped landing stage on the pier tip: two anchor posts stand 21 cm
    # inside the deck end, planks flush with the deck (z~10) and reach 1.2 m
    # past it, leaving a 48 cm gap to the south bank (y=-3650).
    spawn_deal("9_Props_Dock", "Pier_LandingStage_Deal", "SM_KIT_Lord_BridgeDeck",
               (600.0, -3510.0, -16.0), yaw=90.0, scale=(2.0, 2.2, 2.2))
    spawn_boat("11_RiverDetail", "Boat_Ferry", -1250.0, -3210.0, -112.0, yaw=-12.0)
    spawn_box("11_RiverDetail", "DriftLog_A", (2050.0, -3260.0, -108.0),
              (2.2, 0.22, 0.22), "timber_dark", yaw=22.0, collision=False, cast_shadow=False)
    spawn_box("11_RiverDetail", "DriftLog_B", (-2400.0, 3260.0, -108.0),
              (1.7, 0.18, 0.18), "timber_dark", yaw=-18.0, collision=False, cast_shadow=False)

    for i, (ix, iy) in enumerate(((1750.0, 3260.0), (-2550.0, -3300.0))):
        spawn_box("11_RiverDetail", f"Islet_{i}", (ix, iy, -150.0),
                  (3.1, 2.0, 1.8), "mud_wet", mesh=sphere_mesh, collision=True)
        spawn_rock("11_RiverDetail", f"Islet_{i}_RockA", ix - 80.0, iy + 20.0, -104.0,
                   0.55, 0.45, 0.35, "rock_dark", True)
        spawn_reeds("11_RiverDetail", f"Islet_{i}", ix, iy + 40.0, count=10,
                    spread=220.0, height=130.0, base_z=-58.0)

    for i, (bx, by, byaw, bsx, bsy, bsz) in enumerate((
        (2920.0, 3210.0, 12.0, 2.40, 1.45, 0.20),
        (-3020.0, -3370.0, -9.0, 2.65, 1.60, 0.22),
        (3290.0, 2380.0, 18.0, 1.80, 1.15, 0.16),
    )):
        spawn_box("11_RiverDetail", f"SandBar_{i}", (bx, by, -134.0),
                  (bsx, bsy, bsz), "sand", yaw=byaw, mesh=sphere_mesh,
                  collision=False, cast_shadow=False)
        spawn_box("11_RiverDetail", f"SandBar_{i}_Crest", (bx + 35.0, by - 22.0, -124.0),
                  (bsx * 0.52, bsy * 0.50, bsz * 0.42), "sand",
                  yaw=byaw + 25.0, mesh=sphere_mesh, collision=False,
                  cast_shadow=False)
        spawn_rock("11_RiverDetail", f"SandBar_{i}_RockA", bx - 70.0, by + 35.0,
                   -120.0, 0.38, 0.30, 0.28, "rock" if i % 2 else "rock_dark", False)
        spawn_rock("11_RiverDetail", f"SandBar_{i}_RockB", bx + 55.0, by - 48.0,
                   -122.0, 0.26, 0.24, 0.20, "rock_dark", False)
        spawn_reeds("11_RiverDetail", f"SandBar_{i}", bx, by + 28.0, count=5,
                    spread=105.0, height=95.0, base_z=-116.0)

    # =========================================================================
    # 8. Environment: trees, rocks, reeds, grass, low mounds
    # =========================================================================
    for i, (gx, gy, gw, gd, mat) in enumerate((
        (-2920.0, 1940.0, 1720.0, 1280.0, "grass"),
        (2290.0, 2000.0, 900.0, 1160.0, "grass_dark"),
        (-3010.0, -2050.0, 1460.0, 1180.0, "grass_dark"),
        (-3210.0, 300.0, 760.0, 1780.0, "grass"),
        (2210.0, -1710.0, 940.0, 920.0, "grass_dark"),
    )):
        spawn_box("1_Architecture", f"Terrain_GrassTerrace_{i}",
                  (gx, gy, 1.9), (gw / 100.0, gd / 100.0, 0.024),
                  mat, collision=False, cast_shadow=False)

    tree_positions = (
        (-2750.0, 700.0, 1.15, "broadleaf"),
        (-2530.0, -360.0, 0.95, "broadleaf"),
        (-1500.0, 760.0, 1.05, "broadleaf"),
        (-1280.0, -520.0, 0.90, "willow"),
        (-3050.0, 1550.0, 1.25, "conifer"),
        (-3300.0, 600.0, 1.00, "broadleaf"),
        (1480.0, 1080.0, 1.10, "broadleaf"),
        (2650.0, 1080.0, 1.20, "conifer"),
        (2850.0, -760.0, 0.95, "willow"),
        (1300.0, -720.0, 0.90, "broadleaf"),
        (2700.0, -1550.0, 1.05, "conifer"),
        (3760.0, -2300.0, 0.90, "conifer"),
        (-1180.0, -1180.0, 1.02, "willow"),
        (1180.0, -1160.0, 0.96, "broadleaf"),
        (-1120.0, 700.0, 1.00, "broadleaf"),
        (1120.0, 1180.0, 0.92, "broadleaf"),
        (-2200.0, -1100.0, 1.10, "conifer"),
        (2100.0, 1500.0, 1.15, "broadleaf"),
        (-3000.0, 2250.0, 1.20, "conifer"),
        (-3400.0, -1000.0, 1.10, "broadleaf"),
        (3760.0, 2600.0, 0.90, "willow"),
        (-1900.0, 3720.0, 0.90, "conifer"),
        (1900.0, 3720.0, 0.95, "willow"),
        (-2900.0, -3740.0, 0.95, "conifer"),
        (2450.0, -3740.0, 0.90, "willow"),
        (-3700.0, 1600.0, 1.00, "willow"),
        (-3650.0, -2100.0, 1.05, "conifer"),
        (2750.0, 2150.0, 1.05, "conifer"),
        (2600.0, -2450.0, 1.00, "broadleaf"),
        (-1600.0, 2550.0, 1.00, "broadleaf"),
        # Moved 3.2 m east along the wall: the 0.95-scale Deal willow crown
        # (radius ~2.9 m, drooping to z~100) at 1080,2480 would pass through
        # the Deal watchtower that stands at 850,2290.
        (1400.0, 2510.0, 0.95, "willow"),
        (3760.0, -900.0, 0.90, "willow"),
        (3760.0, 900.0, 0.90, "conifer"),
        (-2600.0, -3740.0, 0.85, "broadleaf"),
        (600.0, -3740.0, 0.85, "willow"),
        (3150.0, 3720.0, 0.85, "willow"),
        (-600.0, 3720.0, 0.85, "conifer"),
        (-3800.0, -500.0, 0.95, "broadleaf"),
        (3800.0, 2000.0, 0.80, "conifer"),
        (-2800.0, 2750.0, 0.90, "willow"),
    )
    for i, (tx, ty, ts, kind) in enumerate(tree_positions):
        spawn_tree("10_Environment", f"Tree_{i:02d}", tx, ty, ts, kind)

    for i, (mx, my, sx, sy, sz, mat) in enumerate((
        (-3300.0, 2150.0, 5.0, 3.8, 1.9, "grass"),
        (-3150.0, -700.0, 4.0, 3.0, 1.5, "grass_dark"),
        (2680.0, 1980.0, 4.6, 3.4, 2.1, "grass"),
        (2380.0, -2180.0, 3.4, 2.8, 1.4, "grass_dark"),
        (3760.0, 1500.0, 2.6, 2.2, 1.1, "grass_dark"),
        (-2500.0, 3720.0, 3.4, 2.4, 1.2, "grass_dark"),
    )):
        spawn_box("10_Environment", f"Mound_{i}", (mx, my, sz * 50.0 - 65.0),
                  (sx, sy, sz), mat, mesh=sphere_mesh, collision=True)
        for j, (ox, oy, shrink, drop) in enumerate((
            (-sx * 0.38, sy * 0.28, 0.58, 0.20),
            (sx * 0.34, -sy * 0.30, 0.46, 0.32),
            (sx * 0.06, sy * 0.42, 0.38, 0.42),
        )):
            spawn_box("10_Environment", f"Mound_{i}_Lobe_{j}",
                      (mx + ox * 50.0, my + oy * 50.0,
                       (sz * shrink * 50.0) - 65.0 + drop * 50.0),
                      (sx * shrink, sy * shrink, sz * shrink), mat,
                      yaw=RNG.uniform(-28.0, 28.0), mesh=sphere_mesh,
                      collision=False, cast_shadow=False)

    for i in range(34):
        if i < 12:
            rx = RNG.uniform(-3600.0, -1000.0)
            ry = RNG.uniform(2840.0, 3050.0)
        elif i < 22:
            rx = RNG.uniform(1000.0, 2900.0)
            ry = RNG.uniform(2840.0, 3050.0)
        elif i < 30:
            rx = RNG.uniform(-3600.0, 1600.0)
            ry = RNG.uniform(-3020.0, -2840.0)
        else:
            rx = RNG.uniform(3020.0, 3220.0)
            ry = RNG.uniform(-2600.0, 2600.0)
        spawn_rock("10_Environment", f"BankRock_{i}", rx, ry, RNG.uniform(-80.0, -20.0),
                   RNG.uniform(0.35, 0.95), RNG.uniform(0.30, 0.80), RNG.uniform(0.25, 0.65),
                   "rock" if i % 3 else "rock_dark", True)

    for i in range(26):
        if i < 9:
            rx = RNG.uniform(-3700.0, -1000.0)
            ry = RNG.uniform(2840.0, 2970.0)
        elif i < 17:
            rx = RNG.uniform(1000.0, 2900.0)
            ry = RNG.uniform(2840.0, 2970.0)
        elif i < 23:
            rx = RNG.uniform(-3700.0, 1600.0)
            ry = RNG.uniform(-2970.0, -2840.0)
        else:
            rx = RNG.uniform(3000.0, 3130.0)
            ry = RNG.uniform(-2600.0, 2600.0)
        spawn_reeds("10_Environment", f"Reeds_{i}", rx, ry,
                    count=RNG.randint(5, 10), spread=RNG.uniform(150.0, 280.0),
                    height=RNG.uniform(85.0, 145.0), base_z=-58.0)

    grass_zones = (
        (-3500.0, -2080.0, 760.0, 1200.0),
        (-3720.0, -560.0, 320.0, 1600.0),
        (1860.0, 1650.0, 820.0, 700.0),
        (1900.0, -2160.0, 900.0, 860.0),
        (-2120.0, 2020.0, 1560.0, 1000.0),
    )
    for i in range(72):
        zx, zy, zw, zd = RNG.choice(grass_zones)
        gx = zx + RNG.uniform(-zw * 0.5, zw * 0.5)
        gy = zy + RNG.uniform(-zd * 0.5, zd * 0.5)
        if near_npc(gx, gy, 160.0):
            continue
        if near_spawn(gx, gy, 240.0):
            continue
        if blocked_ground(gx, gy, 80.0):
            continue
        if i % 5 == 3:
            spawn_fern("10_Environment", f"Fern_{i}", gx, gy,
                       scale=RNG.uniform(0.80, 1.25),
                       spread=RNG.uniform(75.0, 120.0))
        else:
            spawn_grass("10_Environment", f"RoadGrass_{i}", gx, gy,
                        count=RNG.randint(5, 8), spread=RNG.uniform(70.0, 150.0),
                        height=RNG.uniform(26.0, 64.0), lush=(i % 4 == 0))

    for i, (bx, by, bs) in enumerate((
        (-2700.0, 780.0, 0.95), (-2470.0, -300.0, 0.85), (-1420.0, 800.0, 0.85),
        (-1200.0, -450.0, 0.80), (-2950.0, 1650.0, 0.95), (-3220.0, 700.0, 0.90),
        (1550.0, 1120.0, 0.85), (2720.0, 1180.0, 0.95), (2780.0, -680.0, 0.90),
        (1380.0, -650.0, 0.85), (2600.0, -1650.0, 0.90), (-1100.0, -1100.0, 0.90),
        (1250.0, -1100.0, 0.85), (-1050.0, 800.0, 0.85), (1200.0, 1250.0, 0.80),
        (-2100.0, -1000.0, 0.95), (2200.0, 1580.0, 0.85), (-2900.0, 2350.0, 0.90),
        (-3300.0, -950.0, 0.90), (1050.0, 2400.0, 0.80), (-1650.0, 2450.0, 0.85),
        (2650.0, -2350.0, 0.90), (-3650.0, 1700.0, 0.85), (-3550.0, -2000.0, 0.90),
        (-2800.0, 2650.0, 0.85),
    )):
        spawn_shrub("10_Environment", f"Bush_{i}", bx, by, bs)

    # =========================================================================
    # 9. Atmosphere and functional lighting
    # =========================================================================
    dir_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.DirectionalLight, unreal.Vector(0.0, 0.0, 1400.0), rot(-48.0, 34.0, 0.0))
    if dir_light:
        dir_light.set_actor_label("Sun_BlackRiver")
        lc = dir_light.light_component
        if lc:
            lc.set_intensity(2.5)
            lc.set_light_color(unreal.LinearColor(0.98, 0.92, 0.82, 1.0))

    sky_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.SkyLight, unreal.Vector(0.0, 0.0, 700.0), rot())
    if sky_light and sky_light.light_component:
        sky_light.light_component.set_intensity(0.95)
    unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0), rot())
    fog = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 120.0), rot())
    if fog and fog.component:
        fog.component.set_fog_density(0.016)

    for label, lx, ly, lz, color, intensity, radius in (
        ("Light_Checkpoint", 0.0, 2200.0, 360.0, unreal.LinearColor(1.0, 0.72, 0.38, 1.0), 8.0, 950.0),
        ("Light_Bridge", 0.0, 3080.0, 300.0, unreal.LinearColor(0.95, 0.68, 0.32, 1.0), 6.5, 760.0),
        ("Light_Camp", 2050.0, 300.0, 280.0, unreal.LinearColor(1.0, 0.56, 0.20, 1.0), 8.0, 950.0),
        ("Light_Herbalist", -2100.0, 300.0, 270.0, unreal.LinearColor(0.56, 0.92, 0.62, 1.0), 5.5, 760.0),
        ("Light_Market", 0.0, 0.0, 320.0, unreal.LinearColor(1.0, 0.80, 0.48, 1.0), 7.0, 950.0),
        ("Light_MarketWest", -500.0, 200.0, 220.0, unreal.LinearColor(1.0, 0.58, 0.24, 1.0), 5.0, 620.0),
        ("Light_Dock", 600.0, -2100.0, 260.0, unreal.LinearColor(0.95, 0.62, 0.24, 1.0), 6.0, 900.0),
        ("Light_Warehouse", 950.0, -2250.0, 230.0, unreal.LinearColor(0.95, 0.64, 0.26, 1.0), 5.0, 620.0),
    ):
        pl = unreal.EditorLevelLibrary.spawn_actor_from_class(
            unreal.PointLight, unreal.Vector(lx, ly, lz), rot())
        if pl:
            pl.set_actor_label(label)
            pl.set_folder_path("0_Lighting")
            plc = pl.point_light_component
            if plc:
                plc.set_intensity(intensity)
                plc.set_light_color(color)
                plc.set_attenuation_radius(radius)

    # =========================================================================
    # 10. PlayerStart / static NPCs / static interactables from the content pack
    # =========================================================================
    ps_spec = pack["PlayerStart"]
    ps = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.PlayerStart, vec(ps_spec["Location"]), rot(0.0, ps_spec["Yaw"], 0.0))
    if ps:
        ps.set_actor_label("PlayerStart_BlackRiver")
        ps.set_folder_path("2_NPCs")

    for spec in pack.get("NPCs", []):
        npc = unreal.EditorLevelLibrary.spawn_actor_from_class(
            unreal.CWNPCCharacter, vec(spec["Location"]), rot(0.0, spec.get("Yaw", 0.0), 0.0))
        if not npc:
            continue
        npc.set_actor_label(f"{spec['NPCID']}_{spec['DisplayName']}")
        npc.set_folder_path("2_NPCs")
        npc.set_editor_property("NPCID", unreal.Name(spec["NPCID"]))
        npc.set_editor_property("DisplayName", unreal.Text(spec["DisplayName"]))
        stats_comp = npc.get_editor_property("SpecialStats")
        if stats_comp:
            stats_comp.set_editor_property("RoleName", unreal.Name(spec.get("Faction", "")))
        stats["npcs"] += 1

    for spec in pack.get("Props", []):
        prop = unreal.EditorLevelLibrary.spawn_actor_from_class(
            unreal.CWInteractableActor, vec(spec["Location"]), rot(0.0, spec.get("Yaw", 0.0), 0.0))
        if not prop:
            continue
        prop.set_actor_label(f"{spec['PropID']}_{spec['DisplayName']}")
        prop.set_folder_path("3_Interactables")
        prop.set_editor_property("InteractableID", unreal.Name(spec["PropID"]))
        prop.set_editor_property("DisplayName", unreal.Text(spec["DisplayName"]))
        prop.set_editor_property("InteractVerb", unreal.Text(spec.get("InteractVerb", "查看")))
        type_name = INTERACTABLE_TYPES.get(spec.get("Type", "Generic"), "GENERIC")
        prop.set_interactable_type(getattr(unreal.CWInteractableType, type_name, unreal.CWInteractableType.GENERIC))

        prop_id = spec.get("PropID", "")
        px, py = float(spec["Location"][0]), float(spec["Location"][1])
        pyaw = float(spec.get("Yaw", 0.0))
        if spec.get("Type", "Generic") == "Generic":
            # Generic props have no built-in visual styling; the default cube used
            # to sit half-buried and cut through NPCs. Keep a correctly sized
            # invisible interaction volume and dress it with a station mesh.
            mesh_comp = prop.get_editor_property("MeshComponent")
            if mesh_comp:
                mesh_comp.set_visibility(False, True)
                mesh_comp.set_relative_location(
                    unreal.Vector(0.0, 0.0, 45.0), False, False)
                mesh_comp.set_relative_scale3d(unreal.Vector(1.8, 0.72, 0.90))
            station = DEAL_STATIONS.get(prop_id)
            if station:
                # Deal station mesh replaces the whitebox table; visual-only so
                # the gameplay interaction volume on the prop keeps handling
                # collision and traces.
                mesh_name, station_scale, dx, dy = station
                spawn_deal("3_Interactables", f"{prop_id}_DealStation", mesh_name,
                           (px, py, 0.0), yaw=pyaw, scale=station_scale,
                           center=(px + dx, py + dy), collision=False)
            else:
                spawn_table_visual("3_Interactables", f"{prop_id}_Furniture",
                                   px, py, 0.0, pyaw)
        elif spec.get("Type") == "Chest" and prop_id in DEAL_CHEST_SHELLS:
            # Skin the DT "Chest" whitebox with the Deal chest: visual-only shell
            # centred on the whitebox bounds, the interactable stays untouched.
            mesh_name, shell_scale, ox, oy = DEAL_CHEST_SHELLS[prop_id]
            rad = math.radians(pyaw)
            cx = px + ox * math.cos(rad) - oy * math.sin(rad)
            cy = py + ox * math.sin(rad) + oy * math.cos(rad)
            spawn_deal("3_Interactables", f"{prop_id}_DealShell", mesh_name,
                       (px, py, 0.0), yaw=pyaw, scale=shell_scale,
                       center=(cx, cy), collision=False)
        elif spec.get("Type") == "Fireplace" and prop_id in DEAL_FIREPLACES:
            # Hide legacy concrete chimney whitebox on Fireplace and skin with SM_Prop_CampBrazier (R5-P1-02).
            for comp_prop in ("MeshComponent", "VisualLidOrRoofMesh", "VisualLeftPostOrPillar",
                              "VisualRightPostOrPillar", "VisualTrimOrLock", "VisualDetailPlacard"):
                try:
                    c = prop.get_editor_property(comp_prop)
                    if c:
                        c.set_visibility(False, True)
                        c.set_hidden_in_game(True, True)
                except Exception:
                    pass
            mesh_name, fp_scale, ox, oy = DEAL_FIREPLACES[prop_id]
            spawn_deal("3_Interactables", f"{prop_id}_DealBrazier", mesh_name,
                       (px, py, 0.0), yaw=pyaw, scale=fp_scale,
                       center=(px + ox, py + oy), collision=False)
            fp_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
                unreal.PointLight, unreal.Vector(px, py, 95.0), rot())
            if fp_light:
                fp_light.set_actor_label(f"{prop_id}_FireLight")
                fp_light.set_folder_path("0_Lighting")
                if fp_light.point_light_component:
                    fp_light.point_light_component.set_intensity(6.0)
                    fp_light.point_light_component.set_light_color(unreal.LinearColor(1.0, 0.56, 0.20, 1.0))
                    fp_light.point_light_component.set_attenuation_radius(520.0)
        stats["props"] += 1

    nav = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.NavMeshBoundsVolume, unreal.Vector(0.0, 0.0, 200.0), rot())
    if nav:
        nav.set_actor_label("NavMeshBounds_BlackRiver")
        nav.set_actor_scale3d(unreal.Vector(46.0, 46.0, 8.0))

    unreal.EditorLevelLibrary.save_current_level()
    print(
        f"[BakeBlackRiver] Boxes={stats['boxes']} Deal={stats['deal']} NPCs={stats['npcs']} Props={stats['props']} "
        f"Trees={stats['trees']} Rocks={stats['rocks']} Reeds={stats['reeds']} "
        f"Shrubs={stats['shrubs']} -> {MAP_PATH}")


if __name__ == "__main__":
    main()
