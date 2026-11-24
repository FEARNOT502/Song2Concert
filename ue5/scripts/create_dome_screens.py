"""The stage's LED walls in /Game/Maps/TokyoDomeGeneral: the web's LED face (rig.js ledMaterial) on the three
screen meshes, and the tags AS2CShowDirector uses to draw the walls' content (core.js screenContent) into them.

  - M_S2C_LedScreen (unlit): the content texture "Art" sampled per LED pixel (pitch 5 mm), the diode mask and the
    module seams up close, the shoulder that keeps a white sleeve's type readable, the beat pulse (MPC ScreenGlow)
    and the house dimming (MPC House)
  - MI_S2C_Led_<mesh> per wall: Pix = size / pitch, Bright 1.85 for the main wall, 1.65 for the wings
    (concert-production.js showScreen), Expo set at run time per sleeve
  - actor tags "S2C.Screen" and "aspect=<w/h>"
Sizes from .ue5-local/export/screens/screens.json (docs/ue5/export-screen-art.mjs). Run after create_dome_show.py:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SCREENS_JSON = os.path.join(REPO, ".ue5-local", "export", "screens", "screens.json")
MAP_PATH = "/Game/Maps/TokyoDomeGeneral"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MI_DIR = "/Game/Porting/Show/Screens"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary
PITCH = 0.005
SCREEN_MESHES = ("S_LED_screen_2", "S_LED_screen_4", "S_LED_screen_6")

LED_HLSL = r"""
// the exported planes keep three.js's UVs (v up); the drawn content has its first row at the top
float2 uvc = float2(UV.x, 1.0 - UV.y);
float2 cell = uvc * Pix;
float2 id = floor(cell);
float2 f = frac(cell) - 0.5;
float2 suv = (id + 0.5) / Pix;
float2 gx = ddx(uvc), gy = ddy(uvc);
// the content target holds sRGB values (composed like a 2D canvas); decode to linear
float3 cs = saturate(Texture2DSampleGrad(Art, ArtSampler, suv, gx, gy).rgb);
float3 c = lerp(cs / 12.92, pow((cs + 0.055) / 1.055, 2.4), step(0.04045, cs));
float fw = max(length(ddx(cell)), length(ddy(cell)));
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
    unreal.log("[dome-screens] " + msg)


def _set(obj, props):
    for k, v in props.items():
        obj.set_editor_property(k, v)
    return obj


def led_material():
    name, folder = "M_S2C_LedScreen", "/Game/Porting/Materials"
    path = folder + "/" + name
    if LIB.does_asset_exist(path):
        mat = unreal.load_asset(path)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    _set(mat, {"shading_model": unreal.MaterialShadingModel.MSM_UNLIT, "used_with_nanite": True})
    mpc = unreal.load_asset(MPC_PATH)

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
    c = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, -500, 0)
    c.set_editor_property("code", LED_HLSL)
    c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    c.set_editor_property("description", "LedScreen")
    ins = []
    for n in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    for n, e in inputs.items():
        # the Pix vector's RG pins
        if not MEL.connect_material_expressions(e, "", c, n):
            raise RuntimeError("connect " + n)
    MEL.connect_material_property(c, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def instance(parent, mesh_name, w, h, bright):
    name = "MI_S2C_Led_" + mesh_name
    path = MI_DIR + "/" + name
    mi = unreal.load_asset(path) if LIB.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, MI_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", parent)
    MEL.set_material_instance_vector_parameter_value(mi, "Pix", unreal.LinearColor(w / PITCH, h / PITCH, 0, 0))
    MEL.set_material_instance_scalar_parameter_value(mi, "Bright", bright)
    MEL.update_material_instance(mi)
    LIB.save_loaded_asset(mi)
    return mi


def main():
    walls = json.load(open(SCREENS_JSON, encoding="utf-8"))["idle"]["walls"]   # largest first: the main wall
    mat = led_material()
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    found = []
    for a in actors.get_all_level_actors():
        if not isinstance(a, unreal.StaticMeshActor):
            continue
        comp = a.static_mesh_component
        mesh = comp.get_editor_property("static_mesh")
        if mesh and mesh.get_name() in SCREEN_MESHES:
            box = mesh.get_bounding_box()
            ext = box.max - box.min
            found.append((ext.x * ext.y + ext.x * ext.z + ext.y * ext.z, a, comp, mesh.get_name()))
    if len(found) != 3:
        raise RuntimeError("expected 3 LED walls, found %d" % len(found))
    found.sort(key=lambda f: -f[0])
    report = []
    for (_, a, comp, mesh_name), wall in zip(found, walls):
        mi = instance(mat, mesh_name, wall["w"], wall["h"], wall["bright"])
        comp.set_material(0, mi)
        tags = [t for t in a.get_editor_property("tags") if not str(t).startswith(("S2C.Screen", "aspect="))]
        tags += [unreal.Name("S2C.Screen"), unreal.Name("aspect=%.4f" % wall["aspect"])]
        a.set_editor_property("tags", tags)
        report.append((a.get_actor_label(), mesh_name, wall["w"], wall["h"], wall["bright"]))
    report.append(screen_light(actors, found[0][1], walls[0]))
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("walls %s" % json.dumps(report))


def screen_light(actors, wall_actor, wall):
    """The main wall's RectAreaLight (rig.js ledScreen light: true; concert-production.js gives it to the main wall
    only): the wall's size, 10 cm in front of its face, facing the room; no shadows, as in the web. The director sets
    its colour and level from the drawn content each frame."""
    for a in actors.get_all_level_actors():
        if a.actor_has_tag("S2C.ScreenLight"):
            actors.destroy_actor(a)
    origin, extent = wall_actor.get_actor_bounds(False)
    ext = [extent.x, extent.y, extent.z]
    axis = ext.index(min(ext))
    centre = [origin.x, origin.y, origin.z]
    room = [0.0, 8100.0, origin.z]   # the dome's middle (the field), which the walls face
    sign = 1.0 if room[axis] > centre[axis] else -1.0
    n = [0.0, 0.0, 0.0]
    n[axis] = sign
    normal = unreal.Vector(*n)
    loc = origin + normal * (ext[axis] + 10.0)
    a = actors.spawn_actor_from_class(unreal.RectLight, loc, unreal.MathLibrary.make_rot_from_x(normal))
    a.set_actor_label("Show_ScreenLight")
    a.set_folder_path("Show")
    a.set_editor_property("tags", [unreal.Name("S2C.ScreenLight")])
    c = a.rect_light_component
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    try:
        c.set_editor_property("intensity_units", unreal.LightUnits.NITS)
    except Exception as e:  # noqa: BLE001
        log("rect light nits unavailable: %s" % e)
    c.set_editor_property("intensity", 0.0)
    c.set_editor_property("source_width", wall["w"] * 100.0)
    c.set_editor_property("source_height", wall["h"] * 100.0)
    c.set_editor_property("attenuation_radius", 16000.0)
    c.set_editor_property("barn_door_angle", 88.0)
    c.set_editor_property("barn_door_length", 0.0)
    c.set_editor_property("cast_shadows", False)
    c.set_editor_property("volumetric_scattering_intensity", 0.0)
    return ("Show_ScreenLight", [round(loc.x), round(loc.y), round(loc.z)], n, wall["w"], wall["h"],
            str(c.get_editor_property("intensity_units")))


main()
