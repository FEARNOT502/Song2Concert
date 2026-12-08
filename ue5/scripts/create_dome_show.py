"""Put the Tokyo Dome show rig into /Game/Maps/TokyoDomeGeneral (folder "Show"), for AS2CShowDirector to drive.

From the dome fixture export and the crowd and fan-light exports under .ue5-local/export:
  - beam cones: one ISM per fixture kind, an instance at every lens, +X along the web's resting aim, scale =
    (length m, radius m, radius m) on a 1 m cone; component tags [kind, half=<rad>, length=<m>]; custom data RGB+level
    one optical volume per fixture head, with aperture and falloff per kind
  - 45,679 fan lights: billboard ISM with the web's per-seat scene attributes
  - key/wash spots (concert-production.js: 2 at radius 24 az +-.82 y 25.8 on the stage, 2 at (+-24, 23.5, 106) aimed at
    (0, 2.2, 89.6)), 6 real mover spots (no shadows, 2 with volumetric scattering), haze (height fog + volumetric fog),
    an unbound post-process volume, and tags on the existing house spots
  - materials M_S2C_Beam (additive, per-instance colour/level, fades along the cone and to its edges, depth fade) and
    M_S2C_Stick (camera-facing glow and web fan-light cues from MPC_S2CShow)
  - AS2CShowDirector, if the C++ class is loaded
Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))


def _local_export(*parts):
    p = os.path.join(REPO, ".ue5-local", "export", *parts)
    if os.path.isfile(p):
        return p
    return os.path.join(os.path.dirname(REPO), "ue5-first-session", ".ue5-local", "export", *parts)


VENUE_JSON = _local_export("dome", "venue.json")
CROWD_JSON = _local_export("crowd", "crowd.json")
FANLIGHT_JSON = _local_export("crowd", "fanlights.json")
MAP_PATH = "/Game/Maps/TokyoDomeGeneral"
SHOW_DIR = "/Game/Porting/Show"
MPC_PATH = SHOW_DIR + "/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary
STAGE_Z = 28.0

# kind, half angle (radians), throw (m), optical aperture radius (m), softness, lens pixels
# Web fixture optics (src/three/rig.js:218–229, 310–320).
FIXTURES = {
    "I_Mesh_138": ("beam", 0.025, 260.0, 0.086, 0.05, 1),
    "I_Mesh_139": ("spot", 0.100, 260.0, 0.148, 0.25, 1),
    "I_Mesh_140": ("wash", 0.220, 260.0, 0.197, 0.90, 7),
    "I_Mesh_141": ("par", 0.200, 260.0, 0.123, 0.80, 1),
    "I_Mesh_137": ("stand4f", 0.025, 260.0, 0.070, 0.05, 1),
}


# lamp-face prototype: (kind, half angle rad, beam length m, real light candela at full, aperture m, flare cm)  (show.js flashUnits)
FLASH = {
    "I_DG1_47": ("blinder", 0.36, 32.0, 90000.0, 0.35, 220.0),
    "I_DG1_49": ("strobe", 0.48, 22.0, 75000.0, 0.30, 190.0),
}


def log(msg):
    unreal.log("[dome-show] " + msg)


def ue(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def web_quat(q):
    return unreal.Quat(-q[0], -q[2], -q[1], q[3])


# ------------------------------------------------------------------ assets

def ensure_mpc():
    mpc = unreal.load_asset(MPC_PATH)
    scalars = list(mpc.get_editor_property("scalar_parameters"))
    have = {str(p.get_editor_property("parameter_name")) for p in scalars}
    for name, d in (("House", 1.0), ("Show", 0.0), ("Time", 0.0), ("Phase", 0.0), ("Kick", 0.0), ("Energy", 0.3),
                    ("Section", 1.0), ("RoofSky", 1.0), ("ScreenGlow", 0.0), ("BeamHaze", 0.0)):
        if name not in have:
            p = unreal.CollectionScalarParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", d)
            scalars.append(p)
    mpc.set_editor_property("scalar_parameters", scalars)
    vectors = list(mpc.get_editor_property("vector_parameters"))
    have = {str(p.get_editor_property("parameter_name")) for p in vectors}
    for name, c in (("PalA", (1.0, 0.31, 0.06)), ("PalB", (0.58, 0.15, 1.0)), ("PalC", (0.21, 0.48, 1.0)), ("PalD", (1.0, 0.63, 0.25))):
        if name not in have:
            p = unreal.CollectionVectorParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", unreal.LinearColor(*c, 1.0))
            vectors.append(p)
    for name in ("FanCue", "FanMotion", "FanChase", "FanSong"):
        if name not in have:
            p = unreal.CollectionVectorParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
            vectors.append(p)
    mpc.set_editor_property("vector_parameters", vectors)
    LIB.save_loaded_asset(mpc)
    return mpc


def cone_mesh():
    """Closed inward-facing proxy along +X. Only the eye ray exit face is drawn."""
    path = SHOW_DIR + "/SM_S2C_BeamVolume"
    if LIB.does_asset_exist(path):
        return unreal.load_asset(path)
    dyn = unreal.DynamicMesh()
    opts = unreal.GeometryScriptPrimitiveOptions()
    opts.set_editor_property("flip_orientation", True)
    # Build along +Z, then turn so +Z becomes +X.
    xf = unreal.Transform(location=unreal.Vector(0, 0, 0), rotation=unreal.Rotator(roll=0, pitch=-90, yaw=0), scale=unreal.Vector(1, 1, 1))
    unreal.GeometryScript_Primitives.append_cone(dyn, opts, xf, 12.0, 100.0, 100.0, 24, 1, True,
                                                 unreal.GeometryScriptPrimitiveOriginMode.BASE)
    asset_opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    asset_opts.set_editor_property("enable_nanite", False)
    mesh, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dyn, path, asset_opts)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("cone mesh failed")
    box = mesh.get_bounding_box()
    log("cone bounds %s .. %s" % (box.min, box.max))
    # (the Geometry Script asset lives only in memory until saved; unsaved, the map loads with no beams at all)
    if not LIB.save_loaded_asset(mesh):
        raise RuntimeError("could not save " + path)
    return mesh


MATERIAL_DIR = "/Game/Porting/Materials"


def new_material(name):
    path = MATERIAL_DIR + "/" + name
    if LIB.does_asset_exist(path):
        m = unreal.load_asset(path)
        MEL.delete_all_material_expressions(m)
        return m
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())


def custom(mat, x, y, code, inputs, out=unreal.CustomMaterialOutputType.CMOT_FLOAT1, desc=""):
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


def link(a, ao, b, bi):
    if not MEL.connect_material_expressions(a, ao, b, bi):
        raise RuntimeError("connect %s.%s -> %s.%s" % (a.get_name(), ao, b.get_name(), bi))


BEAM_HLSL = r"""
struct S2CBeam
{
    float hash(float3 p)
    {
        p = frac(p * 0.3183099 + 0.1) * 17.0;
        return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
    }
    float noise(float3 x)
    {
        float3 i = floor(x), f = frac(x);
        f = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(lerp(hash(i), hash(i + float3(1, 0, 0)), f.x), lerp(hash(i + float3(0, 1, 0)), hash(i + float3(1, 1, 0)), f.x), f.y),
                    lerp(lerp(hash(i + float3(0, 0, 1)), hash(i + float3(1, 0, 1)), f.x), lerp(hash(i + float3(0, 1, 1)), hash(i + float3(1, 1, 1)), f.x), f.y), f.z);
    }

    float3 integrate(float3 P, float3 C, float3 O, float3 Tip, float3 Rim, float3 Col,
                     float Lvl, float Gain, float Aperture, float Softness, float Haze, float T,
                     float SceneZ, float PixelZ)
    {
        // The closed convex proxy supplies one exit face per pixel, even when
        // the near plane clips its entrance. Occlusion is handled by SceneZ below.
        if (Lvl <= 0.0005 || Haze <= 0.01) return 0.0;
        // Intersect the eye ray with the optical cone's finite axis and the opaque scene.
        // Express its coefficients in metres around the lens, not in absolute UE units.
        float3 Axis = (Tip - O) * 0.01;
        float L = max(length(Axis), 0.01);
        float3 U = Axis / L;
        float3 V = normalize(P - C);
        float3 W = (C - O) * 0.01;
        float endRadius = length(Rim - Tip) * (0.01 / 1.12);
        float slope = max((endRadius - Aperture) / L, 0.0);
        float along = dot(W, U), rise = dot(V, U);
        float Lo = 0.0;
        float Hi = length(P - C) * 0.01 * SceneZ / max(PixelZ, 1.0);
        if (abs(rise) > 0.00001)
        {
            float2 cap = float2(-along, L - along) / rise;
            Lo = max(Lo, min(cap.x, cap.y));
            Hi = min(Hi, max(cap.x, cap.y));
        }
        else if (along < 0.0 || along > L) return 0.0;
        if (Hi <= Lo) return 0.0;

        float3 atLo = W + V * Lo;
        float axialLo = dot(atLo, U);
        float3 perp = atLo - U * axialLo;
        float3 drift = V - U * rise;
        float radLo = Aperture + slope * axialLo;
        float radChange = slope * rise;
        float aa = dot(drift, drift) - radChange * radChange;
        float bb = dot(perp, drift) - radLo * radChange;
        float cc = dot(perp, perp) - radLo * radLo;
        float entry = 0.0, exit = Hi - Lo;
        if (abs(aa) < 0.000001)
        {
            if (bb > 0.000001) exit = min(exit, -cc / (2.0 * bb));
            else if (bb < -0.000001) entry = max(entry, -cc / (2.0 * bb));
            else if (cc > 0.0) return 0.0;
        }
        else
        {
            float discriminant = bb * bb - aa * cc;
            if (discriminant < 0.0)
            {
                if (aa > 0.0) return 0.0;
            }
            else
            {
                float root = sqrt(discriminant);
                float2 roots = float2(-bb - root, -bb + root) / aa;
                float first = min(roots.x, roots.y), last = max(roots.x, roots.y);
                if (aa > 0.0)
                {
                    entry = max(entry, first);
                    exit = min(exit, last);
                }
                else if (first > 0.0) exit = min(exit, first);
                else entry = max(entry, last);
            }
        }
        if (exit <= entry) return 0.0;

        // Web profile and haze scales (src/three/render.js:93–150), integrated in metres.
        float path = exit - entry;
        float3 X = atLo + V * (entry + 0.5 * path);
        float axial = clamp(dot(X, U), 0.0, L);
        float profile = 0.0;
        [unroll] for (int i = 0; i < 2; i++)
        {
            float3 S = X + V * (path * (i == 0 ? -0.25 : 0.25));
            float h = clamp(dot(S, U), 0.0, L);
            float radius = max(Aperture + slope * h, 0.02);
            float3 r = (S - U * h) / radius;
            float x = saturate(dot(r, r));
            float hard = (1.0 - smoothstep(0.55, 1.0, x)) * (1.0 - 0.45 * x);
            float soft = exp(-3.2 * x) * (1.0 - smoothstep(0.72, 1.0, x));
            profile += lerp(hard, soft, Softness);
        }
        float fade = smoothstep(0.0, 0.10, axial) * (1.0 - smoothstep(L - max(0.65, 0.14 * L), L, axial));
        // Web fall 1.3 for the tight optics; the wide soft ones spread their flux over a growing disc, so they
        // move towards inverse square. Otherwise the far ends of washes aimed at the stands fill the air
        // around the camera as a uniform white veil (A25, real-song chorus, 2026-11-24).
        float falloff = pow(1.0 + 0.25 * axial, -lerp(1.3, 2.0, Softness));
        float3 H = X + O * 0.01;
        float large = noise(H * 0.045 + T * float3(0.020, 0.008, -0.012));
        float fine = noise(H * 0.16 + T * float3(-0.038, 0.017, 0.025));
        float density = (0.58 + 0.48 * large + 0.17 * fine) * exp(-max(H.z, 0.0) / 56.0);
        float facing = saturate(0.5 - 0.5 * dot(U, V));
        float scatter = (0.64 + 0.50 * facing * facing) * lerp(0.94, 0.34, smoothstep(0.32, 0.86, Softness));
        float radiance = Gain * Lvl * Haze * density * profile * 0.5 * min(path, 24.0) * fade * falloff * scatter;
        return Col * (radiance / (1.0 + 0.90 * radiance));
    }
};
S2CBeam Beam;
return Beam.integrate(P, C, O, Tip, Rim, Col, Lvl, Gain, Aperture, Softness, Haze, T, SceneZ, PixelZ);
"""
 
 
def beam_material(mpc):
    """Single-scattering approximation over a scene-depth-clipped optical volume."""
    mat = new_material("M_S2C_Beam")
    _set(mat, {"blend_mode": unreal.BlendMode.BLEND_ADDITIVE,
               "shading_model": unreal.MaterialShadingModel.MSM_UNLIT,
               "two_sided": False, "disable_depth_test": True, "used_with_instanced_static_meshes": True})

    def ex(cls, x, y, **props):
        return _set(MEL.create_material_expression(mat, cls, x, y), props)

    def world_point(point, y):
        cst = ex(unreal.MaterialExpressionConstant3Vector, -1200, y, constant=unreal.LinearColor(*point, 1))
        tr = ex(unreal.MaterialExpressionTransformPosition, -1000, y,
                transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE,
                transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
        link(cst, "", tr, "")
        return tr

    inputs = {
        "P": ex(unreal.MaterialExpressionWorldPosition, -1000, -450),
        "C": ex(unreal.MaterialExpressionCameraPositionWS, -1000, -360),
        "O": world_point((0, 0, 0), -270),
        "Tip": world_point((100, 0, 0), -180),
        "Rim": world_point((100, 100, 0), -90),
        "Col": ex(unreal.MaterialExpressionPerInstanceCustomData3Vector, -1000, 0, data_index=0),
        "Lvl": ex(unreal.MaterialExpressionPerInstanceCustomData, -1000, 90, data_index=3),
        "Gain": ex(unreal.MaterialExpressionScalarParameter, -1000, 180, parameter_name="BeamIntensity", default_value=0.68),
        "Aperture": ex(unreal.MaterialExpressionPerInstanceCustomData, -1000, 270, data_index=4),
        "Softness": ex(unreal.MaterialExpressionPerInstanceCustomData, -1000, 360, data_index=5),
        "Haze": ex(unreal.MaterialExpressionCollectionParameter, -1000, 450, collection=mpc, parameter_name="BeamHaze"),
        "T": ex(unreal.MaterialExpressionCollectionParameter, -1000, 540, collection=mpc, parameter_name="Time"),
        "SceneZ": ex(unreal.MaterialExpressionSceneDepth, -1000, 630),
        "PixelZ": ex(unreal.MaterialExpressionPixelDepth, -1000, 720),
    }
    shader = custom(mat, -490, 0, BEAM_HLSL, list(inputs), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "BeamScattering")
    for name, source in inputs.items():
        link(source, "", shader, name)
    MEL.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("could not save beam material")
    return mat


def fixture_lens_material():
    mat = new_material("M_S2C_FixtureLens")
    _set(mat, {"shading_model": unreal.MaterialShadingModel.MSM_UNLIT,
               "used_with_instanced_static_meshes": True})
    colour = _set(MEL.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData3Vector, -640, -80), {"data_index": 0})
    level = _set(MEL.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -640, 120), {"data_index": 3})
    shader = custom(mat, -330, 0, "return Tint * (0.018 + min(2.6, 2.5 * Level));",
                    ["Tint", "Level"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, "LensEmission")
    link(colour, "", shader, "Tint")
    link(level, "", shader, "Level")
    MEL.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def flash_face_material():
    """Blinder lamps / strobe bars: unlit, the per-instance colour the director writes (custom data 0-2)."""
    mat = new_material("M_S2C_FlashFace")
    _set(mat, {"shading_model": unreal.MaterialShadingModel.MSM_UNLIT, "used_with_instanced_static_meshes": True,
               "used_with_nanite": True})
    col = MEL.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData3Vector, -400, 0)
    col.set_editor_property("data_index", 0)
    MEL.connect_material_property(col, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def flash_flare_material():
    """Camera-facing additive glare & star-streak flare at each blinder/strobe unit (Before DOF)."""
    mat = new_material("M_S2C_FlashFlare")
    _set(mat, {"blend_mode": unreal.BlendMode.BLEND_ADDITIVE, "shading_model": unreal.MaterialShadingModel.MSM_UNLIT,
               "two_sided": True, "used_with_instanced_static_meshes": True,
               "max_world_position_offset_displacement": 1500.0,
               "translucency_pass": unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF})

    def ex(cls, x, y, **props):
        return _set(MEL.create_material_expression(mat, cls, x, y), props)

    uv = ex(unreal.MaterialExpressionTextureCoordinate, -1100, -320)
    centre = ex(unreal.MaterialExpressionTransformPosition, -1100, -210,
                transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE,
                transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    link(ex(unreal.MaterialExpressionConstant3Vector, -1350, -210), "", centre, "")
    original = ex(unreal.MaterialExpressionWorldPosition, -1100, -480)
    cam = ex(unreal.MaterialExpressionCameraPositionWS, -1100, -400)
    col = ex(unreal.MaterialExpressionPerInstanceCustomData3Vector, -1100, 0, data_index=0)
    lvl = ex(unreal.MaterialExpressionPerInstanceCustomData, -1100, 100, data_index=3)
    base_size = ex(unreal.MaterialExpressionPerInstanceCustomData, -1100, 200, data_index=4)

    wpo_in = {"Centre": centre, "Cam": cam, "Original": original, "UV": uv, "Lvl": lvl, "BaseSizeCm": base_size}
    wpo_code = """
