"""The floor's light sticks split into exact halves and quarters (the big rooms' maps).

The sticks' place across the house (custom data 4, "Around": the web's aZone.y) is what the stick material's
part2/part4 cut the house by. The web gives a floor block its column's index over the count less one (show.js
floorZones), so the last column sits at exactly 1.0 and frac() wraps it into the first half / first quarter, and
the pens are keyed round x = 0, so the middle pen straddles the house's centre line: the floor never split in two
or four (the user, 2026-12-08). Here each floor stick (Tier 0) takes its own place instead:

- end stage: across the floor, 0 at its left edge to just under 1 at its right (UE X, the web's x);
- round a centre stage (360): its angle round the stage, which the web already gave each stick (custom data 7,
  "Azimuth": aPlace.x, -pi..pi over a whole turn), the same measure the stands' halves and quarters turn on.

The stands keep the web's blocks. Idempotent; run after a venue's create_show:
  UnrealEditor-Cmd.exe <Song2Concert.uproject> -run=pythonscript -script=<this file> -unattended -nop4 -nosplash
"""

import unreal

# the dome and the stadium (the user's report) and the arena and KSPO DOME, whose floors came from the same code
MAPS = {"TokyoDomeGeneral": False, "TokyoDome360": True, "Stadium": False, "Stadium360": True,
        "Arena": False, "Arena360": True, "KspoDome": False, "KspoDome360": True}
TIER, AROUND, AZIMUTH = 3, 4, 7
TOP = 0.9999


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
            for i in floor:
                u = data[i * nf + AZIMUTH] if rounded else (xs[i] - x0) / max(x1 - x0, 1.0)
                u = min(max(u, 0.0), TOP)
                if abs(u - data[i * nf + AROUND]) > 1e-6:
                    comp.set_custom_data_value(i, AROUND, u, False)
                    changed += 1
            unreal.log("S2CFLOOR %s: %d floor sticks, x %.0f..%.0f cm, %s" % (name, len(floor), x0, x1, "angle" if rounded else "across"))
    if changed:
        unreal.EditorLevelLibrary.save_current_level()
    unreal.log("S2CFLOOR %s: %d sticks changed" % (name, changed))


for map_name, is_round in MAPS.items():
    fix(map_name, is_round)
