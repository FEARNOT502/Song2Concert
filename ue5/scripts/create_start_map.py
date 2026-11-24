"""Create /Game/Maps/Start, the minimal start map for the packaged prototype.

Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import unreal

MAP_PATH = "/Game/Maps/Start"


def log(msg):
    unreal.log("[create_start_map] " + msg)


def spawn(actor_class, location, rotation=unreal.Rotator(roll=0, pitch=0, yaw=0)):
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(actor_class, location, rotation)
    if actor is None:
        raise RuntimeError("Failed to spawn " + actor_class.get_name())
    return actor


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
    floor.set_actor_scale3d(unreal.Vector(40, 40, 1))
    floor.set_actor_label("Floor")

    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(roll=0, pitch=-40, yaw=-30))
    sun.light_component.set_editor_property("atmosphere_sun_light", True)
    sun.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sun.set_actor_label("Sun")

    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 300))
    sky.light_component.set_editor_property("real_time_capture", True)
    sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky.set_actor_label("SkyLight")

    spawn(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0)).set_actor_label("SkyAtmosphere")

    spawn(unreal.PlayerStart, unreal.Vector(0, 0, 120)).set_actor_label("PlayerStart")

    # Visible marker in front of the default pawn (which looks down +X).
    text = spawn(unreal.TextRenderActor, unreal.Vector(800, 0, 220), unreal.Rotator(roll=0, pitch=0, yaw=180))
    comp = text.text_render
    comp.set_text("Song2Concert UE5 Start")
    comp.set_editor_property("horizontal_alignment", unreal.HorizTextAligment.EHTA_CENTER)
    comp.set_editor_property("world_size", 60.0)
    comp.set_editor_property("text_render_color", unreal.Color(255, 230, 120, 255))
    text.set_actor_label("StartMarker")

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("saved " + MAP_PATH)


main()
