"""Apply Stadium 360 visual quality / temporal noise fixes using Stadium-local LED strip material.

  - M_S2C_Stadium_LedStrip on S_LED_strips_1 (Nanite enabled)
  - Softened prop MIs (Roughness >= 0.78, Metallic * 0.3) in /Game/Porting/Stadium/360/Props/
"""

import unreal

MAP_PATH = "/Game/Maps/Stadium360"
VENUE_DIR = "/Game/Porting/Stadium/360/Venue"
STADIUM_MAT_DIR = "/Game/Porting/Stadium/Materials"
PROP_MI_DIR = "/Game/Porting/Stadium/360/Props"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

STRIP_MESH = "S_LED_strips_1"
PROP_MESHES = (
    "I_deck_led_housing_1", "I_deck_led_housing_2", "I_deck_led_housing_3", "I_deck_led_housing_4",
    "I_footlight_1", "I_footlight_2", "I_footlight_3", "I_footlight_4", "I_footlight_5",
)


def log(msg):
    unreal.log("[stadium360-visuals] " + msg)


def clone_softened_prop_mi(mesh_name, slot_idx, src_mi):
    if not isinstance(src_mi, unreal.MaterialInstance):
        return None
    mi_name = "MI_S2C_Prop_%s_%d" % (mesh_name, slot_idx)
    mi_path = PROP_MI_DIR + "/" + mi_name
    if LIB.does_asset_exist(mi_path):
        mi = unreal.load_asset(mi_path)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            mi_name, PROP_MI_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mi.set_editor_property("parent", src_mi.get_base_material())
        for p in ("BaseColorFactor", "UVOffsetScale", "EmissiveColor"):
            MEL.set_material_instance_vector_parameter_value(
                mi, p, MEL.get_material_instance_vector_parameter_value(src_mi, p))
        for p in ("EmissiveShowLevel",):
            MEL.set_material_instance_scalar_parameter_value(
                mi, p, MEL.get_material_instance_scalar_parameter_value(src_mi, p))
        for p in ("UseVertexColor", "UseBaseColorTexture", "UseMetallicRoughnessTexture", "UseNormalTexture"):
            MEL.set_material_instance_static_switch_parameter_value(
                mi, p, MEL.get_material_instance_static_switch_parameter_value(src_mi, p))
        for p in ("BaseColorTexture", "MetallicRoughnessTexture", "NormalTexture"):
            tex = MEL.get_material_instance_texture_parameter_value(src_mi, p)
            if tex:
                MEL.set_material_instance_texture_parameter_value(mi, p, tex)
        rough = MEL.get_material_instance_scalar_parameter_value(src_mi, "RoughnessFactor")
        metal = MEL.get_material_instance_scalar_parameter_value(src_mi, "MetallicFactor")
        MEL.set_material_instance_scalar_parameter_value(mi, "RoughnessFactor", max(float(rough), 0.78))
        MEL.set_material_instance_scalar_parameter_value(mi, "MetallicFactor", float(metal) * 0.3)
        ov_src = src_mi.get_editor_property("base_property_overrides")
        ov_dst = mi.get_editor_property("base_property_overrides")
        ov_dst.set_editor_property("override_two_sided", True)
        ov_dst.set_editor_property("two_sided", ov_src.get_editor_property("two_sided"))
        mi.set_editor_property("base_property_overrides", ov_dst)
    MEL.update_material_instance(mi)
    LIB.save_loaded_asset(mi)
    return mi


def main():
    strip_mat = unreal.load_asset(STADIUM_MAT_DIR + "/M_S2C_Stadium_LedStrip")
    if not strip_mat:
        raise RuntimeError("Missing /Game/Porting/Stadium/Materials/M_S2C_Stadium_LedStrip")

    meshes = {}
    for asset in LIB.list_assets(VENUE_DIR, recursive=True):
        obj = unreal.load_asset(asset)
        if isinstance(obj, unreal.StaticMesh):
            meshes[obj.get_name()] = obj

    strip_mesh = meshes.get(STRIP_MESH)
    if strip_mesh:
        ns = strip_mesh.get_editor_property("nanite_settings")
        ns.set_editor_property("enabled", True)
        strip_mesh.set_editor_property("nanite_settings", ns)
        strip_mesh.set_material(0, strip_mat)
        LIB.save_loaded_asset(strip_mesh)
        log("strip %s -> M_S2C_Stadium_LedStrip" % STRIP_MESH)

    prop_mis = {}
    for name in PROP_MESHES:
        m = meshes.get(name)
        if not m:
            continue
        slots = m.get_editor_property("static_materials")
        for idx, slot in enumerate(slots):
            src = slot.get_editor_property("material_interface")
            if src and not src.get_name().startswith("MI_S2C_Prop_"):
                mi = clone_softened_prop_mi(name, idx, src)
            elif LIB.does_asset_exist("%s/MI_S2C_Prop_%s_%d" % (PROP_MI_DIR, name, idx)):
                mi = unreal.load_asset("%s/MI_S2C_Prop_%s_%d" % (PROP_MI_DIR, name, idx))
            else:
                mi = None
            if mi:
                m.set_material(idx, mi)
                prop_mis[name] = mi
        LIB.save_loaded_asset(m)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    updated_comps = 0
    for a in actors.get_all_level_actors():
        for comp in a.get_components_by_class(unreal.StaticMeshComponent):
            sm = comp.get_editor_property("static_mesh")
            if not sm:
                continue
            n = sm.get_name()
            if n == STRIP_MESH:
                comp.set_material(0, strip_mat)
                updated_comps += 1
            elif n in prop_mis:
                comp.set_material(0, prop_mis[n])
                updated_comps += 1
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("updated %d level components and saved %s" % (updated_comps, MAP_PATH))


main()
