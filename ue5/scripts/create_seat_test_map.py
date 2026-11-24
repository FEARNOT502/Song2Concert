"""Create /Game/Dev/SeatTest: three Tokyo Dome general seats placed with the web seat transform.

Web (three.js, metres, +Y up) seat s -> UE (cm, +Z up):
  location = (s.x, s.z, s.y) * 100
  yaw_deg  = -degrees(s.yaw)        # web rotates about +Y, local front is +Z (UE mesh front +Y)

The camera mirrors docs/ue5/render-seat-reference.mjs so the two renders can be compared.
Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import math

import unreal

MAP_PATH = "/Game/Dev/SeatTest"
SEAT = "/Game/Porting/TokyoDome/tokyo-dome-general-seat/StaticMeshes/tokyo-dome-general-seat"
MARKER_DIR = "/Game/Dev/Materials"

# Keep in sync with docs/ue5/render-seat-reference.mjs.
WEB_SEATS = [(-0.7, 0.0, 0.0, 0.0), (0.0, 0.0, 0.0, math.pi / 2), (0.7, 0.0, 0.0, math.pi)]  # x, y, z, yaw
WEB_CAMERA = (1.2, 1.4, 2.6)
WEB_TARGET = (0.0, 0.4, 0.0)
WEB_VFOV_DEG = 59.0
ASPECT = 16.0 / 9.0
WEB_MARKERS = [((1.0, 0.05, 0.0), "Red", unreal.LinearColor(1, 0, 0, 1)),     # web +X
               ((0.0, 0.05, 1.0), "Blue", unreal.LinearColor(0, 0, 1, 1))]    # web +Z


def to_ue(p):
    return unreal.Vector(p[0] * 100.0, p[2] * 100.0, p[1] * 100.0)


def spawn(actor_class, location, rotation=None):
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        actor_class, location, rotation or unreal.Rotator(roll=0, pitch=0, yaw=0))
    if actor is None:
        raise RuntimeError("Failed to spawn " + actor_class.get_name())
    return actor


def marker_material(name, color):
    path = "%s/MI_Marker%s" % (MARKER_DIR, name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mi = unreal.load_asset(path)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "MI_Marker" + name, MARKER_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mi.set_editor_property("parent", unreal.load_asset("/Engine/BasicShapes/BasicShapeMaterial"))
    unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, "Color", color)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    return mi


def main():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        # Rebuild in place: deleting a map asset and re-creating it at the same path fails.
        if not levels.load_level(MAP_PATH):
            raise RuntimeError("load_level failed for " + MAP_PATH)
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        keep = (unreal.WorldSettings, unreal.Brush)
        actors.destroy_actors([a for a in actors.get_all_level_actors() if not isinstance(a, keep)])
    elif not levels.new_level(MAP_PATH):
        raise RuntimeError("new_level failed for " + MAP_PATH)
    floor = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane"))
    floor.set_actor_scale3d(unreal.Vector(20, 20, 1))

    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(roll=0, pitch=-50, yaw=-120))
    sun.light_component.set_editor_property("atmosphere_sun_light", True)
    sun.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 300))
    sky.light_component.set_editor_property("real_time_capture", True)
    sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    spawn(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))

    seat_mesh = unreal.load_asset(SEAT)
    for i, (x, y, z, yaw) in enumerate(WEB_SEATS):
        seat = spawn(unreal.StaticMeshActor, to_ue((x, y, z)),
                     unreal.Rotator(roll=0, pitch=0, yaw=-math.degrees(yaw)))
        seat.static_mesh_component.set_static_mesh(seat_mesh)
        seat.set_actor_label("Seat%d_webYaw%d" % (i, round(math.degrees(yaw))))

    cube = unreal.load_asset("/Engine/BasicShapes/Cube")
    for pos, name, color in WEB_MARKERS:
        m = spawn(unreal.StaticMeshActor, to_ue(pos))
        m.static_mesh_component.set_static_mesh(cube)
        m.static_mesh_component.set_material(0, marker_material(name, color))
        m.set_actor_scale3d(unreal.Vector(0.1, 0.1, 0.1))
        m.set_actor_label("Marker" + name)

    # The default pawn (a sphere) spawns at a PlayerStart; keep it behind the compare camera.
    spawn(unreal.PlayerStart, unreal.Vector(600, 1500, 120))

    cam_loc, target = to_ue(WEB_CAMERA), to_ue(WEB_TARGET)
    cam = spawn(unreal.CameraActor, cam_loc, unreal.MathLibrary.find_look_at_rotation(cam_loc, target))
    comp = cam.camera_component
    # three.js fov is vertical; UE field_of_view is horizontal.
    comp.set_editor_property("field_of_view",
                             math.degrees(2 * math.atan(math.tan(math.radians(WEB_VFOV_DEG / 2)) * ASPECT)))
    comp.set_editor_property("aspect_ratio", ASPECT)
    comp.set_editor_property("constrain_aspect_ratio", True)
    cam.set_editor_property("auto_activate_for_player", unreal.AutoReceiveInput.PLAYER0)
    cam.set_actor_label("CompareCamera")

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    unreal.log("[seat-test] saved %s camera=%s rot=%s" % (MAP_PATH, cam_loc, cam.get_actor_rotation()))


main()
