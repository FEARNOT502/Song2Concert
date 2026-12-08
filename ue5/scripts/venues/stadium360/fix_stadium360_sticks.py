"""The Stadium 360's light sticks: a fan-light material of its own, as a room round a centre stage.

The map used the shared /Game/Porting/Materials/M_S2C_Stick, which the dome's end stage built (round 0, turn 0),
so the house's halves and quarters split at the middle of the short sides and the sweeps round the house did not
close on themselves (the user, 2026-12-08: a line down the middle of a short side). The web runs the stadium round
with its split turned an eighth (concert-production.js splitTurn .125: the quarters are its four sides, the lines at
the corners). This builds the dome's stick material for that room into /Game/Porting/Stadium360/Materials and puts it
on the map's sticks; create_stadium360_show.py loads it from there.

  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import os

import unreal

MAP_PATH = "/Game/Maps/Stadium360"
MATERIAL_DIR = "/Game/Porting/Stadium360/Materials"
ROOM = {"round": 1, "turn": 0.125}
DOME_SHOW = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "create_dome_show.py")


def dome_show():
    """create_dome_show.py's functions, without running its main()."""
    with open(DOME_SHOW, encoding="utf-8") as f:
        source = f.read()
    tail = source.rstrip().rsplit("\n", 1)
    if tail[1].strip() != "main()":
        raise RuntimeError("create_dome_show.py no longer ends in main()")
    ns = {"__file__": os.path.abspath(DOME_SHOW), "__name__": "create_dome_show"}
    exec(compile(tail[0], DOME_SHOW, "exec"), ns)
    ns["MATERIAL_DIR"] = MATERIAL_DIR
    return ns


def main():
    show = dome_show()
    mpc = unreal.load_asset(show["MPC_PATH"])
    if not mpc:
        raise RuntimeError("missing " + show["MPC_PATH"])
    mat = show["stick_material"](mpc, ROOM)
    unreal.log("[stadium360-sticks] built %s (round %d, turn %g)" % (mat.get_path_name(), ROOM["round"], ROOM["turn"]))

    unreal.EditorLoadingAndSavingUtils.load_map(MAP_PATH)
    world = unreal.EditorLevelLibrary.get_editor_world()
    done = 0
    for actor in unreal.GameplayStatics.get_all_actors_with_tag(world, "S2C.Sticks"):
        for comp in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
            comp.modify()
            comp.set_material(0, mat)
            done += comp.get_instance_count()
    if not done:
        raise RuntimeError("no sticks in " + MAP_PATH)
    if not unreal.EditorLevelLibrary.save_current_level():
        raise RuntimeError("save_current_level failed")
    unreal.log("[stadium360-sticks] %d sticks on %s" % (done, mat.get_name()))


main()
