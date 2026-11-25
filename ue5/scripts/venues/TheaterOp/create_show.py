"""Apply the exported OP SEATING concert lighting and start the playback director."""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))


EXPORT = os.path.join(REPO, ".ue5-local", "export", "theater-op")
RIG_JSON = os.path.join(EXPORT, "rig.json")
CROWD_JSON = os.path.join(EXPORT, "crowd", "crowd.json")
VENUE_JSON = os.path.join(EXPORT, "venue.json")
MAP_PATH = "/Game/Maps/TheaterOp"
MATERIAL_DIR = "/Game/Porting/TheaterOp/Materials"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary
# M_S2C_Beam is calibrated for the dome (BeamIntensity 0.68); the theater web room uses beamGain 0.3 against the
# dome's 0.41: 0.68 * 0.3 / 0.41 = 0.50.
BEAM_INTENSITY = 0.50
EXPOSURE_BIAS = -2.0


def log(msg):
    unreal.log("[theater-op-show] " + msg)


def ue(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def srgb_color(rgb):
    encode = lambda value: (12.92 * value if value <= 0.0031308 else 1.055 * value ** (1 / 2.4) - 0.055)
    r, g, b = (max(0, min(255, round(encode(max(0.0, c)) * 255))) for c in rgb)
    return unreal.Color(r=r, g=g, b=b, a=255)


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


def beam_instance(parent):
    """A venue instance of the shared beam master with the theater's own beam gain."""
    name = "MI_TheaterOp_Beam"
    path = MATERIAL_DIR + "/" + name
    mi = unreal.load_asset(path) if LIB.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, MATERIAL_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", parent)
    MEL.set_material_instance_scalar_parameter_value(mi, "BeamIntensity", BEAM_INTENSITY)
    MEL.update_material_instance(mi)
    if not LIB.save_loaded_asset(mi):
        raise RuntimeError("could not save " + name)
    return mi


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
    with open(RIG_JSON, encoding="utf-8") as source:
        rig = json.load(source)
    with open(CROWD_JSON, encoding="utf-8") as source:
        crowd = json.load(source)
    mpc = unreal.load_asset(MPC_PATH)
    cone = unreal.load_asset("/Game/Porting/Show/SM_S2C_BeamVolume")
    beam_mat = beam_instance(unreal.load_asset("/Game/Porting/Materials/M_S2C_Beam"))
    billboard = unreal.load_asset("/Engine/BasicShapes/Plane")
    aisle_mat = stick_material(mpc, {"round": 0, "turn": 0})

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors.destroy_actors([a for a in actors.get_all_level_actors() if str(a.get_folder_path()) == "Show"])
    stats = {"house_sources": {}, "house_spot_proxies": 0, "stage_lights": {}, "skipped_screen_lights": 0}
    with open(VENUE_JSON, encoding="utf-8") as source:
        screens = [ue(*wall["centre"]) for wall in json.load(source)["screenMeshes"] if wall["light"]]
    for i, light in enumerate(rig["lights"]):
        kind = light["type"]
        if kind == "HemisphereLight" or light.get("role") == "house":
            # The tagged house downlights are already in assemble_map.py.
            continue
        playing = light["playback"]
        house = not playing["visible"] or playing["intensity"] < 0.001
        settings = light if house else playing
        if not settings["visible"] or settings["intensity"] < 0.001:
            continue
        p = ue(*settings["position"])
        if kind == "RectAreaLight" and any((p - c).length() < 50.0 for c in screens):
            # the LED wall's own area light: create_screens.py adds it as S2C.ScreenLight
            stats["skipped_screen_lights"] += 1
            continue
        label = light["name"] or "TheaterOp_Light_%d" % i
        tags = ["S2C.HouseSpot"] if house else ["S2C.StageSpot"]
        if kind == "SpotLight":
            a = spot(p, ue(*settings["target"]), settings["intensity"], math.degrees(settings["angle"]), label, tags,
                     radius=(settings["distance"] or 30.0) * 100.0, inner=1.0 - settings["penumbra"])
            lights = [a.spot_light_component]
        elif house and kind == "PointLight":
            # The native house fade controls spot components. Opposing wide cones approximate the idle point source.
            lights = [spot(p, p + unreal.Vector(0, 0, z), settings["intensity"], 89.0, "%s_%s" % (label, suffix), tags,
                           radius=(settings["distance"] or 30.0) * 100.0, inner=0.85).spot_light_component
                      for z, suffix in ((1, "up"), (-1, "down"))]
        elif house and kind == "RectAreaLight":
            candela = settings["intensity"] * settings["width"] * settings["height"]
            source = spot(p, p + ue(*settings["normal"]), candela, 80.0, label, tags, radius=1800.0)
            lights = [source.spot_light_component]
        elif kind == "PointLight":
            c = spawn(unreal.PointLight, p, label=label, tags=tags).point_light_component
            c.set_mobility(unreal.ComponentMobility.MOVABLE)
            c.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
            c.set_editor_property("intensity", settings["intensity"])
            c.set_editor_property("attenuation_radius", (settings["distance"] or 30.0) * 100.0)
            lights = [c]
        elif kind == "RectAreaLight":
            normal = ue(*settings["normal"])
            c = spawn(unreal.RectLight, p, unreal.MathLibrary.make_rot_from_x(normal), label, tags).rect_light_component
            c.set_mobility(unreal.ComponentMobility.MOVABLE)
            c.set_editor_property("intensity_units", unreal.LightUnits.NITS)
            c.set_editor_property("intensity", settings["intensity"])
            c.set_editor_property("source_width", settings["width"] * 100.0)
            c.set_editor_property("source_height", settings["height"] * 100.0)
            lights = [c]
        else:
            raise RuntimeError("Unsupported concert light: %s (%s)" % (label, kind))
        for component in lights:
            component.set_editor_property("light_color", srgb_color(settings["color"]))
            component.set_editor_property("cast_shadows", bool(settings["shadow"]))
        if house:
            stats["house_sources"][kind] = stats["house_sources"].get(kind, 0) + 1
            stats["house_spot_proxies"] += len(lights)
        else:
            stats["stage_lights"][kind] = stats["stage_lights"].get(kind, 0) + 1

    # Keep the exported concert fixture targets until the director has Theater profiles.
    host = spawn(unreal.StaticMeshActor, unreal.Vector(), label="TheaterOp_Beams")
    comp = add_ism(host, "ConcertBeams", cone)
    comp.set_material(0, beam_mat)
    comp.set_num_custom_data_floats(6)
    comp.set_editor_property("cast_shadow", False)
    transforms = []
    stage_beams = [beam for beam in rig["beams"] if beam["intensity"] > 0.001]
    for beam in stage_beams:
        reach = beam["length"]
        radius = 1.12 * (beam["aperture"] + reach * math.tan(beam["angle"]))
        transforms.append(unreal.Transform(location=ue(*beam["position"]),
                          rotation=unreal.MathLibrary.make_rot_from_x(ue(*beam["direction"])),
                          scale=unreal.Vector(reach, radius, radius)))
    comp.add_instances(transforms, False, True)
    for index, beam in enumerate(stage_beams):
        for key, value in enumerate([*beam["color"], beam["intensity"], beam["aperture"], beam["softness"]]):
            comp.set_custom_data_value(index, key, float(value), False)
    stats["beam_instances"] = comp.get_instance_count()

    dots = spawn(unreal.StaticMeshActor, unreal.Vector(), label="TheaterOp_AisleDots", tags=["S2C.Sticks"])
    sc = add_ism(dots, "TheaterOp_AisleDots", billboard, hierarchical=True)
    sc.set_material(0, aisle_mat)
    sc.set_num_custom_data_floats(9)
    sc.set_editor_property("cast_shadow", False)
    sc.add_instances([unreal.Transform(location=ue(*p[:3])) for p in crowd["dots"]], False, True)
    for index, point in enumerate(crowd["dots"]):
        for key, value in enumerate([point[3], point[4], point[5], -1, 0, 0, 0, 0, 0]):
            sc.set_custom_data_value(index, key, float(value), False)
    stats["aisle_dots"] = sc.get_instance_count()

    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 1400, 0), label="TheaterOp_Haze", tags=["S2C.Fog"])
    fc = fog.component
    fc.set_editor_property("fog_density", 0.0014)
    fc.set_editor_property("fog_height_falloff", 0.05)
    fc.set_editor_property("volumetric_fog_distance", 9000.0)
    fc.set_volumetric_fog(True)
    fc.set_editor_property("volumetric_fog_scattering_distribution", 0.48)
    ppv = spawn(unreal.PostProcessVolume, unreal.Vector(0, 1400, 500), label="TheaterOp_PostProcess", tags=["S2C.PPV"])
    ppv.set_editor_property("unbound", True)
    settings = ppv.get_editor_property("settings")
    # The web draws the theater at a fixed exposure (grade.exposure 1.25); UE's eye adaptation lifted the dark house
    # several times over it (beams and the lit set at 20/42/52 s, measured against capture-web-show.mjs). Found with
    # r.ExposureOffset on the packaged map; as a PPV bias -2.7 came out about 1.5-2x darker than the cvar, so -2.0.
    _set(settings, {"override_auto_exposure_bias": True, "auto_exposure_bias": EXPOSURE_BIAS,
                    "override_auto_exposure_min_brightness": True, "auto_exposure_min_brightness": 0.0,
                    "override_auto_exposure_max_brightness": True, "auto_exposure_max_brightness": 3.0,
                    "override_bloom_intensity": True, "bloom_intensity": 0.55})
    ppv.set_editor_property("settings", settings)
    cls = unreal.load_class(None, "/Script/Song2Concert.S2CShowDirector")
    if not cls:
        raise RuntimeError("Song2Concert director class unavailable")
    director = spawn(cls, unreal.Vector(0, 1400, 500), label="ShowDirector", tags=["S2C.Director"])
    director.set_editor_property("show_parameters", mpc)
    director.set_editor_property("stage_z", float(rig["stageTarget"][2]))
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    with open(os.path.join(EXPORT, "show-assembly.json"), "w", encoding="utf-8") as output:
        json.dump(stats, output, indent=2)
    log("rig %s in %.1fs" % (json.dumps(stats), time.time() - t0))


main()
