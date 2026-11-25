"""Assemble /Game/Maps/Stadium360 from the Stadium 360 web export.

Inputs:
  .ue5-local/export/stadium-360/venue.json
Assets:
  /Game/Porting/Stadium/360/Venue/Structure
  /Game/Porting/Stadium/360/Venue/Instanced
  /Game/Porting/Stadium/Materials/M_S2C_Stadium_NightSky
  /Game/Porting/Stadium/Materials/M_S2C_Stadium_Arch
"""

import json
import math
import os
import time

import unreal

MAP_PATH = "/Game/Maps/Stadium360"
REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium-360", "venue.json")
STRUCTURE = "/Game/Porting/Stadium/360/Venue/Structure"
INSTANCED = "/Game/Porting/Stadium/360/Venue/Instanced"
STADIUM_MAT_DIR = "/Game/Porting/Stadium/Materials"
EFFECT_MESHES = {"I_Equipment_contact_shadows_1"}
LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[stadium360-map] " + msg)


def loc(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def web_transform(t):
    px, py, pz, qx, qy, qz, qw, sx, sy, sz = t
    q = unreal.Quat(-qx, -qz, -qy, qw)
    return unreal.Transform(location=loc(px, py, pz), rotation=q.rotator(), scale=unreal.Vector(sx, sz, sy))


def srgb_color(linear):
    enc = lambda c: 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055
    r, g, b = (max(0, min(255, round(255 * enc(max(0.0, min(1.0, c)))))) for c in linear[:3])
    return unreal.Color(r=r, g=g, b=b, a=255)


def spawn(actor_class, location=None, rotation=None, label=None, folder=None):
    a = unreal.EditorLevelLibrary.spawn_actor_from_class(
        actor_class, location or unreal.Vector(0, 0, 0), rotation or unreal.Rotator(roll=0, pitch=0, yaw=0))
    if a is None:
        raise RuntimeError("Failed to spawn " + actor_class.get_name())
    if label:
        a.set_actor_label(label)
    if folder:
        a.set_folder_path(folder)
    return a


def add_hism(actor, name, mesh):
    subs = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root = subs.k2_gather_subobject_data_for_instance(actor)[0]
    handle, fail = subs.add_new_subobject(unreal.AddNewSubobjectParams(
        parent_handle=root, new_class=unreal.HierarchicalInstancedStaticMeshComponent, blueprint_context=None))
    if not fail.is_empty():
        raise RuntimeError("add_new_subobject failed: %s" % fail)
    subs.rename_subobject(handle, unreal.Text(name))
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    comp = lib.get_associated_object(lib.get_data(handle))
    comp.set_static_mesh(mesh)
    comp.set_mobility(unreal.ComponentMobility.STATIC)
    return comp


def open_map():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if LIB.does_asset_exist(MAP_PATH):
        if not levels.load_level(MAP_PATH):
            raise RuntimeError("load_level failed")
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        actors.destroy_actors([a for a in actors.get_all_level_actors()
                               if not isinstance(a, (unreal.WorldSettings, unreal.Brush))])
    elif not levels.new_level(MAP_PATH):
        raise RuntimeError("new_level failed")
    return levels


def meshes_in(path):
    out = {}
    for asset in LIB.list_assets(path, recursive=True):
        o = unreal.load_asset(asset)
        if isinstance(o, unreal.StaticMesh):
            out[o.get_name()] = o
    return out


def main():
    t0 = time.time()
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    sky_mat = unreal.load_asset(STADIUM_MAT_DIR + "/M_S2C_Stadium_NightSky")
    arch_mat = unreal.load_asset(STADIUM_MAT_DIR + "/M_S2C_Stadium_Arch")
    if not sky_mat or not arch_mat:
        raise RuntimeError("Missing Stadium custom sky/arch materials in " + STADIUM_MAT_DIR)

    levels = open_map()
    sky_names = {n for n, f in venue["meshes"].items() if any(m.get("shaderKind") == "nightSky" for m in f.get("materials", []))}
    arch_names = set()
    for n, f in venue["meshes"].items():
        bbox = f.get("bbox")
        if any(m.get("shaderKind") == "arch" for m in f.get("materials", [])) or (
            f.get("geoType") == "TubeGeometry" and bbox and bbox[4] > 120.0
        ):
            arch_names.add(n)

    stats = {"structure_actors": 0, "hism": 0, "hism_instances": 0, "single_actors": 0, "seat_instances": 0, "lights": 0}

    structure = meshes_in(STRUCTURE)
    for name, mesh in sorted(structure.items()):
        if name in EFFECT_MESHES:
            continue
        if name in sky_names:
            ns = mesh.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            mesh.set_editor_property("nanite_settings", ns)
            mesh.set_material(0, sky_mat)
            LIB.save_loaded_asset(mesh)
        elif name in arch_names:
            ns = mesh.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            mesh.set_editor_property("nanite_settings", ns)
            mesh.set_material(0, arch_mat)
            LIB.save_loaded_asset(mesh)

        a = spawn(unreal.StaticMeshActor, label=name, folder="Structure")
        comp = a.static_mesh_component
        comp.set_static_mesh(mesh)
        if name in sky_names:
            comp.set_material(0, sky_mat)
            comp.set_editor_property("cast_shadow", False)
            comp.set_editor_property("affect_distance_field_lighting", False)
        elif name in arch_names:
            comp.set_material(0, arch_mat)
        stats["structure_actors"] += 1

    instanced = meshes_in(INSTANCED)
    host = spawn(unreal.StaticMeshActor, label="Stadium360_Instanced", folder="Instanced")
    for item in venue["instances"]:
        name = item["name"]
        if name in EFFECT_MESHES:
            continue
        mesh = instanced.get(name)
        if mesh is None:
            raise RuntimeError("missing instanced mesh asset " + name)
        facts = venue["meshes"].get(name, {})
        is_seat = facts.get("tris") == 8 and facts.get("label") == "Mesh" and facts.get("bbox") and abs(facts["bbox"][0] + 0.22) < 0.02
        if item["count"] == 1:
            t = web_transform(item["transforms"][0])
            a = spawn(unreal.StaticMeshActor, t.translation, t.rotation.rotator(), label=name, folder="Instanced")
            a.set_actor_scale3d(t.scale3d)
            a.static_mesh_component.set_static_mesh(mesh)
            stats["single_actors"] += 1
            continue
        comp = add_hism(host, name, mesh)
        comp.add_instances([web_transform(t) for t in item["transforms"]], False, True)
        if comp.get_instance_count() != item["count"]:
            raise RuntimeError("%s: %d instances, expected %d" % (name, comp.get_instance_count(), item["count"]))
        stats["hism"] += 1
        stats["hism_instances"] += item["count"]
        if is_seat:
            stats["seat_instances"] += item["count"]

    if stats["seat_instances"] != venue.get("seatCount", 0):
        raise RuntimeError("seat count mismatch: %d vs %s" % (stats["seat_instances"], venue.get("seatCount")))

    for i, l in enumerate(venue["lights"]):
        if l["type"] != "SpotLight":
            continue
        p, tgt = loc(*l["position"]), loc(*l["target"])
        a = spawn(unreal.SpotLight, p, unreal.MathLibrary.find_look_at_rotation(p, tgt), label="HouseSpot_%d" % i, folder="Lights")
        c = a.spot_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
        decay = float(l.get("decay") or 2.0)
        cd = float(l["intensity"]) * (80.0 ** (2.0 - decay))
        c.set_editor_property("intensity", cd)
        c.set_editor_property("light_color", srgb_color(l["color"]))
        outer = math.degrees(l["angle"])
        c.set_editor_property("outer_cone_angle", outer)
        c.set_editor_property("inner_cone_angle", outer * (1.0 - l.get("penumbra", 0.0)))
        c.set_editor_property("attenuation_radius", (l["distance"] or 315.0) * 100.0)
        c.set_editor_property("cast_shadows", bool(l.get("castShadow")))
        stats["lights"] += 1

    cam = venue["camera"]
    eye = loc(*cam["eye"])
    dx, dy, dz = cam["direction"][0], cam["direction"][2], cam["direction"][1]
    camera = spawn(unreal.CameraActor, eye, unreal.Rotator(roll=0, pitch=math.degrees(math.asin(dz)), yaw=math.degrees(math.atan2(dy, dx))),
                   label="FOH_Pitch_Camera", folder="Views")
    cc = camera.camera_component
    cc.set_editor_property("field_of_view", math.degrees(2 * math.atan(math.tan(math.radians(cam["fov"] / 2)) * cam["aspect"])))
    cc.set_editor_property("aspect_ratio", cam["aspect"])
    cc.set_editor_property("constrain_aspect_ratio", True)
    camera.set_editor_property("auto_activate_for_player", unreal.AutoReceiveInput.PLAYER0)
    spawn(unreal.PlayerStart, eye + unreal.Vector(0, 3000, 0), folder="Views")

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("saved %s in %.1fs: %s" % (MAP_PATH, time.time() - t0, json.dumps(stats)))


main()
