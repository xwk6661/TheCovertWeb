"""Split the two multi-piece BlackRiver ``SM_PACK_*`` GLBs into single props.

The Deal deliverables ship two packs whose connected mesh islands are the
individual props previewed on their reference sheets:

  SM_PACK_CampAndInnFurniture.glb -> PROP_InnBed, PROP_InnBench, PROP_RoundTable
  SM_PACK_RoadAndDockSigns.glb    -> PROP_RoadSignpost, PROP_StreetLamp, PROP_MooringBollard

Each part is written as its own GLB (same flat palette PNG + material) under
ArtSource/Models/BlackRiverDeal/Parts/SM_<Part>.glb so the standard Deal import
pipeline can build one static mesh + palette material instance per prop.

Pivot normalization (so placements can use actor XY as the ground spot):
  * default: bbox centre in XZ, bbox bottom in Y (glTF Y-up)
  * PROP_StreetLamp: centre of the post foot on the ground, so yaw swings the arm

Run with the project Python (needs numpy):
  python Scripts/bake/split_blackriver_deal_packs.py
"""

import json
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC_DIR = os.path.join(ROOT, "ArtSource", "Models", "BlackRiverDeal")
OUT_DIR = os.path.join(SRC_DIR, "Parts")
REPORT_PATH = os.path.join(OUT_DIR, "split_report.json")

CLUSTER_GAP_M = 0.008

# pack file -> {triangle count of the part cluster: part stem}
PACK_SPECS = {
    "SM_PACK_CampAndInnFurniture.glb": {
        1204: "PROP_InnBed",
        184: "PROP_InnBench",
        152: "PROP_RoundTable",
    },
    "SM_PACK_RoadAndDockSigns.glb": {
        72: "PROP_RoadSignpost",
        501: "PROP_StreetLamp",
        1533: "PROP_MooringBollard",
    },
}


def load_glb(path):
    data = open(path, "rb").read()
    magic, _version, length = struct.unpack_from("<4sII", data, 0)
    if magic != b"glTF":
        raise RuntimeError("not a GLB: %s" % path)
    offset = 12
    doc = None
    binary = b""
    while offset < length:
        chunk_len, chunk_type = struct.unpack_from("<I4s", data, offset)
        chunk = data[offset + 8:offset + 8 + chunk_len]
        offset += 8 + chunk_len
        if chunk_type == b"JSON":
            doc = json.loads(chunk.decode("utf-8"))
        elif chunk_type == b"BIN\x00":
            binary = chunk
    if doc is None:
        raise RuntimeError("no JSON chunk: %s" % path)
    return doc, binary


def read_accessor(doc, binary, index, dtype, ncols):
    acc = doc["accessors"][index]
    view = doc["bufferViews"][acc["bufferView"]]
    start = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
    arr = np.frombuffer(binary, dtype=dtype, count=acc["count"] * ncols, offset=start)
    return arr.reshape(acc["count"], ncols) if ncols > 1 else arr


def mesh_islands(doc, binary):
    """Group triangles of the single primitive into welded connected islands."""
    prim = doc["meshes"][0]["primitives"][0]
    pos = read_accessor(doc, binary, prim["attributes"]["POSITION"], np.float32, 3)
    idx = read_accessor(doc, binary, prim["indices"], np.uint32, 1).reshape(-1, 3).astype(np.int64)
    key = pos.view(np.dtype((np.void, pos.shape[1] * pos.dtype.itemsize))).ravel()
    _uniq, inv = np.unique(key, return_inverse=True)
    parent = np.arange(len(_uniq))

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for tri in inv[idx]:
        a, b, c = (find(int(tri[0])), find(int(tri[1])), find(int(tri[2])))
        if a != b:
            parent[b] = a
        a, c = find(a), find(c)
        if a != c:
            parent[c] = a
    roots = np.array([find(inv[t[0]]) for t in idx])
    islands = []
    for root in np.unique(roots):
        tri = idx[roots == root]
        vids = np.unique(tri)
        pts = pos[vids]
        islands.append({"tri": tri, "vids": vids, "min": pts.min(axis=0), "max": pts.max(axis=0)})
    return islands, pos, idx


