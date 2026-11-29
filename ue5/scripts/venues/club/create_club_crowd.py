"""Stand the Club crowd (303 standing people) in /Game/Maps/Club using READ-ONLY M_S2C_Person."""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SRC = os.path.join(REPO, ".ue5-local", "export", "club", "crowd")
DEST = "/Game/Porting/Club/Crowd"
MASTER = "/Game/Porting/Materials/M_S2C_Person"
MAP_PATH = "/Game/Maps/Club"

LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[club-crowd] " + msg)


def import_people():
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(SRC, "people.glb"))
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    meshes = {}
    for a in LIB.list_assets(DEST, recursive=True):
        o = unreal.load_asset(a)
        if isinstance(o, unreal.StaticMesh) and o.get_name().startswith("P_h"):
            meshes[o.get_name()] = o
    if len(meshes) != 16:
        raise RuntimeError("expected 16 people meshes, got %s" % sorted(meshes))
    return meshes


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


def main():
    t0 = time.time()
    crowd = json.load(open(os.path.join(SRC, "crowd.json"), encoding="utf-8"))
    meshes = import_people()
    mat = unreal.load_asset(MASTER)
    if not mat:
        raise RuntimeError("Missing shared material " + MASTER)
    for m in meshes.values():
        m.set_material(0, mat)
        ns = m.get_editor_property("nanite_settings")
        ns.set_editor_property("enabled", True)
        m.set_editor_property("nanite_settings", ns)
        LIB.save_loaded_asset(m)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError("load_level failed")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors.destroy_actors([a for a in actors.get_all_level_actors() if str(a.get_folder_path()) == "Crowd"])

    buckets = {name: [] for name in meshes}
    for item in crowd["people3d"]:
        x, y, z = item["pos"]
        h = item["h"]
        t = unreal.Transform(
            location=unreal.Vector(x * 100.0, z * 100.0, y * 100.0),
            rotation=unreal.Rotator(roll=0, pitch=0, yaw=-math.degrees(item["turn"])),
            scale=unreal.Vector(h, h, h),
        )
        buckets["P_h%d_%s" % (item["hair"], item["pose"])].append((t, item["data"]))

    host = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    host.set_actor_label("Club_Crowd")
    host.set_folder_path("Crowd")
    placed = 0
    for name, items in sorted(buckets.items()):
        if not items:
            continue
        comp = add_hism(host, name, meshes[name])
        comp.set_num_custom_data_floats(7)
        comp.add_instances([t for t, _ in items], False, True)
        for idx, (_, data) in enumerate(items):
            for k, v in enumerate(data):
                comp.set_custom_data_value(idx, k, float(v), False)
        comp.set_editor_property("cast_shadow", True)
        placed += comp.get_instance_count()
    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("placed %d people in %d HISMs, %.1fs" % (
        placed, sum(1 for v in buckets.values() if v), time.time() - t0))


main()
