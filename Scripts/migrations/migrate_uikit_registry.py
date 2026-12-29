#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""migrate_uikit_registry.py —— Phase 1 批次 B：生成 UI 素材语义注册表。

用法（无头执行）：
    UnrealEditor-Cmd.exe <Project>.uproject -run=pythonscript ^
        -script="<Project>/Scripts/migrations/migrate_uikit_registry.py" -unattended -nullrhi -nosplash

产出：
    /Game/Data/UI/DT_UIKitAliases    —— 行结构 FCWUIKitAliasRow，由 Scripts/data/uikit_aliases.csv 导入
    /Game/Data/UI/DA_UIKitRegistry   —— UCWUIKitRegistryDataAsset，AliasTable 指向上述表

幂等：重复执行整体覆盖重建（CSV 为唯一真源）。
"""
import pathlib
import unreal

PROJECT_DIR = pathlib.Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
CSV_PATH = str(PROJECT_DIR / "Scripts/data/uikit_aliases.csv")
DEST_DIR = "/Game/Data/UI"
TABLE_NAME = "DT_UIKitAliases"
REGISTRY_NAME = "DA_UIKitRegistry"
RESULT_PATH = str(PROJECT_DIR / "Saved/phase1_uikit_result.txt")

lines = []


def log(msg):
    lines.append(str(msg))
    unreal.log("[P1-UIKIT] " + str(msg))


def import_alias_table():
    if not pathlib.Path(CSV_PATH).exists():
        raise RuntimeError("CSV 不存在: %s" % CSV_PATH)

    row_struct = unreal.load_object(None, "/Script/TheCovertWeb.CWUIKitAliasRow")
    if not row_struct:
        raise RuntimeError("无法加载行结构 /Script/TheCovertWeb.CWUIKitAliasRow（模块是否已编译？）")

    factory = unreal.CSVImportFactory()
    settings = factory.get_editor_property("automated_import_settings")
    settings.set_editor_property("import_row_struct", row_struct)
    factory.set_editor_property("automated_import_settings", settings)

    task = unreal.AssetImportTask()
    task.set_editor_property("filename", CSV_PATH)
    task.set_editor_property("destination_path", DEST_DIR)
    task.set_editor_property("destination_name", TABLE_NAME)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    task.set_editor_property("factory", factory)

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    table_path = "%s/%s" % (DEST_DIR, TABLE_NAME)
    table = unreal.EditorAssetLibrary.load_asset(table_path)
    if not table:
        raise RuntimeError("CSV 导入后未能加载 %s" % table_path)
    try:
        row_names = table.get_row_names()
        row_count = len(row_names)
    except Exception as exc:  # noqa: BLE001
        log("get_row_names 不可用：%s" % exc)
        row_count = -1
    log("别名表已导入：%s（%d 行）" % (table_path, row_count))
    if row_count == 0:
        raise RuntimeError("别名表为空，CSV 导入可能失败（检查列名与行结构字段是否一致）")
    return table, row_count


def build_registry(table):
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    registry_path = "%s/%s" % (DEST_DIR, REGISTRY_NAME)

    if unreal.EditorAssetLibrary.does_asset_exist(registry_path):
        registry = unreal.EditorAssetLibrary.load_asset(registry_path)
        log("注册表已存在，覆盖字段：%s" % registry_path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.CWUIKitRegistryDataAsset)
        registry = asset_tools.create_asset(REGISTRY_NAME, DEST_DIR, unreal.CWUIKitRegistryDataAsset, factory)
        log("新建注册表：%s" % registry_path)

    if not registry:
        raise RuntimeError("创建/加载 DA_UIKitRegistry 失败")

    registry.set_editor_property("alias_table", table)
    unreal.EditorAssetLibrary.save_loaded_asset(registry, only_if_is_dirty=False)
    log("AliasTable 已挂载并保存")
    return registry


def main():
    table, row_count = import_alias_table()
    registry = build_registry(table)

    # 回读校验：确认表与注册表真的落盘可用
    back = registry.get_editor_property("alias_table")
    log("回读 alias_table = %s" % back)
    if not back:
        raise RuntimeError("注册表 alias_table 回读为空")

    log("完成：DT 行数=%d" % row_count)


try:
    main()
except Exception as exc:  # noqa: BLE001
    log("失败：%s" % exc)
    lines.append("TRACEBACK_DONE")
finally:
    with open(RESULT_PATH, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")