float3 toCam = Cam - Centre;
float dist = max(length(toCam), 1.0);
float active = step(0.001, Lvl);
float size = min(1400.0, BaseSizeCm * (0.45 + 0.00032 * dist)) * saturate(Lvl * 1.4) * active;
float2 p = UV - 0.5;
float3 billboard = (ResolvedView.ViewRight * p.x + ResolvedView.ViewUp * p.y) * size;
return (Centre - Original) + (toCam / dist) * 40.0 * active + billboard;
"""
    wpo = custom(mat, -650, -260, wpo_code, list(wpo_in), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "FlashFlareWPO")
    for name, src in wpo_in.items():
        link(src, "", wpo, name)
    MEL.connect_material_property(wpo, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    em_in = {"UV": uv, "Col": col, "Lvl": lvl}
    em_code = """
if (Lvl <= 0.001) return float3(0.0, 0.0, 0.0);
float2 p = (UV - 0.5) * 2.0;
float r = length(p);
float edge = saturate(1.0 - r);
float core = exp(-r * r * 36.0);
float halo = exp(-r * 4.5) * 0.55 * edge;
float hStreak = exp(-abs(p.y) * 22.0) * exp(-abs(p.x) * 2.4) * 0.65 * edge;
float vStreak = exp(-abs(p.x) * 28.0) * exp(-abs(p.y) * 4.2) * 0.28 * edge;
float intensity = core + halo + hStreak + vStreak;
float3 hotCol = lerp(Col, float3(1.0, 1.0, 1.0), saturate(core * 0.75 + 0.35 * Lvl));
return hotCol * intensity * Lvl * 18.0;
"""
    em = custom(mat, -650, 80, em_code, list(em_in), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "FlashFlareGlow")
    for name, src in em_in.items():
        link(src, "", em, name)
    MEL.connect_material_property(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("could not save flash flare material")
    return mat


def _set(obj, props):
    for k, v in props.items():
        obj.set_editor_property(k, v)
    return obj


def web_fan_cues():
    """Adapt the shader's cue functions only. Geometry and projection use UE inputs."""
    with open(os.path.join(REPO, "src", "three", "people.js"), encoding="utf-8") as source:
        web = source.read()
    crowd = web.index("export function crowdLights(")
    start = web.index("      float h1(", crowd)
    end = web.index("      void main()", start)
    cues = web[start:end]
    for glsl, hlsl in (("vec3", "float3"), ("fract(", "frac("), ("mix(", "lerp("), ("mod(", "wrap(")):
        cues = cues.replace(glsl, hlsl)
    for i, name in enumerate("ABCD"):
        cues = cues.replace("uPal[%d]" % i, "Pal" + name)
    cues = cues.replace("float3(1.0)", "float3(1.0, 1.0, 1.0)")
    return close_round(cues)


