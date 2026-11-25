"""Put the Club show rig into /Game/Maps/Club (folder "Show") for AS2CShowDirector.

Uses shared READ-ONLY assets under /Game/Porting/Show/ and /Game/Porting/Materials/.
"""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "club", "venue.json")
MAP_PATH = "/Game/Maps/Club"
SHOW_DIR = "/Game/Porting/Show"
MAT_DIR = "/Game/Porting/Materials"
MPC_PATH = SHOW_DIR + "/MPC_S2CShow"
STAGE_Z = 1.5

FIXTURES = {
    "I_Mesh_12": ("beam", 0.035, 12.0, 0.043, 0.05, 1),
    "I_Mesh_13": ("wash", 0.280, 5.0, 0.108, 0.90, 7),
    "I_Mesh_14": ("par", 0.200, 4.5, 0.055, 0.80, 1),
}

BLINDER_MESHES = ("S_Mesh_8", "S_Mesh_9", "S_Mesh_10", "S_Mesh_11")


def log(msg):
    unreal.log("[club-show] " + msg)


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


def spot(loc, target, candela, half_deg, label, tags, volumetric=0.0, radius=1600.0, inner=0.6):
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
    mpc = unreal.load_asset(MPC_PATH)
    cone = unreal.load_asset(SHOW_DIR + "/SM_S2C_BeamVolume")
    beam_mat = unreal.load_asset(MAT_DIR + "/M_S2C_Beam")
    flare_mat = unreal.load_asset(MAT_DIR + "/M_S2C_FlashFlare")
    billboard = unreal.load_asset("/Engine/BasicShapes/Plane")
    for n, obj in (("MPC", mpc), ("Cone", cone), ("Beam", beam_mat), ("Flare", flare_mat)):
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
            radius = 1.12 * (aperture + length * math.tan(half))
            xs.append(unreal.Transform(location=ue(*t[:3]), rotation=web_quat(t[3:7]).rotator(),
                                       scale=unreal.Vector(length, radius, radius)))
        comp.add_instances(xs, False, True)
        for i in range(len(xs)):
            comp.set_custom_data_value(i, 4, aperture, False)
            comp.set_custom_data_value(i, 5, softness, False)
        stats[kind] = len(xs)

    flash = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Show_Flash", tags=["S2C.Flash"])
    comp = add_ism(flash, "Flash_blinder", cone)
    comp.set_material(0, beam_mat)
    comp.set_num_custom_data_floats(6)
    comp.set_editor_property("cast_shadow", False)
    comp.set_editor_property("component_tags", [unreal.Name("blinder")])
    flare = add_ism(flash, "Flare_blinder", billboard)
    flare.set_material(0, flare_mat)
    flare.set_num_custom_data_floats(5)
    flare.set_editor_property("cast_shadow", False)
    flare.set_editor_property("component_tags", [unreal.Name("flare"), unreal.Name("blinder")])

    fwd = ue(0.0, -0.12, 1.0) / 100.0
    fwd.normalize()
    half, length, candela, aperture, flare_cm = 0.42, 6.5, 30.0, 0.05, 28.0
    radius = 1.12 * (aperture + length * math.tan(half))
    xs, flare_xs = [], []
    for i, mname in enumerate(BLINDER_MESHES):
        b = venue["meshes"][mname]["bbox"]
        p = ue((b[0] + b[3]) * 0.5, (b[1] + b[4]) * 0.5, (b[2] + b[5]) * 0.5)
        loc_cone = p + fwd * 5.0
        xs.append(unreal.Transform(location=loc_cone, rotation=unreal.MathLibrary.make_rot_from_x(fwd),
                                   scale=unreal.Vector(length, radius, radius)))
        flare_xs.append(unreal.Transform(location=p + fwd * 8.0))
        spot(loc_cone, loc_cone + fwd * 500.0, candela, 24.0, "Show_Blinder_%d" % i,
             ["S2C.FlashLight", "blinder"], volumetric=0.08, radius=1400.0, inner=0.35)
    comp.add_instances(xs, False, True)
    for i in range(len(xs)):
        comp.set_custom_data_value(i, 4, aperture, False)
        comp.set_custom_data_value(i, 5, 0.50, False)
    flare.add_instances(flare_xs, False, True)
    for i in range(len(flare_xs)):
        flare.set_custom_data_value(i, 4, flare_cm, False)
    stats["flash_blinder"] = len(xs)

    # Club key & color stage spots (L0..L3)
    for i in range(4):
        l = venue["lights"][i]
        spot(ue(*l["position"]), ue(*l["target"]), 0.0, 35.0, "Show_Key_%d" % i, ["S2C.KeyLight"],
             volumetric=0.18, radius=1600.0, inner=0.30)

    for a in actors.get_all_level_actors():
        if a.get_actor_label().startswith("HouseSpot_"):
            a.set_editor_property("tags", [unreal.Name("S2C.HouseSpot")])

    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 800, 0), label="Show_Haze", tags=["S2C.Fog"])
    fc = fog.component
    fc.set_editor_property("fog_density", 0.0022)
    fc.set_editor_property("fog_height_falloff", 0.15)
    fc.set_editor_property("volumetric_fog_distance", 3000.0)
    fc.set_editor_property("fog_cutoff_distance", 6000.0)
    fc.set_volumetric_fog(True)
    fc.set_editor_property("volumetric_fog_scattering_distribution", 0.50)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.01, 0.01, 0.012, 1))

    haze = spawn(unreal.LocalFogVolume, ue(0.0, 2.0, 3.5), label="Show_LocalHaze_0", tags=["S2C.LocalHaze"])
    haze.set_actor_scale3d(unreal.Vector(7.0 / 5.0, 7.0 / 5.0, 7.0 / 5.0))
    local = haze.get_component_by_class(unreal.LocalFogVolumeComponent)
    _set(local, {
        "radial_fog_extinction": 0.015,
        "height_fog_extinction": 0.01,
        "height_fog_falloff": 200.0,
        "fog_phase_g": 0.42,
        "fog_albedo": unreal.LinearColor(0.93, 0.87, 0.83, 1),
        "fog_emissive": unreal.LinearColor(0.002, 0.0012, 0.0008, 1),
    })

    ppv = spawn(unreal.PostProcessVolume, unreal.Vector(0, 800, 200), label="Show_PostProcess", tags=["S2C.PPV"])
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    for k, v in (
        ("override_auto_exposure_min_brightness", True), ("auto_exposure_min_brightness", 0.15),
        ("override_auto_exposure_max_brightness", True), ("auto_exposure_max_brightness", 2.0),
        ("override_bloom_intensity", True), ("bloom_intensity", 0.55),
        ("override_bloom_threshold", True), ("bloom_threshold", 1.0),
    ):
        s.set_editor_property(k, v)
    ppv.set_editor_property("settings", s)

    cls = unreal.load_class(None, "/Script/Song2Concert.S2CShowDirector")
    if not cls:
        raise RuntimeError("/Script/Song2Concert.S2CShowDirector class not loaded; build Song2ConcertEditor first")
    d = spawn(cls, unreal.Vector(0, 800, 400), label="ShowDirector", tags=["S2C.Director"])
    d.set_editor_property("show_parameters", mpc)
    for k, v in (
        ("beam_gain", 0.85),
        ("key_candela", 60.0),
        ("mover_candela", 80.0),
        ("stage_z", STAGE_Z),
    ):
        d.set_editor_property(k, v)
    stats["director"] = True

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("rig %s in %.1fs" % (json.dumps(stats), time.time() - t0))


main()
