"""Import the Stadium 360 venue exported by docs/ue5/venues/stadium/export-stadium-venue.mjs --mode 360.

  .ue5-local/export/stadium-360/structure.glb -> /Game/Porting/Stadium/360/Venue/Structure
  .ue5-local/export/stadium-360/instanced.glb -> /Game/Porting/Stadium/360/Venue/Instanced

Writes .ue5-local/import/stadium360-venue.json.
"""

import json
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SRC = os.path.join(REPO, ".ue5-local", "export", "stadium-360")
VENUE_JSON = os.path.join(SRC, "venue.json")
REPORT = os.path.join(REPO, ".ue5-local", "import", "stadium360-venue.json")
DEST = "/Game/Porting/Stadium/360/Venue"
PARTS = (("structure.glb", DEST + "/Structure"), ("instanced.glb", DEST + "/Instanced"))


def log(msg):
    unreal.log("[stadium360-venue-import] " + msg)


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
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    expected = set(venue["meshes"].keys())
    imported_names = set()
    report = {"parts": {}}
    for name, dest in PARTS:
        paths, secs = import_glb(os.path.join(SRC, name), dest)
        meshes, mats, kinds = [], {}, {}
        for asset in unreal.EditorAssetLibrary.list_assets(dest, recursive=True):
            obj = unreal.load_asset(asset)
            kind = obj.get_class().get_name()
            kinds[kind] = kinds.get(kind, 0) + 1
            if isinstance(obj, unreal.StaticMesh):
                imported_names.add(obj.get_name())
                slots = []
                for slot in obj.get_editor_property("static_materials"):
                    mi = slot.get_editor_property("material_interface")
                    slots.append(mi.get_path_name() if mi else None)
                meshes.append({
                    "asset": obj.get_path_name(),
                    "name": obj.get_name(),
                    "tris": obj.get_num_triangles(0),
                    "nanite": obj.get_editor_property("nanite_settings").get_editor_property("enabled"),
                    "slots": slots,
                })
            elif isinstance(obj, unreal.MaterialInstance):
                parent = obj.get_editor_property("parent")
                key = parent.get_path_name() if parent else None
                mats[key] = mats.get(key, 0) + 1
        report["parts"][name] = {
            "dest": dest,
            "seconds": round(secs, 1),
            "imported_objects": len(paths),
            "asset_kinds": kinds,
            "material_parents": mats,
            "static_meshes": meshes,
        }
        log("%s: %s" % (name, kinds))

    missing = sorted(expected - imported_names)
    extra = sorted(imported_names - expected)
    report["missing"] = missing
    report["extra"] = extra
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=1)
    log("imported %d/%d expected meshes (missing=%d, extra=%d), report %s" % (
        len(imported_names), len(expected), len(missing), len(extra), REPORT))
    if missing or extra:
        raise RuntimeError("Mesh mismatch: missing=%s extra=%s" % (missing[:10], extra[:10]))


main()
