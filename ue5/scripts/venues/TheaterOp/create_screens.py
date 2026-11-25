"""Bind LED wall meshes by their export IDs and tag the scene lights."""

import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "theater-op", "venue.json")
MAP_PATH = "/Game/Maps/TheaterOp"
MI_DIR = "/Game/Porting/TheaterOp/Materials/Screens"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary
PITCH = 0.0039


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
    with open(VENUE_JSON, encoding="utf-8") as source:
        walls = {wall["mesh"]: wall for wall in json.load(source)["screenMeshes"]}
    if not walls:
        unreal.log("[theater-op-screens] 0 LED walls in the web scene")
        return
    mat = unreal.load_asset("/Game/Porting/Materials/M_S2C_LedScreen")
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not mat or not levels.load_level(MAP_PATH):
        raise RuntimeError("Missing screen master or map")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    found = set()
    lights = 0
    for actor in actors.get_all_level_actors():
        if actor.actor_has_tag("S2C.ScreenLight"):
            actors.destroy_actor(actor)
            continue
        if not isinstance(actor, unreal.StaticMeshActor):
            continue
        comp = actor.static_mesh_component
        mesh = comp.get_editor_property("static_mesh")
        if not mesh or mesh.get_name() not in walls:
            continue
        name = mesh.get_name()
        wall = walls[name]
        comp.set_material(0, instance(mat, name, wall["w"], wall["h"], wall["bright"]))
        actor.set_editor_property("tags", [unreal.Name("S2C.Screen"), unreal.Name("aspect=%.4f" % wall["aspect"])])
        found.add(name)
        if wall["light"]:
            screen_light(actors, wall, lights)
            lights += 1
    if found != set(walls):
        raise RuntimeError("Missing LED walls: %s" % sorted(set(walls) - found))
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    unreal.log("[theater-op-screens] %d walls, %d lights" % (len(found), lights))


def screen_light(actors, wall, index):
    x, y, z = wall["centre"]
    nx, ny, nz = wall["normal"]
    normal = unreal.Vector(nx, nz, ny)
    loc = unreal.Vector(x * 100.0, z * 100.0, y * 100.0) + normal * 10.0
    actor = actors.spawn_actor_from_class(unreal.RectLight, loc, unreal.MathLibrary.make_rot_from_x(normal))
    actor.set_actor_label("Show_ScreenLight_%d" % index)
    actor.set_folder_path("Show")
    actor.set_editor_property("tags", [unreal.Name("S2C.ScreenLight")])
    comp = actor.rect_light_component
    comp.set_mobility(unreal.ComponentMobility.MOVABLE)
    comp.set_editor_property("intensity_units", unreal.LightUnits.NITS)
    comp.set_editor_property("intensity", 0.0)
    comp.set_editor_property("source_width", wall["w"] * 100.0)
    comp.set_editor_property("source_height", wall["h"] * 100.0)
    comp.set_editor_property("attenuation_radius", 16000.0)
    comp.set_editor_property("cast_shadows", False)
    comp.set_editor_property("volumetric_scattering_intensity", 0.0)


main()
