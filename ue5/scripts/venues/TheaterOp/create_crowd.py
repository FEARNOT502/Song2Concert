"""Place the Theater crowd on read-only, seated Tokyo Dome UE meshes."""

import json
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SRC = os.path.join(REPO, ".ue5-local", "export", "theater-op", "crowd")
DOME_PEOPLE = "/Game/Porting/TokyoDome/Crowd/people/StaticMeshes"
MAP_PATH = "/Game/Maps/TheaterOp"

def log(msg):
    unreal.log("[theater-op-crowd] " + msg)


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


def pose(t):
    x, y, z, qx, qy, qz, qw, sx, sy, sz = t
    return unreal.Transform(location=unreal.Vector(x * 100.0, z * 100.0, y * 100.0),
                            rotation=unreal.Quat(-qx, -qz, -qy, qw).rotator(),
                            scale=unreal.Vector(sx, sz, sy))


def main():
    t0 = time.time()
    crowd = json.load(open(os.path.join(SRC, "crowd.json"), encoding="utf-8"))
    banks = crowd["banks"]
    names = {f"P_h{hair}_seated" for hair in range(4)}
    if set(banks) != names:
        raise RuntimeError("Expected the four seated Tokyo Dome variants")
    meshes = {name: unreal.load_asset(f"{DOME_PEOPLE}/{name}") for name in names}
    if not all(isinstance(mesh, unreal.StaticMesh) for mesh in meshes.values()):
        raise RuntimeError("Missing a seated Tokyo Dome crowd mesh")

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    old = [a for a in actors.get_all_level_actors() if str(a.get_folder_path()) == "Crowd"]
    actors.destroy_actors(old)

    expected = sum(len(items) for items in banks.values())

    host = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    host.set_actor_label("TheaterOp_Crowd")
    host.set_folder_path("Crowd")
    placed = 0
    for name, people in sorted(banks.items()):
        comp = add_hism(host, name, meshes[name])
        comp.set_num_custom_data_floats(7)
        comp.add_instances([pose(person["transform"]) for person in people], False, True)
        for index, person in enumerate(people):
            for key, value in enumerate(person["color"]):
                comp.set_custom_data_value(index, key, float(value), False)
        comp.set_editor_property("cast_shadow", False)
        placed += comp.get_instance_count()
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    if placed != expected:
        raise RuntimeError("Crowd count mismatch: %d / %d" % (placed, expected))
    log("placed %d people using %d shared Tokyo Dome meshes, %.1fs" % (placed, len(banks), time.time() - t0))


main()
