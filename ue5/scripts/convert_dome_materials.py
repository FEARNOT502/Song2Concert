"""Give the imported Tokyo Dome venue meshes project-owned materials.

Interchange's glTF material instances (/InterchangeAssets/gltf/...) live in an engine plugin: they ignore
COLOR_0 and their parents lack the InstancedStaticMeshes usage the HISM placement needs, and glTF clamps
colours to 0..1 (the web's lamps and lenses are HDR). So every slot gets an instance of one of three
masters built here, with factors from the web export (.ue5-local/export/dome/venue.json, linear colours)
and textures / UV transform taken from the Interchange instance.

  M_S2C_Lit          opaque lit: BaseColorFactor x [BaseColorTexture] x [VertexColor], metal/rough (+MR texture), normal, emissive
  M_S2C_Translucent  same, translucent (surface forward shading) with Opacity
  M_S2C_Unlit        unlit: emissive = BaseColorFactor x [BaseColorTexture] x [VertexColor] x EmissiveStrength

Writes .ue5-local/import/dome-materials.json. Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import hashlib
import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "dome", "venue.json")
REPORT = os.path.join(REPO, ".ue5-local", "import", "dome-materials.json")
VENUE = "/Game/Porting/TokyoDome/Venue"
MASTER_DIR = "/Game/Porting/Materials"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"     # made by create_dome_roof.py / create_dome_show.py
MI_DIR = VENUE + "/Materials"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary
WHITE = "/Engine/EngineResources/WhiteSquareTexture"
NORMAL = "/Engine/EngineMaterials/DefaultNormal"
# meshes not placed in UE (fake contact shadows, a shader-instanced effect): leave them alone
EFFECT_MESHES = {"I_Equipment_contact_shadows_1", "S_Mesh_133"}
# meshes whose material another script owns (create_dome_roof.py: the membrane roof)
CUSTOM_MESHES = {"S_Mesh_98"}
LENS_MESHES = {"I_Mesh_137", "I_Mesh_138", "I_Mesh_139", "I_Mesh_140", "I_Mesh_141", "I_DG1_47", "I_DG1_49", "I_footlight_lens_1"}


def log(msg):
    unreal.log("[dome-materials] " + msg)


# ------------------------------------------------------------------ masters

def expr(mat, cls, x, y, **props):
    e = MEL.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, out, b, inp):
    if not MEL.connect_material_expressions(a, out, b, inp):
        raise RuntimeError("connect %s.%s -> %s.%s failed" % (a.get_name(), out, b.get_name(), inp))


def mask(mat, src, x, y, r=False, g=False, b=False, a=False):
    m = expr(mat, unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=a)
    link(src, "", m, "")
    return m


def mul(mat, a, b, x, y, a_out="", b_out=""):
    m = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    link(a, a_out, m, "A")
    link(b, b_out, m, "B")
    return m


def switch(mat, name, true_src, false_src, x, y, true_out="", false_out=""):
    s = expr(mat, unreal.MaterialExpressionStaticSwitchParameter, x, y, parameter_name=name, default_value=False)
    link(true_src, true_out, s, "True")
    link(false_src, false_out, s, "False")
    return s


def build_master(name, kind, linear_default):
    path = "%s/%s" % (MASTER_DIR, name)
    if LIB.does_asset_exist(path):
        mat = unreal.load_asset(path)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MASTER_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("two_sided", False)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", kind != "translucent")
    if kind == "translucent":
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        # TLM_SURFACE is the editor's "Surface ForwardShading" (lit with specular/reflections like opaque glass)
        mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
        # full resolution (the After-DOF pass, the show's beams, runs at half: DefaultEngine.ini)
        mat.set_editor_property("translucency_pass", unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)
    else:
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT if kind == "unlit"
                            else unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    # UV = TexCoord * UVOffsetScale.ba + UVOffsetScale.rg   (glTF KHR_texture_transform without rotation)
    uvos = expr(mat, unreal.MaterialExpressionVectorParameter, -1900, 0, parameter_name="UVOffsetScale",
                default_value=unreal.LinearColor(0, 0, 1, 1))
    tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1900, -150)
    # (a VectorParameter's default output is RGB only, so take the channel pins and append them)
    def append(a_out, b_out, y):
        ap = expr(mat, unreal.MaterialExpressionAppendVector, -1700, y)
        link(uvos, a_out, ap, "A")
        link(uvos, b_out, ap, "B")
        return ap
    uv = expr(mat, unreal.MaterialExpressionAdd, -1500, -100)
    link(mul(mat, tc, append("B", "A", 50), -1600, -150), "", uv, "A")
    link(append("R", "G", 150), "", uv, "B")

    one3 = expr(mat, unreal.MaterialExpressionConstant3Vector, -1300, 300, constant=unreal.LinearColor(1, 1, 1, 1))
    one = expr(mat, unreal.MaterialExpressionConstant, -1300, 400, r=1.0)
    bc_tex = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1300, -300, parameter_name="BaseColorTexture",
                  texture=unreal.load_asset(WHITE), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    link(uv, "", bc_tex, "UVs")
    use_tex = switch(mat, "UseBaseColorTexture", bc_tex, one3, -1000, -250, true_out="RGB")
    vc = mask(mat, expr(mat, unreal.MaterialExpressionVertexColor, -1300, 150), -1150, 150, r=True, g=True, b=True)
    use_vc = switch(mat, "UseVertexColor", vc, one3, -1000, 100)
    factor = expr(mat, unreal.MaterialExpressionVectorParameter, -1000, -450, parameter_name="BaseColorFactor",
                  default_value=unreal.LinearColor(1, 1, 1, 1))
    color = mul(mat, mul(mat, factor, use_tex, -800, -350), use_vc, -600, -250)

    # The web dims the building's own light with the house: stand/room/passage glow and the ring lenses all scale with
    # house (dome.js standLit/roomLit/houseLit, lenses .035 + 1.95 house). Here: emissive x lerp(EmissiveShowLevel, 1, House);
    # 0 for the architecture (concourse, vomitories, passages off while a song plays), 1 for screens, LEDs, equipment.
    house = expr(mat, unreal.MaterialExpressionCollectionParameter, -1000, 1400,
                 collection=unreal.load_asset(MPC_PATH), parameter_name="House")
    show_level = expr(mat, unreal.MaterialExpressionScalarParameter, -1000, 1500, parameter_name="EmissiveShowLevel", default_value=1.0)
    one_h = expr(mat, unreal.MaterialExpressionConstant, -1000, 1600, r=1.0)
    house_mul = expr(mat, unreal.MaterialExpressionLinearInterpolate, -800, 1450)
    link(show_level, "", house_mul, "A")
    link(one_h, "", house_mul, "B")
    link(house, "", house_mul, "Alpha")

    if kind == "unlit":
        strength = expr(mat, unreal.MaterialExpressionScalarParameter, -600, -50, parameter_name="EmissiveStrength", default_value=1.0)
        MEL.connect_material_property(mul(mat, mul(mat, color, strength, -400, -150), house_mul, -250, -100), "",
                                      unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        MEL.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
        mr_tex = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1300, 550, parameter_name="MetallicRoughnessTexture",
                      texture=linear_default, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        link(uv, "", mr_tex, "UVs")
        rough_tex = switch(mat, "UseMetallicRoughnessTexture", mr_tex, one, -1000, 500, true_out="G")
        metal_tex = switch(mat, "UseMetallicRoughnessTexture", mr_tex, one, -1000, 650, true_out="B")
        rough = expr(mat, unreal.MaterialExpressionScalarParameter, -1000, 400, parameter_name="RoughnessFactor", default_value=0.5)
        metal = expr(mat, unreal.MaterialExpressionScalarParameter, -1000, 750, parameter_name="MetallicFactor", default_value=0.0)
        MEL.connect_material_property(mul(mat, rough, rough_tex, -700, 450), "", unreal.MaterialProperty.MP_ROUGHNESS)
        MEL.connect_material_property(mul(mat, metal, metal_tex, -700, 700), "", unreal.MaterialProperty.MP_METALLIC)
        n_tex = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1300, 900, parameter_name="NormalTexture",
                     texture=unreal.load_asset(NORMAL), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        link(uv, "", n_tex, "UVs")
        flat = expr(mat, unreal.MaterialExpressionConstant3Vector, -1300, 1100, constant=unreal.LinearColor(0, 0, 1, 1))
        MEL.connect_material_property(switch(mat, "UseNormalTexture", n_tex, flat, -1000, 950, true_out="RGB"), "",
                                      unreal.MaterialProperty.MP_NORMAL)
        em = expr(mat, unreal.MaterialExpressionVectorParameter, -1000, 1200, parameter_name="EmissiveColor",
                  default_value=unreal.LinearColor(0, 0, 0, 1))
        MEL.connect_material_property(mul(mat, em, house_mul, -700, 1250), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        if kind == "translucent":
            op = expr(mat, unreal.MaterialExpressionScalarParameter, -700, 1300, parameter_name="Opacity", default_value=0.5)
            MEL.connect_material_property(op, "", unreal.MaterialProperty.MP_OPACITY)

    MEL.layout_material_expressions(mat)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


# ------------------------------------------------------------------ instances

def show_level_for(mesh_name, facts, textures, kind):
    """How much of a slot's own light stays on while a song plays (house = 0).

    The building (structure meshes "S_*": stand faces, concourses, vomitories, passages, ring and ceiling lenses) goes
    dark; screens and displays (textured, or the LED screen panels), the stage LED strips and the equipment's own
    indicators (instanced "I_*") keep theirs. The user asked for the concourse and vomitory lights to be off in the show.
    """
    # fixture lenses (truss/floor movers, 4F beams, blinders, strobes, footlights): dark glass in the show, the beam's
    # own hot spot at the lens (M_S2C_Beam) is the light; full with the house up as before
    if mesh_name in LENS_MESHES:
        return 0.03
    if mesh_name.startswith("I_"):
        return 1.0
    if "BaseColorTexture" in textures or facts.get("type") == "ShaderMaterial":
        return 1.0
    if mesh_name.startswith("S_LED_"):
        return 1.0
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

    # a non-sRGB texture for the MR sampler's default (the engine's white square is sRGB)
    linear_default = None
    for asset in LIB.list_assets(VENUE, recursive=True):
        o = unreal.load_asset(asset)
        if isinstance(o, unreal.Texture2D) and not o.get_editor_property("srgb") \
                and o.get_editor_property("compression_settings") == unreal.TextureCompressionSettings.TC_DEFAULT:
            linear_default = o
            break
    if linear_default is None:
        raise RuntimeError("no linear texture found for the MR default")
    masters = {k: build_master(n, k, linear_default) for k, n in
               (("lit", "M_S2C_Lit"), ("translucent", "M_S2C_Translucent"), ("unlit", "M_S2C_Unlit"))}

    made, stats = {}, {"lit": 0, "translucent": 0, "unlit": 0, "screen": 0, "skipped_effect": 0}
    report = {"meshes": {}}
    for asset in LIB.list_assets(VENUE, recursive=True):
        mesh = unreal.load_asset(asset)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        name = mesh.get_name()
        if name in EFFECT_MESHES:
            stats["skipped_effect"] += 1
            continue
        if name in CUSTOM_MESHES:
            stats.setdefault("custom", 0)
            stats["custom"] += 1
            continue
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

    # drop instances an earlier run made that no slot uses any more
    keep = {mi.get_path_name() for mi in made.values()}
    stale = [a for a in LIB.list_assets(MI_DIR, recursive=False)
             if isinstance(unreal.load_asset(a), unreal.MaterialInstanceConstant) and unreal.load_asset(a).get_path_name() not in keep
             and not unreal.load_asset(a).get_name().startswith("MI_S2C_")]   # owned by other scripts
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
