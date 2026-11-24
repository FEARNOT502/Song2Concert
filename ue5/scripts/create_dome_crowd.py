"""Stand the Tokyo Dome crowd in /Game/Maps/TokyoDomeGeneral as 3D people.

Input: .ue5-local/export/crowd/{people.glb, crowd.json} from docs/ue5/export-dome-crowd.mjs.
  people.glb: 12 people (4 hair styles x arms down / one up / both up), UV0.x = body part
  crowd.json: people [x,y,z,h,cell,top,skin,rnd] where the web stands its cut-outs, tops/hairs palettes, stage

Each person becomes an instance of one of 16 Nanite HISMs (folder "Crowd"), facing the stage, with
per-instance custom data [topR, topG, topB, skin, hairR, hairG, hairB] that M_S2C_Person turns into
clothes, skin and hair the way people.js personMaterial does (pants = top * 0.35 + (0.02, 0.02, 0.025),
shoes 0.02, skinRamp). The field (cell 5) stands; the stands (cell 4) sit, as the web's waist-up cut-outs do.
The person at the listener's seat (A25 row 6 seat 4) is left out, as the web does.
Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import json
import math
import os
import time

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
SRC = os.path.join(REPO, ".ue5-local", "export", "crowd")
SEATS_JSON = os.path.join(REPO, ".ue5-local", "export", "dome-general-seats.json")
DEST = "/Game/Porting/TokyoDome/Crowd"
MASTER = "/Game/Porting/Materials/M_S2C_Person"
MAP_PATH = "/Game/Maps/TokyoDomeGeneral"

MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[dome-crowd] " + msg)


def hsh(n):
    return math.modf(math.sin(n * 91.3458) * 47453.5453)[0] % 1.0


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


def build_person_material():
    if LIB.does_asset_exist(MASTER):
        mat = unreal.load_asset(MASTER)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_S2C_Person", "/Game/Porting/Materials",
                                                                     unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)

    def e(cls, x, y, **props):
        ex = MEL.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            ex.set_editor_property(k, v)
        return ex

    tc = e(unreal.MaterialExpressionTextureCoordinate, -900, 0)
    part = e(unreal.MaterialExpressionComponentMask, -750, 0, r=True, g=False, b=False, a=False)
    MEL.connect_material_expressions(tc, "", part, "")
    top = e(unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, 150, data_index=0)
    skin = e(unreal.MaterialExpressionPerInstanceCustomData, -900, 300, data_index=3)
    hair = e(unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, 450, data_index=4)
    custom = e(unreal.MaterialExpressionCustom, -450, 150,
               output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, description="PersonColour",
               code=("// people.js personMaterial: 0 top, 1 skin, 2 hair, 3 pants, 4 shoes\n"
                     "float3 a = float3(0.72, 0.42, 0.28), b = float3(0.5, 0.24, 0.12), c = float3(0.14, 0.06, 0.03);\n"
                     "float3 skinC = Skin < 0.5 ? lerp(a, b, Skin * 2.0) : lerp(b, c, Skin * 2.0 - 1.0);\n"
                     "float3 pants = Top * 0.35 + float3(0.02, 0.02, 0.025);\n"
                     "return Part < 0.5 ? Top : Part < 1.5 ? skinC : Part < 2.5 ? Hair : Part < 3.5 ? pants : float3(0.02, 0.02, 0.02);"))
    inputs = []
    for name in ("Part", "Top", "Skin", "Hair"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    MEL.connect_material_expressions(part, "", custom, "Part")
    MEL.connect_material_expressions(top, "", custom, "Top")
    MEL.connect_material_expressions(skin, "", custom, "Skin")
    MEL.connect_material_expressions(hair, "", custom, "Hair")
    MEL.connect_material_property(custom, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = e(unreal.MaterialExpressionScalarParameter, -450, 400, parameter_name="Roughness", default_value=0.85)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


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
    cam = json.load(open(SEATS_JSON, encoding="utf-8"))["camera"]["eye"]
    meshes = import_people()
    mat = build_person_material()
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
    old = [a for a in actors.get_all_level_actors() if str(a.get_folder_path()) == "Crowd"]
    actors.destroy_actors(old)

    sx, sz = crowd["stage"][0], crowd["stage"][2]
    tops, hairs = crowd["tops"], crowd["hairs"]
    buckets = {name: [] for name in meshes}
    skipped = 0
    for i, (x, y, z, h, cell, top, skin, rnd) in enumerate(crowd["people"]):
        if math.hypot(x - cam[0], z - cam[2]) < 0.4 and abs(cam[1] - y) < 2.5:
            skipped += 1               # the listener's own place stays empty
            continue
        yaw = math.atan2(sx - x, sz - z)     # front +Z turned toward the stage
        hair_style = int(hsh(rnd * 13.1 + i * 0.37) * 4) % 4
        if cell == 4:                         # the stands: seated, hips over the place the web gives (seat centre + 0.12 m)
            pose = "seated"
        else:                                 # the field: standing, some arms up
            u = hsh(rnd * 7.7 + 1.3)
            pose = "bothup" if u < 0.12 else "oneup" if u < 0.32 else "down"
        hair_col = hairs[int(hsh(rnd * 3.3 + 2.1) * len(hairs)) % len(hairs)]
        t = unreal.Transform(location=unreal.Vector(x * 100.0, z * 100.0, y * 100.0),
                             rotation=unreal.Rotator(roll=0, pitch=0, yaw=-math.degrees(yaw)),
                             scale=unreal.Vector(h, h, h))
        buckets["P_h%d_%s" % (hair_style, pose)].append((t, tops[int(top) % len(tops)] + [skin] + hair_col))

    host = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    host.set_actor_label("TokyoDome_Crowd")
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
    log("placed %d people (skipped %d at the listener seat) in %d HISMs, %.1fs" %
        (placed, skipped, sum(1 for v in buckets.values() if v), time.time() - t0))


main()
