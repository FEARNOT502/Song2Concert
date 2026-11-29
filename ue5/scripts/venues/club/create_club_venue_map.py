"""Assemble /Game/Maps/Club from the Club web export.

Inputs:
  .ue5-local/export/club/venue.json
Assets:
  /Game/Porting/Club/Venue/Structure
  /Game/Porting/Club/Venue/Instanced
"""

import json
import math
import os
import time

import unreal

MAP_PATH = "/Game/Maps/Club"
REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "club", "venue.json")
STRUCTURE = "/Game/Porting/Club/Venue/Structure"
INSTANCED = "/Game/Porting/Club/Venue/Instanced"
EFFECT_MESHES = {"I_Equipment_contact_shadows_1"}
LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[club-map] " + msg)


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


def open_map():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if LIB.does_asset_exist(MAP_PATH):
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
    for asset in LIB.list_assets(path, recursive=True):
        o = unreal.load_asset(asset)
        if isinstance(o, unreal.StaticMesh):
            out[o.get_name()] = o
    return out


def spawn_house_spot(p, tgt, candela, outer_deg, inner_deg, radius_cm, color, label):
    a = spawn(unreal.SpotLight, p, unreal.MathLibrary.find_look_at_rotation(p, tgt), label=label, folder="Lights")
    c = a.spot_light_component
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    c.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
    c.set_editor_property("intensity", candela)
    c.set_editor_property("light_color", color)
    c.set_editor_property("outer_cone_angle", outer_deg)
    c.set_editor_property("inner_cone_angle", inner_deg)
    c.set_editor_property("attenuation_radius", radius_cm)
    c.set_editor_property("cast_shadows", False)
    return a


def main():
    t0 = time.time()
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    levels = open_map()
    stats = {"structure_actors": 0, "hism": 0, "hism_instances": 0, "single_actors": 0, "lights": 0}

    structure = meshes_in(STRUCTURE)
    for name, mesh in sorted(structure.items()):
        if name in EFFECT_MESHES:
            continue
        a = spawn(unreal.StaticMeshActor, label=name, folder="Structure")
        a.static_mesh_component.set_static_mesh(mesh)
        stats["structure_actors"] += 1

    instanced = meshes_in(INSTANCED)
    host = spawn(unreal.StaticMeshActor, label="Club_Instanced", folder="Instanced")
    for item in venue["instances"]:
        name = item["name"]
        if name in EFFECT_MESHES:
            continue
        mesh = instanced.get(name)
        if mesh is None:
            raise RuntimeError("missing instanced mesh asset " + name)
        if item["count"] == 1:
            t = web_transform(item["transforms"][0])
            a = spawn(unreal.StaticMeshActor, t.translation, t.rotation.rotator(), label=name, folder="Instanced")
            a.set_actor_scale3d(t.scale3d)
            a.static_mesh_component.set_static_mesh(mesh)
            stats["single_actors"] += 1
            continue
        comp = add_hism(host, name, mesh)
        comp.add_instances([web_transform(t) for t in item["transforms"]], False, True)
        if comp.get_instance_count() != item["count"]:
            raise RuntimeError("%s: %d instances, expected %d" % (name, comp.get_instance_count(), item["count"]))
        stats["hism"] += 1
        stats["hism_instances"] += item["count"]

    # Exported L0 (key SpotLight), L5..L7 (house PointLights converted to SpotLight for S2C.HouseSpot + persistent bar PointLight)
    lights = venue["lights"]
    l0 = lights[0]
    spawn_house_spot(
        loc(*l0["position"]), loc(*l0["target"]), float(l0["intensity"] or 12.0),
        math.degrees(l0["angle"]), math.degrees(l0["angle"]) * (1.0 - l0.get("penumbra", 0.7)),
        1600.0, srgb_color(l0["color"]), "HouseSpot_0"
    )
    stats["lights"] += 1

    for idx, l_idx in enumerate((5, 6, 7), start=1):
        hl = lights[l_idx]
        p = loc(*hl["position"])
        tgt = loc(hl["position"][0], 0.0, hl["position"][2])
        spawn_house_spot(
            p, tgt, 14.0, 80.0, 50.0,
            (hl["distance"] or 10.0) * 100.0, srgb_color(hl["color"]), "HouseSpot_%d" % idx
        )
        stats["lights"] += 1

    # Persistent bar PointLight accent (club.js:306)
    bl = lights[7]
    bar = spawn(unreal.PointLight, loc(*bl["position"]), label="Bar_PointLight", folder="Lights")
    bc = bar.point_light_component
    bc.set_mobility(unreal.ComponentMobility.STATIC)
    bc.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
    bc.set_editor_property("intensity", 2.5)
    bc.set_editor_property("light_color", srgb_color(bl["color"]))
    bc.set_editor_property("attenuation_radius", 600.0)
    bc.set_editor_property("cast_shadows", False)
    stats["lights"] += 1

    cam = venue["camera"]
    eye = loc(*cam["eye"])
    dx, dy, dz = cam["direction"][0], cam["direction"][2], cam["direction"][1]
    camera = spawn(unreal.CameraActor, eye, unreal.Rotator(roll=0, pitch=math.degrees(math.asin(dz)), yaw=math.degrees(math.atan2(dy, dx))),
                   label="Club_FOH_Camera", folder="Views")
    cc = camera.camera_component
    cc.set_editor_property("field_of_view", math.degrees(2 * math.atan(math.tan(math.radians(cam["fov"] / 2)) * cam["aspect"])))
    cc.set_editor_property("aspect_ratio", cam["aspect"])
    cc.set_editor_property("constrain_aspect_ratio", True)
    camera.set_editor_property("auto_activate_for_player", unreal.AutoReceiveInput.PLAYER0)
    spawn(unreal.PlayerStart, eye + unreal.Vector(0, 100, 0), folder="Views")

    if not levels.save_current_level():
        raise RuntimeError("save_current_level failed")
    log("saved %s in %.1fs: %s" % (MAP_PATH, time.time() - t0, json.dumps(stats)))


main()
