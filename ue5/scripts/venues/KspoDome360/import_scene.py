"""Import the KSPO DOME-specific GLBs with Interchange and verify all mesh names."""

import json
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SRC = os.path.join(REPO, ".ue5-local", "export", "kspo-360")
REPORT = os.path.join(REPO, ".ue5-local", "import", "kspo-360-import.json")
DEST = "/Game/Porting/KspoDome360/Venue"
PARTS = (("structure.glb", DEST + "/Structure"), ("instanced.glb", DEST + "/Instanced"))


def log(msg):
    unreal.log("[kspo-360-import] " + msg)


def import_glb(path, dest):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    t0 = time.time()
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    paths = [str(p) for p in (task.get_editor_property("imported_object_paths") or [])]
    log("%s -> %s: %d objects in %.1fs" % (os.path.basename(path), dest, len(paths), time.time() - t0))
    return paths, time.time() - t0


def main():
    with open(os.path.join(SRC, "venue.json"), encoding="utf-8") as source:
        venue = json.load(source)
    expected = set(venue["meshes"]) - set(venue.get("reused", {}))
    actual = set()
    report = {"parts": {} }
    for name, dest in PARTS:
        paths, secs = import_glb(os.path.join(SRC, name), dest)
        meshes, mats, kinds = [], {}, {}
        for asset in unreal.EditorAssetLibrary.list_assets(dest, recursive=True):
            obj = unreal.load_asset(asset)
            kind = obj.get_class().get_name()
            kinds[kind] = kinds.get(kind, 0) + 1
            if isinstance(obj, unreal.StaticMesh):
                slots = []
                for slot in obj.get_editor_property("static_materials"):
                    mi = slot.get_editor_property("material_interface")
                    slots.append(mi.get_path_name() if mi else None)
                actual.add(obj.get_name())
                meshes.append({"asset": obj.get_path_name(), "name": obj.get_name(), "tris": obj.get_num_triangles(0),
                               "nanite": obj.get_editor_property("nanite_settings").get_editor_property("enabled"),
                               "slots": slots})
            elif isinstance(obj, unreal.MaterialInstance):
                parent = obj.get_editor_property("parent")
                key = parent.get_path_name() if parent else None
                mats[key] = mats.get(key, 0) + 1
        report["parts"][name] = {"dest": dest, "seconds": round(secs, 1), "imported_objects": len(paths),
                                 "asset_kinds": kinds, "material_parents": mats, "static_meshes": meshes}
        log("%s: %s" % (name, kinds))
    if actual != expected:
        raise RuntimeError("mesh mismatch: missing %s; extra %s" % (sorted(expected - actual), sorted(actual - expected)))
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=1)
    log("report written to " + REPORT)


main()
