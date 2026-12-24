// The Shaders page's rows, applied. See vk_apply_shaders.hpp.

#include "src/client/platform/vk_apply_shaders.hpp"

#include "core/platform.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/ui/vk_menu.hpp"
#include "src/client/render/vk_post.hpp"
#include "ui/shaders_page.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

namespace page = farlands::ui::shaders_page;

// The page's document, read once: this file names no shader, so the file stays the one list of
// what the page holds.
page::Document& document() {
    static page::Document doc;
    static bool read = false;
    if (!read) {
        read = true;
        std::string text;
        if (!farlands::active_platform().read_text("data/shaders.json", text) ||
            !page::parse(text, doc)) {
            std::fprintf(stderr, "shaders: cannot read data/shaders.json\n");
        }
    }
    return doc;
}

// The entry whose switch is this row, or whose own rows hold this key: the two spellings the
// page uses, and nothing else is a row of that page.
const page::Entry* entry_by_switch(std::string_view key) {
    for (const page::Entry& entry : document().entries) {
        if (entry.switch_key() == key) return &entry;
    }
    return nullptr;
}

const page::Entry* entry_by_param(std::string_view key) {
    for (const page::Entry& entry : document().entries) {
        for (const page::Param& param : entry.params) {
            if (param.key == key) return &entry;
        }
    }
    return nullptr;
}

// The numbers the page has handed over. A switch flip carries no value, so an effect switched on
// is replayed from here.
std::vector<std::pair<std::string, double>>& numbers() {
    static std::vector<std::pair<std::string, double>> held;
    return held;
}

void remember(const std::string& key, double number) {
    for (std::pair<std::string, double>& held : numbers()) {
        if (held.first != key) continue;
        held.second = number;
        return;
    }
    numbers().push_back({key, number});
}

double recall(std::string_view key, double fallback) {
    for (const std::pair<std::string, double>& held : numbers()) {
        if (held.first == key) return held.second;
    }
    return fallback;
}

// The effects the chain draws a pass for. The world's three and the camera's one are the
// environment's and the frame loop's, so they are not passes.
bool is_post_shader(std::string_view id) {
    return id == "anime" || id == "crt" || id == "grain" || id == "invert" || id == "sepia" ||
           id == "phosphor" || id == "blur";
}

// A world effect's rows all land in the environment buffer, and every one of them reads the
// switch: an effect that is off is its number at zero, which is a straight world.
void apply_world(const page::Entry& entry, const MenuKnobs& knobs) {
    if (knobs.environment == nullptr) return;
    const bool on = recall(entry.switch_key(), entry.enabled ? 1.0 : 0.0) > 0.5;
    if (entry.id == "bend") {
        knobs.environment->set_bend(on ? recall("world_bend", 0.7) : 0.0,
                                    static_cast<float>(recall("world_bend_radius", 256.0)),
                                    static_cast<float>(recall("world_bend_rise", 1.0)));
    } else if (entry.id == "horizon") {
        knobs.environment->set_horizon(on,
                                       static_cast<float>(recall("world_horizon_radius", 1500.0)));
    } else if (entry.id == "noisy_blocks") {
        knobs.environment->set_block_noise(on ? static_cast<float>(recall("block_noise", 25.0))
                                              : 0.0f);
    }
}

} // namespace

bool apply_shader_row(const Menu& menu, std::string_view key, bool shader_page, double number,
                      const MenuKnobs& knobs) {
    (void)menu;
    if (!shader_page) return false;
    const page::Entry* entry = entry_by_switch(key);
    const bool is_switch = entry != nullptr;
    if (entry == nullptr) entry = entry_by_param(key);
    if (entry == nullptr) return false;
    remember(std::string(key), number);
    if (knobs.post == nullptr) return false;

    if (is_switch) {
        const bool on = number != 0.0;
        remember(entry->switch_key(), on ? 1.0 : 0.0);
        if (is_post_shader(entry->id) || entry->id == "camera_jitter") {
            knobs.post->set_effect_on(entry->id, on);
        } else {
            apply_world(*entry, knobs);
        }
        std::printf("[v1] shader: %s %s\n", entry->id.c_str(), on ? "on" : "off");
        std::fflush(stdout);
        return true;
    }

    if (is_post_shader(entry->id)) {
        knobs.post->set_effect_param(entry->id, std::string(key), number);
        return true;
    }
    if (entry->id == "camera_jitter") {
        const float strength = static_cast<float>(recall("camera_jitter_strength", 0.02));
        const float rate = static_cast<float>(recall("camera_jitter_rate", 24.0));
        knobs.post->set_camera_jitter(strength, rate);
        std::printf("[v1] shader: camera_jitter %.3f m at %.0f Hz\n", static_cast<double>(strength),
                    static_cast<double>(rate));
        std::fflush(stdout);
        return true;
    }
    // The world's own rows: the bend, the horizon, the grain.
    apply_world(*entry, knobs);
    return true;
}

int32_t apply_shader_state(const Menu& menu, const MenuKnobs& knobs) {
    int32_t applied = 0;
    for (const page::Entry& entry : document().entries) {
        const std::string switch_key = entry.switch_key();
        const double on = menu.value_of(switch_key.c_str());
        if (!std::isnan(on) && apply_shader_row(menu, switch_key, true, on, knobs)) ++applied;
        for (const page::Param& param : entry.params) {
            const double value = menu.shader_param_value(param.key.c_str());
            if (std::isnan(value)) continue;
            if (apply_shader_row(menu, param.key, true, value, knobs)) ++applied;
        }
    }
    std::printf("[v1] shader: %d rows of the Shaders page applied\n", static_cast<int>(applied));
    std::fflush(stdout);
    return applied;
}

} // namespace detail
} // namespace vk1
