"""Assemble the KSPO DOME map from the live KSPO DOME 360 export."""

import json
import math
import os
import time

import unreal

MAP_PATH = "/Game/Maps/KspoDome360"
REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
EXPORT = os.path.join(REPO, ".ue5-local", "export", "kspo-360")
VENUE_JSON = os.path.join(EXPORT, "venue.json")
VIEW_JSON = os.path.join(REPO, "ue5", "Content", "NonAssets", "Venues", "kspo-360.ue.json")
DEST = "/Game/Porting/KspoDome360/Venue"
# per-instance colour (three.js InstancedMesh.instanceColor: the seats' mosaic) for meshes the show does not drive
COLOR_MASTER = "/Game/Porting/KspoDome/Materials/M_KspoInstanceColor"   # shared with GENERAL
COLOR_MI_DIR = "/Game/Porting/KspoDome360/Materials/InstanceColor"
LIB = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary


def log(msg):
    unreal.log("[kspo-360-map] " + msg)


def loc(x, y, z):
    return unreal.Vector(x * 100.0, z * 100.0, y * 100.0)


def web_transform(t):
    px, py, pz, qx, qy, qz, qw, sx, sy, sz = t
    q = unreal.Quat(-qx, -qz, -qy, qw)
    return unreal.Transform(location=loc(px, py, pz), rotation=q.rotator(), scale=unreal.Vector(sx, sz, sy))


def srgb_color(linear):
    enc = lambda c: 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055
    r, g, b = (max(0, min(255, round(255 * enc(max(0.0, min(1.0, c)))))) for c in linear[:3])
    return unreal.Color(r=r, g=g, b=b, a=255)


def spawn(actor_class, location=None, rotation=None, label=None, folder=None):
    a = unreal.EditorLevelLibrary.spawn_actor_from_class(
        actor_class, location or unreal.Vector(0, 0, 0), rotation or unreal.Rotator(roll=0, pitch=0, yaw=0))
    if a is None:
        raise RuntimeError("Failed to spawn " + actor_class.get_name())
    if label:
        a.set_actor_label(label)
    if folder:
        a.set_folder_path(folder)
    return a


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


