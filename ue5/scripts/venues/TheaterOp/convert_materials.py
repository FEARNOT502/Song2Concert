"""Apply venue-specific material instances using read-only Song2Concert masters."""

import hashlib
import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "theater-op", "venue.json")
REPORT = os.path.join(REPO, ".ue5-local", "import", "theater-op-materials.json")
VENUE = "/Game/Porting/TheaterOp/Venue"
MASTER_DIR = "/Game/Porting/Materials"
MI_DIR = "/Game/Porting/TheaterOp/Materials/Scene"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary
def log(msg):
    unreal.log("[theater-op-materials] " + msg)


# ------------------------------------------------------------------ masters

def show_level_for(mesh_name, facts, textures, kind):
    """How much of a slot's own light stays on while a song plays (house = 0), after theater.js update().

    The theater building's glow follows the house: the ceiling and balcony lamps (lampMat, ceiling.setHouse) and the
    apron strip (lipM, 0.25 * house) go dark, as in OPEN PIT. What stays: the exit signs, textured signs and the LED
    wall, the LED wall's accent bezel (stage.js: 0.7 + glow * 0.6), the band gear's status LEDs (constant emissive),
    and the towers' practical lamps at half (KELVIN(2600) * (6 * house + 3 * live)).
    """
    if facts.get("type") == "ShaderMaterial" or "BaseColorTexture" in textures:
        return 1.0
    if kind == "unlit":
        r, g, b = facts.get("color") or (0.0, 0.0, 0.0)
        if g > 1.0 and g > max(r, b) * 3.0:            # exit signs
            return 1.0
        if r > 5.0:                                    # concert tower practicals: 6 with the house up, 3 in the show
            return 0.5
        if abs(r - 0.7) < 0.01 and abs(g - 0.2166) < 0.01 and abs(b - 0.0417) < 0.01:   # LED bezel, accent * 0.7
            return 1.0
        # the fixtures' lens instances (white MeshBasicMaterial, rig.js iLens) and the house lamps: dark glass in
        # the show; the beams' own hot spots (M_S2C_Beam) are the light
        return 0.03 if mesh_name.startswith("I_") else 0.0
    if mesh_name.startswith("I_") and any(facts.get("emissive") or (0, 0, 0)) and (facts.get("emissiveIntensity") or 0) > 0:
        return 1.0                                     # band gear status LEDs and the vocal mic's tally lamp
    return 0.0


def is_ours(mi):
    return isinstance(mi, unreal.MaterialInstance) and mi.get_base_material().get_path_name().startswith(MASTER_DIR + "/")


def source_textures(mi):
    """(textures, UV offset/scale, base name) of the slot's current material.

    Works on the Interchange instance (bHas*Texture switches, BaseColorTexture_OffsetScale) and on an
    instance this script made earlier (Use*Texture switches, UVOffsetScale), so re-running is idempotent.
    """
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
    if ours:   # MI_<interchange name>_<hash> -> <interchange name>
        base = base[3:].rsplit("_", 1)[0]
    return out, os_, base


def main():
    venue = json.load(open(VENUE_JSON, encoding="utf-8"))
    facts_by_mesh = venue["meshes"]

    masters = {kind: unreal.load_asset(MASTER_DIR + "/" + name) for kind, name in
               (("lit", "M_S2C_Lit"), ("translucent", "M_S2C_Translucent"), ("unlit", "M_S2C_Unlit"))}
    if not all(masters.values()):
        raise RuntimeError("Missing shared venue master")

    made, stats = {}, {"lit": 0, "translucent": 0, "unlit": 0, "screen": 0, "skipped_effect": 0}
    report = {"meshes": {}}
    for asset in LIB.list_assets(VENUE, recursive=True):
        mesh = unreal.load_asset(asset)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        name = mesh.get_name()
        facts = facts_by_mesh.get(name)
        if facts is None:
            raise RuntimeError("no web facts for mesh " + name)
        slots = mesh.get_editor_property("static_materials")
        assigned = []
        nanite_ok = True
        for i, slot in enumerate(slots):
            src = slot.get_editor_property("material_interface")
            f = facts["materials"][min(i, len(facts["materials"]) - 1)]
            textures, uvos, src_name = source_textures(src)
            if f["type"] == "ShaderMaterial":                 # the LED screens: dark, switched-off panel for now
                kind, color, stats_key = "unlit", [0.004, 0.004, 0.005], "screen"
            elif f["type"] == "MeshBasicMaterial":
                kind, color, stats_key = "unlit", f["color"], "unlit"
            elif (f.get("opacity") or 1) < 1:
                kind, color, stats_key = "translucent", f["color"], "translucent"
            else:
                kind, color, stats_key = "lit", f["color"], "lit"
            stats[stats_key] += 1
            if kind == "translucent":
                nanite_ok = False
            params = {
                "kind": kind, "BaseColorFactor": [round(c, 4) for c in color],
                "UseVertexColor": bool(f.get("vertexColors")) and "color" in facts["attributes"],
                "TwoSided": f.get("side") in (1, 2),
                "RoughnessFactor": round(f.get("roughness") if f.get("roughness") is not None else 1.0, 4),
                "MetallicFactor": round(f.get("metalness") or 0.0, 4),
                "EmissiveColor": [round(c * (f.get("emissiveIntensity") or 1), 4) for c in (f.get("emissive") or [0, 0, 0])],
                "Opacity": f.get("opacity"),
                "textures": {k: v.get_path_name() for k, v in textures.items()},
                "UVOffsetScale": [round(v, 4) for v in uvos],
                "EmissiveShowLevel": show_level_for(name, f, textures, kind),
            }
            key = json.dumps(params, sort_keys=True)
            mi = made.get(key)
            if mi is None:
                base = src_name.replace(" ", "_")[:40]
                mi_name = "MI_%s_%s" % (base, hashlib.sha1(key.encode()).hexdigest()[:6])
                mi_path = "%s/%s" % (MI_DIR, mi_name)
                mi = unreal.load_asset(mi_path) if LIB.does_asset_exist(mi_path) else \
                    unreal.AssetToolsHelpers.get_asset_tools().create_asset(mi_name, MI_DIR, unreal.MaterialInstanceConstant,
                                                                           unreal.MaterialInstanceConstantFactoryNew())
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
        if not nanite_ok:   # Nanite does not draw translucent materials
            ns = mesh.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            mesh.set_editor_property("nanite_settings", ns)
        LIB.save_loaded_asset(mesh)
        report["meshes"][name] = {"nanite": nanite_ok, "slots": assigned}

    report["stats"] = stats
    report["instances_created"] = len(made)
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=1)
    log("slots %s, %d material instances, report %s" % (stats, len(made), REPORT))


main()
