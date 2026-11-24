"""Place the Tokyo Dome GENERAL-mode seats exported from the web app into /Game/Dev/DomeSeats.

Input: <repo>/.ue5-local/export/dome-general-seats.json from docs/ue5/export-dome-seats.mjs.
Each web instance [x, y, z, yaw, sx, sy, sz] (metres, +Y up, front +Z turned by yaw about +Y) becomes
  location = (x, z, y) * 100 cm,  yaw = -degrees(yaw),  scale = (sx, sz, sy)
on one HierarchicalInstancedStaticMeshComponent of the imported general seat. A camera reproduces the
web A25 row 6 seat 4 view. Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import json
import math
import os

import unreal

MAP_PATH = "/Game/Dev/DomeSeats"
SEAT = "/Game/Porting/TokyoDome/tokyo-dome-general-seat/StaticMeshes/tokyo-dome-general-seat"
REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
EXPORT = os.path.join(REPO, ".ue5-local", "export", "dome-general-seats.json")


def log(msg):
    unreal.log("[dome-seats] " + msg)


def ue_location(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def spawn(actor_class, location, rotation=None):
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        actor_class, location, rotation or unreal.Rotator(roll=0, pitch=0, yaw=0))
    if actor is None:
        raise RuntimeError("Failed to spawn " + actor_class.get_name())
    return actor


def open_map():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        if not levels.load_level(MAP_PATH):
            raise RuntimeError("load_level failed")
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        keep = (unreal.WorldSettings, unreal.Brush)
        actors.destroy_actors([a for a in actors.get_all_level_actors() if not isinstance(a, keep)])
    elif not levels.new_level(MAP_PATH):
        raise RuntimeError("new_level failed")
    return levels


def add_hism(actor, name):
    """Add a HISM under the actor's root through the subobject system (works in the commandlet)."""
    subs = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root = subs.k2_gather_subobject_data_for_instance(actor)[0]
    params = unreal.AddNewSubobjectParams(
        parent_handle=root, new_class=unreal.HierarchicalInstancedStaticMeshComponent, blueprint_context=None)
    handle, fail = subs.add_new_subobject(params)
    if not fail.is_empty():
        raise RuntimeError("add_new_subobject failed: %s" % fail)
    subs.rename_subobject(handle, unreal.Text(name))
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    return lib.get_associated_object(lib.get_data(handle))


def main():
    data = json.load(open(EXPORT, encoding="utf-8"))
    seats = data["parts"]["general"]
    open_map()

    # StaticMeshActor (no mesh) as host: its root is already Static, so the Static HISM attaches cleanly
    host = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    host.set_actor_label("TokyoDome_GeneralSeats")

    hism = add_hism(host, "GeneralSeats")
    hism.set_static_mesh(unreal.load_asset(SEAT))
    hism.set_mobility(unreal.ComponentMobility.STATIC)

    transforms = []
    for x, y, z, yaw, sx, sy, sz in seats:
        transforms.append(unreal.Transform(
            location=ue_location(x, y, z),
            rotation=unreal.Rotator(roll=0, pitch=0, yaw=-math.degrees(yaw)),
            scale=unreal.Vector(sx, sz, sy)))
    hism.add_instances(transforms, False, True)
    count = hism.get_instance_count()
    if count != len(seats):
        raise RuntimeError("instance count %d != exported %d" % (count, len(seats)))

    # light for the lit view; the base-colour capture ignores it
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 5000), unreal.Rotator(roll=0, pitch=-55, yaw=-60))
    sun.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 3000))
    sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky.light_component.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    sky.light_component.set_editor_property("cubemap", unreal.load_asset("/Engine/MapTemplates/Sky/SunsetAmbientCubemap"))

    cam = data["camera"]
    eye = ue_location(*cam["eye"])
    dx, dy, dz = cam["direction"][0], cam["direction"][2], cam["direction"][1]  # web (x, y, z) -> UE (x, z, y)
    rot = unreal.Rotator(roll=0, pitch=math.degrees(math.asin(dz)), yaw=math.degrees(math.atan2(dy, dx)))
    camera = spawn(unreal.CameraActor, eye, rot)
    comp = camera.camera_component
    comp.set_editor_property("field_of_view", math.degrees(
        2 * math.atan(math.tan(math.radians(cam["fov"] / 2)) * cam["aspect"])))
    comp.set_editor_property("aspect_ratio", cam["aspect"])
    comp.set_editor_property("constrain_aspect_ratio", True)
    camera.set_editor_property("auto_activate_for_player", unreal.AutoReceiveInput.PLAYER0)
    camera.set_actor_label("A25_Row6_Seat4_Camera")
    # keep the default pawn (a sphere) behind the camera
    spawn(unreal.PlayerStart, eye + unreal.Vector(0, 3000, 0))

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("saved %s: %d instances, camera %s %s, hfov %.2f" % (
        MAP_PATH, count, eye, rot, comp.get_editor_property("field_of_view")))


main()
