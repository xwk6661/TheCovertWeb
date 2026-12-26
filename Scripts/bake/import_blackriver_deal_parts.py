"""Import the six split BlackRiverDeal pack props as standalone static meshes.

Source: ArtSource/Models/BlackRiverDeal/Parts/SM_PROP_*.glb (built by
        Scripts/bake/split_blackriver_deal_packs.py)
Output: /Game/World/Environments/BlackRiverDeal/{Meshes,Texures,Materials}
        SM_PROP_InnBed, SM_PROP_InnBench, SM_PROP_RoundTable,
        SM_PROP_RoadSignpost, SM_PROP_StreetLamp, SM_PROP_MooringBollard
        (+ T_BlackRiverDeal_<stem> palettes and MI_BlackRiverDeal_<stem>)

Reuses the helpers of import_blackriver_deal_assets.py so the palettes and
material instances stay on the same master (M_BlackRiverDeal_Palette).

Run (same commandlet flags as the main Deal import):
  UnrealEditor-Cmd.exe TheCovertWeb.uproject -run=pythonscript ^
    -script="Scripts/bake/import_blackriver_deal_parts.py" -unattended -nosplash ^
    -AllowCommandletRendering
"""

import glob
import json
import os
import sys

import unreal

HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else ""
if HERE and HERE not in sys.path:
    sys.path.insert(0, HERE)
import import_blackriver_deal_assets as base  # noqa: E402

PARTS_DIR = os.path.join(base.SRC_DIR, "Parts")
REPORT_PATH = os.path.join(base.PROJECT_ROOT, "Saved", "BlackRiverDeal", "import_parts_report.json")


def main():
    for folder in (base.MESH_DIR, base.TEX_DIR, base.MAT_DIR):
        if not unreal.EditorAssetLibrary.does_directory_exist(folder):
            unreal.EditorAssetLibrary.make_directory(folder)

    files = sorted(glob.glob(os.path.join(PARTS_DIR, "SM_*.glb")))
    if not files:
        raise RuntimeError("no split part GLBs in " + PARTS_DIR)
    print("[DealPartsImport] source=%s count=%d" % (PARTS_DIR, len(files)))

    textures = {}
    for path in files:
        stem = base.asset_stem_from_glb(os.path.basename(path))
        png_bytes, tex_w, tex_h = base.read_glb_palette(path)
        textures[stem] = base.import_palette_texture(stem, png_bytes)
        print("[DealPartsImport] palette %s %dx%d" % (stem, tex_w, tex_h))

    master = base.ensure_master_material(textures[base.asset_stem_from_glb(os.path.basename(files[0]))])
    instances = {}
    for path in files:
        stem = base.asset_stem_from_glb(os.path.basename(path))
        instances[stem] = base.ensure_material_instance(master, stem, textures[stem])
    print("[DealPartsImport] materials ready: %s + %d instances" % (base.MASTER_PATH, len(instances)))

    report = {"source_dir": PARTS_DIR, "parts": {}}
    failures = []
    for path in files:
        stem = base.asset_stem_from_glb(os.path.basename(path))
        try:
            info = base.import_static_mesh(stem, path, instances[stem])
            report["parts"]["SM_" + stem] = info
            print("[DealPartsImport] mesh SM_%s tris=%d bounds_extent=%s origin=%s collision=%s" % (
                stem, info["triangles"], info["extent_cm"], info["origin_cm"], info["collision"]))
        except Exception as exc:  # noqa: BLE001
            failures.append("SM_%s: %r" % (stem, exc))
            print("[DealPartsImport] FAILED SM_%s %r" % (stem, exc))

    # Same cleanup as the main Deal import: the Interchange staging folder
    # (_Scratch/<Mesh>) must not stay behind (content policy forbids empty dirs).
    if unreal.EditorAssetLibrary.does_directory_exist(base.DEST_ROOT + "/_Scratch"):
        try:
            unreal.EditorAssetLibrary.delete_directory(base.DEST_ROOT + "/_Scratch")
        except Exception:
            pass

    os.makedirs(os.path.dirname(REPORT_PATH), exist_ok=True)
    with open(REPORT_PATH, "w", encoding="utf-8") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=1)

    print("[DealPartsImport] done parts=%d failures=%d report=%s" % (
        len(report["parts"]), len(failures), REPORT_PATH))
    if failures:
        raise RuntimeError("Deal parts import failures: " + "; ".join(failures))


if __name__ == "__main__":
    main()