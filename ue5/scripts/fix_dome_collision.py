"""Walkable collision for the Tokyo Dome venue meshes: their Nanite fallback at full detail.

UE builds a Nanite mesh's collision from its fallback mesh, and Interchange leaves the fallback target at Auto, which
simplifies it heavily (the 24 m concourse slab: 22372 triangles -> 1217) and ignores the percent / error values. The floors are drawn whole by Nanite but their collision loses
triangles: S2CWalk found the 24 m concourse floor open behind six of the upper deck's vomitories (E9, E10, E13, E24,
E28, E42) and the outfield's F8 and F9, and bumps on the field floor. The web model (td-data.js floors, stands.js
prism) covers those places whole, and so does the exported structure.glb. Setting the fallback target to 100 % of
the source triangles makes the collision the model itself. Only the structure: the walk ignores instanced meshes.

Run after import_dome_venue.py (idempotent):
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import time

import unreal

FOLDERS = ("/Game/Porting/TokyoDome/Venue/Structure",)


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
            if changed <= 12 or changed % 50 == 0:
                unreal.log("fix_dome_collision: %s fallback %d -> %d triangles" % (mesh.get_name(), before, mesh.get_num_triangles(0)))
    unreal.log_warning("fix_dome_collision: %d meshes set to full-detail fallback, %d left as they were, %.0f s" % (changed, kept, time.time() - t0))


main()
