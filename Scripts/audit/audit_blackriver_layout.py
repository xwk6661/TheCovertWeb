import unreal, math, os

MAP_PATH = "/Game/World/Maps/L_BlackRiverTrade"
unreal.EditorLevelLibrary.load_level(MAP_PATH)
world = unreal.EditorLevelLibrary.get_editor_world()
actors = list(unreal.EditorLevelLibrary.get_all_level_actors())

def tags_of(a):
    return {str(t) for t in a.tags}

IGNORE_TAGS = {"BlackRiverFloor", "ContentFloor", "BlackRiverRiverbed", "MinimalFloor"}

npcs = [a for a in actors if isinstance(a, unreal.CWNPCCharacter)]
smas = [a for a in actors if isinstance(a, unreal.StaticMeshActor)]
props = [a for a in actors if isinstance(a, unreal.CWInteractableActor)]
lights = [a for a in actors if isinstance(a, unreal.Light)]

lines = []
lines.append(f"actors={len(actors)} static_meshes={len(smas)} npcs={len(npcs)} interactables={len(props)} lights={len(lights)}")

# Collect material names used by static meshes.
mat_counts = {}
for sma in smas:
    comp = sma.static_mesh_component
    if not comp:
        continue
    mat = comp.get_material(0)
    name = mat.get_name() if mat else "None"
    mat_counts[name] = mat_counts.get(name, 0) + 1
lines.append("materials=" + repr(sorted(mat_counts.items(), key=lambda kv: -kv[1])[:18]))

# Key feature presence checks. Interactable actors carry a "{ID}_{DisplayName}"
# label, so accept both exact labels and ID-prefixed labels.
labels = {str(a.get_actor_label()) for a in actors}
for key in ("Terrain_TradePlateau", "Water_North", "Water_East", "Water_South", "Bridge_Deck",
            "Pier_Deck", "Checkpoint_Wall_W", "Inn_Roof_SlopeN", "Warehouse_Roof_SlopeN",
            "Station_MarketCounter_DealStation", "Station_HerbalistTable_DealStation",
            "Desk_TaxOffice_DealStation", "Desk_CheckLedger",
            "Board_BlackRiverDecree_DealShell", "Chest_SmugglerCrate_DealShell",
            "Inn_RoofCap_Deal", "Well_Deal", "Watchtower_Deal"):
    present = any(label == key or label.startswith(key + "_") for label in labels)
    lines.append(f"feature {key}: {'YES' if present else 'NO'}")

def bounds2d(a):
    origin, extent = a.get_actor_bounds(False)
    return origin, extent

def circle_box_violation(cx, cy, r, origin, extent):
    minx, maxx = origin.x - extent.x, origin.x + extent.x
    miny, maxy = origin.y - extent.y, origin.y + extent.y
    nx = min(max(cx, minx), maxx)
    ny = min(max(cy, miny), maxy)
    d = math.hypot(cx - nx, cy - ny)
    return d, r - d

violations = []
for npc in npcs:
    npc_loc = npc.get_actor_location()
    cx, cy = npc_loc.x, npc_loc.y
    r = 42.0
    npc_bottom = npc_loc.z - 96.0
    npc_top = npc_loc.z + 96.0
    for sma in smas:
        if tags_of(sma) & IGNORE_TAGS:
            continue
        label = sma.get_actor_label()
        if any(tok in label for tok in ("Water", "Ripple", "Grass", "Reed", "Road_",
                                        "Plaza_", "Edge_", "Mound_", "Bush_", "DriftLog",
                                        "_Floor", "Floor_")):
            continue
        o, e = bounds2d(sma)
        bottom = o.z - e.z
        top = o.z + e.z
        if top < npc_bottom + 12.0 or bottom > npc_top - 25.0:
            continue
        dist, gap = circle_box_violation(cx, cy, r, o, e)
        if gap > 0:
            violations.append((gap, npc.get_actor_label(), label, dist, e.x, e.y, top))
    for prop in props:
        label = prop.get_actor_label()
        if "Gate_" in label:
            continue
        o, e = bounds2d(prop)
        bottom = o.z - e.z
        top = o.z + e.z
        if top < npc_bottom + 12.0 or bottom > npc_top - 25.0:
            continue
        dist, gap = circle_box_violation(cx, cy, r, o, e)
        if gap > 0:
            violations.append((gap, npc.get_actor_label(), label, dist, e.x, e.y, top))

violations.sort(key=lambda v: -v[0])
lines.append(f"npc_clearance_violations={len(violations)}")
for v in violations[:30]:
    lines.append(f"  gap={v[0]:.1f} npc={v[1]} actor={v[2]} dist={v[3]:.1f} ext=({v[4]:.1f},{v[5]:.1f}) top={v[6]:.1f}")

# NPC-NPC distance.
npc_pairs = []
for i, a in enumerate(npcs):
    ao = a.get_actor_location()
    for b in npcs[i+1:]:
        bo = b.get_actor_location()
        d = math.hypot(ao.x - bo.x, ao.y - bo.y)
        if d < 180.0:
            npc_pairs.append((d, a.get_actor_label(), b.get_actor_label()))
lines.append(f"npc_npc_close_pairs={len(npc_pairs)}")
for p in sorted(npc_pairs):
    lines.append(f"  d={p[0]:.1f} {p[1]} <-> {p[2]}")

out = os.path.join(unreal.Paths.project_saved_dir(), "blackriver_layout_report.txt")
open(out, "w", encoding="utf-8").write("\n".join(lines))
print("written", out)