def cluster_islands(islands, gap):
    parent = list(range(len(islands)))

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for i in range(len(islands)):
        for j in range(i + 1, len(islands)):
            a, b = islands[i], islands[j]
            if np.all(a["min"] - gap <= b["max"]) and np.all(b["min"] - gap <= a["max"]):
                ri, rj = find(i), find(j)
                if ri != rj:
                    parent[rj] = ri
    groups = {}
    for i in range(len(islands)):
        groups.setdefault(find(i), []).append(i)
    return list(groups.values())


def build_part_glb(doc, binary, pos, islands, member_ids, pivot):
    """Return (glb_bytes, info) for one part; positions are re-based on pivot."""
    tris = np.concatenate([islands[i]["tri"] for i in member_ids], axis=0)
    vids = np.unique(tris)
    remap = np.full(int(pos.shape[0]), -1, dtype=np.int64)
    remap[vids] = np.arange(len(vids))
    tris_local = remap[tris]

    prim = doc["meshes"][0]["primitives"][0]
    normals = read_accessor(doc, binary, prim["attributes"]["NORMAL"], np.float32, 3)[vids]
    uvs = read_accessor(doc, binary, prim["attributes"]["TEXCOORD_0"], np.float32, 2)[vids]
    positions = (pos[vids] - pivot[None, :]).astype(np.float32)
    indices = tris_local.astype(np.uint32).reshape(-1)

    img_view = doc["bufferViews"][doc["images"][0]["bufferView"]]
    img_start = img_view.get("byteOffset", 0)
    png = binary[img_start:img_start + img_view["byteLength"]]

    chunks = [positions.tobytes(), normals.tobytes(), uvs.tobytes(), indices.tobytes(), png]
    views = []
    offset = 0
    for data, target in zip(chunks, (34962, 34962, 34962, 34963, None)):
        pad = (-len(data)) % 4
        padded = data + b"\x00" * pad
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target is not None:
            view["target"] = target
        views.append(view)
        offset += len(padded)
    blob = b"".join(
        data + b"\x00" * ((-len(data)) % 4)
        for data in chunks
    )

    out = {
        "asset": {"version": "2.0", "generator": "split_blackriver_deal_packs.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "LowPoly_FlatPalette", "mesh": 0}],
        "meshes": [{"name": "Mesh", "primitives": [{
            "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
            "indices": 3, "material": 0, "mode": 4,
        }]}],
        "materials": doc["materials"],
        "textures": doc["textures"],
        "samplers": doc["samplers"],
        "images": [{"bufferView": 4, "mimeType": "image/png"}],
        "bufferViews": views,
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": int(len(positions)), "type": "VEC3",
             "min": [float(v) for v in positions.min(axis=0)],
             "max": [float(v) for v in positions.max(axis=0)]},
            {"bufferView": 1, "componentType": 5126, "count": int(len(normals)), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": int(len(uvs)), "type": "VEC2"},
            {"bufferView": 3, "componentType": 5125, "count": int(len(indices)), "type": "SCALAR"},
        ],
        "buffers": [{"byteLength": len(blob)}],
    }

    json_bytes = json.dumps(out, separators=(",", ":")).encode("utf-8")
    json_bytes += b" " * ((-len(json_bytes)) % 4)
    glb = b"glTF" + struct.pack("<II", 2, 12 + 8 + len(json_bytes) + 8 + len(blob))
    glb += struct.pack("<I4s", len(json_bytes), b"JSON") + json_bytes
    glb += struct.pack("<I4s", len(blob), b"BIN\x00") + blob

    # UE axes: X = gltf.x, Y = gltf.z, Z = gltf.y (centimetres at scale 1).
    mn, mx = positions.min(axis=0), positions.max(axis=0)
    size_cm = [round(float(mx[0] - mn[0]) * 100.0, 2),
               round(float(mx[2] - mn[2]) * 100.0, 2),
               round(float(mx[1] - mn[1]) * 100.0, 2)]
    center_cm = [round(float((mn[0] + mx[0]) * 0.5) * 100.0, 2),
                 round(float((mn[2] + mx[2]) * 0.5) * 100.0, 2),
                 round(float((mn[1] + mx[1]) * 0.5) * 100.0, 2)]
    info = {
        "triangles": int(len(tris)),
        "vertices": int(len(vids)),
        "mesh_size_cm": size_cm,            # X, Y, Z extents in UE space
        "bounds_center_rel_pivot_cm": center_cm,
    }
    return glb, info


