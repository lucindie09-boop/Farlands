#ifndef FARLANDS_VK_CHAT_WORLD_HPP
#define FARLANDS_VK_CHAT_WORLD_HPP

// -----------------------------------------------------------------------------
// The answer lines of the chat's world commands, kept out of the frame loop.
//
// `/up`, `/time`, `/locatebiome`, `/clearmobs`, `/genstats` and `/texturepack` end in the
// driver's hands: only it has the body, the clock, the generator, the mobs and the pack
// folder. What the chat owns is the wording, so the formatting lives here and the driver's
// hooks return these strings. Every sentence keeps the game's own words where the game has
// one (`chat_commands.cpp`, `chat_commands_world.cpp`).
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace chat_world {

// "Rose 1.0 blocks, glass at (0, 250, 0)", or the taken-cell answer when the block under
// the new feet already held something.
[[nodiscard]] std::string risen(double rise, int32_t cell_x, int32_t cell_y, int32_t cell_z,
                                bool placed);

// "Time set to noon (day_time 0.50)".
[[nodiscard]] std::string time_set(const std::string& form, double day_time);
// "Day speed 2.00x: a full day takes 600.0s (was 1200.0s)."
[[nodiscard]] std::string time_speed(double multiplier, double day_seconds, double was_seconds);

// "The nearest plains is at (12, 64, -8). Click to teleport." -- the line is the spot link.
[[nodiscard]] std::string biome_found(const std::string& name, int32_t x, int32_t y,
                                      int32_t z);
[[nodiscard]] std::string biome_none(const std::string& name, int32_t radius);
// The walk stopped at its probe budget rather than the radius: there may be one further out.
[[nodiscard]] std::string biome_gave_up(const std::string& name, int32_t searched);
// "Unknown biome: swamp (ocean, hills, plains)" -- the game's own list is the fallback.
[[nodiscard]] std::string biome_unknown(const std::string& name);

// "Cleared 2 mobs." and "No mobs to clear."
[[nodiscard]] std::string mobs_cleared(int32_t count);

// `/spikes`: the sentence that turns the logger on, and the one that turns it off. The summary
// itself is the logger's own (`ui/spike_log.hpp`), because its numbers are the logger's.
[[nodiscard]] std::string spikes_on(int32_t bodies);
[[nodiscard]] std::string spikes_off(const std::string& summary);

// `/squish`: the bend's amount and whether it is on at all. "World bend 0.40 (on)" and the
// sentence the zero gets.
[[nodiscard]] std::string squished(double amount);

// `/testicons`: how many icons were written and where, or why none were. The writing itself is
// `write_block_icons`, which is the only part of this that touches the disk.
[[nodiscard]] std::string icons_written(int32_t count, const std::string& folder);
[[nodiscard]] std::string icons_failed(const std::string& why);
// One PNG per block, 16x16, into `folder` (created when missing). Returns how many were
// written; `why` says what stopped it when the count is zero.
int32_t write_block_icons(const std::string& folder, std::string& why);

// "Texture pack activated: demo", "Texture pack cleared (built-in textures)" and the
// refusal, plus the listing when `/texturepack` came with no name.
[[nodiscard]] std::string pack_active(const std::string& name);
[[nodiscard]] std::string pack_cleared();
[[nodiscard]] std::string pack_unknown(const std::string& name);
[[nodiscard]] std::string pack_list(const std::vector<std::string>& names);

// The lines the game prints in its ERROR colour: a name it does not know, and an icon write
// that did not happen. The chat's colour rule reads this list, so the words and the colour sit
// in one place rather than being tested for in the chat box.
inline constexpr const char* kErrorPrefixes[] = {
    "Unknown biome: ", "Unknown texture pack: ", "No icons written: ", "Could not find "};
[[nodiscard]] bool answer_is_failure(const std::string& line);

} // namespace chat_world
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_CHAT_WORLD_HPP
