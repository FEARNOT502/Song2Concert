"""Rebuild the round rooms' light-stick materials in place, with the web's sweeps closed round the centre stage.

Three of the web's fan-light sweeps ran only part of their colour cycle round the house, so where the seat's place
round it comes back from 1 to 0 the colour jumped along a line (fan_cues_round.py; the user, 2026-12-09). Each
venue's create_show.py now closes them; this rebuilds just their stick materials (the maps already use them, so the
rest of each show stays as it is). The Stadium 360 has its own: venues/stadium360/fix_stadium360_sticks.py.

  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import os

import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
# the web's rooms round a centre stage (concert-production.js: splitTurn 0 but the stadium's)
VENUES = {"TokyoDome360": {"round": 1, "turn": 0}, "Arena360": {"round": 1, "turn": 0}, "KspoDome360": {"round": 1, "turn": 0}}


def show(venue):
    """A venue's create_show.py functions, without running its main()."""
    path = os.path.join(HERE, "venues", venue, "create_show.py")
    with open(path, encoding="utf-8") as f:
        head, tail = f.read().rstrip().rsplit("\n", 1)
    if tail.strip() != "main()":
        raise RuntimeError(path + " no longer ends in main()")
    ns = {"__file__": path, "__name__": "create_show_" + venue}
    exec(compile(head, path, "exec"), ns)
    return ns


for venue, room in VENUES.items():
    ns = show(venue)
    mpc = unreal.load_asset(ns["MPC_PATH"])
    if not mpc:
        raise RuntimeError("missing " + ns["MPC_PATH"])
    mat = ns["stick_material"](mpc, room)
    unreal.log("[round-sticks] %s: %s (round %d, turn %g)" % (venue, mat.get_path_name(), room["round"], room["turn"]))
