"""Walkable collision for the TheaterOp structure: its Nanite fallback at the source triangles.

Interchange leaves a Nanite mesh's fallback target at Auto, which simplifies it heavily (and ignores the percent /
error values); UE builds the walk's collision from that fallback, so floors open up (Tokyo Dome: the concourse behind
six upper-deck vomitories). Same fix as ue5/scripts/fix_dome_collision.py: fallback target PERCENT_TRIANGLES, 100 %.
Only the structure: the walk ignores instanced meshes.

Run after import_scene.py and convert_materials.py (idempotent):
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import time

import unreal

FOLDERS = ("/Game/Porting/TheaterOp/Venue/Structure",)


def main():
    t0 = time.time()
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    changed = kept = 0
    for folder in FOLDERS:
        for data in reg.get_assets_by_path(folder, recursive=True):
            if str(data.asset_class_path.asset_name) != "StaticMesh":
                continue
            mesh = data.get_asset()
            ns = mesh.get_editor_property("nanite_settings")
            if not ns.get_editor_property("enabled"):
                kept += 1
                continue
            if ns.get_editor_property("fallback_target") == unreal.NaniteFallbackTarget.PERCENT_TRIANGLES and ns.get_editor_property("fallback_percent_triangles") >= 1.0:
                kept += 1
                continue
            before = mesh.get_num_triangles(0)
            ns.set_editor_property("fallback_target", unreal.NaniteFallbackTarget.PERCENT_TRIANGLES)
            ns.set_editor_property("fallback_relative_error", 0.0)
            ns.set_editor_property("fallback_percent_triangles", 1.0)
            mesh.modify()
            mesh.set_editor_property("nanite_settings", ns)   # rebuilds the mesh (and its collision)
            unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
            changed += 1
            # every mesh is logged: the log is the check that the fallback grew
            unreal.log("theaterop fix_collision: %s fallback %d -> %d triangles" % (mesh.get_name(), before, mesh.get_num_triangles(0)))
    unreal.log_warning("theaterop fix_collision: %d meshes set to full-detail fallback, %d left as they were, %.0f s" % (changed, kept, time.time() - t0))


main()
