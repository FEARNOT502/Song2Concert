"""Import public/assets/tokyo-dome-general-seat.glb with Interchange and compare it to the source.

Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash

Writes <repo>/.ue5-local/import/tokyo-dome-general-seat.json and logs a summary
prefixed with [seat-import].
"""

import json
import os
import struct

import unreal

DEST = "/Game/Porting/TokyoDome"
PROJECT_DIR = os.path.abspath(unreal.Paths.project_dir())
REPO = os.path.abspath(os.path.join(PROJECT_DIR, ".."))
SOURCE = os.path.join(REPO, "public", "assets", "tokyo-dome-general-seat.glb")
REPORT = os.path.join(REPO, ".ue5-local", "import", "tokyo-dome-general-seat.json")
MATERIAL_DIR = "/Game/Porting/Materials"
MASTER = MATERIAL_DIR + "/M_VertexColorPBR"
SEAT_MI = DEST + "/MI_TokyoDomeGeneralSeat"


def log(msg):
    unreal.log("[seat-import] " + msg)


# ---------------------------------------------------------------- source GLB

def read_glb(path):
    data = open(path, "rb").read()
    magic, version, _ = struct.unpack_from("<4sII", data, 0)
    assert magic == b"glTF" and version == 2, "not a glTF 2.0 binary"
    json_len, json_type = struct.unpack_from("<II", data, 12)
    assert json_type == 0x4E4F534A
    gltf = json.loads(data[20:20 + json_len])
    bin_off = 20 + json_len
    bin_len, bin_type = struct.unpack_from("<II", data, bin_off)
    assert bin_type == 0x004E4942
    blob = data[bin_off + 8:bin_off + 8 + bin_len]

    def accessor(i):
        acc = gltf["accessors"][i]
        view = gltf["bufferViews"][acc["bufferView"]]
        comps = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[acc["type"]]
        fmt = {5126: "f", 5123: "H", 5125: "I", 5121: "B"}[acc["componentType"]]
        start = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
        flat = struct.unpack_from("<%d%s" % (acc["count"] * comps, fmt), blob, start)
        return [flat[k:k + comps] for k in range(0, len(flat), comps)] if comps > 1 else list(flat)

    prim = gltf["meshes"][0]["primitives"][0]
    return {
        "gltf": gltf,
        "positions": accessor(prim["attributes"]["POSITION"]),
        "colors": accessor(prim["attributes"]["COLOR_0"]) if "COLOR_0" in prim["attributes"] else [],
        "indices": accessor(prim["indices"]),
    }


def bounds(points):
    mins = [min(p[a] for p in points) for a in range(3)]
    maxs = [max(p[a] for p in points) for a in range(3)]
    return mins, maxs, [maxs[a] - mins[a] for a in range(3)]


def forward_from_backrest(points, up_axis, horiz_axes):
    """Seat front points away from the backrest top. Returns (axis, sign)."""
    mins, maxs, size = bounds(points)
    top = [p for p in points if p[up_axis] >= mins[up_axis] + 0.8 * size[up_axis]]
    best = None
    for a in horiz_axes:
        centre = (mins[a] + maxs[a]) / 2
        top_c = sum(p[a] for p in top) / len(top)
        offset = top_c - centre
        if best is None or abs(offset) > abs(best[1]):
            best = (a, offset)
    axis, offset = best
    return axis, (-1 if offset > 0 else 1)


def color_histogram(colors, digits=3):
    hist = {}
    for c in colors:
        key = tuple(round(v, digits) for v in c[:3])
        hist[key] = hist.get(key, 0) + 1
    return hist


def max_color_error(colors, reference):
    """Largest per-channel distance from each colour to its nearest reference colour."""
    refs = [tuple(r[:3]) for r in reference]
    worst = 0.0
    for c in colors:
        worst = max(worst, min(max(abs(c[i] - r[i]) for i in range(3)) for r in refs))
    return worst


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


# ---------------------------------------------------------------- import

def import_seat():
    # Re-runs overwrite in place (replace_existing); deleting first and re-creating the same
    # packages in one session leaves stale linkers ("Error opening file").
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", SOURCE)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    imported = list(task.get_editor_property("imported_object_paths") or [])
    log("imported object paths: %s" % imported)
    return imported


