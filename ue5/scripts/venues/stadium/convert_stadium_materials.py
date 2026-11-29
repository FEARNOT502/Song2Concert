"""Assign project-owned MaterialInstances to Stadium meshes without modifying shared M_S2C_* masters.

Reads READ-ONLY masters from /Game/Porting/Materials/{M_S2C_Lit,M_S2C_Translucent,M_S2C_Unlit}
and writes MIs only into /Game/Porting/Stadium/Venue/Materials/.
"""

import hashlib
import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "stadium", "venue.json")
REPORT = os.path.join(REPO, ".ue5-local", "import", "stadium-materials.json")
VENUE = "/Game/Porting/Stadium/Venue"
MASTER_DIR = "/Game/Porting/Materials"
MI_DIR = VENUE + "/Materials"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

EFFECT_MESHES = {"I_Equipment_contact_shadows_1"}
LENS_MESHES = {"I_Mesh_225", "I_Mesh_226", "I_Mesh_227", "I_Mesh_228", "I_footlight_lens_1"}


def log(msg):
    unreal.log("[stadium-materials] " + msg)


def is_custom_mesh(name, facts):
    for m in facts.get("materials", []):
        if m.get("shaderKind") in ("nightSky", "arch", "ledScreen"):
            return True
    bbox = facts.get("bbox")
    if facts.get("geoType") == "TubeGeometry" and bbox and bbox[4] > 120.0:
        return True
    return False


def show_level_for(mesh_name, facts, textures):
    if mesh_name in LENS_MESHES:
        return 0.03
    if mesh_name.startswith("I_"):
        return 1.0
    if "BaseColorTexture" in textures or facts.get("shaderKind") == "ledScreen":
        return 1.0
    if mesh_name.startswith("S_LED_"):
        return 1.0
    # Wembley steel roof trusses (stadium.js:648: 0.06 show vs 0.31 house)
    if facts.get("geoType") == "BufferGeometry" and abs((facts.get("emissiveIntensity") or 0.0) - 0.31) < 1e-3:
        return 0.19
    return 0.0


def is_ours(mi):
    return isinstance(mi, unreal.MaterialInstance) and mi.get_base_material().get_path_name().startswith(MASTER_DIR + "/")


def source_textures(mi):
    out = {}
    if not isinstance(mi, unreal.MaterialInstance):
        return out, (0.0, 0.0, 1.0, 1.0), (mi.get_name() if mi else "mat")
    on = {str(n) for n in MEL.get_static_switch_parameter_names(mi) if MEL.get_material_instance_static_switch_parameter_value(mi, n)}
    ours = is_ours(mi)
    for param in ("BaseColorTexture", "MetallicRoughnessTexture", "NormalTexture"):
        flag = ("Use" + param) if ours else ("bHas" + param)
        if flag in on:
            tex = MEL.get_material_instance_texture_parameter_value(mi, param)
            if tex:
                out[param] = tex
    os_ = MEL.get_material_instance_vector_parameter_value(mi, "UVOffsetScale" if ours else "BaseColorTexture_OffsetScale").to_tuple()
    base = mi.get_name()
    if ours:
        base = base[3:].rsplit("_", 1)[0]
    return out, os_, base


