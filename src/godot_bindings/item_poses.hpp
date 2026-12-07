#ifndef FARLANDS_GODOT_BINDINGS_ITEM_POSES_HPP
#define FARLANDS_GODOT_BINDINGS_ITEM_POSES_HPP

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>

// The ONE reader of `data/items.json`'s optional `pose` field, native. Replaces
// scripts/item_poses.gd.
//
// An item's pose is a claim about its ART, not an item mechanic: which resting position the
// first-person viewmodel draws it with, and how the third-person hand turns and seats it.
// That is why it lives outside `ItemRegistry` -- and why it is read here, once, for both
// consumers rather than twice, so the rule cannot drift between the two hands that obey it.
//
// Consumers: the native `Viewmodel` (the resting position a held item renders with) and
// the native `PlayerModel` (the `item2` turn and seat in the third-person hand).
//
// Entries are matched by NAME, not by id: item ids are positional (`FIRST_ITEM_ID + index`),
// so they shift whenever an entry is inserted rather than appended. The pose is upper-cased
// here because both consumers compare it that way (`"item2"` in the file is `ITEM2` to them).
//
// `by_id` answers the script's own shape -- id -> {"name": String, "pose": String} -- so the
// viewmodel's loop over it is unchanged; `pose_for` is the one-id form the third-person hand
// asks once per held item.
class ItemPoses : public godot::Object {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(ItemPoses, godot::Object)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // Every entry that names a pose, keyed by its resolved item id.
    [[nodiscard]] static godot::Dictionary by_id();

    // The pose an id names, upper-cased, or "" for an item that names none (or for a block).
    [[nodiscard]] static godot::String pose_for(int32_t id);

    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_ITEM_POSES_HPP
