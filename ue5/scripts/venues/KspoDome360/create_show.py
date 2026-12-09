"""Place the exported KSPO DOME 360 fixtures, fanlights, haze and director."""

import json
import math
import os
import time

import unreal

import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
from fan_cues_round import close_round  # noqa: E402

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))


EXPORT = os.path.join(REPO, ".ue5-local", "export", "kspo-360")
VENUE_JSON = os.path.join(EXPORT, "venue.json")
CROWD_JSON = os.path.join(EXPORT, "crowd", "crowd.json")
FANLIGHT_JSON = os.path.join(EXPORT, "crowd", "fanlights.json")
VIEW_JSON = os.path.join(REPO, "ue5", "Content", "NonAssets", "Venues", "kspo-360.ue.json")
MAP_PATH = "/Game/Maps/KspoDome360"
MATERIAL_DIR = "/Game/Porting/KspoDome360/Materials"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

# angle, aperture, softness and lens pixels per head (rig.js, concert-models.js).
FIXTURES = {
    "beam": (0.025, 0.086, 0.05, 1),
    "spot": (0.100, 0.148, 0.25, 1),
    "wash": (0.220, 0.197, 0.90, 7),
    "par": (0.200, 0.123, 0.80, 1),
}
FLASH = {
    "blinder": (0.42, 40.0, 0.35, 220.0),
    "strobe": (0.60, 24.0, 0.30, 190.0),
}
# Keep the physical keys on the infield. KR1's 64 m reach still applies to
# the moving beam volumes, which are independent of surface lighting.
KEY_REACH_M = 38.0


def log(msg):
    unreal.log("[kspo-360-show] " + msg)


def ue(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def web_quat(q):
    return unreal.Quat(-q[0], -q[2], -q[1], q[3])


# ------------------------------------------------------------------ assets

def new_material(name):
    path = MATERIAL_DIR + "/" + name
    if LIB.does_asset_exist(path):
        m = unreal.load_asset(path)
        MEL.delete_all_material_expressions(m)
        return m
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())