def mesh_data(mesh, lod_type=unreal.GeometryScriptLODType.SOURCE_MODEL):
    """Positions (cm) and per-vertex linear colours via Geometry Script."""
    dyn = unreal.DynamicMesh()
    opts = unreal.GeometryScriptCopyMeshFromAssetOptions()
    opts.set_editor_property("apply_build_settings", False)
    lod = unreal.GeometryScriptMeshReadLOD()
    lod.set_editor_property("lod_type", lod_type)
    lod.set_editor_property("lod_index", 0)
    dyn, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_from_static_mesh(mesh, dyn, opts, lod)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("copy_mesh_from_static_mesh failed")
    # Geometry Script returns (DynamicMesh, outputs...) tuples in Python.
    _, pos_list, _ = unreal.GeometryScript_MeshQueries.get_all_vertex_positions(dyn, True)
    lists = unreal.GeometryScript_List
    positions = [(v.x, v.y, v.z) for v in lists.convert_vector_list_to_array(pos_list)]
    # Per welded vertex; take the last colour seen rather than blending split values.
    _, color_list, valid, _ = unreal.GeometryScript_VertexColors.get_mesh_per_vertex_colors(dyn, False)
    colors = [(c.r, c.g, c.b) for c in lists.convert_color_list_to_array(color_list)] if valid else []
    triangles = unreal.GeometryScript_MeshQueries.get_num_triangle_i_ds(dyn)
    return positions, colors, triangles


def ensure_vertex_color_master():
    """Opaque lit master: BaseColor = VertexColor * BaseColorFactor, like glTF COLOR_0.

    The Interchange glTF instance (MI_Default_Opaque_DS) renders these seats white: its base colour
    ignores COLOR_0 (checked with the BaseColor buffer visualisation), so seats get this material.
    """
    lib = unreal.EditorAssetLibrary
    mel = unreal.MaterialEditingLibrary
    if lib.does_asset_exist(MASTER):
        return ensure_usage(unreal.load_asset(MASTER))
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "M_VertexColorPBR", MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("two_sided", True)
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -700, -100)
    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -700, 100)
    tint.set_editor_property("parameter_name", "BaseColorFactor")
    tint.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -400, 0)
    mel.connect_material_expressions(vc, "", mul, "A")
    mel.connect_material_expressions(tint, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    for name, value, prop, y in (("Metallic", 0.0, unreal.MaterialProperty.MP_METALLIC, 250),
                                 ("Roughness", 0.5, unreal.MaterialProperty.MP_ROUGHNESS, 350)):
        p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, y)
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", value)
        mel.connect_material_property(p, "", prop)
    return ensure_usage(mat, force=True)


# Usage flags the cooked/game shaders need. Without them the game falls back to the default material
# ("missing usage flag InstancedStaticMeshes / Nanite"): the seats are HISM instances and Interchange
# builds the seat mesh with Nanite on.
USAGES = ("used_with_instanced_static_meshes", "used_with_nanite")


def ensure_usage(mat, force=False):
    changed = force
    for flag in USAGES:
        if not mat.get_editor_property(flag):
            mat.set_editor_property(flag, True)
            changed = True
    if changed:
        unreal.MaterialEditingLibrary.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
    return mat


