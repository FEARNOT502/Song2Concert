"""Usage flags the cooked game needs (the editor sets them on the fly, a packaged game falls back to the default
checker material instead and logs "missing usage flag ... Default Material will be used in game"):

- M_S2C_LedScreen on instanced meshes: the FOH desk's monitors (S2CFohScreens) and the fan map (S2CFanMap) put it on
  the venues' merged HISMs. They showed their GLB look, then the checker, then nothing.
- M_S2C_FixtureLens on Nanite meshes.

Idempotent. Run, then package:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import unreal

LIB = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
WANT = {
    "/Game/Porting/Materials/M_S2C_LedScreen": ("used_with_instanced_static_meshes", "used_with_nanite"),
    "/Game/Porting/Materials/M_S2C_FixtureLens": ("used_with_nanite", "used_with_instanced_static_meshes"),
}

for path, flags in WANT.items():
    mat = unreal.load_asset(path)
    if not mat:
        raise RuntimeError("missing " + path)
    changed = [f for f in flags if not mat.get_editor_property(f)]
    for f in changed:
        mat.set_editor_property(f, True)
    if changed:
        MEL.recompile_material(mat)
        if not LIB.save_loaded_asset(mat, only_if_is_dirty=False):
            raise RuntimeError("failed to save " + path)
    unreal.log_warning("fix_material_usage: %s %s" % (path, ", ".join(changed) or "already set"))
