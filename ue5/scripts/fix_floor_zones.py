"""The floor's light sticks split into exact halves and quarters (the big rooms' maps).

The sticks' place across the house (custom data 4, "Around": the web's aZone.y) is what the stick material's
part2/part4 cut the house by. The web gives a floor block its column's index over the count less one (show.js
floorZones), so the last column sits at exactly 1.0 and frac() wraps it into the first half / first quarter, and
the pens are keyed round x = 0, so the middle pen straddles the house's centre line: the floor never split in two
or four (the user, 2026-12-08). Here each floor stick (Tier 0) takes its own place instead:

- end stage: across the floor (UE X, the web's x), 0 at its left edge to just under 1 at its right, the half at
  its centre line and each quarter line within 6 m of the line with a quarter of the floor's sticks beyond it,
  where it cuts the fewest pens (an aisle, or the seam between two), so the quarters hold about as many: the dome's floor is wide at the front (the
  wings by the stage) and narrow at the back, so quarters of its width left the outer ones a wedge of the wing and
  one pen column (a fifth of the floor) and clipped the edge of the next pen (the user, 2026-12-08, from the
  upper deck at the back);
- round a centre stage (360): its angle round the stage, which the web already gave each stick (custom data 7,
  "Azimuth": aPlace.x, -pi..pi over a whole turn), the same measure the stands' halves and quarters turn on.

The stands keep the web's blocks. Idempotent; run after a venue's create_show:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import bisect

import unreal

# the dome and the stadium (the user's report) and the arena and KSPO DOME, whose floors came from the same code
MAPS = {"TokyoDomeGeneral": False, "TokyoDome360": True, "Stadium": False, "Stadium360": True,
        "Arena": False, "Arena360": True, "KspoDome": False, "KspoDome360": True}
TIER, AROUND, AZIMUTH = 3, 4, 7
TOP = 0.9999


def cuts(xs):
    """The quarter, half and three-quarter lines across an end stage's floor (cm). The half is the centre line (a pen
    on it splits down its middle). The quarter lines, the same way out either side, go within 6 m of where a quarter
    of the floor's sticks lie beyond each, where the outer quarters hold 20-30 % of the floor and the lines part the
    fewest sticks near them (an aisle, or the seam between two pens); where every such place is about as crowded
    (a quarter as many or more), at the even split."""
    order = sorted(xs)
    n = len(order)
    x0, x1 = order[0], order[-1]

    def cut(c):   # sticks within 40 cm of a line at x = c: none in an aisle, a few at the seam of two pens
        return bisect.bisect(order, c + 40) - bisect.bisect(order, c - 40)

    def middle(c):   # the middle of the gap between the sticks either side of c
        i = bisect.bisect(order, c)
        return (order[max(i - 1, 0)] + order[min(i, n - 1)]) / 2

    # the two lines as a pair, the same way out from the centre (the floors are laid out alike either side of it)
    mid = (x0 + x1) / 2
    exact = (mid - order[n // 4], order[n * 3 // 4] - mid)
    exact = sum(exact) / 2

    def fair(d):
        return abs(bisect.bisect(order, mid - d) / n - .25) <= .05 and abs(bisect.bisect(order, mid + d) / n - .75) <= .05

    def pair(d):
        return cut(mid - d) + cut(mid + d)

    near = [d for d in (exact + 5 * j for j in range(-120, 121)) if d > 0 and fair(d)]
    best = min(near, key=lambda d: (pair(d), abs(d - exact))) if near else exact
    # only where that leaves pens whole (or nearly): where every line cuts pens, the even split
    if pair(best) > pair(exact) / 4:
        best = exact
    lines = [middle(mid - best), mid, middle(mid + best)] if best != exact else [mid - exact, mid, mid + exact]
    return [x0] + lines + [x1]


def across(x, edges):
    for k in range(4):
        if x <= edges[k + 1] or k == 3:
            return (k + (x - edges[k]) / max(edges[k + 1] - edges[k], 1.0)) / 4.0


def fix(name, rounded):
    unreal.EditorLoadingAndSavingUtils.load_map("/Game/Maps/" + name)
    world = unreal.EditorLevelLibrary.get_editor_world()
    changed = 0
    for actor in unreal.GameplayStatics.get_all_actors_with_tag(world, "S2C.Sticks"):
        for comp in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
            nf = comp.get_editor_property("num_custom_data_floats")
            if nf <= AZIMUTH:
                continue
            data = list(comp.get_editor_property("per_instance_sm_custom_data"))
            floor = [i for i in range(comp.get_instance_count()) if abs(data[i * nf + TIER]) < 0.5]
            if not floor:
                continue
            comp.modify()
            xs = {i: comp.get_instance_transform(i, True).translation.x for i in floor}
            x0, x1 = min(xs.values()), max(xs.values())
            edges = cuts([xs[i] for i in floor])
            for i in floor:
                u = data[i * nf + AZIMUTH] if rounded else across(xs[i], edges)
                u = min(max(u, 0.0), TOP)
                if abs(u - data[i * nf + AROUND]) > 1e-6:
                    comp.set_custom_data_value(i, AROUND, u, False)
                    changed += 1
            unreal.log("S2CFLOOR %s: %d floor sticks, x %.0f..%.0f cm, %s" % (name, len(floor), x0, x1,
                       "angle" if rounded else "lines at %s cm" % ", ".join("%.0f" % e for e in edges[1:4])))
    if changed:
        unreal.EditorLevelLibrary.save_current_level()
    unreal.log("S2CFLOOR %s: %d sticks changed" % (name, changed))


for map_name, is_round in MAPS.items():
    fix(map_name, is_round)