# Round a centre stage the seat's place round the house (aPlace.x, 0..1) comes back to 0 where it started, but
# three of the web's sweeps run it a fraction of their colour cycle (two slanted gradients, the tide's two-colour
# blend, the bridge's pulse running across), so at that line (the stadium's short side, mid way) the colour jumps.
# Round, each takes a whole number of its cycles and the pulse runs round; an end stage keeps the web's.
ROUND_CLOSE = (
    ("float span(float n, float per)",
     "float ring(float k, float n) { return uRound > 0.5 ? aPlace.x * 4.0 * max(1.0, floor(n / 4.0 + 0.5)) + k * n * aPlace.y"
     " : slant(k) * n; }\n      float ringDuo(float n) { return uRound > 0.5 ? aPlace.x * max(1.0, floor(n + 0.5)) : aPlace.x * n; }\n"
     "      float span(float n, float per)"),
    ("grad(c0 + slant(0.5) * 2.0)", "grad(c0 + ring(0.5, 2.0))"),
    ("grad(c0 + slant(0.8) * 3.0 - ph * 0.5)", "grad(c0 + ring(0.8, 3.0) - ph * 0.5)"),
    ("duo(az() * 0.5 - bar / 8.0, c0, c0 + 1.0)", "duo(ringDuo(0.5) - bar / 8.0, c0, c0 + 1.0)"),
    ("float x = frac(ph) * 1.4 - 0.2 - az();",
     "float x = uRound > 0.5 ? frac(frac(ph) - az() + 0.5) - 0.5 : frac(ph) * 1.4 - 0.2 - az();"),
)


