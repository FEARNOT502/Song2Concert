"""Assemble /Game/Maps/TokyoDomeGeneral from the web export.

Inputs (from docs/ue5/export-dome-venue.mjs and export-dome-seats.mjs):
  .ue5-local/export/dome/venue.json            per-instance transforms, lights
  .ue5-local/export/dome-general-seats.json    general seats, A25 row 6 seat 4 camera
Assets (from import_dome_venue.py, convert_dome_materials.py, import_tokyo_dome_general_seat.py).

Web (metres, +Y up, right-handed) -> UE (cm, +Z up, left-handed):
  location (x, y, z)           -> (x, z, y) * 100
  quaternion (x, y, z, w)      -> (-x, -z, -y, w)        (so a web yaw about +Y becomes UE yaw = -yaw)
  scale (sx, sy, sz)           -> (sx, sz, sy)
Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import json
import math
import os
import time

import unreal

MAP_PATH = "/Game/Maps/TokyoDomeGeneral"
REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "dome", "venue.json")
SEATS_JSON = os.path.join(REPO, ".ue5-local", "export", "dome-general-seats.json")
STRUCTURE = "/Game/Porting/TokyoDome/Venue/Structure"
INSTANCED = "/Game/Porting/TokyoDome/Venue/Instanced"
GENERAL_SEAT = "/Game/Porting/TokyoDome/tokyo-dome-general-seat/StaticMeshes/tokyo-dome-general-seat"
EFFECT_MESHES = {"I_Equipment_contact_shadows_1", "S_Mesh_133"}   # rebuilt later as UE effects


def log(msg):
    unreal.log("[dome-map] " + msg)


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
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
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
    for asset in unreal.EditorAssetLibrary.list_assets(path, recursive=True):
        o = unreal.load_asset(asset)
        if isinstance(o, unreal.StaticMesh):
            out[o.get_name()] = o
    return out


def main():
    t0 = time.time()
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    seats = json.load(open(SEATS_JSON, encoding="utf-8"))
    levels = open_map()
    stats = {"structure_actors": 0, "hism": 0, "hism_instances": 0, "single_actors": 0, "general_seats": 0, "lights": 0,
             "instance_colors_ignored": []}

    structure = meshes_in(STRUCTURE)
    for name, mesh in sorted(structure.items()):
        if name in EFFECT_MESHES:
            continue
        a = spawn(unreal.StaticMeshActor, label=name, folder="Structure")
        a.static_mesh_component.set_static_mesh(mesh)
        stats["structure_actors"] += 1

    instanced = meshes_in(INSTANCED)
    host = spawn(unreal.StaticMeshActor, label="TokyoDome_Instanced", folder="Instanced")
    for item in venue["instances"]:
        name = item["name"]
        if name in EFFECT_MESHES:
            continue
        mesh = instanced.get(name)
        if mesh is None:
            raise RuntimeError("missing instanced mesh asset " + name)
        if item.get("instanceColors"):
            stats["instance_colors_ignored"].append(name)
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

    seat_host = spawn(unreal.StaticMeshActor, label="TokyoDome_GeneralSeats", folder="Seats")
    gen = add_hism(seat_host, "GeneralSeats", unreal.load_asset(GENERAL_SEAT))
    gen.add_instances([unreal.Transform(location=loc(x, y, z), rotation=unreal.Rotator(roll=0, pitch=0, yaw=-math.degrees(yaw)),
                                        scale=unreal.Vector(sx, sz, sy))
                       for x, y, z, yaw, sx, sy, sz in seats["parts"]["general"]], False, True)
    stats["general_seats"] = gen.get_instance_count()
    if stats["general_seats"] != len(seats["parts"]["general"]):
        raise RuntimeError("general seat count mismatch")

    # the house spots (house lights up: the web's paused state)
    for i, l in enumerate(venue["lights"]):
        if l["type"] != "SpotLight":
            continue
        p, tgt = loc(*l["position"]), loc(*l["target"])
        a = spawn(unreal.SpotLight, p, unreal.MathLibrary.find_look_at_rotation(p, tgt), label="HouseSpot_%d" % i, folder="Lights")
        c = a.spot_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
        c.set_editor_property("intensity", float(l["intensity"]))      # three.js physical spot intensity is in candela
        c.set_editor_property("light_color", srgb_color(l["color"]))   # LightColor is an sRGB FColor
        outer = math.degrees(l["angle"])
        c.set_editor_property("outer_cone_angle", outer)
        c.set_editor_property("inner_cone_angle", outer * (1.0 - l.get("penumbra", 0.0)))
        c.set_editor_property("attenuation_radius", (l["distance"] or 300.0) * 100.0)
        c.set_editor_property("cast_shadows", bool(l.get("castShadow")))
        stats["lights"] += 1

    cam = seats["camera"]
    eye = loc(*cam["eye"])
    dx, dy, dz = cam["direction"][0], cam["direction"][2], cam["direction"][1]
    camera = spawn(unreal.CameraActor, eye, unreal.Rotator(roll=0, pitch=math.degrees(math.asin(dz)), yaw=math.degrees(math.atan2(dy, dx))),
                   label="A25_Row6_Seat4_Camera", folder="Views")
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