def main():
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    facts_by_mesh = venue["meshes"]

    masters = {}
    for k, n in (("lit", "M_S2C_Lit"), ("translucent", "M_S2C_Translucent"), ("unlit", "M_S2C_Unlit")):
        p = "%s/%s" % (MASTER_DIR, n)
        m = unreal.load_asset(p)
        if not m:
            raise RuntimeError("Missing shared master material: " + p)
        masters[k] = m

    made, stats = {}, {"lit": 0, "translucent": 0, "unlit": 0, "skipped_effect": 0, "custom": 0}
    report = {"meshes": {}}
    for asset in LIB.list_assets(VENUE, recursive=True):
        mesh = unreal.load_asset(asset)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        name = mesh.get_name()
        if name in EFFECT_MESHES:
            stats["skipped_effect"] += 1
            continue
        facts = facts_by_mesh.get(name)
        if facts is None:
            raise RuntimeError("no web facts for mesh " + name)
        if is_custom_mesh(name, facts):
            stats["custom"] += 1
            continue

        slots = mesh.get_editor_property("static_materials")
        assigned = []
        nanite_ok = True
        for i, slot in enumerate(slots):
            src = slot.get_editor_property("material_interface")
            f = facts["materials"][min(i, len(facts["materials"]) - 1)]
            textures, uvos, src_name = source_textures(src)
            if f["type"] == "MeshBasicMaterial":
                kind, color, stats_key = "unlit", f.get("color") or [1, 1, 1], "unlit"
            elif (f.get("opacity") or 1) < 1:
                kind, color, stats_key = "translucent", f.get("color") or [1, 1, 1], "translucent"
            else:
                kind, color, stats_key = "lit", f.get("color") or [1, 1, 1], "lit"
            stats[stats_key] += 1
            if kind == "translucent":
                nanite_ok = False
            params = {
                "kind": kind,
                "BaseColorFactor": [round(c, 4) for c in color],
                "UseVertexColor": bool(f.get("vertexColors")) and "color" in facts["attributes"],
                "TwoSided": f.get("side") in (1, 2),
                "RoughnessFactor": round(f.get("roughness") if f.get("roughness") is not None else 1.0, 4),
                "MetallicFactor": round(f.get("metalness") or 0.0, 4),
                "EmissiveColor": [round(c * (f.get("emissiveIntensity") or 1), 4) for c in (f.get("emissive") or [0, 0, 0])],
                "Opacity": f.get("opacity"),
                "textures": {k: v.get_path_name() for k, v in textures.items()},
                "UVOffsetScale": [round(v, 4) for v in uvos],
                "EmissiveShowLevel": show_level_for(name, f, textures),
            }
            key = json.dumps(params, sort_keys=True)
            mi = made.get(key)
            if mi is None:
                base = src_name.replace(" ", "_")[:40]
                mi_name = "MI_%s_%s" % (base, hashlib.sha1(key.encode()).hexdigest()[:6])
                mi_path = "%s/%s" % (MI_DIR, mi_name)
                mi = unreal.load_asset(mi_path) if LIB.does_asset_exist(mi_path) else \
                    unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                        mi_name, MI_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
                mi.set_editor_property("parent", masters[kind])
                MEL.set_material_instance_vector_parameter_value(mi, "BaseColorFactor", unreal.LinearColor(*params["BaseColorFactor"], 1.0))
                MEL.set_material_instance_vector_parameter_value(mi, "UVOffsetScale", unreal.LinearColor(*params["UVOffsetScale"]))
                MEL.set_material_instance_scalar_parameter_value(mi, "EmissiveShowLevel", params["EmissiveShowLevel"])
                MEL.set_material_instance_static_switch_parameter_value(mi, "UseVertexColor", params["UseVertexColor"])
                MEL.set_material_instance_static_switch_parameter_value(mi, "UseBaseColorTexture", "BaseColorTexture" in textures)
                if "BaseColorTexture" in textures:
                    MEL.set_material_instance_texture_parameter_value(mi, "BaseColorTexture", textures["BaseColorTexture"])
                if kind != "unlit":
                    MEL.set_material_instance_scalar_parameter_value(mi, "RoughnessFactor", params["RoughnessFactor"])
                    MEL.set_material_instance_scalar_parameter_value(mi, "MetallicFactor", params["MetallicFactor"])
                    MEL.set_material_instance_vector_parameter_value(mi, "EmissiveColor", unreal.LinearColor(*params["EmissiveColor"], 1.0))
                    MEL.set_material_instance_static_switch_parameter_value(mi, "UseMetallicRoughnessTexture", "MetallicRoughnessTexture" in textures)
                    MEL.set_material_instance_static_switch_parameter_value(mi, "UseNormalTexture", "NormalTexture" in textures)
                    for p in ("MetallicRoughnessTexture", "NormalTexture"):
                        if p in textures:
                            MEL.set_material_instance_texture_parameter_value(mi, p, textures[p])
                if kind == "translucent":
                    MEL.set_material_instance_scalar_parameter_value(mi, "Opacity", float(params["Opacity"]))
                overrides = mi.get_editor_property("base_property_overrides")
                overrides.set_editor_property("override_two_sided", True)
                overrides.set_editor_property("two_sided", params["TwoSided"])
                mi.set_editor_property("base_property_overrides", overrides)
                MEL.update_material_instance(mi)
                LIB.save_loaded_asset(mi)
                made[key] = mi
            mesh.set_material(i, mi)
            assigned.append({"slot": i, "mi": mi.get_name(), **{k: params[k] for k in ("kind", "BaseColorFactor", "UseVertexColor", "TwoSided")}})
        if not nanite_ok:
            ns = mesh.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            mesh.set_editor_property("nanite_settings", ns)
        LIB.save_loaded_asset(mesh)
        report["meshes"][name] = {"nanite": nanite_ok, "slots": assigned}

    keep = {mi.get_path_name() for mi in made.values()}
    stale = [a for a in LIB.list_assets(MI_DIR, recursive=False)
             if isinstance(unreal.load_asset(a), unreal.MaterialInstanceConstant)
             and unreal.load_asset(a).get_path_name() not in keep
             and not unreal.load_asset(a).get_name().startswith("MI_S2C_")]
    for a in stale:
        LIB.delete_asset(a)
    report["stale_deleted"] = len(stale)
    report["stats"] = stats
    report["instances_created"] = len(made)
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=1)
    log("slots %s, %d material instances, report %s" % (stats, len(made), REPORT))


main()