def close_round(cues):
    for old, new in ROUND_CLOSE:
        if cues.count(old) != 1:
            raise RuntimeError("fan cues changed: " + old)
        cues = cues.replace(old, new)
    return cues


def stick_material(mpc, room):
    mat = new_material("M_S2C_Stick")
    _set(mat, {"blend_mode": unreal.BlendMode.BLEND_ADDITIVE, "shading_model": unreal.MaterialShadingModel.MSM_UNLIT,
               "two_sided": True, "used_with_instanced_static_meshes": True,
               "max_world_position_offset_displacement": 220.0,
               # full resolution: the beams' After-DOF pass runs at half (DefaultEngine.ini), which blurs the points
               "translucency_pass": unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF})

    def ex(cls, x, y, **props):
        return _set(MEL.create_material_expression(mat, cls, x, y), props)

    data = {name: ex(unreal.MaterialExpressionPerInstanceCustomData, -1120, i * 75, data_index=i)
            for i, name in enumerate(("Seed", "SizeM", "Chance", "Tier", "Around", "Block", "Row", "Azimuth", "Up"))}
    params = {name: ex(unreal.MaterialExpressionCollectionParameter, -1400, i * 75, collection=mpc, parameter_name=name)
              for i, name in enumerate(("Time", "House", "FanCue", "FanMotion", "FanChase", "FanSong", "PalA", "PalB", "PalC", "PalD"))}
    uv = ex(unreal.MaterialExpressionTextureCoordinate, -1120, -350)
    centre = ex(unreal.MaterialExpressionTransformPosition, -1120, -245,
                transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE,
                transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    link(ex(unreal.MaterialExpressionConstant3Vector, -1400, -245), "", centre, "")
    px_code = """
float depth = max(dot(Centre - Cam, ResolvedView.ViewForward), 10.0);
float pixelScale = 0.5 * ResolvedView.ViewSizeAndInvSize.y * ResolvedView.ViewToClip[1][1];
float px = SizeM * 100.0 * lerp(1.0, 0.75, Tier < 0 ? 0.0 : FanChase.w) * pixelScale / depth;
"""
    geometry = ex(unreal.MaterialExpressionWorldPosition, -1120, -550)
    camera = ex(unreal.MaterialExpressionCameraPositionWS, -1120, -450)
    shared = {"Centre": centre, "Cam": camera, "SizeM": data["SizeM"], "FanChase": params["FanChase"]}
    in_wpo = dict(shared, UV=uv, Original=geometry, Chance=data["Chance"], Tier=data["Tier"])
    wpo_code = px_code + """
bool aisle = Tier < 0.0;
float3 toCamera = Cam - Centre;
float on = aisle ? (dot(toCamera.xy, toCamera.xy) >= 3600.0 || abs(toCamera.z) >= 160.0)
                  : step(Chance, lerp(0.93, 0.62, FanChase.w));
float size = (aisle ? clamp(px, 1.2, 3.0) : clamp(px, 2.2, 7.0)) * (depth / max(pixelScale, 1.0)) * on;
float2 p = UV - 0.5;
float3 billboard = (ResolvedView.ViewRight * p.x + ResolvedView.ViewUp * p.y) * size;
return (Centre - Original) + normalize(toCamera) * (aisle ? 0.0 : 35.0) + billboard;
"""
    wpo = custom(mat, -700, -350, wpo_code, list(in_wpo), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "FanLightBillboard")
    for name, source in in_wpo.items():
        link(source, "", wpo, name)
    MEL.connect_material_property(wpo, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    in_colour = shared | data | params
    colour_code = """
struct FanLightCue {
    float uRound, uTurn, uPhase, uBeat, uLook, uRoll, uStep, uStepT, uKick;
    float4 aZone;
    float2 aPlace;
    float3 PalA, PalB, PalC, PalD;
    float wrap(float x, float m) { return x - m * floor(x / m); }
    float part4(float u) { return floor(frac(u + uTurn) * 4.0); }
    float part2(float u) { return floor(frac(u + uTurn) * 2.0); }
""" + web_fan_cues() + """
};
if (Tier < 0.0) return float3(1.0, 0.95, 0.85) * 0.25 * (0.65 + 0.35 * sin(Time * 3.0 + Seed));
FanLightCue s;
s.uRound = ROOM_ROUND; s.uTurn = ROOM_TURN;
s.uPhase = FanMotion.x; s.uBeat = FanMotion.y; s.uLook = FanSong.z;
s.uRoll = FanChase.z; s.uStep = FanChase.x; s.uStepT = FanChase.y; s.uKick = FanSong.x;
s.aZone = float4(Tier, Around, Block, Row);
s.aPlace = float2(Azimuth, Up);
s.PalA = PalA.rgb; s.PalB = PalB.rgb; s.PalC = PalC.rgb; s.PalD = PalD.rgb;
if (FanChase.w > 0.5) {
    float3 flash = float3(1.0, 0.95, 0.88) * (0.75 + 0.25 * sin(Time * 2.3 + Seed)) * 1.25;
""" + px_code + """
    return flash * (1.0 - 0.60 * House) * lerp(1.0, 1.9, 1.0 - smoothstep(0.6, 2.4, px));
}
float3 scene = s.cue(FanCue.x, FanCue.z, FanMotion.z);
[branch] if (FanCue.w < 1.0) scene = lerp(s.cue(FanCue.y, FanCue.z - 1.0, FanMotion.w), scene, FanCue.w);
float3 stick = scene * 0.75 * (0.75 + 0.4 * FanSong.y);
float3 own = lerp(float3(0.90, 0.90, 0.90), s.PalA, 0.5) *
             (0.35 + 0.25 * step(0.5, frac(Time * 0.4 + Seed)));
float3 light = lerp(stick, own, House) * (1.0 - 0.60 * House);
""" + px_code + """
return light * lerp(1.0, 1.9, 1.0 - smoothstep(0.6, 2.4, px));
"""
    colour_code = colour_code.replace("ROOM_ROUND", str(room["round"])).replace("ROOM_TURN", str(room["turn"]))
    cue = custom(mat, -700, 150, colour_code, list(in_colour), unreal.CustomMaterialOutputType.CMOT_FLOAT3, "WebFanLightCue")
    for name, source in in_colour.items():
        link(source, "", cue, name)
    colour = ex(unreal.MaterialExpressionVertexInterpolator, -480, 150)
    link(cue, "", colour, "")
    # The web sprite's radial stops (core.js:330–341).
    pixel = custom(mat, -270, 70, """
float r = length(UV - 0.5) * 2.0;
float alpha = r < 0.12 ? lerp(1.0, 0.55, r / 0.12) :
              r < 0.35 ? lerp(0.55, 0.12, (r - 0.12) / 0.23) :
              0.12 * saturate((1.0 - r) / 0.65);
return Colour * alpha * 3.0;
""", ["UV", "Colour"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, "FanLightGlow")
    link(uv, "", pixel, "UV")
    link(colour, "", pixel, "Colour")
    MEL.connect_material_property(pixel, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("could not save fan-light material")
    return mat


# ------------------------------------------------------------------ level

def add_ism(actor, name, mesh, hierarchical=False):
    subs = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root = subs.k2_gather_subobject_data_for_instance(actor)[0]
    cls = unreal.HierarchicalInstancedStaticMeshComponent if hierarchical else unreal.InstancedStaticMeshComponent
    handle, fail = subs.add_new_subobject(unreal.AddNewSubobjectParams(parent_handle=root, new_class=cls, blueprint_context=None))
    if not fail.is_empty():
        raise RuntimeError("add_new_subobject failed: %s" % fail)
    subs.rename_subobject(handle, unreal.Text(name))
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    comp = lib.get_associated_object(lib.get_data(handle))
    comp.set_static_mesh(mesh)
    return comp


def spawn(cls, loc, rot=None, label=None, tags=()):
    a = unreal.EditorLevelLibrary.spawn_actor_from_class(cls, loc, rot or unreal.Rotator(roll=0, pitch=0, yaw=0))
    if label:
        a.set_actor_label(label)
    a.set_folder_path("Show")
    if tags:
        a.set_editor_property("tags", [unreal.Name(t) for t in tags])
    return a


def spot(loc, target, candela, half_deg, label, tags, volumetric=0.0, radius=7200.0, inner=0.6):
    rot = unreal.MathLibrary.find_look_at_rotation(loc, target)
    a = spawn(unreal.SpotLight, loc, rot, label, tags)
    c = a.spot_light_component
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    c.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
    c.set_editor_property("intensity", candela)
    c.set_editor_property("outer_cone_angle", half_deg)
    c.set_editor_property("inner_cone_angle", half_deg * inner)
    c.set_editor_property("attenuation_radius", radius)
    c.set_editor_property("cast_shadows", False)
    c.set_editor_property("cast_volumetric_shadow", False)
    c.set_editor_property("volumetric_scattering_intensity", volumetric)
    return a


def main():
    t0 = time.time()
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    if not os.path.isfile(FANLIGHT_JSON):
        raise RuntimeError("Run python ue5/scripts/export_dome_fanlights.py before generating the show")
    with open(FANLIGHT_JSON, encoding="utf-8") as source:
        fan_room = json.load(source)
    mpc = ensure_mpc()
    cone = cone_mesh()
    beam_mat = beam_material(mpc)
    lens_mat = fixture_lens_material()
    stick_mat = stick_material(mpc, fan_room)
    billboard = unreal.load_asset("/Engine/BasicShapes/Plane")

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors.destroy_actors([a for a in actors.get_all_level_actors() if str(a.get_folder_path()) == "Show"])

    stats = {}
    # beams
    host = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Beams", tags=["S2C.Beams"])
    instances = {i["name"]: i for i in venue["instances"]}
    for proto, (kind, half, length, aperture, softness, stride) in FIXTURES.items():
        lenses = instances[proto]["transforms"]
        if len(lenses) % stride:
            raise RuntimeError("%s: incomplete lens bank" % proto)
        # A wash has one central optic followed by six emitters. Their beams overlap physically.
        centres = lenses[::stride]
        if kind == "wash" and len(centres) != len(instances["I_wash_head_1"]["transforms"]):
            raise RuntimeError("wash central optics do not match the moving heads")
        comp = add_ism(host, "Beam_" + kind, cone)
        comp.set_material(0, beam_mat)
        comp.set_num_custom_data_floats(6)
        comp.set_editor_property("cast_shadow", False)
        comp.set_editor_property("component_tags", [unreal.Name(kind), unreal.Name("aperture=%g" % aperture)])
        xs = []
        for t in centres:
            reach = 31.36 if t[1] < 4.5 and kind in ("spot", "wash", "par") else length
            radius = 1.12 * (aperture + reach * math.tan(half))
            xs.append(unreal.Transform(location=ue(*t[:3]), rotation=web_quat(t[3:7]).rotator(),
                                       scale=unreal.Vector(reach, radius, radius)))
        comp.add_instances(xs, False, True)
        for i in range(len(xs)):
            comp.set_custom_data_value(i, 4, aperture, False)
            comp.set_custom_data_value(i, 5, softness, False)
        stats[kind] = len(xs)

    # blinders and strobes (concert-production.js flashUnits, show.js runBlinders / runStrobes): the lamp faces are
    # the venue's I_DG1_47 (blinders, 4) and I_DG1_49 (strobes, 4); each unit gets the web's wide beam (wash, soft
    # .95) 25 cm in front of its face and a real light at the house; AS2CShowDirector drives all three
    flash = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Flash", tags=["S2C.Flash"])
    face_mat = flash_face_material()
    flare_mat = flash_flare_material()
    flash_faces = {}
    for a in actors.get_all_level_actors():
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            m = c.get_editor_property("static_mesh")
            if m and m.get_name() in FLASH:
                flash_faces[m.get_name()] = c
    for proto, (kind, half, length, candela, aperture, flare_cm) in FLASH.items():
        faces = instances[proto]["transforms"]
        comp = add_ism(flash, "Flash_" + kind, cone)
        comp.set_material(0, beam_mat)
        comp.set_num_custom_data_floats(6)
        comp.set_editor_property("cast_shadow", False)
        comp.set_editor_property("component_tags", [unreal.Name(kind)])
        flare = add_ism(flash, "Flare_" + kind, billboard)
        flare.set_material(0, flare_mat)
        flare.set_num_custom_data_floats(5)
        flare.set_editor_property("cast_shadow", False)
        flare.set_editor_property("component_tags", [unreal.Name("flare"), unreal.Name(kind)])
        xs = []
        flare_xs = []
        for i, t in enumerate(faces):
            rot = web_quat(t[3:7])
            fwd = rot.rotate_vector(unreal.Vector(0, 1, 0))   # the face's web +Z (three's lookAt) is UE +Y
            loc = ue(*t[:3]) + fwd * 25.0
            radius = 1.12 * (aperture + length * math.tan(half))
            xs.append(unreal.Transform(location=loc, rotation=unreal.MathLibrary.make_rot_from_x(fwd),
                                       scale=unreal.Vector(length, radius, radius)))
            flare_xs.append(unreal.Transform(location=ue(*t[:3]) + fwd * 35.0))
            spot(loc, loc + fwd * 1000.0, candela, math.degrees(half), "Show_%s_%d" % (kind.capitalize(), i),
                 ["S2C.FlashLight", kind], volumetric=0.35, radius=7000.0, inner=0.35)
        comp.add_instances(xs, False, True)
        for i in range(len(xs)):
            comp.set_custom_data_value(i, 4, aperture, False)
            comp.set_custom_data_value(i, 5, 0.50, False)
        flare.add_instances(flare_xs, False, True)
        for i in range(len(flare_xs)):
            flare.set_custom_data_value(i, 4, flare_cm, False)
        face = flash_faces.get(proto)
        if face is None:
            raise RuntimeError("no instanced mesh for %s" % proto)
        face.set_material(0, face_mat)
        face.set_num_custom_data_floats(3)
        stats["flash_" + kind] = len(xs)

    # lightsticks and phone torches
    sticks = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Lightsticks", tags=["S2C.Sticks"])
    sc = add_ism(sticks, "Lightsticks", billboard, hierarchical=True)
    sc.set_material(0, stick_mat)
    sc.set_num_custom_data_floats(9)
    sc.set_editor_property("cast_shadow", False)
    pts = fan_room["points"]
    stats["fanlights"] = len(pts)
    # The old export also contains non-programmed aisle marker points
    # (concert-production.js:724–726). Keep them independent of fan-light mode.
    with open(CROWD_JSON, encoding="utf-8") as source:
        aisle = [[*p[:4], p[5], 0, -1, 0, 0, 0, 0, 0]
                 for p in json.load(source)["lights"] if p[5] == 0.04 and p[6] == 1]
    pts = pts + aisle
    stats["aisle_lights"] = len(aisle)
    sc.add_instances([unreal.Transform(location=ue(*p[:3])) for p in pts], False, True)
    for i, p in enumerate(pts):
        for k, v in enumerate(p[3:]):
            sc.set_custom_data_value(i, k, float(v), False)
    stats["lightsticks"] = sc.get_instance_count()

    # key / wash spots (concert-production.js)
    for i, s in enumerate((-1, 1)):
        az = 0.82 * s
        loc = ue(24 * math.sin(az), 25.8, STAGE_Z + 24 * math.cos(az))
        spot(loc, ue(0, 2.5, STAGE_Z), 0.0, 22.0, "Show_Key_%d" % i, ["S2C.KeyLight"], volumetric=0.16, inner=0.20)
    for i, s in enumerate((-1, 1)):
        # Runway end-stage keys (concert-production.js:646-653): tighten to keep off floor audience beside/beyond deck
        spot(ue(24 * s, 23.5, 106), ue(0, 1.65, 86.5), 0.0, 8.5, "Show_Key_%d" % (i + 2), ["S2C.KeyLight"],
             radius=4500.0, inner=0.25)
    # real movers on the spot row: no shadows, two with volumetric scattering into the haze
    spot_item = instances["I_Mesh_139"]["transforms"]
    for i in range(6):
        t = spot_item[(i * len(spot_item)) // 6]
        loc = ue(t[0], t[1], t[2])
        spot(loc, ue(0, 0, 80), 0.0, math.degrees(FIXTURES["I_Mesh_139"][1]) * 1.55, "Show_Mover_%d" % i, ["S2C.MoverLight"],
             volumetric=0.22 if i in (1, 4) else 0.0, radius=6800.0, inner=0.15)  # soft-edged pools, no hard rim on the roof
    # tag the existing house spots
    for a in actors.get_all_level_actors():
        if a.get_actor_label().startswith("HouseSpot_"):
            a.set_editor_property("tags", [unreal.Name("S2C.HouseSpot")])

    # haze and exposure
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 8000, 0), label="Show_Haze", tags=["S2C.Fog"])
    fc = fog.component
    fc.set_editor_property("fog_density", 0.002)
    fc.set_editor_property("fog_height_falloff", 0.05)
    fc.set_editor_property("volumetric_fog_distance", 20500.0)    # Tokyo Dome air (src/three/rx/index.js:42–44)
    fc.set_volumetric_fog(True)
    fc.set_editor_property("volumetric_fog_scattering_distribution", 0.48)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.01, 0.01, 0.012, 1))
    for i, (x, y, z, radius) in enumerate(((-23, 6, 54, 35), (22, 9, 73, 34))):
        haze = spawn(unreal.LocalFogVolume, ue(x, y, z), label="Show_LocalHaze_%d" % i, tags=["S2C.LocalHaze"])
        haze.set_actor_scale3d(unreal.Vector(radius / 5.0, radius / 5.0, radius / 5.0))
        local = haze.get_component_by_class(unreal.LocalFogVolumeComponent)
        _set(local, {"radial_fog_extinction": 0.045, "height_fog_extinction": 0.035,
                     "height_fog_falloff": 350.0, "fog_phase_g": 0.42,
                     "fog_albedo": unreal.LinearColor(0.93, 0.87, 0.83, 1),
                     "fog_emissive": unreal.LinearColor(0.003, 0.0018, 0.0012, 1)})
    ppv = spawn(unreal.PostProcessVolume, unreal.Vector(0, 8000, 1000), label="Show_PostProcess", tags=["S2C.PPV"])
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    for k, v in (("override_auto_exposure_min_brightness", True), ("auto_exposure_min_brightness", 1.0),
                 ("override_auto_exposure_max_brightness", True), ("auto_exposure_max_brightness", 4.0),
                 ("override_bloom_intensity", True), ("bloom_intensity", 0.38),
                 ("override_bloom_threshold", True), ("bloom_threshold", 1.2)):
        s.set_editor_property(k, v)
    ppv.set_editor_property("settings", s)

    # the director (C++), when the module with AS2CShowDirector is loaded
    cls = unreal.load_class(None, "/Script/Song2Concert.S2CShowDirector")
    if cls:
        d = spawn(cls, unreal.Vector(0, 8000, 2000), label="ShowDirector", tags=["S2C.Director"])
        d.set_editor_property("show_parameters", mpc)
        d.set_editor_property("fixture_lens_material", lens_mat)
        stats["director"] = True
    else:
        stats["director"] = False
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("rig %s in %.1fs" % (json.dumps(stats), time.time() - t0))


main()