def assign_seat_material(mesh, gltf_material):
    """Material instance carrying the glTF factors, assigned to the seat's only slot."""
    master = ensure_vertex_color_master()
    lib = unreal.EditorAssetLibrary
    if lib.does_asset_exist(SEAT_MI):
        mi = unreal.load_asset(SEAT_MI)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            SEAT_MI.rsplit("/", 1)[1], DEST, unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", master)
    pbr = gltf_material.get("pbrMetallicRoughness", {})
    mel = unreal.MaterialEditingLibrary
    mel.set_material_instance_scalar_parameter_value(mi, "Metallic", pbr.get("metallicFactor", 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", pbr.get("roughnessFactor", 1.0))
    mel.set_material_instance_vector_parameter_value(
        mi, "BaseColorFactor", unreal.LinearColor(*pbr.get("baseColorFactor", [1.0, 1.0, 1.0, 1.0])))
    lib.save_loaded_asset(mi)
    mesh.set_material(0, mi)
    lib.save_loaded_asset(mesh)
    return mi


def material_info(mi):
    if mi is None:
        return None
    info = {"class": mi.get_class().get_name(), "path": mi.get_path_name()}
    if isinstance(mi, unreal.MaterialInstance):
        parent = mi.get_editor_property("parent")
        mel = unreal.MaterialEditingLibrary
        info["parent"] = parent.get_path_name() if parent else None
        info["base_material"] = mi.get_base_material().get_path_name()
        for name in ("MetallicFactor", "RoughnessFactor", "Metallic", "Roughness"):
            if name in [str(n) for n in mel.get_scalar_parameter_names(mi)]:
                info[name] = mel.get_material_instance_scalar_parameter_value(mi, name)
        c = mel.get_material_instance_vector_parameter_value(mi, "BaseColorFactor")
        info["BaseColorFactor"] = [c.r, c.g, c.b, c.a]
    return info


def main():
    src = read_glb(SOURCE)
    src_min, src_max, src_size = bounds(src["positions"])
    src_fwd = forward_from_backrest(src["positions"], 1, (0, 2))
    src_hist = color_histogram(src["colors"])
    mat = src["gltf"]["materials"][0]

    imported = import_seat()
    meshes = [unreal.load_asset(p.split(".")[0]) for p in imported]
    meshes = [m for m in meshes if isinstance(m, unreal.StaticMesh)]
    if not meshes:
        assets = unreal.EditorAssetLibrary.list_assets(DEST, recursive=True)
        meshes = [m for m in (unreal.load_asset(a) for a in assets) if isinstance(m, unreal.StaticMesh)]
    all_assets = [str(a) for a in unreal.EditorAssetLibrary.list_assets(DEST, recursive=True)]
    report = {
        "source": {
            "file": SOURCE,
            "vertices": len(src["positions"]),
            "triangles": len(src["indices"]) // 3,
            "bounds_min_m": src_min,
            "bounds_max_m": src_max,
            "size_m": src_size,
            "forward": "%s%s" % ("+" if src_fwd[1] > 0 else "-", "XYZ"[src_fwd[0]]),
            "material": mat["name"],
            "double_sided": mat.get("doubleSided", False),
            "metallic": mat["pbrMetallicRoughness"].get("metallicFactor"),
            "roughness": mat["pbrMetallicRoughness"].get("roughnessFactor"),
            "distinct_vertex_colors": len(src_hist),
        },
        "imported_assets": all_assets,
        "static_meshes": [],
    }

    for mesh in meshes:
        assign_seat_material(mesh, mat)
        box = mesh.get_bounding_box()
        mn, mx = box.min, box.max
        positions, colors, tri_count = mesh_data(mesh)
        fwd = forward_from_backrest(positions, 2, (0, 1))
        hist = color_histogram(colors)
        # Compare colours directly and after an sRGB->linear decode, against the source multiset.
        lin_hist = color_histogram([tuple(srgb_to_linear(v) for v in c) for c in colors])
        slots = []
        for slot in mesh.get_editor_property("static_materials"):
            mi = slot.get_editor_property("material_interface")
            slots.append({
                "slot": str(slot.get_editor_property("material_slot_name")),
                "material": material_info(mi),
            })
        # StaticMeshEditorSubsystem (has_vertex_colors) is not created under -run=pythonscript and the
        # deprecated library wrapper then returns False, so read the cooked-side render data instead.
        _, render_colors, _ = mesh_data(mesh, unreal.GeometryScriptLODType.RENDER_DATA)
        entry = {
            "asset": mesh.get_path_name(),
            "nanite_enabled": mesh.get_editor_property("nanite_settings").get_editor_property("enabled"),
            "render_vertices_lod0": mesh.get_num_vertices(0),
            "triangles_lod0": mesh.get_num_triangles(0),
            "source_model_vertices": len(positions),
            "source_model_triangles": tri_count,
            "bounds_min_cm": [mn.x, mn.y, mn.z],
            "bounds_max_cm": [mx.x, mx.y, mx.z],
            "size_cm": [mx.x - mn.x, mx.y - mn.y, mx.z - mn.z],
            "floor_z_cm_at_origin": mn.z,
            "forward": "%s%s" % ("+" if fwd[1] > 0 else "-", "XYZ"[fwd[0]]),
            "material_slots": slots,
            "render_data_vertex_colors": len(render_colors),
            # Render data stores 8-bit FColor (sRGB-encoded), so compare with a tolerance.
            "render_data_distinct_colors": len(color_histogram(render_colors)),
            "render_data_max_color_error": max_color_error(render_colors, src["colors"]),
            "source_model_max_color_error": max_color_error(colors, src["colors"]),
            "distinct_vertex_colors": len(hist),
            "vertex_color_instances": len(colors),
            "vertex_colors_match_source_linear": set(hist) == set(src_hist),
            "vertex_colors_match_after_srgb_decode": set(lin_hist) == set(src_hist),
            "sample_colors": [list(k) for k in sorted(hist)[:6]],
            "source_sample_colors": [list(k) for k in sorted(src_hist)[:6]],
        }
        report["static_meshes"].append(entry)

    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2)
    log(json.dumps(report))
    log("report written to " + REPORT)


main()
