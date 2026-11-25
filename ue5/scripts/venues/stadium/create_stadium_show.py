"""Put the Stadium GENERAL show rig into /Game/Maps/Stadium (folder "Show") for AS2CShowDirector.

Uses shared READ-ONLY assets under /Game/Porting/Show/ and /Game/Porting/Materials/.
"""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium", "venue.json")
CROWD_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium", "crowd", "crowd.json")
FANLIGHT_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium", "crowd", "fanlights.json")
MAP_PATH = "/Game/Maps/Stadium"
SHOW_DIR = "/Game/Porting/Show"
MAT_DIR = "/Game/Porting/Materials"
MPC_PATH = SHOW_DIR + "/MPC_S2CShow"
STAGE_Z = 20.0

FIXTURES = {
    "I_Mesh_225": ("beam", 0.025, 150.0, 0.086, 0.05, 1),
    "I_Mesh_226": ("spot", 0.100, 150.0, 0.148, 0.25, 1),
    "I_Mesh_227": ("wash", 0.220, 150.0, 0.197, 0.90, 7),
    "I_Mesh_228": ("par", 0.200, 150.0, 0.123, 0.80, 1),
}

FLASH = {
    "I_SG2_51": ("blinder", 0.36, 32.0, 90000.0, 0.35, 220.0),
    "I_SG2_53": ("strobe", 0.48, 22.0, 75000.0, 0.30, 190.0),
}


def log(msg):
    unreal.log("[stadium-show] " + msg)


