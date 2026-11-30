"""Add CrowdRim/Wash/Amb/Stage parameters to MPC_S2CShow and update M_S2C_Person.

Rebuilds /Game/Porting/Materials/M_S2C_Person with stage-backlit rim and wash
terms matching src/three/people.js personMaterial() driven via MPC_S2CShow.

Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import unreal

MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MASTER = "/Game/Porting/Materials/M_S2C_Person"

MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("[person-material] " + msg)


def ensure_crowd_mpc():
    mpc = unreal.load_asset(MPC_PATH)
    if not mpc:
        raise RuntimeError("Missing MPC: " + MPC_PATH)

    scalars = list(mpc.get_editor_property("scalar_parameters"))
    have_s = {str(p.get_editor_property("parameter_name")) for p in scalars}
    for name, default in (("CrowdRim", 1.0),):
        if name not in have_s:
            p = unreal.CollectionScalarParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", default)
            scalars.append(p)
    mpc.set_editor_property("scalar_parameters", scalars)

    vectors = list(mpc.get_editor_property("vector_parameters"))
    have_v = {str(p.get_editor_property("parameter_name")) for p in vectors}
    for name, c in (
        ("CrowdRimColor", (0.0, 0.0, 0.0, 1.0)),
        ("CrowdWash", (0.0, 0.0, 0.0, 1.0)),
        ("CrowdAmb", (0.055, 0.055, 0.099, 1.0)),
        ("CrowdStage", (0.0, 2800.0, 1300.0, 1.0)),
    ):
        if name not in have_v:
            p = unreal.CollectionVectorParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", unreal.LinearColor(*c))
            vectors.append(p)
    mpc.set_editor_property("vector_parameters", vectors)

    if not LIB.save_loaded_asset(mpc):
        raise RuntimeError("Failed to save " + MPC_PATH)
    return mpc


def build_person_material(mpc):
    if LIB.does_asset_exist(MASTER):
        mat = unreal.load_asset(MASTER)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_S2C_Person", "/Game/Porting/Materials", unreal.Material, unreal.MaterialFactoryNew()
        )
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)

    def e(cls, x, y, **props):
        ex = MEL.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            ex.set_editor_property(k, v)
        return ex

    def link(a, ao, b, bi):
        if not MEL.connect_material_expressions(a, ao, b, bi):
            raise RuntimeError("connect %s.%s -> %s.%s" % (a.get_name(), ao, b.get_name(), bi))

    tc = e(unreal.MaterialExpressionTextureCoordinate, -900, 0)
    part = e(unreal.MaterialExpressionComponentMask, -750, 0, r=True, g=False, b=False, a=False)
    link(tc, "", part, "")
    top = e(unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, 150, data_index=0)
    skin = e(unreal.MaterialExpressionPerInstanceCustomData, -900, 300, data_index=3)
    hair = e(unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, 450, data_index=4)

    custom = e(
        unreal.MaterialExpressionCustom,
        -450,
        150,
        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
        description="PersonColour",
        code=(
            "// people.js personMaterial: 0 top, 1 skin, 2 hair, 3 pants, 4 shoes\n"
            "float3 a = float3(0.72, 0.42, 0.28), b = float3(0.5, 0.24, 0.12), c = float3(0.14, 0.06, 0.03);\n"
            "float3 skinC = Skin < 0.5 ? lerp(a, b, Skin * 2.0) : lerp(b, c, Skin * 2.0 - 1.0);\n"
            "float3 pants = Top * 0.35 + float3(0.02, 0.02, 0.025);\n"
            "return Part < 0.5 ? Top : Part < 1.5 ? skinC : Part < 2.5 ? Hair : Part < 3.5 ? pants : float3(0.02, 0.02, 0.02);"
        ),
    )
    inputs = []
    for name in ("Part", "Top", "Skin", "Hair"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    link(part, "", custom, "Part")
    link(top, "", custom, "Top")
    link(skin, "", custom, "Skin")
    link(hair, "", custom, "Hair")
    MEL.connect_material_property(custom, "", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = e(unreal.MaterialExpressionScalarParameter, -450, 400, parameter_name="Roughness", default_value=0.85)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    rim_wash_inputs = {
        "BaseColor": custom,
        "WorldPos": e(unreal.MaterialExpressionWorldPosition, -900, 620),
        "CamPos": e(unreal.MaterialExpressionCameraPositionWS, -900, 720),
        "PixelNormal": e(unreal.MaterialExpressionPixelNormalWS, -900, 820),
        "CrowdRimColor": e(unreal.MaterialExpressionCollectionParameter, -900, 920, collection=mpc, parameter_name="CrowdRimColor"),
        "CrowdWash": e(unreal.MaterialExpressionCollectionParameter, -900, 1020, collection=mpc, parameter_name="CrowdWash"),
        "CrowdAmb": e(unreal.MaterialExpressionCollectionParameter, -900, 1120, collection=mpc, parameter_name="CrowdAmb"),
        "CrowdStage": e(unreal.MaterialExpressionCollectionParameter, -900, 1220, collection=mpc, parameter_name="CrowdStage"),
        "CrowdRim": e(unreal.MaterialExpressionCollectionParameter, -900, 1320, collection=mpc, parameter_name="CrowdRim"),
    }
    rim_wash = e(
        unreal.MaterialExpressionCustom,
        -450,
        800,
        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
        description="CrowdRimWash",
        code=(
            "// people.js personMaterial: stage backlight rim + wash + ambient\n"
            "float3 toCam = CamPos - WorldPos;\n"
            "float3 V = toCam * rsqrt(max(dot(toCam, toCam), 1e-6));\n"
            "float3 toStage = CrowdStage.xyz - WorldPos;\n"
            "float3 L = toStage * rsqrt(max(dot(toStage, toStage), 1e-6));\n"
            "float3 N = PixelNormal * rsqrt(max(dot(PixelNormal, PixelNormal), 1e-6));\n"
            "float f = 1.0 - saturate(dot(N, V));\n"
            "float f2 = f * f;\n"
            "float rim = f2 * f2;\n"
            "float back = saturate(dot(-V, L) * 0.5 + 0.5);\n"
            "float lit = saturate(dot(N, L) * 0.5 + 0.5);\n"
            "return CrowdRimColor.rgb * (rim * back * back * CrowdRim)\n"
            "     + (CrowdWash.rgb * (lit * lit) + CrowdAmb.rgb) * BaseColor;"
        ),
    )
    rw_ins = []
    for name in rim_wash_inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        rw_ins.append(ci)
    rim_wash.set_editor_property("inputs", rw_ins)
    for name, src in rim_wash_inputs.items():
        link(src, "", rim_wash, name)
    MEL.connect_material_property(rim_wash, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    MEL.recompile_material(mat)
    if not LIB.save_loaded_asset(mat):
        raise RuntimeError("Failed to save " + MASTER)
    return mat


def main():
    mpc = ensure_crowd_mpc()
    build_person_material(mpc)
    log("updated MPC_S2CShow and M_S2C_Person with CrowdRim/CrowdWash")


if __name__ == "__main__":
    main()
