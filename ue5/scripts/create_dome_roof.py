"""The Tokyo Dome membrane roof: the web's membraneMaterial (src/three/venues/dome.js, with
src/three/venues/dome-roof.js) ported to a UE material, M_S2C_Roof, on the roof mesh S_Mesh_98.

The pattern is computed in web metres from the pixel's world position (web x = UE X / 100, web z = UE Y / 100,
height = UE Z / 100): the straight cables on the 8.5 m grid, the bowed seams across, the clamps and their lamps,
the staircase of daylight slots down each diagonal (seen through a liner 1.6 m below the outer skin, so they shift
with the view), the four plain corner triangles with their edges and fittings, the fabric widths, and the sag's
shading as a world-space normal tilt. The web's vertex sag (0.65 m between cables) is not displaced; its rho
attribute is recomputed from the roof's superellipse plan (radius 100.5 m, exponent 1.53, centre z 81 m).
Daylight in the slots/lamps follows MPC_S2CShow.RoofSky (1 = house up, the web's uSky).

Run headless:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import json
import os

import unreal

REPO = os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))
VENUE_JSON = os.path.join(REPO, ".ue5-local", "export", "dome", "venue.json")
ROOF_MESH = "/Game/Porting/TokyoDome/Venue/Structure/structure/StaticMeshes/S_Mesh_98"
MASTER_DIR = "/Game/Porting/Materials"
MPC_PATH = "/Game/Porting/Show/MPC_S2CShow"
MEL = unreal.MaterialEditingLibrary
LIB = unreal.EditorAssetLibrary

# constants from dome-roof.js (DOME_ROOF, roofFoldRows outer rows = 89.25 m on all four wings)
HLSL = r"""
struct S2CRoof
{
    float GL; float HG; float2 EDGE;
    float gmod(float x, float y) { return x - y * floor(x / y); }
    float triangleDistance(float2 c) { float2 q = abs(c) - EDGE; return min(q.x, q.y); }
    float roofSagWeight(float2 c) { return 1.0 - smoothstep(-3.5, 0.0, triangleDistance(c)); }
    float triangleInterior(float2 c, float aa) { return smoothstep(-aa, aa, triangleDistance(c)); }
    float triangleBoundary(float2 c, float2 fw) {
        float2 q = abs(c) - EDGE;
        float x = (1.0 - smoothstep(0.09, 0.09 + fw.x, abs(q.x))) * smoothstep(-fw.y, 0.0, q.y);
        float z = (1.0 - smoothstep(0.09, 0.09 + fw.y, abs(q.y))) * smoothstep(-fw.x, 0.0, q.x);
        return max(x, z);
    }
    float triangleEdgeStrip(float2 c, float2 fw) {
        float2 q = abs(c) - EDGE;
        float2 band = smoothstep(0.12 - fw, 0.12 + fw, q) * (1.0 - smoothstep(0.28 - fw, 0.28 + fw, q));
        return max(band.x * smoothstep(0.0, 0.5, q.y), band.y * smoothstep(0.0, 0.5, q.x));
    }
    float triangleFittings(float2 c, float aa) {
        float2 q = abs(c) - EDGE;
        float rowX = gmod(q.x, 3.0) - 1.5, rowZ = gmod(q.y, 3.0) - 1.5;
        float x = length(float2(q.x - 0.9, rowZ)), z = length(float2(rowX, q.y - 0.9));
        return (1.0 - smoothstep(0.12, 0.12 + aa, min(x, z))) * step(0.4, min(q.x, q.y)) * min(1.0, 0.12 / aa);
    }
    float trimmedCross(float primary, float along, float first, float aa) {
        float row = floor((first - abs(along)) / GL + 0.5);
        if (row < 0.0) return 0.0;
        if (row >= 5.0) return 1.0;
        float halfWidth = (2.5 + row) * GL;
        return 1.0 - smoothstep(halfWidth, halfWidth + aa, abs(primary));
    }
    float2 roofLineMask(float2 c, float2 fw, float bowedZ) {
        return float2(trimmedCross(c.y, c.x, 89.25, fw.y), trimmedCross(c.x, bowedZ, 89.25, fw.x));
    }
    float crossZ(float2 c) {
        float d = frac((c.x + HG) / GL) - 0.5;
        float side = sign(c.y) * smoothstep(0.0, GL * 2.0, abs(c.y));
        return c.y - 0.5 * side * (1.0 - 4.0 * d * d) * roofSagWeight(c);
    }
    float stripAt(float2 c, float2 fw, float w0, float w1) {
        float2 a = abs(c) / GL;
        float Lb = floor(a.y) + 0.5, La = floor(a.x) + 0.5;
        float sB = step(Lb, a.x) * step(a.x, Lb + 1.0) * step(Lb, 5.6) * smoothstep(w0, w0 + fw.y, (a.y - Lb) * GL) * (1.0 - smoothstep(w1, w1 + fw.y, (a.y - Lb) * GL));
        float sA = step(La - 1.0, a.y) * step(a.y, La) * step(La, 5.6) * smoothstep(w0, w0 + fw.x, (a.x - La) * GL) * (1.0 - smoothstep(w1, w1 + fw.x, (a.x - La) * GL));
        return max(sA, sB);
    }
    float4 Main(float2 c, float2 fw, float3 wp, float3 cam, float sky) {
        fw += 1e-4;
        float fx = frac((c.x + HG) / GL), dx = fx - 0.5;
        float zs = crossZ(c);
        float dz = frac((zs + HG) / GL) - 0.5;
        float along = abs(frac((c.x + HG) / GL + 0.5) - 0.5) * GL;
        float across = abs(frac((zs + HG) / GL + 0.5) - 0.5) * GL;
        float inTri = triangleInterior(c, max(fw.x, fw.y)), net = 1.0 - inTri;
        float panelBoundary = triangleBoundary(c, fw);
        float2 keep = roofLineMask(c, fw, zs);
        float hw = max(0.09, fw.x * 0.6);
        float kA = 0.78 * max(0.09 / hw, 0.42);
        float aLine = (1.0 - smoothstep(hw, hw + fw.x, along)) * net * keep.x;
        float edgeB = step(EDGE.x, abs(c.x));
        float rb = lerp(0.05, 0.09, edgeB), xw = max(rb, fw.y * 0.6);
        float kB = lerp(0.42, 0.78, edgeB) * max(rb / xw, lerp(0.3, 0.42, edgeB));
        float bLine = (1.0 - smoothstep(xw, xw + fw.y, across)) * net * keep.y;
        float cover = min(1.0, 0.25 / max(fw.x, fw.y));
        float clampD = (1.0 - smoothstep(0.26, 0.26 + fw.x, along)) * (1.0 - smoothstep(0.2, 0.2 + fw.y, across)) * net * cover * min(keep.x, keep.y);
        float lamp = (1.0 - smoothstep(0.17, 0.17 + max(fw.x, fw.y), length(float2(along - 0.55, across)))) * net * cover * cover * min(keep.x, keep.y);
        float3 vdir = normalize(wp - cam);
        float2 par = vdir.xz / max(vdir.y, 0.12) * 1.6;
        float strip = stripAt(c, fw, 0.1, 0.75) * stripAt(c + par, fw, -0.15, 1.0) * net * min(1.0, 0.65 / max(fw.x, fw.y));
        float seam = (1.0 - smoothstep(0.0, 4.0 * fw.x / GL * 1.5 + 0.02, abs(frac(fx * 4.0 + 0.5) - 0.5) * 2.0)) * net;
        float tv = (abs(c.x) - abs(c.y)) / 1.41421 / 4.5;
        float tseam = (1.0 - smoothstep(0.0, (fw.x + fw.y) / 1.41421 / 4.5 * 1.5 + 0.01, abs(frac(tv + 0.5) - 0.5) * 2.0)) * inTri;
        float shade = lerp((1.0 - 0.07 * 4.0 * dx * dx) * (1.0 - 0.12 * smoothstep(0.15, 0.5, abs(dz))), 1.07, inTri);
        float2 local = float2(dx, dz) * GL, cell = floor(float2(c.x, zs) / GL + 0.5);
        float aa = max(fw.x, fw.y), radius = lerp(0.075, 0.20, step(2.5, gmod(abs(cell.x) + abs(cell.y), 4.0)));
        float roundPart = (1.0 - smoothstep(radius, radius + aa, length(local))) * min(1.0, radius / aa) * net;
        float triFittings = triangleFittings(c, aa) * inTri;
        float triEdge = triangleEdgeStrip(c, fw) * inTri;
        float weave = (sin(c.x * 170.0) + sin(c.y * 190.0)) * 0.0025 * (1.0 - smoothstep(0.01, 0.04, aa));
        float lines = (1.0 - kA * aLine) * (1.0 - kB * bLine * (1.0 - aLine)) * (1.0 - 0.55 * clampD) * (1.0 - 0.06 * seam)
                    * (1.0 - 0.06 * tseam) * (1.0 - 0.65 * roundPart) * (1.0 - 0.78 * panelBoundary);
        float lit = max(max(0.35 * lamp, 0.45 * strip) * (1.0 - aLine), max(0.45 * triEdge, 0.7 * triFittings)) * sky;
        float mulC = (shade + weave) * lines * (1.0 + lit);
        // the hang's slope (web normal_fragment_maps): rho from the roof's superellipse plan
        float rho = pow(pow(abs(c.x / 100.5), 1.53) + pow(abs(c.y / 100.5), 1.53), 1.0 / 1.53);
        float k = (1.0 - smoothstep(0.84, 0.98, rho)) * roofSagWeight(c) * 8.0 / GL;
        float gx = (0.65 + 0.12 * (1.0 - 4.0 * dz * dz)) * dx * k;
        float gz = 0.12 * (1.0 - 4.0 * dx * dx) * dz * k;
        return float4(mulC, lit, gx, gz);
    }
};
S2CRoof R; R.GL = 8.5; R.HG = 4.25; R.EDGE = float2(55.25, 46.75);
return R.Main(C, FW, WP, CAM, Sky);
"""


def log(msg):
    unreal.log("[dome-roof] " + msg)


def ensure_mpc():
    if LIB.does_asset_exist(MPC_PATH):
        mpc = unreal.load_asset(MPC_PATH)
    else:
        mpc = unreal.AssetToolsHelpers.get_asset_tools().create_asset("MPC_S2CShow", "/Game/Porting/Show",
                                                                     unreal.MaterialParameterCollection,
                                                                     unreal.MaterialParameterCollectionFactoryNew())
    scalars = list(mpc.get_editor_property("scalar_parameters"))
    names = {str(p.get_editor_property("parameter_name")) for p in scalars}
    for name, default in (("RoofSky", 1.0), ("House", 1.0)):
        if name not in names:
            p = unreal.CollectionScalarParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", default)
            scalars.append(p)
    mpc.set_editor_property("scalar_parameters", scalars)
    LIB.save_loaded_asset(mpc)
    return mpc


def build_roof_material(mpc):
    path = MASTER_DIR + "/M_S2C_Roof"
    if LIB.does_asset_exist(path):
        mat = unreal.load_asset(path)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_S2C_Roof", MASTER_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("used_with_nanite", True)

    def e(cls, x, y, **props):
        ex = MEL.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            ex.set_editor_property(k, v)
        return ex

    def link(a, ao, b, bi):
        if not MEL.connect_material_expressions(a, ao, b, bi):
            raise RuntimeError("connect failed %s.%s -> %s.%s" % (a.get_name(), ao, b.get_name(), bi))

    def mask(src, x, y, **ch):
        m = e(unreal.MaterialExpressionComponentMask, x, y, **{k: ch.get(k, False) for k in "rgba"})
        link(src, "", m, "")
        return m

    def binop(cls, a, b, x, y):
        n = e(cls, x, y)
        link(a, "", n, "A")
        link(b, "", n, "B")
        return n

    # web metres: (x, y=height, z) = (X, Z, Y) / 100 ; plan coordinate c = (x, z - 81)
    wp = e(unreal.MaterialExpressionWorldPosition, -1600, 0)
    cam = e(unreal.MaterialExpressionCameraPositionWS, -1600, 300)
    hundred = e(unreal.MaterialExpressionConstant, -1600, 150, r=100.0)
    wpm = binop(unreal.MaterialExpressionDivide, wp, hundred, -1450, 0)
    cmm = binop(unreal.MaterialExpressionDivide, cam, hundred, -1450, 300)

    def web3(src, y):   # UE (X, Y, Z) -> web (x, y, z) = (X, Z, Y)
        x_, y_, z_ = mask(src, -1300, y, r=True), mask(src, -1300, y + 60, b=True), mask(src, -1300, y + 120, g=True)
        a = e(unreal.MaterialExpressionAppendVector, -1150, y)
        link(x_, "", a, "A")
        link(y_, "", a, "B")
        b = e(unreal.MaterialExpressionAppendVector, -1000, y)
        link(a, "", b, "A")
        link(z_, "", b, "B")
        return b
    wweb = web3(wpm, 0)
    cweb = web3(cmm, 300)
    plan = e(unreal.MaterialExpressionAppendVector, -1150, -200)
    link(mask(wpm, -1300, -250, r=True), "", plan, "A")
    link(mask(wpm, -1300, -180, g=True), "", plan, "B")
    off = e(unreal.MaterialExpressionConstant2Vector, -1150, -100, r=0.0, g=81.0)
    c = binop(unreal.MaterialExpressionSubtract, plan, off, -1000, -200)
    # fwidth of the plan coordinate, from the graph's own derivatives (Nanite supplies them)
    ddx = e(unreal.MaterialExpressionDDX, -950, -350)
    ddy = e(unreal.MaterialExpressionDDY, -950, -280)
    link(c, "", ddx, "")
    link(c, "", ddy, "")
    adx, ady = e(unreal.MaterialExpressionAbs, -850, -350), e(unreal.MaterialExpressionAbs, -850, -280)
    link(ddx, "", adx, "")
    link(ddy, "", ady, "")
    fw = binop(unreal.MaterialExpressionAdd, adx, ady, -750, -320)
    sky = e(unreal.MaterialExpressionCollectionParameter, -1000, 500, collection=mpc, parameter_name="RoofSky")

    custom = e(unreal.MaterialExpressionCustom, -500, 0, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT4,
               description="DomeMembrane", code=HLSL)
    ins = []
    for name in ("C", "FW", "WP", "CAM", "Sky"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        ins.append(ci)
    custom.set_editor_property("inputs", ins)
    for src, name in ((c, "C"), (fw, "FW"), (wweb, "WP"), (cweb, "CAM"), (sky, "Sky")):
        link(src, "", custom, name)

    colour = e(unreal.MaterialExpressionVectorParameter, -500, -250, parameter_name="MembraneColor",
               default_value=unreal.LinearColor(0.7758, 0.7454, 0.6724, 1))
    mul_c = mask(custom, -300, 0, r=True)
    lit = mask(custom, -300, 80, g=True)
    base = binop(unreal.MaterialExpressionMultiply, colour, mul_c, -150, -150)
    MEL.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    k07 = e(unreal.MaterialExpressionConstant, -300, 160, r=0.7)
    emis = binop(unreal.MaterialExpressionMultiply, binop(unreal.MaterialExpressionMultiply, base, lit, -150, 80), k07, 0, 80)
    # the light the show throws up onto the fabric (dome.js uBounce): a/b mixed by .5 + .5 sin(.3 t) x
    # (.02 + .037 energy + .012 kick) x show, plus a warm (.2, .16, .11) x (.03 + .85 house); times shade x lines x pale
    mp = {}
    for n in ("PalA", "PalB", "Time", "Energy", "Kick", "Show", "House"):
        mp[n] = e(unreal.MaterialExpressionCollectionParameter, -500, 700 + 60 * len(mp), collection=mpc, parameter_name=n)
    gain = e(unreal.MaterialExpressionScalarParameter, -500, 1150, parameter_name="BounceGain", default_value=1.0)
    bounce = e(unreal.MaterialExpressionCustom, -250, 800, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
               description="RoofBounce", code=(
                   "float3 show = lerp(A.rgb, B.rgb, 0.5 + 0.5 * sin(0.3 * T)) * (0.02 + 0.037 * E + 0.012 * K) * S;\n"
                   "float3 warm = float3(0.2, 0.16, 0.11) * (0.03 + 0.85 * H);\n"
                   "return (show + warm) * M * G;"))
    ins = []
    for n in ("A", "B", "T", "E", "K", "S", "H", "M", "G"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    bounce.set_editor_property("inputs", ins)
    for src, n in ((mp["PalA"], "A"), (mp["PalB"], "B"), (mp["Time"], "T"), (mp["Energy"], "E"), (mp["Kick"], "K"),
                   (mp["Show"], "S"), (mp["House"], "H"), (mul_c, "M"), (gain, "G")):
        link(src, "", bounce, n)
    emis = binop(unreal.MaterialExpressionAdd, emis, bounce, 100, 200)
    MEL.connect_material_property(emis, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    rough = e(unreal.MaterialExpressionConstant, -150, 250, r=0.95)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # world normal = normalize(facing vertex normal + (gx, gz, 0))   (web g = (gx, 0, gz) -> UE (gx, gz, 0))
    vn = e(unreal.MaterialExpressionVertexNormalWS, -500, 400)
    tss = e(unreal.MaterialExpressionTwoSidedSign, -500, 470)
    facing = binop(unreal.MaterialExpressionMultiply, vn, tss, -350, 420)
    gxy = mask(custom, -350, 520, b=True, a=True)
    zero = e(unreal.MaterialExpressionConstant, -350, 600, r=0.0)
    g3 = e(unreal.MaterialExpressionAppendVector, -200, 540)
    link(gxy, "", g3, "A")
    link(zero, "", g3, "B")
    nsum = binop(unreal.MaterialExpressionAdd, facing, g3, -50, 450)
    nrm = e(unreal.MaterialExpressionNormalize, 100, 450)
    link(nsum, "", nrm, "")
    MEL.connect_material_property(nrm, "", unreal.MaterialProperty.MP_NORMAL)

    MEL.layout_material_expressions(mat)
    MEL.recompile_material(mat)
    LIB.save_loaded_asset(mat)
    return mat


def main():
    mpc = ensure_mpc()
    mat = build_roof_material(mpc)
    roof = unreal.load_asset(ROOF_MESH)
    if roof is None:
        raise RuntimeError("roof mesh missing: " + ROOF_MESH)
    facts = json.load(open(VENUE_JSON, encoding="utf-8"))["meshes"]["S_Mesh_98"]["materials"][0]
    mi_path = "/Game/Porting/TokyoDome/Venue/Materials/MI_S2C_Roof"
    mi = unreal.load_asset(mi_path) if LIB.does_asset_exist(mi_path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "MI_S2C_Roof", "/Game/Porting/TokyoDome/Venue/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", mat)
    MEL.set_material_instance_vector_parameter_value(mi, "MembraneColor", unreal.LinearColor(*facts["color"], 1.0))
    LIB.save_loaded_asset(mi)
    roof.set_material(0, mi)
    LIB.save_loaded_asset(roof)
    log("roof material on %s, colour %s" % (ROOF_MESH, facts["color"]))


main()