def instance_color_master():
    """Lit, base colour = BaseColorFactor x per-instance custom data 0..2 (linear, as three.js multiplies
    material.color by instanceColor). Two-sided like the web's seat material (side 2)."""
    if LIB.does_asset_exist(COLOR_MASTER):
        mat = unreal.load_asset(COLOR_MASTER)
        MEL.delete_all_material_expressions(mat)
    else:
        folder, name = COLOR_MASTER.rsplit("/", 1)
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)

    def e(cls, x, y, **props):
        ex = MEL.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            ex.set_editor_property(k, v)
        return ex

    col = e(unreal.MaterialExpressionPerInstanceCustomData3Vector, -700, 0, data_index=0)
    factor = e(unreal.MaterialExpressionVectorParameter, -700, -200, parameter_name="BaseColorFactor",
               default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = e(unreal.MaterialExpressionMultiply, -400, -100)
    MEL.connect_material_expressions(factor, "", mul, "A")
    MEL.connect_material_expressions(col, "", mul, "B")
    MEL.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = e(unreal.MaterialExpressionScalarParameter, -400, 150, parameter_name="RoughnessFactor", default_value=0.9)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    metal = e(unreal.MaterialExpressionScalarParameter, -400, 300, parameter_name="MetallicFactor", default_value=0.0)
    MEL.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def instance_color_mi(master, name, facts):
    mi_name = "MI_Color_" + name
    path = COLOR_MI_DIR + "/" + mi_name
    mi = unreal.load_asset(path) if LIB.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        mi_name, COLOR_MI_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", master)
    c = facts.get("color") or [1, 1, 1]
    MEL.set_material_instance_vector_parameter_value(mi, "BaseColorFactor", unreal.LinearColor(c[0], c[1], c[2], 1.0))
    MEL.set_material_instance_scalar_parameter_value(mi, "RoughnessFactor", float(facts.get("roughness") if facts.get("roughness") is not None else 1.0))
    MEL.set_material_instance_scalar_parameter_value(mi, "MetallicFactor", float(facts.get("metalness") or 0.0))
    LIB.save_loaded_asset(mi)
    return mi


def open_map():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        if not levels.load_level(MAP_PATH):
            raise RuntimeError("load_level failed")
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        actors.destroy_actors([a for a in actors.get_all_level_actors()
                               if not isinstance(a, (unreal.WorldSettings, unreal.Brush))])
    elif not levels.new_level(MAP_PATH):
        raise RuntimeError("new_level failed")
    return levels


def meshes_in(path):
    out = {}
    for asset in unreal.EditorAssetLibrary.list_assets(path, recursive=True):
        o = unreal.load_asset(asset)
        if isinstance(o, unreal.StaticMesh):
            out[o.get_name()] = o
    return out


def main():
    t0 = time.time()
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    view = json.load(open(VIEW_JSON, encoding="utf-8"))
    levels = open_map()
    stats = {"structure_actors": 0, "hism": 0, "instances": 0,
             "seat_instances": 0, "lights": {}, "instance_colors_ignored": []}
    # meshes the same as GENERAL's (export-scene.mjs "reused") come from /Game/Porting/KspoDome
    reused = {name: unreal.load_asset(path) for name, path in venue.get("reused", {}).items()}
    if not all(reused.values()):
        raise RuntimeError("Missing shared KSPO GENERAL meshes: %s" % [n for n, m in reused.items() if not m])
    meshes = meshes_in(DEST) | reused
    stats["reused_meshes"] = len(reused)
    instanced = {item["name"] for item in venue["instances"]}
    for name in venue["meshes"]:
        if name not in instanced:
            a = spawn(unreal.StaticMeshActor, label=name, folder="Structure")
            a.static_mesh_component.set_static_mesh(meshes[name])
            stats["structure_actors"] += 1

    host = spawn(unreal.StaticMeshActor, label="Kspo360_Instanced", folder="Instanced")
    seats = spawn(unreal.StaticMeshActor, label="Kspo360_Seats", folder="Seats")
    seat_names = set(venue["seatMeshes"])
    floor_names = set(venue["floorSeatMeshes"])
    floor_count = {item["count"] for item in venue["instances"] if item["name"] in floor_names}
    # 360: the floor is standing (gymnastic-seats.js gymFloor('360')), no field chairs
    if floor_names and (len(floor_names) != 2 or len(floor_count) != 1):
        raise RuntimeError("Expected two mesh parts per field chair")
    stats["floor_chairs"] = floor_count.pop() if floor_count else 0
    driven = set(venue.get("fixtureMeshes", {}).values()) | set(venue.get("flashMeshes", {}))   # the show colours these
    color_master = None
    stats["instance_colors"] = {}
    for item in venue["instances"]:
        name = item["name"]
        is_seat = name in seat_names or name in floor_names
        comp = add_hism(seats if is_seat else host, name, meshes[name])
        colors = item.get("instanceColors") if name not in driven else None
        if colors:
            comp.set_num_custom_data_floats(3)
        comp.add_instances([web_transform(t) for t in item["transforms"]], False, True)
        if colors:
            for idx in range(item["count"]):
                for k in range(3):
                    comp.set_custom_data_value(idx, k, float(colors[idx * 3 + k]), False)
            color_master = color_master or instance_color_master()
            comp.set_material(0, instance_color_mi(color_master, name, venue["meshes"][name]["materials"][0]))
            stats["instance_colors"][name] = len({tuple(colors[i:i + 3]) for i in range(0, len(colors), 3)})
        count = comp.get_instance_count()
        if count != item["count"]:
            raise RuntimeError("%s: %d instances, expected %d" % (name, count, item["count"]))
        stats["hism"] += 1
        stats["instances"] += count
        if is_seat:
            stats["seat_instances"] += count
        if item.get("instanceColors") and not colors:
            stats["instance_colors_ignored"].append(name)
    stats["stand_seats"] = stats["seat_instances"] - stats["floor_chairs"] * 2

    # the house spots (house lights up: the web's paused state)
    for i, l in enumerate(venue["lights"]):
        if l["type"] != "SpotLight":
            continue
        p, tgt = loc(*l["position"]), loc(*l["target"])
        role = "HouseSpot"
        if l.get("role") != "house":
            continue
        a = spawn(unreal.SpotLight, p, unreal.MathLibrary.find_look_at_rotation(p, tgt), label="%s_%d" % (role, i), folder="Lights")
        a.set_editor_property("tags", [unreal.Name("S2C." + role)])
        c = a.spot_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
        c.set_editor_property("intensity", float(l["intensity"]))      # three.js physical spot intensity is in candela
        c.set_editor_property("light_color", srgb_color(l["color"]))   # LightColor is an sRGB FColor
        outer = math.degrees(l["angle"])
        c.set_editor_property("outer_cone_angle", outer)
        c.set_editor_property("inner_cone_angle", outer * (1.0 - l.get("penumbra", 0.0)))
        c.set_editor_property("attenuation_radius", (l["distance"] or 300.0) * 100.0)
        c.set_editor_property("cast_shadows", bool(l.get("castShadow")))
        stats["lights"][role] = stats["lights"].get(role, 0) + 1

    cam = view["camera"]
    eye = loc(*cam["eye"])
    dx, dy, dz = cam["direction"][0], cam["direction"][2], cam["direction"][1]
    camera = spawn(unreal.CameraActor, eye, unreal.Rotator(roll=0, pitch=math.degrees(math.asin(dz)), yaw=math.degrees(math.atan2(dy, dx))),
                   label="FOH_Camera", folder="Views")
    cc = camera.camera_component
    cc.set_editor_property("field_of_view", math.degrees(2 * math.atan(math.tan(math.radians(cam["fov"] / 2)) * cam["aspect"])))
    cc.set_editor_property("aspect_ratio", cam["aspect"])
    cc.set_editor_property("constrain_aspect_ratio", True)
    camera.set_editor_property("auto_activate_for_player", unreal.AutoReceiveInput.PLAYER0)
    spawn(unreal.PlayerStart, eye + unreal.Vector(0, 3000, 0), folder="Views")

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    with open(os.path.join(EXPORT, "assembly.json"), "w", encoding="utf-8") as output:
        json.dump(stats, output, indent=2)
    log("saved %s in %.1fs: %s" % (MAP_PATH, time.time() - t0, json.dumps(stats)))


main()
