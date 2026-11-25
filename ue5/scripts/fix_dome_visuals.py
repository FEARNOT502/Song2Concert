"""Visual quality fixes for /Game/Maps/TokyoDomeGeneral (Items 7a, 7b, 8a):

  7a. M_S2C_StageDrape on I_masking_1..3: matte velvet (BaseColor ~0.008, Roughness 1, Specular 0)
      to remove sub-pixel specular aliasing on the back drape folds.
  7b. M_S2C_LedStrip on S_LED_strips_1 (Nanite kept enabled, no WPO so truss bars don't z-fight
      against truss chords): palette-tinted restrained luminance; plus higher roughness / lower
      metallic on cloned stage-prop MIs for I_deck_led_housing_1..4 and I_footlight_1..5.
  8a. M_S2C_LedScreen shader update: continuous UV blend at audience distance and 0.60x mip gradient
      scaling to restore sharp text and cover art at A25 under r.ScreenPercentage=75.

Run headless after create_dome_show.py:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import os
import unreal

MAP_PATH = "/Game/Maps/TokyoDomeGeneral"
VENUE_DIR = "/Game/Porting/TokyoDome/Venue"
MAT_DIR = "/Game/Porting/Materials"
PROP_MI_DIR = "/Game/Porting/Show/Props"
SCREEN_MI_DIR = "/Game/Porting/Show/Screens"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

DRAPE_MESHES = ("I_masking_1", "I_masking_2", "I_masking_3")
STRIP_MESH = "S_LED_strips_1"
PROP_MESHES = (
    "I_deck_led_housing_1", "I_deck_led_housing_2", "I_deck_led_housing_3", "I_deck_led_housing_4",
    "I_footlight_1", "I_footlight_2", "I_footlight_3", "I_footlight_4", "I_footlight_5",
)

LED_HLSL = r"""
// the exported planes keep three.js's UVs (v up); the drawn content has its first row at the top
float2 uvc = float2(UV.x, 1.0 - UV.y);
float2 cell = uvc * Pix;
float2 id = floor(cell);
float2 f = frac(cell) - 0.5;
float2 suv = (id + 0.5) / Pix;
float fw = max(length(ddx(cell)), length(ddy(cell)));
// At audience distance, sample continuous UVs instead of snapping to discrete diode centers,
// and pull mip bias sharper (0.60x gradients) to counter 75% internal res + box RT mips.
float2 sampleUv = lerp(suv, uvc, smoothstep(0.35, 1.0, fw));
float2 gx = ddx(uvc) * 0.60, gy = ddy(uvc) * 0.60;
// the content target holds sRGB values (composed like a 2D canvas); decode to linear
float3 cs = saturate(Texture2DSampleGrad(Art, ArtSampler, sampleUv, gx, gy).rgb);
float3 c = lerp(cs / 12.92, pow((cs + 0.055) / 1.055, 2.4), step(0.04045, cs));
float diode = 1.0 - smoothstep(0.26, 0.4, length(f));
float mask = lerp(diode * 2.4, 1.0, smoothstep(0.35, 1.2, fw));
float2 mcell = frac(cell / 128.0);
float seam = 1.0 - 0.35 * (step(mcell.x, 0.5 / 128.0) + step(mcell.y, 0.5 / 128.0)) * (1.0 - smoothstep(0.5, 2.0, fw));
float3 lvl = c * Bright * (0.92 + 0.12 * Pulse) * Expo;
float3 o = max(lvl - 0.75, 0.0);
lvl = min(lvl, 0.75) + o / (1.0 + o / 0.4);
float3 col = lvl * mask * seam + 0.004 * (1.0 - mask * 0.5);
col *= 1.0 - House * 0.45;
return col * Gain;
"""


def log(msg):
    unreal.log("[dome-visuals] " + msg)


def _set(obj, props):
    for k, v in props.items():
        obj.set_editor_property(k, v)
    return obj


def new_material(name):
    path = MAT_DIR + "/" + name
    if LIB.does_asset_exist(path):
        mat = unreal.load_asset(path)
        MEL.delete_all_material_expressions(mat)
        return mat
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())


def link(a, ao, b, bi):
    if not MEL.connect_material_expressions(a, ao, b, bi):
        raise RuntimeError("connect %s.%s -> %s.%s failed" % (a.get_name(), ao, b.get_name(), bi))


def custom(mat, x, y, code, inputs, out=unreal.CustomMaterialOutputType.CMOT_FLOAT3, desc=""):
    c = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("code", code)
    c.set_editor_property("output_type", out)
    c.set_editor_property("description", desc)
    ins = []
    for n in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    return c


def build_stage_drape_material():
    mat = new_material("M_S2C_StageDrape")
    _set(mat, {
        "shading_model": unreal.MaterialShadingModel.MSM_DEFAULT_LIT,
        "blend_mode": unreal.BlendMode.BLEND_OPAQUE,
        "two_sided": True,
        "used_with_instanced_static_meshes": True,
        "used_with_nanite": True,
    })
    bc = _set(MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -350, -150),
              {"constant": unreal.LinearColor(0.008, 0.008, 0.009, 1.0)})
    rough = _set(MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -350, 0), {"r": 1.0})
    metal = _set(MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -350, 80), {"r": 0.0})
    spec = _set(MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -350, 160), {"r": 0.0})
    MEL.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("failed to save M_S2C_StageDrape")
    return mat


def build_led_strip_material(mpc):
    mat = new_material("M_S2C_LedStrip")
    _set(mat, {
        "shading_model": unreal.MaterialShadingModel.MSM_UNLIT,
        "blend_mode": unreal.BlendMode.BLEND_OPAQUE,
        "two_sided": False,
        "used_with_nanite": True,
    })

    def ex(cls, x, y, **props):
        return _set(MEL.create_material_expression(mat, cls, x, y), props)

    world_pos = ex(unreal.MaterialExpressionWorldPosition, -950, -320)

    em_in = {
        "WorldPos": world_pos,
        "PalA": ex(unreal.MaterialExpressionCollectionParameter, -950, 20, collection=mpc, parameter_name="PalA"),
        "PalB": ex(unreal.MaterialExpressionCollectionParameter, -950, 100, collection=mpc, parameter_name="PalB"),
        "Show": ex(unreal.MaterialExpressionCollectionParameter, -950, 180, collection=mpc, parameter_name="Show"),
        "Energy": ex(unreal.MaterialExpressionCollectionParameter, -950, 260, collection=mpc, parameter_name="Energy"),
        "Kick": ex(unreal.MaterialExpressionCollectionParameter, -950, 340, collection=mpc, parameter_name="Kick"),
        "Time": ex(unreal.MaterialExpressionCollectionParameter, -950, 420, collection=mpc, parameter_name="Time"),
    }
    em = custom(mat, -550, 150, """
