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
    "SM_PROP_Barrel_Single": (2.1, 4.8),
    "SM_PROP_CampfireRing": (-1.3, 0.4),
    "SM_PROP_Crate_Single": (0.0, 0.0),
    "SM_PROP_WoodGate_Leaf": (-0.2, 3.6),
    "SM_ENV_Grass_Tuft": (2.2, -0.3),
    "SM_ENV_Reeds_Clump": (0.0, 1.7),
    "SM_ENV_Rock_Cluster": (-5.4, -2.5),
    "SM_ENV_Shrub_Cluster": (1.6, -15.9),
    "SM_FAC_Banner_Base": (0.0, 0.0),
    "SM_MOD_Fence_Wood": (3.0, -0.6),
    "SM_MOD_Palisade_Wall": (-0.7, 0.0),
    "SM_MOD_Pillar_Corner": (0.0, 0.0),
    "SM_MOD_Roof_GableEnd": (-0.2, 0.0),
    "SM_MOD_Roof_Slope": (0.0, -1.4),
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

# Chest interactables skinned by Deal meshes.  Values:
#   (mesh, scale, dx_cm, dy_cm, hide_whitebox)
# where dx/dy shift the shell centre away from the prop pivot:
#   Chest_SmugglerCrate at (2240,460)  -> SM_Chest_SmugglerCrate (87 x 143 x 119 cm)
#   fully encloses the DT "Chest" whitebox (X[-37,41] Y[-55,55] Z[-1,59] cm);
#   Chest_DockBribeBox at (760,-2240)  -> centre (758,-2248) keeps the shell
#   clear of the warehouse wall-corner trim post;
#   Desk_CheckLedger at (2360,200)     -> Type="Chest" in BlackRiverTrade.json,
#   skinned by the open-legged SM_Desk_CheckLedger table (same scale 1.25 as
#   Desk_TaxOffice); hide_whitebox=True hides the underlying whitebox chest
#   submeshes in-game while keeping MeshComponent collision for interaction.
DEAL_CHEST_SHELLS = {
    "Chest_SmugglerCrate": ("SM_Chest_SmugglerCrate", 1.7, 2.0, 0.0, False),
    "Chest_DockBribeBox": ("SM_Chest_SmugglerCrate", 1.7, -2.0, -8.0, False),
    "Desk_CheckLedger": ("SM_Desk_CheckLedger", 1.25, 0.0, 0.0, True),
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
        (740.0, 2260.0, -1100.0, -800.0),      # Road_RiverWalk (connected SE trail)
        (1940.0, 2260.0, -960.0, -290.0),      # Road_CampSouth (camp south gate connector)
        (-660.0, 660.0, -560.0, 560.0),        # Plaza_Market
        (-660.0, 660.0, 1790.0, 2610.0),       # Plaza_Checkpoint
        (1440.0, 2760.0, -310.0, 910.0),       # Plaza_CampYard
        (-2635.0, -1565.0, -235.0, 835.0),     # Plaza_HerbalistYard
        (90.0, 1410.0, -2615.0, -1745.0),      # Plaza_Dock
        (-180.0, 260.0, -1200.0, -900.0),      # Spawn_Apron
        (-620.0, -80.0, -200.0, 510.0),        # Inn footprint
        (-2380.0, -1820.0, 130.0, 550.0),      # Herbalist shed
        (-2480.0, -2160.0, -160.0, 80.0),      # Herb plot west
        (-2040.0, -1720.0, -160.0, 80.0),      # Herb plot east
        (-2640.0, -2500.0, 300.0, 530.0),      # Drying racks
        (790.0, 1510.0, -2450.0, -1880.0),     # Warehouse (shifted north for spacious quay apron)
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
                   collision=True, cast_shadow=True, tags=None):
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
                          mesh=deal_mesh(name), collision=collision, tags=tags,
                          cast_shadow=cast_shadow)
        if actor:
            stats["deal"] += 1
        return actor

    def spawn_roof(folder, prefix, cx, cy, base_z, width, depth, rise, mat_key,
                   thickness=10.0, use_deal_roof=None):
        """Pitched roof, ridge along X.

        Thatch roofs (except Inn_Roof, which carries its dedicated SM_KIT_Mkt_InnRoofCap)
        mount tiled SM_MOD_Roof_Slope panels + SM_MOD_Roof_GableEnd caps over thin
        structural *_SlopeN / *_SlopeS under-sheathing slabs so audit_blackriver_roofs.py
        stays green and zero light leaks through tiled seams.
        """
        if use_deal_roof is None:
            use_deal_roof = (mat_key == "thatch" and prefix != "Inn_Roof")
        half_depth = depth * 0.5
        angle = math.degrees(math.atan2(rise, half_depth))
        slab_len = math.hypot(half_depth + 8.0, rise + 3.0)
        sheath_z_off = -5.0 if use_deal_roof else -1.5
        sheath_w = (width - 8.0) if use_deal_roof else width
        sheath_len = (slab_len - 10.0) if use_deal_roof else slab_len
        for sign in (-1.0, 1.0):
            spawn_box(
                folder, f"{prefix}_Slope{'S' if sign < 0 else 'N'}",
                (cx, cy + sign * (depth * 0.25 + 2.0), base_z + rise * 0.5 + sheath_z_off),
                (sheath_w / 100.0, sheath_len / 100.0, (6.0 if use_deal_roof else thickness) / 100.0),
                "timber_dark" if use_deal_roof else mat_key, roll=sign * angle)
            if not use_deal_roof:
                if mat_key in ("thatch", "timber", "wood_pale", "cloth_amber"):
                    for rafter_i, x_factor in enumerate((-0.36, 0.0, 0.36)):
                        spawn_box(
                            folder, f"{prefix}_Rafter_{'S' if sign < 0 else 'N'}_{rafter_i}",
                            (cx + width * x_factor,
                             cy + sign * (depth * 0.25 + 2.0),
                             base_z + rise * 0.5 - 1.5 + thickness * 0.68),
                            (0.055, slab_len / 100.0, 0.07),
                            "timber_dark", roll=sign * angle, collision=False,
                            cast_shadow=False)
                spawn_box(
                    folder, f"{prefix}_Eave_{'S' if sign < 0 else 'N'}",
                    (cx, cy + sign * (depth * 0.5 + 4.0), base_z - 3.0),
                    ((width + 18.0) / 100.0, 0.12, 0.12), "timber_dark",
                    collision=True, cast_shadow=True)

        if use_deal_roof:
            # Tile SM_MOD_Roof_Slope (native 87.2 x 87.2 x 30.0 cm, ridge at -Y, eave at +Y,
            # natural built-in pitch ~10 deg). Keep natural slab thickness (sz=1.25) and tilt
            # by extra_tilt = max(0, angle - 10) so both slopes hug SM_MOD_Roof_GableEnd cleanly.
            # Note UE rotation order is Yaw(Z)*Pitch(Y)*Roll(X): Roll=+tilt tilts local +Y (eave)
            # DOWN, so North (yaw=0) and South (yaw=180) BOTH use Roll=+extra_tilt!
            extra_tilt = max(0.0, angle - 10.0)
            n_tiles = max(1, int(round((width + 20.0) / 215.0)))
            tile_w = (width + 20.0) / n_tiles
            sx = (tile_w + 4.0) / 87.2
            sy = (slab_len + 12.0) / 87.2
            sz = 1.25
            tile_z = base_z + rise * 0.5 - 12.0
            for sign in (-1.0, 1.0):
                side_tag = "N" if sign > 0 else "S"
                tile_yaw = 0.0 if sign > 0 else 180.0
                tile_cy = cy + sign * (half_depth * 0.5 + 3.0)
                for ti in range(n_tiles):
                    tx = cx - (width + 20.0) * 0.5 + (ti + 0.5) * tile_w
                    actor = spawn_deal(folder, f"{prefix}_RoofTile_{side_tag}_{ti}",
                                       "SM_MOD_Roof_Slope", (tx, tile_cy, tile_z),
                                       yaw=tile_yaw, scale=(sx, sy, sz),
                                       center=(tx, tile_cy), collision=False)
                    if actor and extra_tilt > 0.1:
                        actor.set_actor_rotation(rot(0.0, tile_yaw, extra_tilt), False)
            # Seal east/west triangular gable ends with SM_MOD_Roof_GableEnd (native 106.3 x 18.2 x 63.1 cm)
            gsx = (depth + 2.0) / 106.3
            gsy = 1.20
            gsz = (rise + 4.0) / 63.1
            for x_sign in (-1.0, 1.0):
                gx = cx + x_sign * (width * 0.5 - 10.0)
                spawn_deal(folder, f"{prefix}_GableEnd_{'E' if x_sign > 0 else 'W'}",
                           "SM_MOD_Roof_GableEnd", (gx, cy, base_z - 3.0),
                           yaw=90.0, scale=(gsx, gsy, gsz),
                           center=(gx, cy), collision=False)
        else:
            gable_steps = 18
            for x_sign in (-1.0, 1.0):
                gx = cx + x_sign * (width * 0.5 - 12.0)
                for gi in range(gable_steps):
                    top_frac = (gi + 1.0) / gable_steps
                    mid_frac = (gi + 0.5) / gable_steps
                    band_z = base_z - 5.0 + mid_frac * (rise + 1.0)
                    band_depth = max(14.0, (depth - 6.0) * max(0.0, 1.0 - top_frac * 0.92))
                    band_h = (rise / gable_steps) + 5.0
                    spawn_box(
                        folder, f"{prefix}_Gable_{'E' if x_sign > 0 else 'W'}_{gi}",
                        (gx, cy, band_z),
                        (0.24, band_depth / 100.0, band_h / 100.0),
                        mat_key, collision=False, cast_shadow=True)
            spawn_box(folder, f"{prefix}_Ridge", (cx, cy, base_z + rise + 4.0),
                      ((width + 12.0) / 100.0, 0.14, 0.12), "timber_dark", collision=False)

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
        """Tile modular Deal fences: SM_MOD_Palisade_Wall for tall palisades (>=165 cm)
        and SM_MOD_Fence_Wood for low railings, garden fences, and yard boundaries."""
        skip_ranges = skip_ranges or []
        dx, dy = x1 - x0, y1 - y0
        length = math.hypot(dx, dy)
        if length <= 1.0:
            return
        yaw = math.degrees(math.atan2(dy, dx))
        if height >= 165.0:
            mesh_name = "SM_MOD_Palisade_Wall"
            native_len, native_h, target_seg, sy = 92.6, 78.2, 220.0, 1.15
        else:
            mesh_name = "SM_MOD_Fence_Wood"
            native_len, native_h, target_seg, sy = 111.4, 45.1, 200.0, 1.40
        n_seg = max(1, int(round(length / target_seg)))
        seg_len = length / n_seg
        sx = (seg_len + 4.0) / native_len
        sz = height / native_h
        for i in range(n_seg):
            t = (i + 0.5) / n_seg
            if any(a <= t <= b for a, b in skip_ranges):
                continue
            mx, my = x0 + dx * t, y0 + dy * t
            spawn_deal(folder, f"{prefix}_Seg_{i}", mesh_name,
                       (mx, my, 0.0), yaw=yaw, scale=(sx, sy, sz),
                       center=(mx, my), collision=True)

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
        """Spawn low-poly boulder cluster SM_ENV_Rock_Cluster (native 72.5 x 106.4 x 54.0 cm)."""
        if (330.0 <= x <= 870.0 and -3500.0 <= y <= -2760.0) or \
           (abs(x) <= 240.0 and 2770.0 <= y <= 3650.0) or \
           (2900.0 <= x <= 3380.0 and -260.0 <= y <= 260.0):
            return
        for rx, ry, rz, rsx, rsy, rsz in placed_rocks:
            if ((x - rx) ** 2 + (y - ry) ** 2) < (0.95 * 50.0 * (sx + rsx)) ** 2 and \
               abs(z - rz) < 0.60 * 50.0 * (sz + rsz):
                return
        yaw = RNG.uniform(0.0, 360.0)
        dsx = (sx * 100.0) / 72.5
        dsy = (sy * 100.0) / 106.4
        dsz = (sz * 100.0) / 54.0
        base_z = z - sz * 38.0
        spawn_deal(folder, f"{label}_Deal", "SM_ENV_Rock_Cluster",
                   (x, y, base_z), yaw=yaw, scale=(dsx, dsy, dsz),
                   center=(x, y), collision=collision, cast_shadow=collision)
        placed_rocks.append((x, y, z, sx, sy, sz))
        stats["rocks"] += 1

    def spawn_reeds(folder, prefix, x, y, count=7, spread=150.0, height=110.0,
                    base_z=0.0):
        """Spawn low-poly cattail reed clumps SM_ENV_Reeds_Clump (native 95 x 96 x 112.6 cm)."""
        clumps = max(2, (count + 1) // 2)
        for i in range(clumps):
            ox = RNG.uniform(-spread, spread) * 0.45
            oy = RNG.uniform(-spread, spread) * 0.45
            px, py = x + ox, y + oy
            h_scale = (height * RNG.uniform(0.75, 1.15)) / 112.6
            xy_scale = RNG.uniform(0.72, 1.10)
            spawn_deal(folder, f"{prefix}_Reeds_{i}", "SM_ENV_Reeds_Clump",
                       (px, py, base_z), yaw=RNG.uniform(0.0, 360.0),
                       scale=(xy_scale, xy_scale, h_scale), center=(px, py),
                       collision=False, cast_shadow=False)
        stats["reeds"] += 1

    placed_tufts = []

    def tuft_clear(px, py, min_dist=108.0):
        # Keep tufts from overlapping each other (coplanar_pairs=0) or growing inside wilderness campfires
        if math.hypot(px - 1820.0, py - 1680.0) < 165.0 or math.hypot(px + 1390.0, py + 1450.0) < 165.0:
            return False
        if math.hypot(px - 1965.0, py - 1740.0) < 115.0 or math.hypot(px - 1970.0, py - 1615.0) < 100.0:
            return False
        return all((px - tx) ** 2 + (py - ty) ** 2 >= min_dist * min_dist for tx, ty in placed_tufts)

    def spawn_grass(folder, prefix, x, y, count=5, spread=100.0, height=35.0,
                    lush=False):
        """Spawn low-poly grass tufts SM_ENV_Grass_Tuft (native 97 x 99 x 68.3 cm)."""
        tufts = max(2, (count + 1) // 2)
        for i in range(tufts):
            ox = RNG.uniform(-spread, spread) * 0.60
            oy = RNG.uniform(-spread, spread) * 0.60
            px, py = x + ox, y + oy
            if blocked_ground(px, py, 12.0) or not tuft_clear(px, py, 108.0):
                continue
            xy_s = RNG.uniform(0.55, 0.92 if lush else 0.78)
            z_s = (height * RNG.uniform(0.85, 1.35)) / 68.3
            spawn_deal(folder, f"{prefix}_Tuft_{i}", "SM_ENV_Grass_Tuft",
                       (px, py, 1.0), yaw=RNG.uniform(0.0, 360.0),
                       scale=(xy_s, xy_s, z_s), center=(px, py),
                       collision=False, cast_shadow=False)
            placed_tufts.append((px, py))

    def spawn_fern(folder, prefix, x, y, scale=1.0, spread=95.0):
        """Spawn lush low-poly fern/grass cluster using SM_ENV_Grass_Tuft."""
        if blocked_ground(x, y, 18.0) or not tuft_clear(x, y, 118.0):
            return
        s = max(0.65, min(1.30, scale))
        spawn_deal(folder, f"{prefix}_Fern_0", "SM_ENV_Grass_Tuft",
                   (x, y, 1.0), yaw=RNG.uniform(0.0, 360.0),
                   scale=(1.05 * s, 1.05 * s, 0.85 * s), center=(x, y),
                   collision=False, cast_shadow=False)
        placed_tufts.append((x, y))

    def spawn_shrub(folder, label, x, y, scale=1.0):
        """Spawn low-poly bush cluster SM_ENV_Shrub_Cluster (native 84.5 x 108.2 x 71.2 cm)."""
        if not clear_planting(x, y, 45.0) or near_npc(x, y, 160.0) or near_spawn(x, y, 260.0):
            return
        s = max(0.55, min(1.25, scale))
        shrub_yaw = (abs(x * 11.3 + y * 5.7)) % 360.0
        spawn_deal(folder, f"{label}_Deal", "SM_ENV_Shrub_Cluster",
                   (x, y, 0.0), yaw=shrub_yaw,
                   scale=(1.42 * s, 1.42 * s, 1.28 * s), center=(x, y),
                   collision=False, cast_shadow=True)
        stats["shrubs"] += 1

    def spawn_barrel(folder, label, x, y, z=0.0, r=0.55, h=0.95):
        """Deal low-poly wooden barrel (SM_PROP_Barrel_Single, native 48 x 49 cm).

        Preserves the barrel's stout low-poly proportions while honouring each
        placement's approximate radius/height and centering on (x, y).
        """
        sxy = (r * 112.0) / 48.0
        sz = max(sxy * 1.05, min(sxy * 1.32, (h * 92.0) / 49.2))
        byaw = (abs(x * 7.3 + y * 13.7)) % 360.0
        spawn_deal(folder, f"{label}_Deal", "SM_PROP_Barrel_Single",
                   (x, y, z), yaw=byaw, scale=(sxy, sxy, sz), center=(x, y))

    def spawn_crate(folder, label, x, y, z=0.0, sx=1.0, sy=1.0, sz=0.9,
                    yaw=0.0, mat_key="timber"):
        """Deal low-poly wooden cargo crate SM_PROP_Crate_Single (native 70.4 x 70.4 x 69.7 cm)."""
        dsx = (sx * 100.0) / 70.4
        dsy = (sy * 100.0) / 70.4
        dsz = (sz * 100.0) / 69.7
        spawn_deal(folder, f"{label}_Deal", "SM_PROP_Crate_Single",
                   (x, y, z), yaw=yaw, scale=(dsx, dsy, dsz), center=(x, y))

    def spawn_pillar(folder, label, x, y, z=0.0, height=280.0, yaw=0.0, width_scale=1.25):
        """Deal modular timber pillar with stone plinth & knee-braces (SM_MOD_Pillar_Corner, 59.5 x 15.8 x 105.2 cm)."""
        spawn_deal(folder, f"{label}_Deal", "SM_MOD_Pillar_Corner",
                   (x, y, z), yaw=yaw,
                   scale=(width_scale, width_scale * 1.15, height / 105.2),
                   center=(x, y))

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
    # Distant rolling horizon skirts + continuous outer water plane (seamless 360° valley floor, zero blue corner notches)
    spawn_box("1_Architecture", "Water_Horizon", (-200.0, 0.0, -125.0),
              (420.0, 420.0, 0.04), "water", collision=False, cast_shadow=False)
    for skirt_label, sloc, sscale in (
        ("FarSkirt_North", (0.0, 11400.0, -154.0), (460.0, 140.0, 3.0)),
        ("FarSkirt_South", (0.0, -11500.0, -154.0), (460.0, 142.0, 3.0)),
        ("FarSkirt_East", (11600.0, 0.0, -156.0), (140.0, 460.0, 3.0)),
        ("FarSkirt_West", (-12100.0, 0.0, -156.0), (142.0, 460.0, 3.0)),
    ):
        spawn_box("1_Architecture", skirt_label, sloc, sscale, "grass_dark",
                  collision=False, cast_shadow=False)
    # Distant rolling valley hills framing all four far horizons so the world reads as a river valley
    for hi, (hx, hy, hsx, hsy, hsz, hmat) in enumerate((
        (-5200.0, 5600.0, 26.0, 14.0, 5.2, "grass_dark"),
        (-1600.0, 6200.0, 32.0, 16.0, 6.0, "leaf_dark"),
        (2400.0, 5900.0, 28.0, 15.0, 5.4, "grass_dark"),
        (5600.0, 4800.0, 24.0, 16.0, 5.8, "leaf_dark"),
        (6100.0, 1400.0, 16.0, 26.0, 5.0, "grass_dark"),
        (6200.0, -2400.0, 18.0, 28.0, 5.6, "leaf_dark"),
        (4800.0, -5800.0, 26.0, 16.0, 5.4, "grass_dark"),
        (900.0, -6100.0, 32.0, 15.0, 5.8, "leaf_dark"),
        (-3200.0, -5900.0, 30.0, 16.0, 5.2, "grass_dark"),
        (-6600.0, -4200.0, 22.0, 24.0, 5.8, "leaf_dark"),
        (-6900.0, 200.0, 18.0, 30.0, 5.4, "grass_dark"),
        (-6500.0, 3800.0, 20.0, 24.0, 5.6, "leaf_dark"),
    )):
        spawn_box("10_Environment", f"HorizonHill_{hi:02d}",
                  (hx, hy, hsz * 50.0 - 190.0), (hsx, hsy, hsz), hmat,
                  yaw=(hi * 29.0) % 360.0, mesh=sphere_mesh,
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
    spawn_box("1_Architecture", "EastWaterGate_Lintel", (2935.0, 0.0, 245.0),
              (0.42, 6.4, 0.34), "timber_dark")
    # Hanging banner mounted cleanly below EastWaterGate lintel (clear of walkout sightline)
    spawn_deal("1_Architecture", "EastWaterGate_Banner_Deal", "SM_FAC_Banner_Base",
               (2935.0, 0.0, 148.0), yaw=0.0, scale=(1.0, 1.15, 0.90),
               center=(2935.0, 0.0), collision=False, cast_shadow=False)
    # Cobble walkway connecting the new Camp East Gate straight through the East Water Gate towers to the stone stairs
    spawn_box("1_Architecture", "EastWaterGate_Walkway", (2840.0, 0.0, 3.0),
              (2.0, 2.4, 0.05), "cobble", collision=False)
    spawn_deal("11_RiverDetail", "Boat_EastFerry_Deal", "SM_VEH_SmugglerSkiff",
               (3440.0, 0.0, -112.0), yaw=90.0, scale=2.9, center=(3440.0, 0.0))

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
    # Connect Camp South Gate (2100,-300) cleanly to Dock Road (x=755,-950) with zero coplanar overlap
    spawn_box("1_Architecture", "Road_CampSouth", (2100.0, -555.0, 1.7),
              (2.8, 5.1, 0.03), "road", collision=False)
    spawn_box("1_Architecture", "Road_RiverWalk", (1495.0, -950.0, 1.7),
              (14.8, 2.8, 0.03), "road", collision=False)

    # Road kerbs terminate cleanly at plaza borders so stone lines never slice across cobblestones or yards
    for side in (-1.0, 1.0):
        for seg_i, (sy0, sy1) in enumerate(((-2640.0, -1195.0), (-905.0, -555.0), (555.0, 1795.0))):
            spawn_box("1_Architecture", f"Road_NS_Edge_{int(side)}_{seg_i}",
                      (side * 178.0, (sy0 + sy1) * 0.5, 4.0),
                      (0.08, (sy1 - sy0) / 100.0, 0.06), "stone_light",
                      collision=False)
        spawn_box("1_Architecture", f"Road_EW_West_Edge_{int(side)}",
                  (-1115.0, 300.0 + side * 178.0, 4.0), (9.1, 0.08, 0.06),
                  "stone_light", collision=False)
        spawn_box("1_Architecture", f"Road_EW_East_Edge_{int(side)}",
                  (1050.0, 300.0 + side * 178.0, 4.0), (7.8, 0.08, 0.06),
                  "stone_light", collision=False)

    spawn_box("1_Architecture", "Plaza_Checkpoint", (0.0, 2200.0, 3.0),
              (13.0, 8.0, 0.06), "cobble", collision=False)
    spawn_box("1_Architecture", "Plaza_CampYard", (2100.0, 300.0, 2.8),
              (13.0, 12.0, 0.055), "dirt_dark", collision=False)
    spawn_box("1_Architecture", "Plaza_HerbalistYard", (-2100.0, 300.0, 2.8),
              (10.5, 10.5, 0.055), "dirt", collision=False)
    spawn_box("1_Architecture", "Plaza_Market", (0.0, 0.0, 3.4),
              (13.0, 11.0, 0.06), "cobble", collision=False)
    spawn_box("1_Architecture", "Plaza_Dock", (750.0, -2265.0, 2.8),
              (13.2, 10.1, 0.055), "dirt_dark", collision=False)
    spawn_box("1_Architecture", "Spawn_Apron", (40.0, -1050.0, 3.2),
              (4.2, 2.8, 0.05), "cobble", collision=False)
    # Clean spawn road entrance framed solely by the Deal street lamps (removed bare grey Spawn_Waystone stubs per R7 P2-6)
    spawn_street_lamp("1_Architecture", "Spawn_Lantern_W", -265.0, -1095.0, 0.0, 0.0, True)
    spawn_street_lamp("1_Architecture", "Spawn_Lantern_E", 345.0, -1095.0, 0.0, 0.0, True)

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
            bx = x0 + 135.0 + bi * ((length - 270.0) / max(1, brace_n - 1))
            spawn_box("5_Props_Checkpoint", f"Checkpoint_HoardingBrace_{side}_{bi}",
                      (bx, 2612.0, 285.0), (0.12, 0.12, 0.96), "timber_dark",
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
        # Pier caps support the underside of Bridge_Deck (bottom z=-4) instead of poking up through the planks
        spawn_box("5_Props_Checkpoint", f"Bridge_PierCap_{i}", (0.0, py, -14.0),
                  (3.6, 0.72, 0.20), "stone_light")
    for i, py in enumerate((3010.0, 3380.0)):
        for px in (-150.0, 150.0):
            spawn_box("11_RiverDetail", f"Bridge_Foam_{i}_{int(px)}", (px + 48.0, py, -114.0),
                      (1.15, 0.16, 0.02), "water_foam",
                      collision=False, cast_shadow=False)

    # Deal river-bridge stone arch + see-through iron portcullis framing Gate_RiverBridge at (0, 2750, 0).
    # Tagged "RetractableBarrier" so RetractSceneBarriers() hides the barred portcullis mesh when opened
    # (R7 P1-4), revealing the permanent inner stone portal jambs/lintel below for an unobstructed bridge vista.
    spawn_deal("5_Props_Checkpoint", "Bridge_RiverGateArch_Deal", "SM_Gate_RiverBridge",
               (0.0, 2750.0, 0.0), yaw=90.0, scale=4.2, collision=False,
               tags=["RetractableBarrier"])
    for side, jx in (("L", -205.0), ("R", 205.0)):
        spawn_box("5_Props_Checkpoint", f"Gate_PortalJamb_{side}", (jx, 2740.0, 175.0),
                  (0.42, 0.80, 3.50), "stone_light", collision=False)
    spawn_box("5_Props_Checkpoint", "Gate_PortalLintel", (0.0, 2740.0, 342.0),
              (4.5, 0.82, 0.38), "stone_light", collision=False)
    # Timber header beam placed cleanly above the arch (z=365) & heraldic crest banners on both south & north faces
    spawn_box("5_Props_Checkpoint", "Gate_ArchHeader", (0.0, 2740.0, 365.0),
              (4.6, 0.36, 0.28), "timber_dark", collision=False)
    for side, bx in (("L", -205.0), ("R", 205.0)):
        spawn_box("5_Props_Checkpoint", f"Gate_CrestBanner_{side}", (bx, 2630.0, 310.0),
                  (0.62, 0.04, 1.35), "cloth_blue", collision=False, cast_shadow=False)
        spawn_box("5_Props_Checkpoint", f"Gate_CrestTrim_{side}", (bx, 2627.0, 245.0),
                  (0.66, 0.05, 0.10), "cloth_amber", collision=False, cast_shadow=False)
        spawn_box("5_Props_Checkpoint", f"Gate_CrestBannerN_{side}", (bx, 2850.0, 310.0),
                  (0.62, 0.04, 1.35), "cloth_blue", collision=False, cast_shadow=False)
        spawn_box("5_Props_Checkpoint", f"Gate_CrestTrimN_{side}", (bx, 2853.0, 245.0),
                  (0.66, 0.05, 0.10), "cloth_amber", collision=False, cast_shadow=False)

    spawn_box("5_Props_Checkpoint", "GuardHouse_Floor", (-930.0, 2320.0, 6.0),
              (6.0, 4.8, 0.12), "stone_light", collision=False)
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_S", (-930.0, 2080.0, 145.0),
              (6.0, 0.35, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_N", (-930.0, 2560.0, 145.0),
              (6.0, 0.35, 2.9), "stone")
    # Seal the 85 cm dead-end gap between GuardHouse north wall and the Checkpoint curtain wall
    spawn_box("5_Props_Checkpoint", "GuardHouse_WallLink_E", (-630.0, 2620.0, 145.0),
              (0.35, 1.15, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_WallLink_W", (-975.0, 2620.0, 145.0),
              (0.35, 1.15, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_W", (-1230.0, 2320.0, 145.0),
              (0.35, 4.8, 2.9), "stone")
    # Widen GuardHouse east entrance from cramped 56 cm slot to generous 120 cm doorway (y=2260..2380)
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_E_A", (-630.0, 2170.0, 145.0),
              (0.35, 1.8, 2.9), "stone")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Wall_E_B", (-630.0, 2470.0, 145.0),
              (0.35, 1.8, 2.9), "stone")
    # Timber framing, plinths, corner pilasters, framed windows & doorway trim so the GuardHouse matches the settlement's craft
    spawn_wall_trim("5_Props_Checkpoint", "GuardHouse_Trim_S", -930.0, 2080.0,
                    590.0, 280.0, 0.35, axis="x")
    spawn_wall_trim("5_Props_Checkpoint", "GuardHouse_Trim_N", -930.0, 2560.0,
                    590.0, 280.0, 0.35, axis="x")
    spawn_wall_trim("5_Props_Checkpoint", "GuardHouse_Trim_W", -1230.0, 2320.0,
                    470.0, 280.0, 0.35, axis="y")
    spawn_wall_trim("5_Props_Checkpoint", "GuardHouse_Trim_EA", -630.0, 2170.0,
                    170.0, 280.0, 0.35, axis="y")
    spawn_wall_trim("5_Props_Checkpoint", "GuardHouse_Trim_EB", -630.0, 2470.0,
                    170.0, 280.0, 0.35, axis="y")
    for ci, (cx, cy) in enumerate(((-1230.0, 2080.0), (-1230.0, 2560.0), (-630.0, 2080.0), (-630.0, 2560.0))):
        spawn_box("5_Props_Checkpoint", f"GuardHouse_CornerQuoin_{ci}", (cx, cy, 145.0),
                  (0.46, 0.46, 2.92), "stone_light", collision=False)
    for wi, wx in enumerate((-1065.0, -795.0)):
        spawn_box("5_Props_Checkpoint", f"GuardHouse_WindowS_{wi}_Frame", (wx, 2059.0, 185.0),
                  (0.96, 0.10, 0.94), "timber_dark", collision=False)
        spawn_box("5_Props_Checkpoint", f"GuardHouse_WindowS_{wi}_Pane", (wx, 2056.0, 185.0),
                  (0.80, 0.08, 0.78), "cloth_amber", collision=False)
        spawn_box("5_Props_Checkpoint", f"GuardHouse_WindowS_{wi}_Bar", (wx, 2053.0, 185.0),
                  (0.06, 0.06, 0.80), "iron", collision=False, cast_shadow=False)
    for wi, wy in enumerate((2215.0, 2425.0)):
        spawn_box("5_Props_Checkpoint", f"GuardHouse_WindowW_{wi}_Frame", (-1251.0, wy, 185.0),
                  (0.10, 0.96, 0.94), "timber_dark", collision=False)
        spawn_box("5_Props_Checkpoint", f"GuardHouse_WindowW_{wi}_Pane", (-1254.0, wy, 185.0),
                  (0.08, 0.80, 0.78), "cloth_amber", collision=False)
        spawn_box("5_Props_Checkpoint", f"GuardHouse_WindowW_{wi}_Bar", (-1257.0, wy, 185.0),
                  (0.06, 0.06, 0.80), "iron", collision=False, cast_shadow=False)
    for pi, py in enumerate((2255.0, 2385.0)):
        spawn_box("5_Props_Checkpoint", f"GuardHouse_DoorPost_{pi}", (-612.0, py, 130.0),
                  (0.16, 0.14, 2.55), "timber_dark", collision=False)
    spawn_box("5_Props_Checkpoint", "GuardHouse_DoorLintel", (-630.0, 2320.0, 255.0),
              (0.42, 1.50, 0.70), "timber_dark")
    # Interior tie-beams so the ceiling feels structurally framed
    for bi, bx in enumerate((-1080.0, -930.0, -780.0)):
        spawn_box("5_Props_Checkpoint", f"GuardHouse_TieBeam_{bi}", (bx, 2320.0, 282.0),
                  (0.16, 4.5, 0.16), "timber_dark", collision=False, cast_shadow=False)
    spawn_roof("5_Props_Checkpoint", "GuardHouse_Roof", -930.0, 2320.0, 290.0, 640.0, 520.0, 115.0,
               "thatch", thickness=12.0)
    # Full stone hearth + chimney flue grounded cleanly to the GuardHouse floor (fixes floating interior chimney block)
    spawn_box("5_Props_Checkpoint", "GuardHouse_HearthBase", (-1120.0, 2495.0, 55.0),
              (0.95, 0.72, 1.10), "stone_dark")
    spawn_box("5_Props_Checkpoint", "GuardHouse_HearthMantel", (-1120.0, 2486.0, 114.0),
              (1.06, 0.82, 0.12), "timber_dark", collision=False)
    spawn_box("5_Props_Checkpoint", "GuardHouse_HearthEmber", (-1120.0, 2458.0, 32.0),
              (0.48, 0.14, 0.24), "ember", collision=False, cast_shadow=False)
    spawn_box("5_Props_Checkpoint", "GuardHouse_HearthFlue", (-1120.0, 2500.0, 205.0),
              (0.62, 0.56, 1.90), "stone_dark")
    spawn_box("5_Props_Checkpoint", "GuardHouse_Chimney", (-1120.0, 2500.0, 365.0),
              (0.46, 0.46, 1.50), "stone_dark")
    gh_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.PointLight, unreal.Vector(-950.0, 2330.0, 220.0), rot())
    if gh_light:
        gh_light.set_actor_label("Light_GuardHouse_Interior")
        gh_light.set_folder_path("0_Lighting")
        if gh_light.point_light_component:
            gh_light.point_light_component.set_intensity(4.5)
            gh_light.point_light_component.set_light_color(unreal.LinearColor(1.0, 0.70, 0.36, 1.0))
            gh_light.point_light_component.set_attenuation_radius(560.0)
    # Street lamp shifted cleanly south-east of the GuardHouse corner with arm pointing east (+X) out over the plaza
    spawn_street_lamp("5_Props_Checkpoint", "Checkpoint_GuardLantern", -545.0, 2135.0, 0.0, -90.0, True)

    # Open west side of TaxPavilion (x=100) + shift back wall north to y=2235 so players navigating
    # from Vance/plaza toward Clerk Hale (220, 2080) walk straight into the open side instead of
    # hitting the back wall (R7 P1-2), and drop the blank white TaxPavilion_Notice board (R7 P2-6).
    for i, (px, py) in enumerate(((100.0, 1840.0), (460.0, 1840.0),
                                   (100.0, 2235.0), (460.0, 2235.0))):
        spawn_pillar("5_Props_Checkpoint", f"TaxPavilion_Post_{i}", px, py, 0.0,
                     height=282.0, yaw=0.0, width_scale=1.18)
    spawn_roof("5_Props_Checkpoint", "TaxPavilion_Roof", 280.0, 2037.5, 285.0,
               420.0, 445.0, 74.0, "thatch", thickness=10.0)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_Ceiling", (280.0, 2037.5, 281.0),
              (4.08, 4.30, 0.05), "wood_pale", collision=False,
              cast_shadow=False)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_BackScreen", (280.0, 2235.0, 140.0),
              (3.8, 0.12, 2.6), "plaster", collision=True)
    spawn_wall_trim("5_Props_Checkpoint", "TaxPavilion_BackTrim", 280.0, 2235.0,
                    365.0, 255.0, 0.12, axis="x")
    spawn_box("5_Props_Checkpoint", "TaxPavilion_SideScreen_E", (460.0, 2037.5, 57.5),
              (0.12, 3.95, 1.15), "plaster", collision=True)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_SideCap_E", (460.0, 2037.5, 117.0),
              (0.20, 3.98, 0.08), "timber_dark", collision=False)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_SidePlinth_E", (460.0, 2037.5, 12.0),
              (0.20, 3.98, 0.24), "stone_dark", collision=False)
    # Hanging lantern fixture + softened warm interior light (eliminates harsh white ceiling hotspot)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_LanternChain", (280.0, 2020.0, 260.0),
              (0.03, 0.03, 0.36), "iron", collision=False, cast_shadow=False)
    spawn_box("5_Props_Checkpoint", "TaxPavilion_LanternBody", (280.0, 2020.0, 236.0),
              (0.16, 0.16, 0.22), "ember", collision=False, cast_shadow=False)
    spawn_crate("5_Props_Checkpoint", "TaxPavilion_SupplyCrate", 395.0, 2140.0, 0.0, 0.65, 0.55, 0.52, 8.0)
    tax_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.PointLight, unreal.Vector(280.0, 2020.0, 212.0), rot())
    if tax_light:
        tax_light.set_actor_label("Light_TaxPavilion_Interior")
        tax_light.set_folder_path("0_Lighting")
        if tax_light.point_light_component:
            tax_light.point_light_component.set_intensity(2.6)
            tax_light.point_light_component.set_light_color(unreal.LinearColor(1.0, 0.78, 0.45, 1.0))
            tax_light.point_light_component.set_attenuation_radius(380.0)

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

    # Deal guard-house interior: weapon rack, grounded weapon plinth + arms, guard table/bench & cot.
    GUARD_FLOOR_Z = 12.0
    spawn_deal("5_Props_Checkpoint", "GuardHouse_WeaponRack_Deal", "SM_INT_Guard_WeaponRack",
               (-1137.0, 2190.0, GUARD_FLOOR_Z), yaw=90.0, scale=2.0)
    spawn_box("5_Props_Checkpoint", "GuardHouse_ArmsStand", (-1185.0, 2380.0, GUARD_FLOOR_Z + 12.0),
              (0.34, 1.82, 0.24), "timber_dark", collision=False)
    spawn_deal("5_Props_Checkpoint", "GuardHouse_GuardArms_Deal", "SM_WPN_GuardLongsword+LordKiteShield",
               (-1185.0, 2365.0, GUARD_FLOOR_Z + 20.0), yaw=90.0, scale=1.6)
    spawn_deal("5_Props_Checkpoint", "GuardHouse_Table_Deal", "SM_PROP_RoundTable",
               (-875.0, 2225.0, GUARD_FLOOR_Z), yaw=0.0, scale=2.6)
    spawn_deal("5_Props_Checkpoint", "GuardHouse_Bench_Deal", "SM_PROP_InnBench",
               (-875.0, 2150.0, GUARD_FLOOR_Z), yaw=0.0, scale=2.4)
    spawn_deal("5_Props_Checkpoint", "GuardHouse_Cot_Deal", "SM_PROP_InnBed",
               (-850.0, 2480.0, GUARD_FLOOR_Z), yaw=0.0, scale=3.1)

    spawn_crate("5_Props_Checkpoint", "Checkpoint_Crate_A", -520.0, 2450.0, 0.0, 1.2, 1.1, 0.95, 18.0)
    spawn_crate("5_Props_Checkpoint", "Checkpoint_Crate_B", -400.0, 2380.0, 0.0, 0.85, 0.85, 0.7, -12.0)
    spawn_barrel("5_Props_Checkpoint", "Checkpoint_Barrel_A", -1045.0, 2445.0, GUARD_FLOOR_Z)
    spawn_barrel("5_Props_Checkpoint", "Checkpoint_Barrel_B", -1155.0, 2135.0, GUARD_FLOOR_Z, r=0.44, h=0.78)
    # Gate lamps stand south of the checkpoint wall hoarding walkway (y >= 2555) so neither post clips the timber hoarding
    spawn_street_lamp("5_Props_Checkpoint", "Checkpoint_GateLantern_L", -355.0, 2515.0, 0.0, -90.0, False)
    spawn_street_lamp("5_Props_Checkpoint", "Checkpoint_GateLantern_R", 355.0, 2515.0, 0.0, 90.0, False)

    for i, bx in enumerate((-760.0, 760.0)):
        spawn_box("5_Props_Checkpoint", f"BannerPole_{i}", (bx, 2490.0, 230.0),
                  (0.10, 0.10, 4.6), "timber_dark", mesh=cyl_mesh)
        spawn_deal("5_Props_Checkpoint", f"Banner_Deal_{i}", "SM_FAC_Banner_Base",
                   (bx + 54.0, 2490.0, 265.0), yaw=90.0, scale=(1.2, 1.35, 1.85),
                   center=(bx + 54.0, 2490.0), collision=False, cast_shadow=False)

    # =========================================================================
    # 4. East: caravan camp
    # =========================================================================
    spawn_fence_line("6_Props_Camp", "CampFence_West_S", 1450.0, -300.0, 1450.0, 190.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_West_N", 1450.0, 410.0, 1450.0, 1000.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_North", 1450.0, 1000.0, 2750.0, 1000.0,
                     height=235.0, spacing=120.0)
    # Split east fence to open a 220 cm east water-gate passage (y=-110..110) linking the camp straight to EastWaterGate
    spawn_fence_line("6_Props_Camp", "CampFence_East_S", 2750.0, -300.0, 2750.0, -110.0,
                     height=235.0, spacing=120.0)
    spawn_fence_line("6_Props_Camp", "CampFence_East_N", 2750.0, 110.0, 2750.0, 1000.0,
                     height=235.0, spacing=120.0)
    for pi, py in enumerate((-115.0, 115.0)):
        spawn_box("6_Props_Camp", f"CampEastGate_Post_{pi}", (2750.0, py, 140.0),
                  (0.28, 0.28, 2.8), "timber_dark")
    spawn_box("6_Props_Camp", "CampEastGate_Lintel", (2750.0, 0.0, 278.0),
              (0.32, 2.6, 0.28), "timber_dark")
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
    spawn_box("6_Props_Camp", "CampGate_SignFrame", (1420.0, 300.0, 315.0),
              (0.12, 1.72, 0.72), "timber_dark", collision=False)
    spawn_box("6_Props_Camp", "CampGate_Sign", (1420.0, 300.0, 315.0),
              (0.14, 1.54, 0.54), "cloth_amber", collision=False)
    for si, sy in enumerate((250.0, 350.0)):
        spawn_box("6_Props_Camp", f"CampGate_SignChain_{si}", (1420.0, sy, 360.0),
                  (0.05, 0.05, 0.24), "iron", collision=False, cast_shadow=False)
    # Street lamp beside the camp gate, south of the east-west road
    spawn_street_lamp("6_Props_Camp", "CampGate_Lantern", 1360.0, 84.0, 0.0, 0.0, True)

    # Deal canvas tents: local +X is the open tent doorway, so every tent opens
    # welcomingly toward the central campfire (1950, 160), clear of the east fence.
    for label, cx, cy, yaw in (
        ("Tent_Canvas_01", 2250.0, 800.0, 245.0),
        ("Tent_Canvas_02", 2555.0, 790.0, 226.0),
        ("Tent_Canvas_03", 2555.0, -135.0, 155.0),
        ("Tent_Canvas_04", 1760.0, -110.0, 55.0),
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

    # Split Deal beds inside each tent, oriented neatly parallel to the tent walls.
    for label, bx, by, byaw, bscale in (
        ("Tent_Canvas_01", 2265.0, 815.0, 245.0, 3.1),
        ("Tent_Canvas_02", 2570.0, 805.0, 226.0, 3.1),
        ("Tent_Canvas_03", 2575.0, -145.0, 155.0, 3.1),
        ("Tent_Canvas_04", 1745.0, -125.0, 55.0, 2.9),
    ):
        spawn_deal("6_Props_Camp", f"{label}_Bed_Deal", "SM_PROP_InnBed",
                   (bx, by, 0.0), yaw=byaw, scale=bscale)

    # Deal caravan wagon (covered wagon, tail shafts to -X).
    spawn_deal("6_Props_Camp", "Wagon_Deal", "SM_VEH_CaravanWagon",
               (1680.0, 820.0, 0.0), yaw=0.0, scale=3.3)

    # Widen CheckDesk canopy posts well outside the Orin / SmugglerCrate / CheckLedger / Rolf corridor
    # so players walking straight from the camp road to Desk_CheckLedger or Rolf have >220 cm clear path (R7 P0-1).
    for i, (px, py) in enumerate(((1995.0, 405.0), (2460.0, 405.0), (1995.0, -15.0), (2460.0, -15.0))):
        spawn_pillar("6_Props_Camp", f"CheckDesk_Post_{i}", px, py, 0.0,
                     height=258.0, yaw=0.0, width_scale=1.0)
    # Warm ochre awning roof replaces harsh bright-white canvas glare; interior light prevents pitch-black ceiling
    spawn_roof("6_Props_Camp", "CheckDesk_Roof", 2228.0, 195.0, 260.0,
               520.0, 470.0, 72.0, "cloth_amber", thickness=8.0)
    spawn_box("6_Props_Camp", "CheckDesk_Ceiling", (2228.0, 195.0, 256.0),
              (5.05, 4.55, 0.05), "wood_pale", collision=False, cast_shadow=False)
    spawn_box("6_Props_Camp", "CheckDesk_BackScreen", (2460.0, 195.0, 135.0),
              (0.14, 4.2, 2.5), "plaster", collision=True)
    # Trim belongs ONLY on the east back wall + framed back window facing East Water Gate
    spawn_wall_trim("6_Props_Camp", "CheckDesk_BackTrim", 2460.0, 195.0,
                    410.0, 245.0, 0.14, axis="y")
    spawn_box("6_Props_Camp", "CheckDesk_BackWin_Frame", (2469.0, 195.0, 165.0),
              (0.08, 1.04, 0.84), "timber_dark", collision=False)
    spawn_box("6_Props_Camp", "CheckDesk_BackWin_Pane", (2471.0, 195.0, 165.0),
              (0.06, 0.88, 0.68), "cloth_amber", collision=False)
    spawn_box("6_Props_Camp", "CheckDesk_BackWin_Bar", (2474.0, 195.0, 165.0),
              (0.05, 0.06, 0.72), "timber_dark", collision=False, cast_shadow=False)
    desk_light = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.PointLight, unreal.Vector(2255.0, 235.0, 222.0), rot())
    if desk_light:
        desk_light.set_actor_label("Light_CampCheckDesk")
        desk_light.set_folder_path("0_Lighting")
        if desk_light.point_light_component:
            desk_light.point_light_component.set_intensity(3.5)
            desk_light.point_light_component.set_light_color(unreal.LinearColor(1.0, 0.76, 0.42, 1.0))
            desk_light.point_light_component.set_attenuation_radius(420.0)

    for i in range(10):
        ang = i * 36.0
        rad = math.radians(ang)
        spawn_box("6_Props_Camp", f"Campfire_Stone_{i}",
                  (1950.0 + math.cos(rad) * 112.0, 160.0 + math.sin(rad) * 112.0, 7.0),
                  (0.30, 0.24, 0.14), "stone_dark", yaw=ang, mesh=sphere_mesh,
                  collision=False)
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
    spawn_barrel("6_Props_Camp", "Camp_Barrel_C", 2480.0, 560.0, r=0.52, h=0.88)
    # Street lamps: centre lamp stands south-east of the fire ring in the open
    # yard south of the check desk.  Its 58 cm base plinth (2028-2210 x,
    # -25..33 y) clears CargoStack_0 (y <= -26.9) by 2 cm and the desk roof
    # eave (y >= 35) by 2 cm, while the lantern (z 211..314) hangs 9 cm south
    # of the eave and 18 cm clear of the roof slope.  North lamp east of the
    # wagon with its arm over the tent-row approach.
    # Move camp center lantern away from the CheckDesk SW post to illuminate the south yard & crates cleanly
    spawn_street_lamp("6_Props_Camp", "Camp_Lantern_Center", 1840.0, -205.0, 0.0, 0.0, True)
    spawn_street_lamp("6_Props_Camp", "Camp_Lantern_North", 1915.0, 960.0, 0.0, -90.0, False)

    # =========================================================================
    # 5. West: herbalist shed and garden
    # =========================================================================
    spawn_box("7_Props_Herbalist", "Shed_Floor", (-2100.0, 335.0, 6.0),
              (5.2, 4.1, 0.12), "wood_pale", collision=False)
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
        spawn_box("7_Props_Herbalist", f"Shed_Window_E_{i}_Frame", (-1831.0, wy, 188.0),
                  (0.08, 1.04, 0.90), "timber_dark", collision=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_E_{i}", (-1828.0, wy, 188.0),
                  (0.06, 0.88, 0.74), "cloth_amber", collision=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_E_{i}_Bar", (-1824.0, wy, 188.0),
                  (0.05, 0.08, 0.82), "timber_dark", collision=False,
                  cast_shadow=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_E_{i}_Sill", (-1823.0, wy, 144.0),
                  (0.14, 1.12, 0.08), "timber_dark", collision=False)
    spawn_box("7_Props_Herbalist", "Shed_FrontValance", (-2100.0, 520.0, 270.0),
              (5.05, 0.10, 0.34), "timber_dark", collision=False)
    for i, (px, py) in enumerate(((-2350.0, 520.0), (-1850.0, 520.0))):
        spawn_pillar("7_Props_Herbalist", f"Shed_FrontPost_{i}", px, py, 0.0,
                     height=280.0, yaw=0.0, width_scale=1.28)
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
    # Natural clustered apothecary bottles in varied heights, widths & glass/ceramic hues
    for i, (bx, br, bh, bmat) in enumerate((
        (-2285.0, 0.13, 0.34, "herb"),
        (-2255.0, 0.09, 0.22, "cloth_amber"),
        (-2215.0, 0.11, 0.28, "water_shallow"),
        (-2165.0, 0.14, 0.36, "timber_dark"),
        (-2125.0, 0.09, 0.20, "herb"),
        (-2065.0, 0.12, 0.30, "cloth_amber"),
        (-2025.0, 0.10, 0.24, "water_shallow"),
        (-1970.0, 0.14, 0.32, "timber_dark"),
        (-1935.0, 0.09, 0.22, "herb"),
        (-1905.0, 0.11, 0.27, "cloth_red"),
    )):
        spawn_box("7_Props_Herbalist", f"Shed_Bottle_{i}", (bx, 176.0, 220.0 + bh * 50.0),
                  (br, br, bh), bmat, mesh=cyl_mesh,
                  collision=False, cast_shadow=False)
    # Cozy apothecary floor clutter (clear of Sera at -2100,300 and table at -2100,200)
    spawn_crate("7_Props_Herbalist", "Shed_HerbCrate", -1925.0, 240.0, 12.0, 0.72, 0.65, 0.56, -10.0)
    spawn_barrel("7_Props_Herbalist", "Shed_HerbBasket", -1915.0, 365.0, 12.0, r=0.40, h=0.62)
    spawn_box("7_Props_Herbalist", "Shed_HerbBeam", (-2100.0, 420.0, 272.0),
              (5.0, 0.12, 0.12), "timber_dark", collision=False)
    # Leafy tied 3-sprig hanging herb bundles (inverted cones hanging downward from ropes)
    for i, hx in enumerate((-2280.0, -2175.0, -2015.0, -1910.0)):
        spawn_box("7_Props_Herbalist", f"Shed_HerbRope_{i}", (hx, 420.0, 260.0),
                  (0.025, 0.025, 0.26), "rope", collision=False, cast_shadow=False)
        for bi, (ox, oy, oz, bpitch, broll, bmat) in enumerate((
            (0.0, 0.0, 234.0, 180.0, 0.0, "herb"),
            (-5.5, 3.5, 232.0, 164.0, -14.0, "leaf_light"),
            (5.5, -3.5, 232.0, 196.0, 14.0, "leaf_dark"),
        )):
            spawn_box("7_Props_Herbalist", f"Shed_HangingHerb_{i}_{bi}",
                      (hx + ox, 420.0 + oy, oz),
                      (0.11, 0.09, 0.30), bmat, pitch=bpitch, roll=broll,
                      mesh=cone_mesh, collision=False, cast_shadow=False)
    # Back-wall framed windows & apothecary storage facing the newly opened south herb garden
    for wi, wx in enumerate((-2235.0, -1965.0)):
        spawn_box("7_Props_Herbalist", f"Shed_Window_S_{wi}_Frame", (wx, 132.0, 188.0),
                  (1.04, 0.08, 0.90), "timber_dark", collision=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_S_{wi}_Pane", (wx, 129.0, 188.0),
                  (0.88, 0.06, 0.74), "cloth_amber", collision=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_S_{wi}_Bar", (wx, 126.0, 188.0),
                  (0.07, 0.05, 0.78), "timber_dark", collision=False, cast_shadow=False)
        spawn_box("7_Props_Herbalist", f"Shed_Window_S_{wi}_Sill", (wx, 125.0, 144.0),
                  (1.12, 0.14, 0.08), "timber_dark", collision=False)
    for i, (gx, gy) in enumerate(((-2320.0, -40.0), (-1880.0, -40.0))):
        spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_Soil", (gx, gy, 5.0),
                  (2.2, 1.8, 0.08), "dirt_dark", collision=False)
        for edge_i, (ox, oy, lx, ly) in enumerate((
            (0.0, -0.84, 2.38, 0.10), (0.0, 0.84, 2.38, 0.10),
            (-1.12, 0.0, 0.10, 1.76), (1.12, 0.0, 0.10, 1.76),
        )):
            spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_Border_{edge_i}",
                      (gx + ox * 100.0, gy + oy * 100.0, 11.0),
                      (lx, ly, 0.22), "stone_dark", collision=False)
        # Organic multi-blade herb plants + tiny blossoms (replaces blocky green bricks)
        for row in range(4):
            for col in range(5):
                px = gx - 80.0 + col * 40.0
                py = gy - 54.0 + row * 36.0
                base_yaw = (row * 53.0 + col * 37.0) % 360.0
                for leaf_i in range(3):
                    ang = base_yaw + leaf_i * 120.0
                    rad = math.radians(ang)
                    spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_{row}_{col}_L{leaf_i}",
                              (px + math.cos(rad) * 5.0, py + math.sin(rad) * 5.0, 17.0),
                              (0.05, 0.10, 0.24),
                              "herb" if leaf_i == 0 else ("leaf_light" if leaf_i == 1 else "leaf_dark"),
                              yaw=ang, pitch=22.0, collision=False, cast_shadow=False)
                if (row + col) % 2 == 0:
                    spawn_box("7_Props_Herbalist", f"HerbPlot_{i}_{row}_{col}_Bud",
                              (px, py, 27.0), (0.07, 0.07, 0.07),
                              "cloth_amber" if (row % 2 == 0) else "canvas",
                              mesh=sphere_mesh, collision=False, cast_shadow=False)
        spawn_fence_line("7_Props_Herbalist", f"HerbPlot_{i}_FenceS", gx - 110.0, gy - 92.0,
                         gx + 110.0, gy - 92.0, height=55.0, spacing=110.0,
                         mat_post="timber", mat_rail="timber")
        spawn_fence_line("7_Props_Herbalist", f"HerbPlot_{i}_FenceN", gx - 110.0, gy + 92.0,
                         gx + 110.0, gy + 92.0, height=55.0, spacing=110.0,
                         mat_post="timber", mat_rail="timber")

    # Open, sunlit back herb garden replacing the illogical outdoor bed-in-a-pavilion:
    # stepping stones between the two plots, a stone rain-water trough / herb mortar & firewood stack along the back wall.
    for si, sy in enumerate((85.0, 20.0, -45.0, -110.0)):
        spawn_box("7_Props_Herbalist", f"HerbGarden_Step_{si}", (-2100.0, sy, 6.2),
                  (0.95, 0.46, 0.04), "stone_light", collision=False)
    spawn_box("7_Props_Herbalist", "HerbGarden_StoneBasin", (-2100.0, 92.0, 30.0),
              (0.84, 0.62, 0.60), "stone")
    spawn_box("7_Props_Herbalist", "HerbGarden_BasinWater", (-2100.0, 92.0, 61.5),
              (0.68, 0.46, 0.04), "water_shallow", collision=False, cast_shadow=False)
    for ri, (rx, ry, rsx, rsy) in enumerate((
        (0.0, -27.0, 0.86, 0.09), (0.0, 27.0, 0.86, 0.09),
        (-38.0, 0.0, 0.09, 0.62), (38.0, 0.0, 0.09, 0.62),
    )):
        spawn_box("7_Props_Herbalist", f"HerbGarden_BasinRim_{ri}",
                  (-2100.0 + rx, 92.0 + ry, 64.0), (rsx, rsy, 0.10), "stone_light", collision=False)
    spawn_barrel("7_Props_Herbalist", "HerbGarden_RainBarrel", -1935.0, 102.0, 0.0, r=0.40, h=0.72)
    for fi, (fx, fz) in enumerate(((-2275.0, 14.0), (-2240.0, 14.0), (-2258.0, 34.0))):
        spawn_box("7_Props_Herbalist", f"HerbGarden_Firewood_{fi}", (fx, 102.0, fz),
                  (0.22, 0.22, 0.85), "timber_dark", yaw=90.0, pitch=90.0, mesh=cyl_mesh)
    spawn_fence_line("7_Props_Herbalist", "HerbGarden_SouthFenceW", -2460.0, -175.0, -2170.0, -175.0,
                     height=78.0, spacing=145.0, mat_post="timber_dark", mat_rail="timber")
    spawn_fence_line("7_Props_Herbalist", "HerbGarden_SouthFenceE", -2030.0, -175.0, -1740.0, -175.0,
                     height=78.0, spacing=145.0, mat_post="timber_dark", mat_rail="timber")

    # Deal herb-garden dressing: drying racks west of the shed, still furnace at north yard, apothecary cabinet inside shed.
    for i, rx in enumerate((-2610.0, -2510.0)):
        spawn_deal("7_Props_Herbalist", f"DryingRack_{i}_Deal", "SM_PROP_HerbDryingRack",
                   (rx, 415.0, 0.0), yaw=0.0, scale=2.0, center=(rx, 415.0))
    spawn_deal("7_Props_Herbalist", "Herbalist_StillFurnace_Deal", "SM_KIT_Herb_StillFurnace",
               (-2320.0, 700.0, 0.0), yaw=90.0, scale=2.4)
    spawn_deal("7_Props_Herbalist", "Herbalist_ApothecaryCabinet_Deal", "SM_INT_Herb_ApothecaryCabinet",
               (-2280.0, 300.0, 0.0), yaw=90.0, scale=1.9)
    spawn_barrel("7_Props_Herbalist", "Herbalist_WaterBarrel", -1750.0, 700.0, r=0.52, h=0.92)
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
    # Continuous north wall with unbroken stone plinth & timber framing (fixes the dark central notch/gap)
    spawn_box("8_Props_Market", "Inn_Wall_N", (-360.0, 470.0, 155.0),
              (4.8, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_A", (-535.0, -160.0, 155.0),
              (1.3, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_B", (-175.0, -160.0, 155.0),
              (2.1, 0.35, 3.1), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_W", (-600.0, 155.0, 155.0),
              (0.35, 6.3, 3.1), "plaster")
    spawn_wall_trim("8_Props_Market", "Inn_N_Frame", -360.0, 470.0,
                    470.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_SW_Frame", -535.0, -160.0,
                    130.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_SE_Frame", -175.0, -160.0,
                    210.0, 290.0, 0.35, axis="x")
    spawn_wall_trim("8_Props_Market", "Inn_W_Frame", -600.0, 155.0,
                    610.0, 290.0, 0.35, axis="y")
    # Two framed warm windows on the Inn west facade so it no longer reads as a blank white wall
    for wi, wy in enumerate((45.0, 265.0)):
        spawn_box("8_Props_Market", f"Inn_WindowW_{wi}_Frame", (-621.0, wy, 205.0),
                  (0.08, 0.96, 0.98), "timber_dark", collision=False)
        spawn_box("8_Props_Market", f"Inn_WindowW_{wi}_Pane", (-623.0, wy, 205.0),
                  (0.06, 0.80, 0.82), "cloth_amber", collision=False)
        spawn_box("8_Props_Market", f"Inn_WindowW_{wi}_Bar", (-625.5, wy, 205.0),
                  (0.05, 0.06, 0.86), "timber_dark", collision=False, cast_shadow=False)
        spawn_box("8_Props_Market", f"Inn_WindowW_{wi}_Sill", (-625.0, wy, 154.0),
                  (0.12, 1.04, 0.07), "timber_dark", collision=False)
    spawn_box("8_Props_Market", "Inn_Wall_S_Lintel", (-375.0, -160.0, 274.0),
              (2.0, 0.35, 0.72), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_FillW", (-452.0, -160.0, 120.0),
              (0.45, 0.35, 2.4), "plaster")
    spawn_box("8_Props_Market", "Inn_Wall_S_FillE", (-295.0, -160.0, 120.0),
              (0.48, 0.35, 2.4), "plaster")
    # Low-poly wooden door leaf with iron strap & ring handle replacing whitebox Inn_S_Door
    spawn_deal("8_Props_Market", "Inn_S_Door_Deal", "SM_PROP_WoodGate_Leaf",
               (-375.0, -162.0, 0.0), yaw=90.0, scale=(1.90, 1.88, 2.30),
               center=(-375.0, -162.0), collision=False)
    for i, px in enumerate((-438.0, -312.0)):
        spawn_box("8_Props_Market", f"Inn_DoorFrame_{i}", (px, -182.0, 140.0),
                  (0.14, 0.14, 2.80), "timber_dark", collision=False)
    spawn_box("8_Props_Market", "Inn_DoorFrame_Top", (-375.0, -182.0, 275.0),
              (1.50, 0.14, 0.16), "timber_dark", collision=False)
    for i, (wx, wy, sgn) in enumerate(((-525.0, -181.0, -1.0),
                                        (-475.0, 491.0, 1.0), (-245.0, 491.0, 1.0))):
        spawn_box("8_Props_Market", f"Inn_Window_{i}_Frame", (wx, wy, 205.0),
                  (0.92, 0.08, 0.98), "timber_dark", collision=False)
        spawn_box("8_Props_Market", f"Inn_Window_{i}", (wx, wy + sgn * 2.0, 205.0),
                  (0.76, 0.06, 0.82), "cloth_amber", collision=False)
        spawn_box("8_Props_Market", f"Inn_Window_{i}_Bar", (wx, wy + sgn * 4.5, 205.0),
                  (0.06, 0.05, 0.86), "timber_dark", collision=False,
                  cast_shadow=False)
        spawn_box("8_Props_Market", f"Inn_Window_{i}_Sill", (wx, wy + sgn * 4.0, 154.0),
                  (1.00, 0.12, 0.07), "timber_dark", collision=False)
    # Compact side-door porch using modular timber pillars with stone plinths & knee-braces
    for i, px in enumerate((-465.0, -285.0)):
        spawn_pillar("8_Props_Market", f"Inn_PorchPost_{i}", px, -290.0, 0.0,
                     height=252.0, yaw=0.0, width_scale=1.15)
    spawn_roof("8_Props_Market", "Inn_PorchAwning", -375.0, -230.0, 250.0,
               225.0, 155.0, 38.0, "thatch", thickness=7.0)
    spawn_box("8_Props_Market", "Inn_PorchAwning_Ceiling", (-375.0, -230.0, 247.0),
              (2.16, 1.48, 0.05), "wood_pale", collision=False,
              cast_shadow=False)
    # 4 modular veranda pillars (braces aligned along Y beam; post 1 at y=42 keeps >25 cm clearance from Toma)
    for i, (px, py) in enumerate(((-120.0, -130.0), (-120.0, 42.0),
                                   (-120.0, 260.0), (-120.0, 455.0))):
        spawn_pillar("8_Props_Market", f"Inn_VerandaPost_{i}", px, py, 0.0,
                     height=296.0, yaw=90.0, width_scale=1.05)
    spawn_box("8_Props_Market", "Inn_VerandaBeam", (-120.0, 155.0, 295.0),
              (0.20, 6.2, 0.24), "timber_dark")
    # Interior ceiling tie-beams so the tavern ceiling reads as authentic timber joinery
    for bi, by in enumerate((-30.0, 155.0, 340.0)):
        spawn_box("8_Props_Market", f"Inn_CeilingBeam_{bi}", (-360.0, by, 294.0),
                  (4.8, 0.16, 0.18), "timber_dark", collision=False, cast_shadow=False)
    # Tuck the structural Inn_Roof envelope cleanly inside the centered Deal roof cap to eliminate
    # double-eave clashes and the west-gable sunlight leak while preserving both audit features.
    spawn_roof("8_Props_Market", "Inn_Roof", -340.0, 155.0, 300.0, 520.0, 610.0, 128.0,
               "thatch", thickness=10.0)
    spawn_deal("8_Props_Market", "Inn_RoofCap_Deal", "SM_KIT_Mkt_InnRoofCap",
               (-340.0, 155.0, 302.0), yaw=0.0, scale=(8.0, 8.4, 3.8),
               center=(-340.0, 155.0))
    # Framed tavern signboard hanging cleanly from a braced corner bracket (replaces blank floating tan slab)
    spawn_box("8_Props_Market", "Inn_HangingSign_Arm", (-92.0, 488.0, 272.0),
              (0.95, 0.10, 0.10), "timber_dark", collision=False)
    spawn_box("8_Props_Market", "Inn_HangingSign_Brace", (-112.0, 488.0, 250.0),
              (0.55, 0.08, 0.08), "timber_dark", pitch=45.0, collision=False, cast_shadow=False)
    for ci, cx in enumerate((-75.0, -55.0)):
        spawn_box("8_Props_Market", f"Inn_HangingSign_Chain_{ci}", (cx, 488.0, 252.0),
                  (0.03, 0.03, 0.26), "iron", collision=False, cast_shadow=False)
    spawn_box("8_Props_Market", "Inn_HangingSign_Frame", (-65.0, 488.0, 218.0),
              (0.10, 0.72, 0.52), "timber_dark", collision=False)
    spawn_box("8_Props_Market", "Inn_HangingSign", (-65.0, 488.0, 218.0),
              (0.12, 0.58, 0.38), "cloth_amber", collision=False)
    # Split Deal round tables (0.96 m top, 69 cm tall at scale 2.8) with benches + tabletop tankards
    INN_FLOOR_Z = 10.0
    for i, (tx, ty, by) in enumerate(((-430.0, 250.0, 178.0), (-240.0, 250.0, 178.0), (-430.0, 40.0, -32.0))):
        spawn_deal("8_Props_Market", f"Inn_Table_{i}_Deal", "SM_PROP_RoundTable",
                   (tx, ty, INN_FLOOR_Z), yaw=0.0, scale=2.8)
        spawn_deal("8_Props_Market", f"Inn_Bench_{i}_Deal", "SM_PROP_InnBench",
                   (tx, by, INN_FLOOR_Z), yaw=0.0, scale=2.5)
        spawn_box("8_Props_Market", f"Inn_TableMugA_{i}", (tx - 14.0, ty + 10.0, INN_FLOOR_Z + 76.0),
                  (0.09, 0.09, 0.15), "timber", mesh=cyl_mesh, collision=False, cast_shadow=False)
        spawn_box("8_Props_Market", f"Inn_TableMugB_{i}", (tx + 16.0, ty - 8.0, INN_FLOOR_Z + 74.0),
                  (0.08, 0.08, 0.12), "stone_light", mesh=cyl_mesh, collision=False, cast_shadow=False)
    spawn_barrel("8_Props_Market", "Inn_Barrel", -535.0, 60.0, INN_FLOOR_Z, r=0.48, h=0.84)
    # Deal wine rack placed cleanly off the west wall trim with no edge clipping
    spawn_deal("8_Props_Market", "Inn_WineRack_Deal", "SM_INT_Inn_WineRack",
               (-548.0, 365.0, INN_FLOOR_Z), yaw=90.0, scale=1.9)

    # Deal fabric stalls stocked with cloth bolts, spice jars, and trade goods
    for i, (sx, sy) in enumerate(((505.0, 20.0), (505.0, -170.0))):
        spawn_deal("8_Props_Market", f"Stall{i}_Deal", "SM_KIT_Mkt_FabricStall",
                   (sx, sy, 0.0), yaw=270.0, scale=3.0, center=(sx, sy))
    # Stock Stall 0 (horizontal rolled cloth bolts & jars) and Stall 1 (provisions & jars) on the counter deck (z~88)
    for gi, (gx, gy, gz, gsx, gsy, gsz, gmat, gmesh) in enumerate((
        (455.0, 52.0, 96.0, 0.15, 0.15, 0.42, "cloth_red", cyl_mesh),
        (455.0, 30.0, 96.0, 0.15, 0.15, 0.42, "cloth_blue", cyl_mesh),
        (455.0, 8.0, 96.0, 0.15, 0.15, 0.42, "cloth_amber", cyl_mesh),
        (472.0, -28.0, 98.0, 0.14, 0.14, 0.24, "herb", cyl_mesh),
        (492.0, -18.0, 96.0, 0.12, 0.12, 0.20, "stone_light", cyl_mesh),
        (458.0, -135.0, 100.0, 0.36, 0.32, 0.24, "timber", cube_mesh),
        (458.0, -175.0, 96.0, 0.28, 0.24, 0.18, "cloth_green", cube_mesh),
        (476.0, -206.0, 98.0, 0.16, 0.16, 0.24, "timber_dark", cyl_mesh),
        (498.0, -196.0, 96.0, 0.13, 0.13, 0.20, "cloth_amber", cyl_mesh),
    )):
        spawn_box("8_Props_Market", f"StallGoods_{gi}", (gx, gy, gz),
                  (gsx, gsy, gsz), gmat, pitch=90.0 if gi < 3 else 0.0,
                  mesh=gmesh, collision=False, cast_shadow=False)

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
    # 7. South: smuggler dock, quay, warehouse and pier (coherent harbor layout)
    # =========================================================================
    for i in range(8):
        spawn_box("9_Props_Dock", f"QuayBlock_South_{i}",
                  (-760.0 + i * 310.0, -2805.0, -45.0),
                  (2.9, 0.22, 0.55), "stone_dark", collision=False)

    # Warehouse shifted 90 cm north (cy=-2160, y=-2420..-1900) so:
    #   1) the 160 cm west doorway (y=-2155..-1995) opens straight toward Maren & the dock road,
    #      leaving Chest_DockBribeBox (760,-2240) cleanly sheltered beside the south-west wall under the awning
    #      instead of blocking the doorway;
    #   2) a spacious 3.8 m waterfront apron (y=-2800..-2420) opens up between the warehouse and quay wall
    #      for the harbor crane & waterfront cargo flow.
    spawn_box("9_Props_Dock", "Warehouse_Floor", (1150.0, -2160.0, 5.0),
              (6.6, 5.2, 0.10), "stone_light", collision=False)
    spawn_box("9_Props_Dock", "Warehouse_Wall_W_A", (820.0, -2287.5, 160.0),
              (0.40, 2.65, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_W_B", (820.0, -1947.5, 160.0),
              (0.40, 0.95, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_W_Header", (820.0, -2075.0, 282.0),
              (0.42, 1.65, 0.84), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_E", (1480.0, -2160.0, 160.0),
              (0.40, 5.2, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_N", (1150.0, -1900.0, 160.0),
              (6.6, 0.40, 3.2), "timber")
    spawn_box("9_Props_Dock", "Warehouse_Wall_S", (1150.0, -2420.0, 160.0),
              (6.6, 0.40, 3.2), "timber")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_E", 1480.0, -2160.0,
                    500.0, 300.0, 0.40, axis="y")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_N", 1150.0, -1900.0,
                    640.0, 300.0, 0.40, axis="x")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_S", 1150.0, -2420.0,
                    640.0, 300.0, 0.40, axis="x")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_WA", 820.0, -2287.5,
                    255.0, 300.0, 0.40, axis="y")
    spawn_wall_trim("9_Props_Dock", "Warehouse_Trim_WB", 820.0, -1947.5,
                    85.0, 300.0, 0.40, axis="y")
    for i, py in enumerate((-2158.0, -1992.0)):
        spawn_box("9_Props_Dock", f"Warehouse_DoorPost_{i}", (798.0, py, 146.0),
                  (0.18, 0.16, 2.90), "timber_dark")
    spawn_box("9_Props_Dock", "Warehouse_DoorLintel", (798.0, -2075.0, 286.0),
              (0.18, 1.80, 0.20), "timber_dark")
    # Proud timber-framed cargo windows on East, North & South walls (previously buried inside the 40 cm walls)
    for wi, wy in enumerate((-2280.0, -2040.0)):
        spawn_box("9_Props_Dock", f"Warehouse_WindowE_{wi}_Frame", (1502.0, wy, 212.0),
                  (0.08, 1.04, 0.88), "timber_dark", collision=False)
        spawn_box("9_Props_Dock", f"Warehouse_WindowE_{wi}", (1505.0, wy, 212.0),
                  (0.06, 0.88, 0.72), "cloth_amber", collision=False)
        spawn_box("9_Props_Dock", f"Warehouse_WindowE_{wi}_Bar", (1508.0, wy, 212.0),
                  (0.05, 0.06, 0.76), "iron", collision=False, cast_shadow=False)
    for wi, wx in enumerate((990.0, 1310.0)):
        for side, wy, sgn in (("N", -1878.0, 1.0), ("S", -2442.0, -1.0)):
            spawn_box("9_Props_Dock", f"Warehouse_Window{side}_{wi}_Frame", (wx, wy, 212.0),
                      (1.04, 0.08, 0.88), "timber_dark", collision=False)
            spawn_box("9_Props_Dock", f"Warehouse_Window{side}_{wi}", (wx, wy + sgn * 3.0, 212.0),
                      (0.88, 0.06, 0.72), "cloth_amber", collision=False)
            spawn_box("9_Props_Dock", f"Warehouse_Window{side}_{wi}_Bar", (wx, wy + sgn * 6.0, 212.0),
                      (0.06, 0.05, 0.76), "iron", collision=False, cast_shadow=False)
    spawn_roof("9_Props_Dock", "Warehouse_Roof", 1150.0, -2160.0, 320.0, 700.0, 560.0, 120.0,
               "thatch", thickness=12.0)
    # Sloped dark-timber-framed thatch lean-to awning covering both the entrance (y=-2075) & sheltered chest bay (y=-2240)
    spawn_box("9_Props_Dock", "Warehouse_Awning", (768.0, -2160.0, 268.0),
              (1.38, 4.10, 0.09), "thatch", pitch=14.0, collision=False)
    spawn_box("9_Props_Dock", "Warehouse_AwningFascia", (702.0, -2160.0, 250.0),
              (0.10, 4.16, 0.14), "timber_dark", collision=False)
    for ri, ry in enumerate((-2340.0, -2220.0, -2100.0, -1980.0)):
        spawn_box("9_Props_Dock", f"Warehouse_AwningRafter_{ri}", (768.0, ry, 265.0),
                  (1.36, 0.08, 0.08), "timber_dark", pitch=14.0, collision=False, cast_shadow=False)
    for i, py in enumerate((-2345.0, -1975.0)):
        spawn_box("9_Props_Dock", f"Warehouse_AwningPost_{i}", (716.0, py, 126.0),
                  (0.15, 0.15, 2.52), "timber")
        spawn_box("9_Props_Dock", f"Warehouse_AwningBrace_{i}", (736.0, py, 232.0),
                  (0.55, 0.08, 0.08), "timber_dark", pitch=42.0, collision=False, cast_shadow=False)
    # Single clean lantern framing the warehouse entrance from the north-west approach (no longer crowding PierGate)
    spawn_street_lamp("9_Props_Dock", "Warehouse_Lantern", 715.0, -1870.0, 0.0, 180.0, True)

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
    # West pier railing runs continuously; East pier railing opens a 2.0 m boarding bay (y=-3030..-3230) to the moored skiff
    for j, py in enumerate((-2830.0, -3030.0, -3230.0, -3430.0)):
        spawn_box("9_Props_Dock", f"Pier_RailPost_L_{j}", (365.0, py, 60.0),
                  (0.12, 0.12, 1.10), "timber_dark", mesh=cyl_mesh)
        spawn_box("9_Props_Dock", f"Pier_RailPost_R_{j}", (835.0, py, 60.0),
                  (0.12, 0.12, 1.10), "timber_dark", mesh=cyl_mesh)
    spawn_box("9_Props_Dock", "Pier_RailBeam_L", (365.0, -3130.0, 102.0),
              (0.08, 6.5, 0.08), "timber")
    spawn_box("9_Props_Dock", "Pier_RailBeam_R_N", (835.0, -2930.0, 102.0),
              (0.08, 2.0, 0.08), "timber")
    spawn_box("9_Props_Dock", "Pier_RailBeam_R_S", (835.0, -3330.0, 102.0),
              (0.08, 2.0, 0.08), "timber")
    # Timber boarding gangplank sloping cleanly from the east pier bay down to the moored smuggler skiff
    spawn_box("9_Props_Dock", "Pier_BoardingGangplank", (860.0, -3130.0, -32.0),
              (1.25, 1.05, 0.08), "wood_pale", pitch=-32.0, collision=False)
    for i, (px, py, pz) in enumerate((
        (230.0, -2787.0, 13.0),
        (780.0, -2792.0, 12.0),
        (420.0, -3406.0, 12.0),
    )):
        spawn_deal("9_Props_Dock", f"MooringBollard_{i}_Deal", "SM_PROP_MooringBollard",
                   (px, py, pz), yaw=0.0, scale=3.0)

    # Keep cargo neatly stacked along the west side of the pier so the central walkway & east skiff bay stay clear
    spawn_crate("9_Props_Dock", "Dock_Crate_A", 445.0, -2895.0, 12.0, 0.85, 0.80, 0.76, 10.0)
    spawn_crate("9_Props_Dock", "Dock_Crate_B", 455.0, -2995.0, 12.0, 0.68, 0.68, 0.58, -8.0)
    spawn_barrel("9_Props_Dock", "Dock_Barrel_A", 440.0, -3130.0, 10.0)
    spawn_barrel("9_Props_Dock", "Dock_Barrel_B", 455.0, -3230.0, 10.0, r=0.44, h=0.80)

    # Deal dock dressing inside the shifted Warehouse (y=-2420..-1900)
    WAREHOUSE_FLOOR_Z = 10.0
    spawn_deal("9_Props_Dock", "Warehouse_CargoCover_Deal", "SM_PROP_CargoCoverStack",
               (1180.0, -2260.0, WAREHOUSE_FLOOR_Z), yaw=0.0, scale=2.2)
    spawn_deal("9_Props_Dock", "Warehouse_CargoShelf_Deal", "SM_INT_Dock_CargoShelf",
               (1372.0, -2090.0, WAREHOUSE_FLOOR_Z), yaw=270.0, scale=2.2)
    spawn_box("9_Props_Dock", "Warehouse_ArmsStand", (1300.0, -1975.0, WAREHOUSE_FLOOR_Z + 12.0),
              (1.30, 0.36, 0.24), "timber_dark", collision=False)
    spawn_deal("9_Props_Dock", "Warehouse_SmugglerArms_Deal", "SM_WPN_SmugglerCutlass+GreatSword",
               (1300.0, -1975.0, WAREHOUSE_FLOOR_Z + 20.0), yaw=0.0, scale=1.7)
    spawn_barrel("9_Props_Dock", "Warehouse_Barrel_A", 1390.0, -2335.0, WAREHOUSE_FLOOR_Z, r=0.48, h=0.86)
    spawn_barrel("9_Props_Dock", "Warehouse_Barrel_B", 1320.0, -2355.0, WAREHOUSE_FLOOR_Z, r=0.44, h=0.76)
    spawn_crate("9_Props_Dock", "Warehouse_ExtraCrate", 965.0, -1975.0, WAREHOUSE_FLOOR_Z, 0.85, 0.72, 0.68, 12.0)

    # Flatbed cart parked along the north loading bay of the Warehouse; barrel cluster stacked by the west dock fence
    spawn_deal("9_Props_Dock", "Dock_FlatbedCart_Deal", "SM_VEH_FlatbedCart",
               (420.0, -1815.0, 0.0), yaw=12.0, scale=2.6)
    spawn_deal("9_Props_Dock", "Dock_BarrelCluster_Deal", "SM_PROP_BarrelCoverCluster",
               (165.0, -2500.0, 0.0), yaw=0.0, scale=2.0)

    # Harbor crane placed ON THE WATERFRONT QUAY east of the pier (990,-2710) with yaw=180 so its jib & hook
    # reach straight south (-Y) out over the river above the moored smuggler skiff!
    spawn_deal("9_Props_Dock", "Crane_Deal", "SM_KIT_Dock_Crane",
               (990.0, -2710.0, 0.0), yaw=180.0, scale=4.2)

    # Coherent Smuggler-Pier Gatehouse using modular timber pillars & Deal thatch roof
    for side, px in (("W", 488.0), ("E", 712.0)):
        spawn_pillar("9_Props_Dock", f"PierGate_Post_{side}", px, -2620.0, 0.0,
                     height=290.0, yaw=0.0, width_scale=1.35)
    spawn_box("9_Props_Dock", "PierGate_Lintel", (600.0, -2620.0, 286.0),
              (2.75, 0.36, 0.26), "timber_dark")
    spawn_roof("9_Props_Dock", "PierGate_Roof", 600.0, -2620.0, 298.0, 290.0, 145.0, 46.0,
               "thatch", thickness=8.0)
    # Enclose both flanks of PierGate down to the south quay rails so nobody can simply walk 1m around a locked pier gate
    spawn_fence_line("9_Props_Dock", "PierGate_WingFence_W", 280.0, -2620.0, 480.0, -2620.0,
                     height=150.0, spacing=100.0, mat_post="timber_dark", mat_rail="timber")
    spawn_fence_line("9_Props_Dock", "PierGate_ReturnFence_W", 280.0, -2820.0, 280.0, -2620.0,
                     height=150.0, spacing=100.0, mat_post="timber_dark", mat_rail="timber")
    spawn_fence_line("9_Props_Dock", "PierGate_WingFence_E", 720.0, -2620.0, 880.0, -2620.0,
                     height=150.0, spacing=100.0, mat_post="timber_dark", mat_rail="timber")
    spawn_fence_line("9_Props_Dock", "PierGate_ReturnFence_E", 880.0, -2820.0, 880.0, -2620.0,
                     height=150.0, spacing=100.0, mat_post="timber_dark", mat_rail="timber")
    # Single well-spaced street lamp west of PierGate lighting the gate approach
    spawn_street_lamp("9_Props_Dock", "PierGate_Lantern", 385.0, -2540.0, 0.0, -90.0, True)

    # Smuggler skiff moored neatly parallel alongside the east boarding bay of the pier, right beneath the crane jib
    spawn_deal("11_RiverDetail", "Boat_Smuggler_Deal", "SM_VEH_SmugglerSkiff",
               (935.0, -3130.0, -112.0), yaw=90.0, scale=3.0)
    spawn_deal("11_RiverDetail", "Boat_Ferry_Deal", "SM_VEH_SmugglerSkiff",
               (-1250.0, -3210.0, -112.0), yaw=-12.0, scale=3.0, center=(-1250.0, -3210.0))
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
    # 8. Environment: organic meadows, wilderness vignettes, trees, rocks, reeds
    # =========================================================================
    # Replace the old stark rectangular green carpets with natural oval meadow pads
    # cleanly separated from roads/plazas and never overlapping each other (coplanar_pairs=0).
    for i, (gx, gy, rx, ry, yaw, mat) in enumerate((
        (-2880.0, 1960.0, 15.8, 11.4, 14.0, "grass"),
        (-1680.0, 1680.0, 7.6, 5.8, -18.0, "grass_light"),
        (2160.0, 1980.0, 11.2, 9.6, -12.0, "grass_dark"),
        (1240.0, 1480.0, 6.4, 5.2, 22.0, "grass"),
        (-3020.0, -1960.0, 14.8, 12.2, -16.0, "grass_dark"),
        (-1480.0, -1720.0, 10.6, 8.2, 12.0, "grass"),
        (-3220.0, 320.0, 7.8, 15.6, 4.0, "grass"),
        (2180.0, -1780.0, 11.0, 9.4, 16.0, "grass_dark"),
        (-1120.0, -760.0, 6.2, 4.8, -20.0, "grass_light"),
    )):
        spawn_box("10_Environment", f"Meadow_Pad_{i:02d}",
                  (gx, gy, 0.9), (rx, ry, 0.018),
                  mat, yaw=yaw, mesh=cyl_mesh, collision=False, cast_shadow=False)

    # Environmental storytelling vignettes across the four formerly empty plateau quadrants
    # (all placed well clear of roads, plazas, NPCs and player spawn):
    # A) SW Riverside Woodcutter / Timber Yard (-1420, -1640)
    for li, (lx, ly, lz, lyaw) in enumerate((
        (-1460.0, -1580.0, 16.0, 14.0),
        (-1455.0, -1622.0, 16.0, 12.0),
        (-1458.0, -1600.0, 40.0, 13.0),
    )):
        spawn_box("10_Environment", f"SW_TimberLog_{li}", (lx, ly, lz),
                  (0.32, 0.32, 2.35), "timber_dark" if li == 1 else "timber",
                  yaw=lyaw, pitch=90.0, mesh=cyl_mesh)
    for si, (sx, sy, sr) in enumerate(((-1260.0, -1680.0, 0.56), (-1590.0, -1420.0, 0.48), (-1180.0, -1460.0, 0.52))):
        spawn_box("10_Environment", f"SW_Stump_{si}", (sx, sy, 22.0),
                  (sr, sr, 0.44), "timber_dark", mesh=cyl_mesh)
        spawn_box("10_Environment", f"SW_StumpTop_{si}", (sx, sy, 45.0),
                  (sr * 0.92, sr * 0.92, 0.03), "wood_pale", mesh=cyl_mesh, collision=False)
    spawn_crate("10_Environment", "SW_LumberCrate", -1340.0, -1735.0, 0.0, 0.95, 0.85, 0.72, 22.0)
    spawn_barrel("10_Environment", "SW_LumberBarrel", -1245.0, -1745.0, 0.0, r=0.45, h=0.80)
    spawn_deal("10_Environment", "SW_CampFire_Deal", "SM_PROP_CampfireRing",
               (-1390.0, -1450.0, 0.0), yaw=25.0, scale=1.45, center=(-1390.0, -1450.0))
    spawn_fence_line("10_Environment", "SW_YardFence", -1720.0, -1890.0, -1120.0, -1890.0,
                     height=92.0, spacing=180.0)

    # B) NW Weathered Waystone & Roadside Ruin Corner (-1640, 1580)
    spawn_box("10_Environment", "NW_RuinWall_A", (-1680.0, 1660.0, 58.0),
              (2.8, 0.42, 1.16), "stone", yaw=6.0)
    spawn_box("10_Environment", "NW_RuinWall_B", (-1800.0, 1545.0, 44.0),
              (0.42, 2.2, 0.88), "stone_dark", yaw=6.0)
    spawn_box("10_Environment", "NW_RuinPillar", (-1545.0, 1650.0, 95.0),
              (0.46, 0.46, 1.90), "stone_light")
    spawn_rock("10_Environment", "NW_RuinBoulder_A", -1590.0, 1520.0, 18.0, 0.65, 0.55, 0.45, "rock", True)
    spawn_rock("10_Environment", "NW_RuinBoulder_B", -1750.0, 1410.0, 14.0, 0.52, 0.44, 0.36, "rock_dark", True)

    # C) NE Patrol Clearing & Supply Cache (1780, 1680)
    spawn_deal("10_Environment", "NE_CampFire_Deal", "SM_PROP_CampfireRing",
               (1820.0, 1680.0, 0.0), yaw=0.0, scale=1.55, center=(1820.0, 1680.0))
    spawn_crate("10_Environment", "NE_SupplyCrate", 1965.0, 1740.0, 0.0, 0.90, 0.82, 0.72, -16.0)
    spawn_barrel("10_Environment", "NE_SupplyBarrel", 1970.0, 1615.0, 0.0, r=0.46, h=0.82)

    # D) SE Connected Trail Roadside Accents (waystone cleanly off road corner, barrel cluster, wood fence)
    spawn_box("10_Environment", "SE_TrailWaystone", (1870.0, -755.0, 52.0),
              (0.32, 0.32, 1.04), "stone")
    spawn_box("10_Environment", "SE_TrailWaystoneCap", (1870.0, -755.0, 106.0),
              (0.40, 0.40, 0.09), "stone_light", collision=False)
    spawn_barrel("10_Environment", "SE_TrailBarrel_A", 1420.0, -1140.0, 0.0, r=0.48, h=0.86)
    spawn_barrel("10_Environment", "SE_TrailBarrel_B", 1495.0, -1165.0, 0.0, r=0.42, h=0.74)
    spawn_fence_line("10_Environment", "SE_TrailFence", 1040.0, -1135.0, 1760.0, -1135.0,
                     height=92.0, spacing=180.0)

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
        (1180.0, -1380.0, 0.96, "broadleaf"),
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
        # Additional plateau-margin and far-bank trees to enrich sightlines & horizons
        (-2150.0, -2100.0, 1.12, "broadleaf"),
        (-2980.0, -1620.0, 1.18, "conifer"),
        (-860.0, -2180.0, 0.98, "willow"),
        (-2320.0, 1850.0, 1.08, "broadleaf"),
        (-1380.0, 1980.0, 0.95, "conifer"),
        (1680.0, 2250.0, 1.05, "broadleaf"),
        (2420.0, -1820.0, 1.02, "willow"),
        (1950.0, -2380.0, 0.96, "broadleaf"),
        (-3200.0, 3720.0, 1.05, "conifer"),
        (-1250.0, 3720.0, 0.95, "broadleaf"),
        (850.0, 3720.0, 1.00, "conifer"),
        (2550.0, 3720.0, 0.95, "broadleaf"),
        (-1850.0, -3740.0, 1.00, "willow"),
        (-750.0, -3740.0, 0.95, "conifer"),
        (1550.0, -3740.0, 1.02, "broadleaf"),
        (3150.0, -3740.0, 0.92, "conifer"),
        (3780.0, -1650.0, 1.00, "broadleaf"),
        (3780.0, 150.0, 0.92, "willow"),
        (3780.0, 1500.0, 1.05, "conifer"),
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
        # Keep reeds clear of the pier deck, smuggler skiff berth, bridge, and east water gate landing
        if (260.0 <= rx <= 1040.0 and ry <= -2740.0) or \
           (abs(rx) <= 280.0 and ry >= 2740.0) or \
           (rx >= 2920.0 and -260.0 <= ry <= 260.0):
            continue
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
        ("Light_Herbalist", -2100.0, 300.0, 240.0, unreal.LinearColor(1.0, 0.84, 0.56, 1.0), 4.0, 680.0),
        ("Light_Market", 0.0, 0.0, 320.0, unreal.LinearColor(1.0, 0.80, 0.48, 1.0), 7.0, 950.0),
        ("Light_MarketWest", -500.0, 200.0, 220.0, unreal.LinearColor(1.0, 0.58, 0.24, 1.0), 5.0, 620.0),
        ("Light_Dock", 600.0, -2100.0, 260.0, unreal.LinearColor(0.95, 0.62, 0.24, 1.0), 6.0, 900.0),
        ("Light_Warehouse", 1080.0, -2160.0, 230.0, unreal.LinearColor(0.95, 0.64, 0.26, 1.0), 5.0, 660.0),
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
            # Generic props have no built-in visual styling; keep an invisible
            # interaction volume (hidden in game + no shadow so the default whitebox
            # cube never clips through Deal station meshes at runtime) and disable
            # character step-up so players never climb/wedge onto counters (R7 P0-1/P1-5).
            mesh_comp = prop.get_editor_property("MeshComponent")
            if mesh_comp:
                mesh_comp.set_visibility(False, True)
                mesh_comp.set_hidden_in_game(True, True)
                mesh_comp.set_cast_shadow(False)
                mesh_comp.set_editor_property("can_character_step_up_on", unreal.CanBeCharacterBase.ECB_NO)
                mesh_comp.set_relative_location(
                    unreal.Vector(0.0, 0.0, 45.0), False, False)
                mesh_comp.set_relative_scale3d(unreal.Vector(1.8, 0.72, 0.90))
            for sec_prop in ("VisualLidOrRoofMesh", "VisualLeftPostOrPillar",
                             "VisualRightPostOrPillar", "VisualTrimOrLock", "VisualDetailPlacard"):
                try:
                    sc = prop.get_editor_property(sec_prop)
                    if sc:
                        sc.set_visibility(False, True)
                        sc.set_hidden_in_game(True, True)
                        sc.set_cast_shadow(False)
                except Exception:
                    pass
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
            # Skin the DT "Chest" whitebox with a Deal shell (visual-only so the
            # gameplay actor keeps handling collision and traces).  Disable step-up
            # on MeshComponent so players can never climb onto chest tops and wedge
            # hovering at Z=157 (R7 P0-1).
            mesh_name, shell_scale, ox, oy, hide_whitebox = DEAL_CHEST_SHELLS[prop_id]
            for comp_prop in ("MeshComponent", "VisualLidOrRoofMesh",
                              "VisualLeftPostOrPillar", "VisualRightPostOrPillar",
                              "VisualTrimOrLock", "VisualDetailPlacard"):
                try:
                    c = prop.get_editor_property(comp_prop)
                    if c:
                        c.set_editor_property("can_character_step_up_on", unreal.CanBeCharacterBase.ECB_NO)
                        if hide_whitebox:
                            c.set_visibility(False, True)
                            c.set_hidden_in_game(True, True)
                            c.set_cast_shadow(False)
                except Exception:
                    pass
            rad = math.radians(pyaw)
            cx = px + ox * math.cos(rad) - oy * math.sin(rad)
            cy = py + ox * math.sin(rad) + oy * math.cos(rad)
            spawn_deal("3_Interactables", f"{prop_id}_DealShell", mesh_name,
                       (px, py, 0.0), yaw=pyaw, scale=shell_scale,
                       center=(cx, cy), collision=False)
        elif spec.get("Type") == "Gate" and prop_id == "Gate_RiverBridge":
            # Hide the opaque grey whitebox GateDoorMesh in-game (keeping its collision
            # active until TriggerOpenGate() switches it to ECR_Overlap) so the player
            # sees the transparent iron portcullis of Bridge_RiverGateArch_Deal instead
            # of a solid grey wall slab (R7 P1-4).
            for comp_prop in ("MeshComponent", "GateDoorMesh", "VisualLidOrRoofMesh",
                              "VisualLeftPostOrPillar", "VisualRightPostOrPillar",
                              "VisualTrimOrLock", "VisualDetailPlacard"):
                try:
                    c = prop.get_editor_property(comp_prop)
                    if c:
                        c.set_visibility(False, True)
                        c.set_hidden_in_game(True, True)
                        c.set_cast_shadow(False)
                except Exception:
                    pass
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
