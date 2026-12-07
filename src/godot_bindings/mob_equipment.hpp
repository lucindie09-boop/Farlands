#ifndef FARLANDS_GODOT_BINDINGS_MOB_EQUIPMENT_HPP
#define FARLANDS_GODOT_BINDINGS_MOB_EQUIPMENT_HPP

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>

// The dice for what a mob carries, kept out of the body so a chance can be checked
// without luck. Replaces scripts/mob_equipment.gd.
//
// `roll_offhand` takes the roll instead of making it. That is the whole point: a probe
// can hold both sides of the boundary (0.2499 carries, 0.25 does not) and read the rate
// off a few thousand calls, which is the same shape `tests/test_loot_table.cpp` gives the
// loot tables. The body still rolls `randf()` ONCE and keeps the answer -- this has no
// memory and no state. The runtime dice are native in `Goblin::roll_offhand`, which draws
// its own roll; this class is the pure form of that rule, which is what lets a probe hold
// both sides of the boundary, so it stays as the probes' oracle.
//
// Ids are resolved through `BlockTextures::get_block_id_by_name`, the registry the rest of
// the game asks for an id by name, and the answer is cached: names do not change while the
// game runs, and this is read once per body at spawn.
//
// Both entry points are static and bound with bind_static_method, so a probe keeps
// calling `roll_offhand` / `item_id` by the script's own names.
class MobEquipment : public godot::Object {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(MobEquipment, godot::Object)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The id the offhand holds for one roll, or 0 for an empty hand. `chance` is the share
    // of rolls that carry; a roll of exactly `chance` is on the empty side, so the chance is
    // the open end of the interval [0, chance).
    [[nodiscard]] static int32_t roll_offhand(const godot::String& item_name, double chance,
                                              double roll);

    // The id an item name resolves to, cached. 0 when the name is not in the registry --
    // the lookup itself answers -1, and a body carrying -1 would drop an id nothing can
    // spawn, so an unknown name is an empty hand rather than a negative one.
    [[nodiscard]] static int32_t item_id(const godot::String& item_name);

    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_MOB_EQUIPMENT_HPP
