"""Apply Stadium visual quality / temporal noise fixes using READ-ONLY shared materials.

  - M_S2C_StageDrape on I_masking_1..3
  - M_S2C_LedStrip on S_LED_strips_1 (Nanite enabled)
  - Softened prop MIs (Roughness >= 0.78, Metallic * 0.3) in /Game/Porting/Stadium/Props/
"""

import unreal

MAP_PATH = "/Game/Maps/Stadium"
VENUE_DIR = "/Game/Porting/Stadium/Venue"
MAT_DIR = "/Game/Porting/Materials"
STADIUM_MAT_DIR = "/Game/Porting/Stadium/Materials"
PROP_MI_DIR = "/Game/Porting/Stadium/Props"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

DRAPE_MESHES = ("I_masking_1", "I_masking_2", "I_masking_3")
STRIP_MESH = "S_LED_strips_1"
PROP_MESHES = (
    "I_deck_led_housing_1", "I_deck_led_housing_2", "I_deck_led_housing_3", "I_deck_led_housing_4",
    "I_footlight_1", "I_footlight_2", "I_footlight_3", "I_footlight_4", "I_footlight_5",
)


def log(msg):
    unreal.log("[stadium-visuals] " + msg)


def _set(obj, props):
    for k, v in props.items():
        obj.set_editor_property(k, v)
    return obj


def build_stadium_led_strip_material(mpc):
    """Build Stadium-local M_S2C_Stadium_LedStrip (shared M_S2C_LedStrip has broken LedStripHoldWidth WorldPos pin)."""
    name = "M_S2C_Stadium_LedStrip"
    path = STADIUM_MAT_DIR + "/" + name
    if LIB.does_asset_exist(path):
        mat = unreal.load_asset(path)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, STADIUM_MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    _set(mat, {
        "shading_model": unreal.MaterialShadingModel.MSM_UNLIT,
        "blend_mode": unreal.BlendMode.BLEND_OPAQUE,
        "two_sided": False,
        "used_with_nanite": True,
    })

    def ex(cls, x, y, **props):
        return _set(MEL.create_material_expression(mat, cls, x, y), props)

    em_in = {
        "WorldPos": ex(unreal.MaterialExpressionWorldPosition, -950, -320),
        "PalA": ex(unreal.MaterialExpressionCollectionParameter, -950, 20, collection=mpc, parameter_name="PalA"),
        "PalB": ex(unreal.MaterialExpressionCollectionParameter, -950, 100, collection=mpc, parameter_name="PalB"),
        "Show": ex(unreal.MaterialExpressionCollectionParameter, -950, 180, collection=mpc, parameter_name="Show"),
        "Energy": ex(unreal.MaterialExpressionCollectionParameter, -950, 260, collection=mpc, parameter_name="Energy"),
        "Kick": ex(unreal.MaterialExpressionCollectionParameter, -950, 340, collection=mpc, parameter_name="Kick"),
        "Time": ex(unreal.MaterialExpressionCollectionParameter, -950, 420, collection=mpc, parameter_name="Time"),
    }
    c = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, -550, 150)
    c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    c.set_editor_property("description", "StadiumLedStripPalette")
    c.set_editor_property("code", """
float pulse = 0.5 + 0.5 * sin(Time * 0.35 + WorldPos.x * 0.001 + WorldPos.y * 0.001);
float3 tint = lerp(PalA.rgb, PalB.rgb, pulse);
float mx = max(tint.r, max(tint.g, tint.b));
tint = mx > 1e-4 ? tint / mx : float3(1.0, 1.0, 1.0);
float lvl = 0.04 + (0.28 + 0.18 * Energy + 0.14 * Kick) * Show;
return tint * lvl;
""")
    ins = []
    for k in em_in:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", k)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    for k, src in em_in.items():
        if not MEL.connect_material_expressions(src, "", c, k):
            raise RuntimeError("connect %s failed" % k)
    MEL.connect_material_property(c, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("failed to save " + path)
    return mat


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
    mpc = unreal.load_asset(MPC_PATH)
    drape_mat = unreal.load_asset(MAT_DIR + "/M_S2C_StageDrape")
    if not drape_mat or not mpc:
        raise RuntimeError("Missing shared M_S2C_StageDrape or MPC_S2CShow")
    strip_mat = build_stadium_led_strip_material(mpc)

    meshes = {}
    for asset in LIB.list_assets(VENUE_DIR, recursive=True):
        obj = unreal.load_asset(asset)
        if isinstance(obj, unreal.StaticMesh):
            meshes[obj.get_name()] = obj

    for name in DRAPE_MESHES:
        m = meshes.get(name)
        if m:
            m.set_material(0, drape_mat)
            LIB.save_loaded_asset(m)
            log("drape %s -> M_S2C_StageDrape" % name)

    strip_mesh = meshes.get(STRIP_MESH)
    if strip_mesh:
        ns = strip_mesh.get_editor_property("nanite_settings")
        ns.set_editor_property("enabled", True)
        strip_mesh.set_editor_property("nanite_settings", ns)
        strip_mesh.set_material(0, strip_mat)
        LIB.save_loaded_asset(strip_mesh)
        log("strip %s -> M_S2C_LedStrip" % STRIP_MESH)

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
            if n in DRAPE_MESHES:
                comp.set_material(0, drape_mat)
                updated_comps += 1
            elif n == STRIP_MESH:
                comp.set_material(0, strip_mat)
                updated_comps += 1
            elif n in prop_mis:
                comp.set_material(0, prop_mis[n])
                updated_comps += 1
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("updated %d level components and saved %s" % (updated_comps, MAP_PATH))


main()
