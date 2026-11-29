"""Build Stadium-specific shaders under /Game/Porting/Stadium/Materials/:
  1. M_S2C_Stadium_NightSky: London night sky gradient + drifting low city-lit clouds + subtle stars
  2. M_S2C_Stadium_Arch:     Wembley Arch lattice cutout (opacity mask) + floodlit lit surface
"""

import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium", "venue.json")
VENUE_DIR = "/Game/Porting/Stadium/Venue"
MAT_DIR = "/Game/Porting/Stadium/Materials"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

SKY_HLSL = r"""
struct S2CSky
{
    float hash3(float3 p)
    {
        p = frac(p * 0.3183099 + 0.1) * 17.0;
        return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
    }
    float noise3(float3 x)
    {
        float3 i = floor(x), f = frac(x);
        f = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(lerp(hash3(i), hash3(i + float3(1, 0, 0)), f.x),
                         lerp(hash3(i + float3(0, 1, 0)), hash3(i + float3(1, 1, 0)), f.x), f.y),
                    lerp(lerp(hash3(i + float3(0, 0, 1)), hash3(i + float3(1, 0, 1)), f.x),
                         lerp(hash3(i + float3(0, 1, 1)), hash3(i + float3(1, 1, 1)), f.x), f.y), f.z);
    }
    float3 eval(float3 WorldPos, float T)
    {
        float3 d = normalize(WorldPos);
        // UE +Z up, +X/+Y horizontal (matches web +Y up, xz horizontal)
        float y = d.z;
        float3 horizon = float3(0.16, 0.085, 0.05);
        float3 zenith = float3(0.004, 0.007, 0.02);
        float3 c = lerp(horizon, zenith, smoothstep(-0.02, 0.55, y));
        float2 p = d.xy / max(y + 0.15, 0.05);
        float n = noise3(float3(p * 0.06 + float2(T * 0.002, 0.0), 0.3) * 10.0);
        float n2 = noise3(float3(p * 0.17 - float2(0.0, T * 0.003), 0.7) * 10.0);
        float cl = smoothstep(0.45, 0.8, n * 0.7 + n2 * 0.45) * smoothstep(0.0, 0.25, y);
        c = lerp(c, float3(0.1, 0.06, 0.05) * (0.6 + 0.8 * n2), cl * 0.85);
        // subtle overhead starfield (stadium.js:141-148)
        float2 sg = d.xy / max(y + 0.35, 0.2) * 180.0;
        float2 si = floor(sg), sf = frac(sg) - 0.5;
        float sr = hash3(float3(si, 3.1));
        float star = step(0.992, sr) * smoothstep(0.38, 0.05, length(sf)) * smoothstep(0.16, 0.45, y) * (1.0 - cl);
        c += float3(0.45, 0.48, 0.55) * star;
        // web ShaderMaterial outputs without sRGB->linear curve; convert to linear for UE HDR pipeline
        return pow(max(c, 0.0), 2.2);
    }
};
S2CSky Sky;
return Sky.eval(WorldPos, T);
"""

ARCH_MASK_HLSL = r"""
float2 p = float2(UV.x * 520.0, UV.y * 8.0);
float2 a = abs(frac(float2(p.x + p.y, p.x - p.y) * 0.5) - 0.5);
float bar = min(a.x, a.y);
float ring = abs(frac(p.x * 0.5) - 0.5);
return (bar <= 0.09 || ring <= 0.06) ? 1.0 : 0.0;
"""


def log(msg):
    unreal.log("[stadium-sky-arch] " + msg)


def new_material(name):
    path = MAT_DIR + "/" + name
    if LIB.does_asset_exist(path):
        m = unreal.load_asset(path)
        MEL.delete_all_material_expressions(m)
        return m
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())


def ex(mat, cls, x, y, **props):
    node = MEL.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        node.set_editor_property(k, v)
    return node


def link(a, ao, b, bi):
    if not MEL.connect_material_expressions(a, ao, b, bi):
        raise RuntimeError("connect %s.%s -> %s.%s failed" % (a.get_name(), ao, b.get_name(), bi))


def custom(mat, x, y, code, inputs, out_type, desc):
    c = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("code", code)
    c.set_editor_property("output_type", out_type)
    c.set_editor_property("description", desc)
    ins = []
    for n in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    return c


def build_night_sky(mpc):
    mat = new_material("M_S2C_Stadium_NightSky")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_nanite", False)
    wp = ex(mat, unreal.MaterialExpressionWorldPosition, -700, -100)
    t = ex(mat, unreal.MaterialExpressionCollectionParameter, -700, 80, collection=mpc, parameter_name="Time")
    c = custom(mat, -350, 0, SKY_HLSL, ["WorldPos", "T"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, "NightSky")
    link(wp, "", c, "WorldPos")
    link(t, "", c, "T")
    MEL.connect_material_property(c, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def build_arch():
    mat = new_material("M_S2C_Stadium_Arch")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_nanite", False)
    bc = ex(mat, unreal.MaterialExpressionConstant3Vector, -400, -250, constant=unreal.LinearColor(0.5841, 0.5972, 0.6172, 1.0))
    rough = ex(mat, unreal.MaterialExpressionConstant, -400, -100, r=0.75)
    metal = ex(mat, unreal.MaterialExpressionConstant, -400, -20, r=0.10)
    em = ex(mat, unreal.MaterialExpressionConstant3Vector, -400, 80, constant=unreal.LinearColor(0.3231 * 0.18, 0.3515 * 0.18, 0.4020 * 0.18, 1.0))
    uv = ex(mat, unreal.MaterialExpressionTextureCoordinate, -700, 220)
    mask_node = custom(mat, -350, 220, ARCH_MASK_HLSL, ["UV"], unreal.CustomMaterialOutputType.CMOT_FLOAT1, "ArchLatticeMask")
    link(uv, "", mask_node, "UV")
    MEL.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(mask_node, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def main():
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    mpc = unreal.load_asset(MPC_PATH)
    sky_mat = build_night_sky(mpc)
    arch_mat = build_arch()

    sky_names, arch_names = set(), set()
    for name, facts in venue["meshes"].items():
        if any(m.get("shaderKind") == "nightSky" for m in facts.get("materials", [])):
            sky_names.add(name)
        bbox = facts.get("bbox")
        if any(m.get("shaderKind") == "arch" for m in facts.get("materials", [])) or (
            facts.get("geoType") == "TubeGeometry" and bbox and bbox[4] > 120.0
        ):
            arch_names.add(name)

    if not sky_names or not arch_names:
        raise RuntimeError("Missing sky (%s) or arch (%s) mesh in venue.json" % (sky_names, arch_names))

    for asset in LIB.list_assets(VENUE_DIR, recursive=True):
        mesh = unreal.load_asset(asset)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        name = mesh.get_name()
        if name in sky_names:
            ns = mesh.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            mesh.set_editor_property("nanite_settings", ns)
            mesh.set_material(0, sky_mat)
            LIB.save_loaded_asset(mesh)
            log("assigned M_S2C_Stadium_NightSky to " + name)
        elif name in arch_names:
            ns = mesh.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            mesh.set_editor_property("nanite_settings", ns)
            mesh.set_material(0, arch_mat)
            LIB.save_loaded_asset(mesh)
            log("assigned M_S2C_Stadium_Arch to " + name)


main()