def ue(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def web_quat(q):
    return unreal.Quat(-q[0], -q[2], -q[1], q[3])


def _set(obj, props):
    for k, v in props.items():
        obj.set_editor_property(k, v)
    return obj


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


def spot(loc, target, candela, half_deg, label, tags, volumetric=0.0, radius=8500.0, inner=0.6):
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
    fan_room = json.load(open(FANLIGHT_JSON, encoding="utf-8"))
    crowd_data = json.load(open(CROWD_JSON, encoding="utf-8"))

    mpc = unreal.load_asset(MPC_PATH)
    cone = unreal.load_asset(SHOW_DIR + "/SM_S2C_BeamVolume")
    beam_mat = unreal.load_asset(MAT_DIR + "/M_S2C_Beam")
    lens_mat = unreal.load_asset(MAT_DIR + "/M_S2C_FixtureLens")
    flare_mat = unreal.load_asset(MAT_DIR + "/M_S2C_FlashFlare")
    stick_mat = unreal.load_asset(MAT_DIR + "/M_S2C_Stick")
    billboard = unreal.load_asset("/Engine/BasicShapes/Plane")
    for n, obj in (("MPC", mpc), ("Cone", cone), ("Beam", beam_mat), ("Lens", lens_mat), ("Flare", flare_mat), ("Stick", stick_mat)):
        if not obj:
            raise RuntimeError("Missing shared asset: " + n)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors.destroy_actors([a for a in actors.get_all_level_actors() if str(a.get_folder_path()) == "Show"])

    stats = {}
    host = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Beams", tags=["S2C.Beams"])
    instances = {i["name"]: i for i in venue["instances"]}
    for proto, (kind, half, length, aperture, softness, stride) in FIXTURES.items():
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
            reach = 31.36 if t[1] < 4.5 and kind in ("spot", "wash", "par") else length
            radius = 1.12 * (aperture + reach * math.tan(half))
            xs.append(unreal.Transform(location=ue(*t[:3]), rotation=web_quat(t[3:7]).rotator(),
                                       scale=unreal.Vector(reach, radius, radius)))
        comp.add_instances(xs, False, True)
        for i in range(len(xs)):
            comp.set_custom_data_value(i, 4, aperture, False)
            comp.set_custom_data_value(i, 5, softness, False)
        stats[kind] = len(xs)

    flash = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Flash", tags=["S2C.Flash"])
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
        xs, flare_xs = [], []
        for i, t in enumerate(faces):
            rot = web_quat(t[3:7])
            fwd = rot.rotate_vector(unreal.Vector(0, 1, 0))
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
        stats["flash_" + kind] = len(xs)

    sticks = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Lightsticks", tags=["S2C.Sticks"])
    sc = add_ism(sticks, "Lightsticks", billboard, hierarchical=True)
    sc.set_material(0, stick_mat)
    sc.set_num_custom_data_floats(9)
    sc.set_editor_property("cast_shadow", False)
    pts = fan_room["points"]
    stats["fanlights"] = len(pts)
    aisle = [[*p[:4], p[5], 0, -1, 0, 0, 0, 0, 0] for p in crowd_data["lights"]]
    pts = pts + aisle
    stats["aisle_lights"] = len(aisle)
    sc.add_instances([unreal.Transform(location=ue(*p[:3])) for p in pts], False, True)
    for i, p in enumerate(pts):
        for k, v in enumerate(p[3:]):
            sc.set_custom_data_value(i, k, float(v), False)
    stats["lightsticks"] = sc.get_instance_count()

    # Stadium GENERAL key / wash spots (concert-production.js:630-653; L.rig=36, L.tip=86, L.deck=2.9, L.runway=1.85)
    for i, s in enumerate((-1, 1)):
        az = 0.82 * s
        loc = ue(24.0 * math.sin(az), 32.3, STAGE_Z + 24.0 * math.cos(az))
        spot(loc, ue(0.0, 2.9, STAGE_Z), 0.0, 22.0, "Show_Key_%d" % i, ["S2C.KeyLight"], volumetric=0.16, radius=9000.0, inner=0.20)
    for i, s in enumerate((-1, 1)):
        spot(ue(24.0 * s, 30.0, 100.0), ue(0.0, 2.4, 83.6), 0.0, 11.0, "Show_Key_%d" % (i + 2), ["S2C.KeyLight"],
             radius=5500.0, inner=0.25)

    spot_item = instances["I_Mesh_226"]["transforms"]
    for i in range(6):
        t = spot_item[(i * len(spot_item)) // 6]
        loc = ue(t[0], t[1], t[2])
        spot(loc, ue(0.0, 0.0, 64.0), 0.0, math.degrees(FIXTURES["I_Mesh_226"][1]) * 1.55, "Show_Mover_%d" % i, ["S2C.MoverLight"],
             volumetric=0.22 if i in (1, 4) else 0.0, radius=8500.0, inner=0.15)

    for a in actors.get_all_level_actors():
        if a.get_actor_label().startswith("HouseSpot_"):
            a.set_editor_property("tags", [unreal.Name("S2C.HouseSpot")])

    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 6400, 0), label="Show_Haze", tags=["S2C.Fog"])
    fc = fog.component
    fc.set_editor_property("fog_density", 0.0012)
    fc.set_editor_property("fog_height_falloff", 0.05)
    fc.set_editor_property("volumetric_fog_distance", 22000.0)
    fc.set_editor_property("fog_cutoff_distance", 50000.0)
    fc.set_volumetric_fog(True)
    fc.set_editor_property("volumetric_fog_scattering_distribution", 0.48)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.01, 0.01, 0.012, 1))

    for i, (x, y, z, radius) in enumerate(((-24, 6, 48, 38), (24, 9, 68, 36))):
        haze = spawn(unreal.LocalFogVolume, ue(x, y, z), label="Show_LocalHaze_%d" % i, tags=["S2C.LocalHaze"])
        haze.set_actor_scale3d(unreal.Vector(radius / 5.0, radius / 5.0, radius / 5.0))
        local = haze.get_component_by_class(unreal.LocalFogVolumeComponent)
        _set(local, {
            "radial_fog_extinction": 0.035,
            "height_fog_extinction": 0.025,
            "height_fog_falloff": 350.0,
            "fog_phase_g": 0.42,
            "fog_albedo": unreal.LinearColor(0.93, 0.87, 0.83, 1),
            "fog_emissive": unreal.LinearColor(0.0025, 0.0015, 0.001, 1),
        })

    ppv = spawn(unreal.PostProcessVolume, unreal.Vector(0, 6400, 1000), label="Show_PostProcess", tags=["S2C.PPV"])
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    for k, v in (
        ("override_auto_exposure_min_brightness", True), ("auto_exposure_min_brightness", 1.0),
        ("override_auto_exposure_max_brightness", True), ("auto_exposure_max_brightness", 4.0),
        ("override_bloom_intensity", True), ("bloom_intensity", 0.38),
        ("override_bloom_threshold", True), ("bloom_threshold", 1.2),
    ):
        s.set_editor_property(k, v)
    ppv.set_editor_property("settings", s)

    cls = unreal.load_class(None, "/Script/Song2Concert.S2CShowDirector")
    if not cls:
        raise RuntimeError("/Script/Song2Concert.S2CShowDirector class not loaded; build Song2ConcertEditor first")
    d = spawn(cls, unreal.Vector(0, 6400, 2000), label="ShowDirector", tags=["S2C.Director"])
    d.set_editor_property("show_parameters", mpc)
    d.set_editor_property("fixture_lens_material", lens_mat)
    d.set_editor_property("stage_z", STAGE_Z)
    d.set_editor_property("key_candela", 30900.0)
    d.set_editor_property("beam_gain", 0.46)
    stats["director"] = True

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("rig %s in %.1fs" % (json.dumps(stats), time.time() - t0))


main()
