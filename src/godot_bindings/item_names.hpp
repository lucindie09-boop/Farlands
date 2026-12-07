#ifndef FARLANDS_GODOT_BINDINGS_ITEM_NAMES_HPP
#define FARLANDS_GODOT_BINDINGS_ITEM_NAMES_HPP

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>

// What an item is called on screen, native. Replaces scripts/item_names.gd, which
// the native Hotbar loaded by path and called through Object::call for every held
// item, and which the inventory and the tooltip read as well — one name, so the
// held-item label and the tooltip cannot disagree.
//
// The rules themselves are pure (ui/item_names.hpp); this is the table they run
// against: the two registries' names, and data/items.json's display overrides.
// Static methods bound with bind_static_method, so every GDScript call site keeps
// working unchanged.
class ItemNames : public godot::Object {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(ItemNames, godot::Object)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The display name of `block_id`, or "" when there is no id. `from` is any node
    // in the game's tree — the caller is the natural one — because the last-resort
    // lookup is a node path, which only a Node can follow.
    static godot::String display_name(godot::Node* from, int32_t block_id);
    static godot::String title_case(const godot::String& text);

    static void _bind_methods();

private:
    // id -> registry name, built once. Both registries are loaded at startup, before
    // anything asks, so the table cannot go stale in a session; an empty table means
    // no world is up yet, and the next call builds it again rather than trusting one
    // built too early.
    static const std::unordered_map<int32_t, std::string>& names();
    // Registry name -> what to CALL it, from items.json's optional "display" field.
    static const std::unordered_map<std::string, std::string>& display_names();
};

#endif // FARLANDS_GODOT_BINDINGS_ITEM_NAMES_HPP
