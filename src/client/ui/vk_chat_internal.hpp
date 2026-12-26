#ifndef FARLANDS_VK_CHAT_INTERNAL_HPP
#define FARLANDS_VK_CHAT_INTERNAL_HPP

// The chat box's lookup tables as V1 keeps them: plain std types, no Godot header.
//
// The game's own tables live in `src/godot_bindings/chat_internal.hpp` beside godot-typed
// colour helpers, which V1's files may not include. These are the same values, and
// `tests/test_vk_chat_tables.cpp` pins them against the game's header text, so the two
// cannot drift apart without a failing test.

namespace vk1::detail::chat_detail {

struct NamedNumber {
    const char* name;
    double value;
};
struct NamedTool {
    const char* name;
    const char* tool;
};

// /time set's names, in the order a day reaches them (`chat_internal.hpp` kTimeOfDay):
// day_time 0 is midnight and 0.5 noon.
inline constexpr NamedNumber kTimeOfDay[] = {
    {"dawn", 0.25}, {"day", 0.35},    {"noon", 0.5},
    {"dusk", 0.75}, {"night", 0.85},  {"midnight", 0.0},
};
// The game's biome names are its own list (`chat_internal.hpp` kBiomeNames); the real
// table comes from `data/biomes.json`, and V1's /locatebiome reads it there.
inline constexpr const char* kBiomeNames[] = {"ocean", "hills", "plains"};
inline constexpr const char* kTimeVerbs[] = {"set", "speed"};
inline constexpr const char* kPasteKeywords[] = {"undo", "fluids", "gaps", "air", "strict"};
// /summon's mobs, by the name the command takes: every mob's tool is the goblin's.
inline constexpr NamedTool kMobs[] = {{"goblin", "goblin"}, {"zombie", "goblin"},
                                      {"skeleton", "goblin"}};

// The 19 command names, in the game's own order (`chat_internal.hpp` kCommands).
inline constexpr const char* kCommands[] = {
    "/help",      "/give",      "/tp",        "/up",      "/coords",     "/fly",
    "/time",      "/locatebiome", "/summon", "/clearmobs", "/spikes",   "/paste",
    "/squish",    "/testicons", "/clearchat", "/clearinv", "/version",  "/genstats",
    "/texturepack",
};

} // namespace vk1::detail::chat_detail

#endif // FARLANDS_VK_CHAT_INTERNAL_HPP
