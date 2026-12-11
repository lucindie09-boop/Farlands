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

// "Nearest plains at -164,-160, 164 blocks away." and the give-up sentence.
[[nodiscard]] std::string biome_found(const std::string& name, int32_t x, int32_t z,
                                      int32_t blocks);
[[nodiscard]] std::string biome_none(const std::string& name, int32_t radius);
// "Unknown biome: swamp (ocean, hills, plains)" -- the game's own list is the fallback.
[[nodiscard]] std::string biome_unknown(const std::string& name);

// "Cleared 2 mobs." and "No mobs to clear."
[[nodiscard]] std::string mobs_cleared(int32_t count);

// `/spikes`: the sentence that turns the logger on, and the one that turns it off. The summary
// itself is the logger's own (`ui/spike_log.hpp`), because its numbers are the logger's.
[[nodiscard]] std::string spikes_on(int32_t bodies);
[[nodiscard]] std::string spikes_off(const std::string& summary);

// "Texture pack activated: demo", "Texture pack cleared (built-in textures)" and the
// refusal, plus the listing when `/texturepack` came with no name.
[[nodiscard]] std::string pack_active(const std::string& name);
[[nodiscard]] std::string pack_cleared();
[[nodiscard]] std::string pack_unknown(const std::string& name);
[[nodiscard]] std::string pack_list(const std::vector<std::string>& names);

} // namespace chat_world
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_CHAT_WORLD_HPP
