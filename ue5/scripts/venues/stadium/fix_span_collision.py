"""Apply the web's Stadium GENERAL bridge collision to the existing map.

Run with UnrealEditor-Cmd -run=pythonscript -script=<this file>.
The map assembler also calls configure_span_collision before saving.
"""

import unreal

MAP_PATH = "/Game/Maps/Stadium"
FRAME_MESHES = {f"I_bridge_frame_{i}" for i in range(1, 5)}


def configure_span_collision():
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    level_actors = actors.get_all_level_actors()
    frames = [
        comp
        for actor in level_actors
        for comp in actor.get_components_by_class(unreal.InstancedStaticMeshComponent)
        if (mesh := comp.get_editor_property("static_mesh")) and mesh.get_name() in FRAME_MESHES
    ]
    if len(frames) != len(FRAME_MESHES) or any(comp.get_instance_count() != 2 for comp in frames):
        raise RuntimeError(f"Expected four Stadium bridge frame components with two instances each; found {frames}")

    # walk.js skips the instanced visual frames. The deck and ramps are separate
    # meshes, and concert-equipment.js adds two thin rail colliders per bridge.
    for comp in frames:
        comp.modify()
        comp.set_collision_profile_name("NoCollision")

    rails = {actor.get_actor_label(): actor for actor in level_actors if isinstance(actor, unreal.TriggerBox)}
    for bridge_x in (-2400, 2400):
        for offset in (-302, 302):
            rail_x = bridge_x + offset
            label = f"BridgeRailCollision_{rail_x}"
            center = unreal.Vector(rail_x, 4800, 291)
            rail = rails.get(label)
            if rail is None:
                rail = actors.spawn_actor_from_class(unreal.TriggerBox, center)
                if rail is None:
                    raise RuntimeError(f"Cannot spawn {label}")
                rail.set_actor_label(label)
                rail.set_folder_path("Collision")
            rail.modify()
            rail.set_actor_location(center, False, False)

            # Match the web box's full size of 7 × 380 × 90 cm in UE axes.
            box = rail.get_component_by_class(unreal.BoxComponent)
            box.modify()
            box.set_box_extent(unreal.Vector(3.5, 190, 45), False)
            box.set_editor_property("generate_overlap_events", False)
            box.set_collision_enabled(unreal.CollisionEnabled.QUERY_ONLY)
            box.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
            box.set_collision_response_to_channel(unreal.CollisionChannel.ECC_VISIBILITY,
                                                  unreal.CollisionResponseType.ECR_BLOCK)

    unreal.log("[stadium-span] four render components and four rail colliders configured")


if __name__ == "__main__":
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not levels.load_level(MAP_PATH):
        raise RuntimeError(f"Cannot load {MAP_PATH}")
    configure_span_collision()
    if not levels.save_current_level():
        raise RuntimeError(f"Cannot save {MAP_PATH}")
