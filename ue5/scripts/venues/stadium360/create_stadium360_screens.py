"""Configure LED screen materials and tags in /Game/Maps/Stadium360 using READ-ONLY M_S2C_LedScreen."""

import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium-360", "venue.json")
SCREENS_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium-360", "screens", "screens.json")
MAP_PATH = "/Game/Maps/Stadium360"
MI_DIR = "/Game/Porting/Stadium/360/Screens"
LED_MASTER = "/Game/Porting/Materials/M_S2C_LedScreen"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[stadium360-screens] " + msg)


def ue(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def instance(parent, mesh_name, w, h, pitch, bright):
    name = "MI_S2C_Led_" + mesh_name
    path = MI_DIR + "/" + name
    mi = unreal.load_asset(path) if LIB.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, MI_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", parent)
    MEL.set_material_instance_vector_parameter_value(mi, "Pix", unreal.LinearColor(w / pitch, h / pitch, 0, 0))
    MEL.set_material_instance_scalar_parameter_value(mi, "Bright", bright)
    MEL.update_material_instance(mi)
    LIB.save_loaded_asset(mi)
    return mi


def screen_light(actors, wall_actor, wall):
    for a in actors.get_all_level_actors():
        if a.actor_has_tag("S2C.ScreenLight"):
            actors.destroy_actor(a)
    origin, _ = wall_actor.get_actor_bounds(False)
    normal = ue(*wall["normal"]) / 100.0
    normal.normalize()
    loc = origin + normal * 10.0
    a = actors.spawn_actor_from_class(unreal.RectLight, loc, unreal.MathLibrary.make_rot_from_x(normal))
    a.set_actor_label("Show_ScreenLight")
    a.set_folder_path("Show")
    a.set_editor_property("tags", [unreal.Name("S2C.ScreenLight")])
    c = a.rect_light_component
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    try:
        c.set_editor_property("intensity_units", unreal.LightUnits.NITS)
    except Exception as e:  # noqa: BLE001
        log("rect light nits unavailable: %s" % e)
    c.set_editor_property("intensity", 0.0)
    c.set_editor_property("source_width", wall["w"] * 100.0)
    c.set_editor_property("source_height", wall["h"] * 100.0)
    c.set_editor_property("attenuation_radius", 18000.0)
    c.set_editor_property("barn_door_angle", 88.0)
    c.set_editor_property("barn_door_length", 0.0)
    c.set_editor_property("cast_shadows", False)
    c.set_editor_property("volumetric_scattering_intensity", 0.0)
    return ("Show_ScreenLight", [round(loc.x), round(loc.y), round(loc.z)], wall["w"], wall["h"])


def main():
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    walls = json.load(open(SCREENS_JSON, encoding="utf-8"))["idle"]["walls"]
    screen_meshes = {n for n, f in venue["meshes"].items() if any(m.get("shaderKind") == "ledScreen" for m in f.get("materials", []))}
    mat = unreal.load_asset(LED_MASTER)
    if not mat:
        raise RuntimeError("Missing shared material " + LED_MASTER)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    found = []
    for a in actors.get_all_level_actors():
        if not isinstance(a, unreal.StaticMeshActor):
            continue
        comp = a.static_mesh_component
        mesh = comp.get_editor_property("static_mesh")
        if mesh and mesh.get_name() in screen_meshes:
            origin, _ = a.get_actor_bounds(False)
            found.append((a, comp, mesh.get_name(), origin))

    if len(found) != len(walls):
        raise RuntimeError("expected %d LED walls, found %d (%s)" % (len(walls), len(found), [f[2] for f in found]))

    foh_idx = max(range(len(walls)), key=lambda idx: walls[idx]["normal"][2])
    report = []
    foh_actor = None
    for i, wall in enumerate(walls):
        wc = ue(*wall["centre"])
        best = min(found, key=lambda item: (item[3] - wc).length())
        found.remove(best)
        a, comp, mesh_name, _ = best
        if i == foh_idx:
            foh_actor = a
        mi = instance(mat, mesh_name, wall["w"], wall["h"], wall.get("pitch") or 0.005, wall["bright"])
        comp.set_material(0, mi)
        tags = [t for t in a.get_editor_property("tags") if not str(t).startswith(("S2C.Screen", "aspect="))]
        tags += [unreal.Name("S2C.Screen"), unreal.Name("aspect=%.4f" % wall["aspect"])]
        a.set_editor_property("tags", tags)
        report.append((a.get_actor_label(), mesh_name, wall["w"], wall["h"], wall["bright"], wall.get("pitch")))

    report.append(screen_light(actors, foh_actor, walls[foh_idx]))
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("walls %s" % json.dumps(report))


main()