float pulse = 0.5 + 0.5 * sin(Time * 0.35 + WorldPos.x * 0.001 + WorldPos.y * 0.001);
float3 tint = lerp(PalA.rgb, PalB.rgb, pulse);
float mx = max(tint.r, max(tint.g, tint.b));
tint = mx > 1e-4 ? tint / mx : float3(1.0, 1.0, 1.0);
float lvl = 0.04 + (0.28 + 0.18 * Energy + 0.14 * Kick) * Show;
return tint * lvl;
""", list(em_in), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "LedStripPalette")
    for k, src in em_in.items():
        link(src, "", em, k)
    MEL.connect_material_property(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("failed to save M_S2C_LedStrip")
    return mat


def update_led_screen_material(mpc):
    path = MAT_DIR + "/M_S2C_LedScreen"
    if not LIB.does_asset_exist(path):
        raise RuntimeError("missing " + path)
    mat = unreal.load_asset(path)
    MEL.delete_all_material_expressions(mat)
    _set(mat, {"shading_model": unreal.MaterialShadingModel.MSM_UNLIT, "used_with_nanite": True})

    def ex(cls, x, y, **props):
        return _set(MEL.create_material_expression(mat, cls, x, y), props)

    inputs = {
        "UV": ex(unreal.MaterialExpressionTextureCoordinate, -900, -300),
        "Art": ex(unreal.MaterialExpressionTextureObjectParameter, -900, -200, parameter_name="Art",
                  texture=unreal.load_asset("/Engine/EngineResources/Black")),
        "Pix": ex(unreal.MaterialExpressionVectorParameter, -900, -60, parameter_name="Pix",
                  default_value=unreal.LinearColor(4000, 2000, 0, 0)),
        "Bright": ex(unreal.MaterialExpressionScalarParameter, -900, 60, parameter_name="Bright", default_value=1.85),
        "Expo": ex(unreal.MaterialExpressionScalarParameter, -900, 140, parameter_name="Expo", default_value=1.0),
        "Gain": ex(unreal.MaterialExpressionScalarParameter, -900, 220, parameter_name="Gain", default_value=1.0),
        "Pulse": ex(unreal.MaterialExpressionCollectionParameter, -900, 300, collection=mpc, parameter_name="ScreenGlow"),
        "House": ex(unreal.MaterialExpressionCollectionParameter, -900, 380, collection=mpc, parameter_name="House"),
    }
    c = custom(mat, -500, 0, LED_HLSL, list(inputs), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "LedScreen")
    for n, e in inputs.items():
        link(e, "", c, n)
    MEL.connect_material_property(c, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("failed to save M_S2C_LedScreen")
    for asset in LIB.list_assets(SCREEN_MI_DIR, recursive=False):
        obj = unreal.load_asset(asset)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            MEL.update_material_instance(obj)
            LIB.save_loaded_asset(obj)
    return mat


def clone_softened_prop_mi(mesh_name, slot_idx, src_mi):
    if not isinstance(src_mi, unreal.MaterialInstance):
        return None
    mi_name = "MI_S2C_Prop_%s_%d" % (mesh_name, slot_idx)
    mi_path = PROP_MI_DIR + "/" + mi_name
    already = LIB.does_asset_exist(mi_path)
    if already:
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
    drape_mat = build_stage_drape_material()
    strip_mat = build_led_strip_material(mpc)
    update_led_screen_material(mpc)

    meshes = {}
    for asset in LIB.list_assets(VENUE_DIR, recursive=True):
        obj = unreal.load_asset(asset)
        if isinstance(obj, unreal.StaticMesh):
            meshes[obj.get_name()] = obj

    for name in DRAPE_MESHES:
        m = meshes.get(name)
        if not m:
            raise RuntimeError("missing drape mesh " + name)
        m.set_material(0, drape_mat)
        LIB.save_loaded_asset(m)
        log("drape %s -> M_S2C_StageDrape" % name)

    strip_mesh = meshes.get(STRIP_MESH)
    if not strip_mesh:
        raise RuntimeError("missing strip mesh " + STRIP_MESH)
    ns = strip_mesh.get_editor_property("nanite_settings")
    ns.set_editor_property("enabled", True)
    strip_mesh.set_editor_property("nanite_settings", ns)
    strip_mesh.set_material(0, strip_mat)
    LIB.save_loaded_asset(strip_mesh)
    log("strip %s -> M_S2C_LedStrip (nanite on)" % STRIP_MESH)

    prop_mis = {}
    for name in PROP_MESHES:
        m = meshes.get(name)
        if not m:
            log("warning: prop mesh missing " + name)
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
        log("prop %s -> softened rough>=0.78 metal*0.3" % name)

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