def beam_material_instance(parent_mat, intensity):
    path = MATERIAL_DIR + "/MI_S2C_Beam"
    if LIB.does_asset_exist(path):
        mi = unreal.load_asset(path)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "MI_S2C_Beam", MATERIAL_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    mi.set_editor_property("parent", parent_mat)
    MEL.set_material_instance_scalar_parameter_value(mi, "BeamIntensity", float(intensity))
    MEL.update_material_instance(mi)
    if not LIB.save_loaded_asset(mi):
        raise RuntimeError("could not save " + path)
    return mi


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
    return close_round(cues)   # round the centre stage, the sweeps close on themselves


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
        raise RuntimeError("Run python ue5/scripts/docs/ue5/venues/KspoDome360/export-crowd.mjs before generating the show")
    with open(FANLIGHT_JSON, encoding="utf-8") as source:
        fan_room = json.load(source)
    with open(VIEW_JSON, encoding="utf-8") as source:
        view = json.load(source)
        stage_z = view["stageZ"]
        reach = 64.0  # gymnastic-arena-plan.js, KR1 reach
    mpc = unreal.load_asset(MPC_PATH)
    cone = unreal.load_asset("/Game/Porting/Show/SM_S2C_BeamVolume")
    beam_mat = beam_material_instance(unreal.load_asset("/Game/Porting/Materials/M_S2C_Beam"), 0.62)
    lens_mat = unreal.load_asset("/Game/Porting/Materials/M_S2C_FixtureLens")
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
    for kind, (half, aperture, softness, stride) in FIXTURES.items():
        proto = venue["fixtureMeshes"].get(kind)
        if not proto:
            continue
        lenses = instances[proto]["transforms"]
        if len(lenses) % stride:
            raise RuntimeError("%s: incomplete lens bank" % proto)
        centres = lenses[::stride]
        comp = add_ism(host, "Beam_" + kind, cone)
        comp.set_material(0, beam_mat)
        comp.set_num_custom_data_floats(6)
        comp.set_editor_property("cast_shadow", False)
        comp.set_editor_property("component_tags", [unreal.Name(kind), unreal.Name("aperture=%g" % aperture)])
        xs = []
        for t in centres:
            rotation = web_quat(t[3:7])
            position = ue(*t[:3])
            radius = 1.12 * (aperture + reach * math.tan(half))
            xs.append(unreal.Transform(location=position, rotation=rotation.rotator(),
                                       scale=unreal.Vector(reach, radius, radius)))
        comp.add_instances(xs, False, True)
        for i in range(len(xs)):
            comp.set_custom_data_value(i, 4, aperture, False)
            comp.set_custom_data_value(i, 5, softness, False)
        stats[kind] = len(xs)

    # show.js flashUnits: emissive faces, beam volumes and flares, with no
    # physical spotlights washing the seating bowl.
    flash = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Flash", tags=["S2C.Flash"])
    face_mat = unreal.load_asset("/Game/Porting/Materials/M_S2C_FlashFace")
    flare_mat = unreal.load_asset("/Game/Porting/Materials/M_S2C_FlashFlare")
    flash_faces = {}
    for a in actors.get_all_level_actors():
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            m = c.get_editor_property("static_mesh")
            if m and m.get_name() in venue["flashMeshes"]:
                flash_faces[m.get_name()] = c
    for kind, (half, length, aperture, flare_cm) in FLASH.items():
        banks = [proto for proto, role in venue["flashMeshes"].items() if role == kind]
        faces = [t for proto in banks for t in instances[proto]["transforms"]]
        if not faces:
            raise RuntimeError("No " + kind + " faces exported")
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
        for t in faces:
            rot = web_quat(t[3:7])
            fwd = rot.rotate_vector(unreal.Vector(0, 1, 0))   # the face's web +Z (three's lookAt) is UE +Y
            loc = ue(*t[:3]) + fwd * 25.0
            radius = 1.12 * (aperture + length * math.tan(half))
            xs.append(unreal.Transform(location=loc, rotation=unreal.MathLibrary.make_rot_from_x(fwd),
                                       scale=unreal.Vector(length, radius, radius)))
            flare_xs.append(unreal.Transform(location=ue(*t[:3]) + fwd * 35.0))
        comp.add_instances(xs, False, True)
        for i in range(len(xs)):
            comp.set_custom_data_value(i, 4, aperture, False)
            comp.set_custom_data_value(i, 5, 0.50, False)
        flare.add_instances(flare_xs, False, True)
        for i in range(len(flare_xs)):
            flare.set_custom_data_value(i, 4, flare_cm, False)
        for proto in banks:
            face = flash_faces[proto]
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
    if stats["lightsticks"] != len(pts):
        raise RuntimeError("Fanlight instance count mismatch")

    light_path = os.path.join(EXPORT, "rig-lights.json")
    with open(light_path, encoding="utf-8") as source:
        light_data = json.load(source)
    for i, light in enumerate(light_data):
        role = "KeyLight" if light["role"] == "show" else "MoverLight"
        distance = min(light["distance"], KEY_REACH_M) if role == "KeyLight" else light["distance"]
        spot(ue(*light["position"]), ue(*light["target"]), 0.0, math.degrees(light["angle"]),
             "Show_%s_%d" % (role, i), ["S2C." + role], volumetric=0.16 if role == "KeyLight" else 0.0,
             radius=100.0 * distance, inner=1.0 - light["penumbra"])
        stats[role] = stats.get(role, 0) + 1

    # haze and exposure
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 4500, 0), label="Show_Haze", tags=["S2C.Fog"])
    fc = fog.component
    fc.set_editor_property("fog_density", 0.002)
    fc.set_editor_property("fog_height_falloff", 0.05)
    fc.set_editor_property("volumetric_fog_distance", 14000.0)
    fc.set_volumetric_fog(True)
    fc.set_editor_property("volumetric_fog_scattering_distribution", 0.48)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.01, 0.01, 0.012, 1))
    for i, (x, y, z, radius) in enumerate(((-10, 5, stage_z + 5, 21), (10, 7, stage_z + 12, 23))):
        haze = spawn(unreal.LocalFogVolume, ue(x, y, z), label="Show_LocalHaze_%d" % i, tags=["S2C.LocalHaze"])
        haze.set_actor_scale3d(unreal.Vector(radius / 5.0, radius / 5.0, radius / 5.0))
        local = haze.get_component_by_class(unreal.LocalFogVolumeComponent)
        _set(local, {"radial_fog_extinction": 0.025, "height_fog_extinction": 0.020,
                     "height_fog_falloff": 350.0, "fog_phase_g": 0.42,
                     "fog_albedo": unreal.LinearColor(0.93, 0.87, 0.83, 1),
                     "fog_emissive": unreal.LinearColor(0.003, 0.0018, 0.0012, 1)})
    ppv = spawn(unreal.PostProcessVolume, unreal.Vector(0, 4500, 1000), label="Show_PostProcess", tags=["S2C.PPV"])
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    # The web uses a fixed grade, so the dark house should not raise exposure.
    for k, v in (("override_auto_exposure_method", True),
                 ("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL),
                 ("override_auto_exposure_apply_physical_camera_exposure", True),
                 ("auto_exposure_apply_physical_camera_exposure", False),
                 ("override_auto_exposure_bias", True), ("auto_exposure_bias", 0.12),
                 ("override_bloom_intensity", True), ("bloom_intensity", 0.38),
                 ("override_bloom_threshold", True), ("bloom_threshold", 1.2)):
        s.set_editor_property(k, v)
    ppv.set_editor_property("settings", s)

    # the director (C++), when the module with AS2CShowDirector is loaded
    cls = unreal.load_class(None, "/Script/Song2Concert.S2CShowDirector")
    if cls:
        d = spawn(cls, unreal.Vector(0, 4500, 2000), label="ShowDirector", tags=["S2C.Director"])
        d.set_editor_property("show_parameters", mpc)
        d.set_editor_property("stage_z", float(stage_z))
        d.set_editor_property("beam_gain", 0.41)
        d.set_editor_property("key_candela", 11800.0)  # concert-production.js, KSPO (gym) key power
        d.set_editor_property("fixture_lens_material", lens_mat)
        stats["director"] = True
    else:
        raise RuntimeError("Song2Concert director class unavailable")
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    with open(os.path.join(EXPORT, "show-assembly.json"), "w", encoding="utf-8") as output:
        json.dump(stats, output, indent=2)
    log("rig %s in %.1fs" % (json.dumps(stats), time.time() - t0))


main()
