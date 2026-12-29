#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""migrate_visual_tables.py —— Phase 1 批次 B2：生成交互物/道具外观数据表与注册表。

真源：Scripts/data/visual_specs.json（由 extract_visual_specs.py 从改造前 C++ 机械抽取）

产出：
    /Game/Data/Interaction/DT_InteractableVisuals  （行结构 FCWInteractableVisualRow，行名 = 枚举名）
    /Game/Data/Interaction/DA_InteractableVisuals
    /Game/Data/Inventory/DT_ItemVisuals            （行结构 FCWItemVisualRow，行名 = 视觉档案 ID）
    /Game/Data/Inventory/DA_ItemVisuals

用法（无头执行，需先编译 TheCovertWeb 模块）：
    UnrealEditor-Cmd.exe <Project>.uproject -run=pythonscript ^
        -script="<Project>/Scripts/migrations/migrate_visual_tables.py" -unattended -nullrhi -nosplash
"""
import json
import pathlib
import unreal

PROJECT_DIR = pathlib.Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
SPEC_PATH = str(PROJECT_DIR / "Scripts/data/visual_specs.json")
RESULT_PATH = str(PROJECT_DIR / "Saved/phase1_visual_result.txt")

INTER_DIR = "/Game/Data/Interaction"
ITEM_DIR = "/Game/Data/Inventory"
INTER_TABLE = "DT_InteractableVisuals"
ITEM_TABLE = "DT_ItemVisuals"
INTER_DA = "DA_InteractableVisuals"
ITEM_DA = "DA_ItemVisuals"

SHAPE_ENUM = {
    "Cube": unreal.CWWhiteboxShape.CUBE,
    "Cylinder": unreal.CWWhiteboxShape.CYLINDER,
    "Plane": unreal.CWWhiteboxShape.PLANE,
    "Sphere": unreal.CWWhiteboxShape.SPHERE,
}

lines = []


def log(msg):
    lines.append(str(msg))
    unreal.log("[P1-VISUAL] " + str(msg))


def make_part(d):
    part = unreal.CWVisualPartSpec()
    part.set_editor_property("part_slot", unreal.Name(d["slot"]))
    if d.get("shape"):
        part.set_editor_property("apply_mesh", True)
        part.set_editor_property("shape", SHAPE_ENUM[d["shape"]])
    has_transform = bool(d.get("loc") or d.get("rot") or d.get("scale"))
    part.set_editor_property("apply_transform", has_transform)
    if d.get("loc"):
        part.set_editor_property("location", unreal.Vector(*d["loc"]))
    if d.get("rot"):
        part.set_editor_property("rotation", unreal.Rotator(*d["rot"]))
    if d.get("scale"):
        part.set_editor_property("scale", unreal.Vector(*d["scale"]))
    part.set_editor_property("world_scale", bool(d.get("worldScale")))
    part.set_editor_property("apply_visibility", d.get("visible") is not None)
    if d.get("visible") is not None:
        part.set_editor_property("visible", bool(d["visible"]))
    part.set_editor_property("apply_material", d.get("color") is not None)
    if d.get("color"):
        part.set_editor_property("color", unreal.LinearColor(*d["color"]))
    if d.get("colorStolen"):
        part.set_editor_property("has_stolen_color", True)
        part.set_editor_property("stolen_color", unreal.LinearColor(*d["colorStolen"]))
    part.set_editor_property("roughness", float(d.get("rough", 0.6)))
    part.set_editor_property("metallic", float(d.get("metal", 0.0)))
    return part


def part_to_json(d):
    """把抽取结果转成 DataTable JSON 行内结构（字段名与 C++ UPROPERTY 严格一致）。"""
    node = {
        "PartSlot": d["slot"],
        "bApplyMesh": bool(d.get("shape")),
        "Shape": d["shape"] or "Cube",
        "bApplyVisibility": d.get("visible") is not None,
        "bVisible": bool(d.get("visible")),
        "bApplyLocation": bool(d.get("loc")),
        "bApplyRotation": bool(d.get("rot")),
        "bApplyScale": bool(d.get("scale")),
        "Location": {"X": (d["loc"] or [0, 0, 0])[0], "Y": (d["loc"] or [0, 0, 0])[1], "Z": (d["loc"] or [0, 0, 0])[2]},
        "Rotation": {"Pitch": (d["rot"] or [0, 0, 0])[0], "Yaw": (d["rot"] or [0, 0, 0])[1], "Roll": (d["rot"] or [0, 0, 0])[2]},
        "Scale": {"X": (d["scale"] or [1, 1, 1])[0], "Y": (d["scale"] or [1, 1, 1])[1], "Z": (d["scale"] or [1, 1, 1])[2]},
        "bWorldScale": bool(d.get("worldScale")),
        "bApplyMaterial": d.get("color") is not None,
        "Color": {"R": (d["color"] or [1, 1, 1, 1])[0], "G": (d["color"] or [1, 1, 1, 1])[1],
                  "B": (d["color"] or [1, 1, 1, 1])[2], "A": (d["color"] or [1, 1, 1, 1])[3]},
        "bHasStolenColor": bool(d.get("colorStolen")),
        "StolenColor": {"R": (d.get("colorStolen") or [1, 0, 0, 1])[0], "G": (d.get("colorStolen") or [1, 0, 0, 1])[1],
                        "B": (d.get("colorStolen") or [1, 0, 0, 1])[2], "A": (d.get("colorStolen") or [1, 0, 0, 1])[3]},
        "Roughness": float(d.get("rough", 0.6)),
        "Metallic": float(d.get("metal", 0.0)),
    }
    return node


def write_datatable_json(path, rows_json):
    pathlib.Path(path).write_text(json.dumps(rows_json, ensure_ascii=False, indent=1), encoding="utf-8")


def recreate_table_from_json(asset_name, dest_dir, row_struct, json_path):
    path = "%s/%s" % (dest_dir, asset_name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        table = unreal.EditorAssetLibrary.load_asset(path)
        if not table:
            raise RuntimeError("加载既有数据表失败: %s" % path)
    else:
        factory = unreal.DataTableFactory()
        factory.set_editor_property("struct", row_struct)
        table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            asset_name, dest_dir, unreal.DataTable, factory)
    if not table:
        raise RuntimeError("创建数据表失败: %s" % path)

    ok = unreal.DataTableFunctionLibrary.fill_data_table_from_json_file(table, json_path)
    if not ok:
        raise RuntimeError("DataTable JSON 导入失败: %s -> %s" % (json_path, path))
    unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
    log("数据表已更新：%s" % path)
    return table


def recreate_table(asset_name, dest_dir, row_struct, rows):
    path = "%s/%s" % (dest_dir, asset_name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)

    factory = unreal.DataTableFactory()
    factory.set_editor_property("struct", row_struct)
    table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        asset_name, dest_dir, unreal.DataTable, factory)
    if not table:
        raise RuntimeError("创建数据表失败: %s" % path)

    for row_name, row_obj in rows:
        table.add_row(unreal.Name(row_name), row_obj)
    unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
    log("数据表已生成：%s（%d 行）" % (path, len(rows)))
    return table


def recreate_da(asset_name, dest_dir, da_class, table):
    path = "%s/%s" % (dest_dir, asset_name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        da = unreal.EditorAssetLibrary.load_asset(path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", da_class)
        da = unreal.AssetToolsHelpers.get_asset_tools().create_asset(asset_name, dest_dir, da_class, factory)
    if not da:
        raise RuntimeError("创建数据资产失败: %s" % path)
    da.set_editor_property("visual_table", table)
    unreal.EditorAssetLibrary.save_loaded_asset(da, only_if_is_dirty=False)
    log("注册表已生成：%s" % path)
    return da


def main():
    spec = json.loads(pathlib.Path(SPEC_PATH).read_text(encoding="utf-8"))

    # ---- 交互物 ----
    inter_struct = unreal.load_object(None, "/Script/TheCovertWeb.CWInteractableVisualRow")
    inter_json = []
    for type_name, spec_row in spec["interactables"].items():
        inter_json.append({"Name": type_name,
                           "Parts": [part_to_json(p) for p in spec_row["parts"]]})
    inter_json_path = str(PROJECT_DIR / "Saved/DT_InteractableVisuals.json")
    write_datatable_json(inter_json_path, inter_json)
    inter_table = recreate_table_from_json(INTER_TABLE, INTER_DIR, inter_struct, inter_json_path)
    recreate_da(INTER_DA, INTER_DIR, unreal.CWInteractableVisualDataAsset, inter_table)

    # ---- 道具 ----
    item_struct = unreal.load_object(None, "/Script/TheCovertWeb.CWItemVisualRow")
    item_json = []
    for profile_name, spec_row in spec["items"].items():
        keywords = spec_row["keywords"]
        item_json.append({
            "Name": profile_name,
            "MatchKeywords": [] if keywords == ["Default"] else keywords,
            "Priority": int(spec_row.get("priority", 0)),
            "Parts": [part_to_json(p) for p in spec_row["parts"]],
        })
    item_json_path = str(PROJECT_DIR / "Saved/DT_ItemVisuals.json")
    write_datatable_json(item_json_path, item_json)
    item_table = recreate_table_from_json(ITEM_TABLE, ITEM_DIR, item_struct, item_json_path)
    recreate_da(ITEM_DA, ITEM_DIR, unreal.CWItemVisualDataAsset, item_table)

    log("完成：交互物 %d 类 / 道具 %d 档案" % (len(inter_json), len(item_json)))


try:
    main()
except Exception as exc:  # noqa: BLE001
    log("失败：%s" % exc)
finally:
    with open(RESULT_PATH, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")
