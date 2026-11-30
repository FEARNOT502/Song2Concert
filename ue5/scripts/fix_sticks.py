"""Every venue's light-stick material (M_S2C_Stick, made by each show script): steadier while the view turns, and
KSPO DOME's brighter.

- Responsive AA on: the sticks are a few pixels each, additive; with TSR at 75 % they lost their history and blinked
  out while the camera turned. Responsive AA tells TSR to lean on the current frame for them.
- The smallest stick on screen 2.2 -> 3.0 px (the same clamp in the size and the colour code), fewer sub-pixel dots.
- KSPO DOME (both modes): the sticks x1.7 (the user found them too dark).

Run after any venue's create_show (idempotent):
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import unreal

LIB = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
GAIN = {"/Game/Porting/KspoDome/": 1.7, "/Game/Porting/KspoDome360/": 1.7}


def main():
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    done = 0
    for data in reg.get_assets_by_path("/Game/Porting", recursive=True):
        if str(data.asset_name) != "M_S2C_Stick" or str(data.asset_class_path.asset_name) != "Material":
            continue
        path = str(data.package_name)
        mat = data.get_asset()
        gain = next((g for prefix, g in GAIN.items() if path.startswith(prefix)), 1.0)
        changed = []
        if not mat.get_editor_property("enable_responsive_aa"):
            mat.set_editor_property("enable_responsive_aa", True)
            changed.append("responsive AA")
        # the Custom nodes' HLSL (the size and the colour code)
        for ex in _custom_nodes(mat):
            code = ex.get_editor_property("code")
            new = code.replace("clamp(px, 2.2, 7.0)", "clamp(px, 3.0, 7.0)")
            if gain != 1.0 and "S2C_STICK_GAIN" not in new:
                new = new.replace("return light * lerp(1.0, 1.9", "return light * %.2f /*S2C_STICK_GAIN*/ * lerp(1.0, 1.9" % gain)
                new = new.replace("return flash * (1.0 - 0.60 * House)", "return flash * %.2f /*S2C_STICK_GAIN*/ * (1.0 - 0.60 * House)" % gain)
            if new != code:
                ex.set_editor_property("code", new)
                changed.append("code")
        if changed:
            MEL.recompile_material(mat)
            LIB.save_loaded_asset(mat)
            done += 1
        unreal.log_warning("fix_sticks: %s gain %.1f: %s" % (path, gain, ", ".join(changed) or "already done"))
    unreal.log_warning("fix_sticks: %d materials changed" % done)


def _custom_nodes(mat):
    """The Custom nodes feeding the material's outputs (the colour into Emissive, the size into World Position Offset)."""
    out, seen = [], set()
    stack = [MEL.get_material_property_input_node(mat, p) for p in
             (unreal.MaterialProperty.MP_EMISSIVE_COLOR, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)]
    while stack:
        ex = stack.pop()
        if not ex or ex.get_name() in seen:
            continue
        seen.add(ex.get_name())
        if isinstance(ex, unreal.MaterialExpressionCustom):
            out.append(ex)
        stack.extend(MEL.get_inputs_for_material_expression(mat, ex) or [])
    return out


main()
