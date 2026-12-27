#ifndef FARLANDS_UI_ITEM_NAMES_HPP
#define FARLANDS_UI_ITEM_NAMES_HPP

#include <cstdint>
#include <string>
#include <unordered_map>

namespace VoxelEngine {

// What an item is called on screen, as plain strings so the rules can be tested
// without an engine: the registry's own name title-cased for a player.
//
// The game's own rule: the hotbar, the inventory and the
// tooltip all read it; the surfaces have to agree word for word, so there is one
// implementation, and the client's probes pin its answers.

// `oak planks` -> `Oak Planks`. Runs of spaces collapse to one and an empty name
// stays empty.
[[nodiscard]] std::string title_case(const std::string& text);

// The text a player reads for `block_id`, given the registry's `raw` name and the
// optional display overrides from data/items.json (`raw` -> what to call it; the
// rods' thrown state is one thing to a player, so it names both states).
//
// An id no registry knows is still named — "block 42" rather than nothing — and an
// empty name or "air" is treated as no name at all, because the world's own
// lookup answers "air" for every item (items have their own registry).
[[nodiscard]] std::string name_for(int32_t block_id, const std::string& raw,
                                   const std::unordered_map<std::string, std::string>& display);

// The `display` overrides in the text of data/items.json, keyed by registry name.
// An unreadable or malformed file yields an empty table, which makes every name its
// own display name — the state the game is in when the file is missing.
[[nodiscard]] std::unordered_map<std::string, std::string> parse_display_names(const std::string& json);

} // namespace VoxelEngine

#endif // FARLANDS_UI_ITEM_NAMES_HPP
