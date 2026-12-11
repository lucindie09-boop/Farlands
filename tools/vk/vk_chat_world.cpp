// The chat's world answers. See vk_chat_world.hpp.

#include "tools/vk/vk_chat_world.hpp"

#include "ui/spike_log.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {
namespace chat_world {

namespace {

std::string number(double value, int places) {
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", places, value);
    return text;
}

} // namespace

std::string risen(double rise, int32_t cell_x, int32_t cell_y, int32_t cell_z, bool placed) {
    if (!placed) {
        return "Rose " + number(rise, 1) +
               " blocks (that cell is taken, so nothing was placed)";
    }
    return "Rose " + number(rise, 1) + " blocks, glass at (" + std::to_string(cell_x) + ", " +
           std::to_string(cell_y) + ", " + std::to_string(cell_z) + ")";
}

std::string time_set(const std::string& form, double day_time) {
    return "Time set to " + form + " (day_time " + number(day_time, 2) + ")";
}

std::string time_speed(double multiplier, double day_seconds, double was_seconds) {
    return "Day speed " + number(multiplier, 2) + "x: a full day takes " +
           number(day_seconds, 1) + "s (was " + number(was_seconds, 1) + "s).";
}

std::string spikes_on(int32_t bodies) {
    // The threshold is the rule's own, so the sentence cannot drift from what the logger does.
    return "Spike logging on: a line per frame over " +
           number(farlands::ui::spike_log::kRatio, 1) + "x the median and +" +
           number(farlands::ui::spike_log::kMinExtraMs, 1) + " ms, into " +
           farlands::ui::spike_log::kPath + " (" + std::to_string(bodies) + " bodies).";
}

std::string spikes_off(const std::string& summary) {
    return "Spike logging off. " + summary;
}

std::string biome_found(const std::string& name, int32_t x, int32_t z, int32_t blocks) {
    return "Nearest " + name + " at " + std::to_string(x) + "," + std::to_string(z) + ", " +
           std::to_string(blocks) + " blocks away.";
}

std::string biome_none(const std::string& name, int32_t radius) {
    return "No " + name + " within " + std::to_string(radius) + " blocks.";
}

std::string biome_unknown(const std::string& name) {
    return "Unknown biome: " + name + " (ocean, hills, plains)";
}

std::string mobs_cleared(int32_t count) {
    return "Cleared " + std::to_string(count) + " mob" + (count == 1 ? "" : "s");
}

std::string pack_active(const std::string& name) { return "Texture pack activated: " + name; }

std::string pack_cleared() { return "Texture pack cleared (built-in textures)"; }

std::string pack_unknown(const std::string& name) {
    return "Unknown texture pack: " + name + " (use /texturepack to list)";
}

std::string pack_list(const std::vector<std::string>& names) {
    if (names.empty()) {
        return "No texture packs installed (check user://packs/). Built-in textures active.";
    }
    std::string text = "Installed texture packs:";
    for (const std::string& name : names) {
        text += "\n  - " + name;
    }
    text += "\nUse /texturepack <name> to activate, /texturepack off to clear.";
    return text;
}

} // namespace chat_world
} // namespace detail
} // namespace vk1