def split_pack(filename, part_by_tris):
    path = os.path.join(SRC_DIR, filename)
    doc, binary = load_glb(path)
    islands, pos, idx = mesh_islands(doc, binary)
    groups = cluster_islands(islands, CLUSTER_GAP_M)
    if len(groups) != len(part_by_tris):
        raise RuntimeError("%s: expected %d parts, found %d" % (filename, len(part_by_tris), len(groups)))
    result = {}
    for members in groups:
        tris = sum(len(islands[i]["tri"]) for i in members)
        if tris not in part_by_tris:
            raise RuntimeError("%s: unexpected cluster with %d triangles" % (filename, tris))
        stem = part_by_tris[tris]
        pts = pos[np.unique(np.concatenate([islands[i]["vids"] for i in members]))]
        mn, mx = pts.min(axis=0), pts.max(axis=0)
        if stem == "PROP_StreetLamp":
            # Pivot at the centre of the post foot (lowest 2 cm of the lamp).
            foot = pts[pts[:, 1] <= mn[1] + 0.02]
            pivot = np.array([float(foot[:, 0].mean()), float(mn[1]), float(foot[:, 2].mean())],
                             dtype=np.float32)
        else:
            pivot = np.array([(mn[0] + mx[0]) * 0.5, mn[1], (mn[2] + mx[2]) * 0.5], dtype=np.float32)
        glb, info = build_part_glb(doc, binary, pos, islands, members, pivot)
        out_name = "SM_%s.glb" % stem
        with open(os.path.join(OUT_DIR, out_name), "wb") as handle:
            handle.write(glb)
        info.update({
            "glb": out_name,
            "source": filename,
            "pivot_gltf_m": [round(float(v), 4) for v in pivot],
        })
        if stem == "PROP_StreetLamp":
            # Hanging lantern head centre (upper cage) relative to the post foot.
            head = pts[(pts[:, 1] > 0.50) & (pts[:, 2] > -0.05)]
            off = head.mean(axis=0) - pivot
            info["lantern_offset_cm"] = [round(float(off[0]) * 100.0, 1),
                                         round(float(off[2]) * 100.0, 1),
                                         round(float(off[1]) * 100.0, 1)]
        result[stem] = info
        print("[SplitPack] %-22s <- %-36s tris=%4d size_cm=%s center_cm=%s%s" % (
            stem, filename, info["triangles"], info["mesh_size_cm"], info["bounds_center_rel_pivot_cm"],
            " lantern_cm=%s" % info["lantern_offset_cm"] if "lantern_offset_cm" in info else ""))
    return result


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    report = {"source_dir": SRC_DIR, "cluster_gap_m": CLUSTER_GAP_M, "parts": {}}
    for filename, part_by_tris in PACK_SPECS.items():
        report["parts"].update(split_pack(filename, part_by_tris))
    with open(REPORT_PATH, "w", encoding="utf-8") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=1)
    print("[SplitPack] parts=%d report=%s" % (len(report["parts"]), REPORT_PATH))
    return 0


if __name__ == "__main__":
    sys.exit(main())