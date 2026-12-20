"""Rebuild all polished UI WBPs in strict dependency order inside UE 5.9 Editor.

Usage:
    UnrealEditor-Cmd.exe TheCovertWeb.uproject -run=pythonscript ^
        -script="Scripts/ui/rebuild_all_polished_wbps.py" -unattended -nosplash
"""

import os
import runpy
import sys

UI_SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if UI_SCRIPT_DIR not in sys.path:
    sys.path.insert(0, UI_SCRIPT_DIR)

ORDERED_SCRIPTS = [
    "generate_ui_components_wbp.py",
    "generate_hud_subwidgets_wbp.py",
    "generate_hud_root_wbp.py",
    "generate_dialogue_wbp.py",
    "generate_inventory_screen_wbp.py",
    "generate_character_sheet_wbp.py",
    "generate_quest_log_wbp.py",
    "generate_map_wbp.py",
    "generate_pause_menu_wbp.py",
]


def main():
    for script_name in ORDERED_SCRIPTS:
        script_path = os.path.join(UI_SCRIPT_DIR, script_name)
        print(f"\n[UI_POLISH] Running {script_name} ...")
        runpy.run_path(script_path, run_name="__main__")
    print("\n[UI_POLISH] All 7 WBP generator scripts completed successfully.")


if __name__ == "__main__":
    main()
