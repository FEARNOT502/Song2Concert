"""Stand the Stadium 360 crowd in /Game/Maps/Stadium360 as 3D people using READ-ONLY M_S2C_Person."""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SRC = os.path.join(REPO, ".ue5-local", "export", "stadium-360", "crowd")
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium-360", "venue.json")
SHARED_CROWD_DIR = "/Game/Porting/Stadium/Crowd"
DEST = "/Game/Porting/Stadium/360/Crowd"
MASTER = "/Game/Porting/Materials/M_S2C_Person"
MAP_PATH = "/Game/Maps/Stadium360"

LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[stadium360-crowd] " + msg)


def hsh(n):
    return math.modf(math.sin(n * 91.3458) * 47453.5453)[0] % 1.0


def load_or_import_people():
    meshes = {}
    for root in (SHARED_CROWD_DIR, DEST):
        if not LIB.does_directory_exist(root):
            continue
        for a in LIB.list_assets(root, recursive=True):
            o = unreal.load_asset(a)
            if isinstance(o, unreal.StaticMesh) and o.get_name().startswith("P_h"):
                meshes[o.get_name()] = o
        if len(meshes) == 16:
            return meshes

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
    cam = json.load(open(VENUE_JSON, encoding="utf-8"))["camera"]["eye"]
    meshes = load_or_import_people()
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

    sx, sz = crowd["stage"][0], crowd["stage"][2]
    tops, hairs = crowd["tops"], crowd["hairs"]
    buckets = {name: [] for name in meshes}
    skipped = 0
    for i, (x, y, z, h, cell, top, skin, rnd) in enumerate(crowd["people"]):
        if math.hypot(x - cam[0], z - cam[2]) < 0.4 and abs(cam[1] - y) < 2.5:
            skipped += 1
            continue
        yaw = math.atan2(sx - x, sz - z)
        hair_style = int(hsh(rnd * 13.1 + i * 0.37) * 4) % 4
        if cell == 4:
            pose = "seated"
        else:
            u = hsh(rnd * 7.7 + 1.3)
            pose = "bothup" if u < 0.12 else "oneup" if u < 0.32 else "down"
        hair_col = hairs[int(hsh(rnd * 3.3 + 2.1) * len(hairs)) % len(hairs)]
        t = unreal.Transform(location=unreal.Vector(x * 100.0, z * 100.0, y * 100.0),
                             rotation=unreal.Rotator(roll=0, pitch=0, yaw=-math.degrees(yaw)),
                             scale=unreal.Vector(h, h, h))
        buckets["P_h%d_%s" % (hair_style, pose)].append((t, tops[int(top) % len(tops)] + [skin] + hair_col))

    host = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    host.set_actor_label("Stadium360_Crowd")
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
    log("placed %d people (skipped %d) in %d HISMs, %.1fs" % (
        placed, skipped, sum(1 for v in buckets.values() if v), time.time() - t0))


main()
