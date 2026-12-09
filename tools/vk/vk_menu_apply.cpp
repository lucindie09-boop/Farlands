// The settings screen's rows, applied to the objects that honour them. See
// vk_menu_apply.hpp for the table.

#include "tools/vk/vk_menu_apply.hpp"

#include "core/look.hpp"
#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_stream.hpp"
#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

bool apply_menu_change(const Menu::Change& change, const MenuKnobs& knobs) {
    const std::string& key = change.key;
    const bool on = change.value != 0.0;
    // The rows that are V1's own are recorded in V1's own settings file. The frame loop
    // writes it once after the frame's changes, which is why this only marks the value.
    auto record = [&knobs](auto set) {
        if (knobs.v1_settings == nullptr) return;
        set(*knobs.v1_settings);
        if (knobs.v1_settings_dirty != nullptr) *knobs.v1_settings_dirty = true;
    };

    if (key == "frustum_culling") {
        if (knobs.device == nullptr) return false;
        // The device's own switch, the one `--nocull` sets: a culled frame records no draw
        // for a surface wholly outside the frustum, so the count in the `ran` line moves.
        knobs.device->set_culling_enabled(on);
        record([on](farlands::ui::launcher::V1Settings& s) { s.frustum_culling = on; });
        std::printf("[v1] settings: frustum culling %s\n", on ? "on" : "off");
        std::fflush(stdout);
        return true;
    }
    // V1's own row, not the game's page (src/ui/settings_table_controls.hpp mirrors that one
    // and has no sensitivity in it): the mouse's rate, applied to the loop's own float.
    if (key == "look_sensitivity") {
        if (knobs.look_sensitivity == nullptr) return false;
        *knobs.look_sensitivity = std::clamp(static_cast<float>(change.value),
                                             farlands::look::kMinSensitivity,
                                             farlands::look::kMaxSensitivity);
        record([&knobs](farlands::ui::launcher::V1Settings& s) {
            s.look_sensitivity = *knobs.look_sensitivity;
        });
        std::printf("[v1] settings: look sensitivity %.3f\n",
                    static_cast<double>(*knobs.look_sensitivity));
        std::fflush(stdout);
        return true;
    }
    // V1's button, pressed with Enter. Escape no longer quits -- it closes the top screen -- so
    // this row is where quitting lives now, and the window's own close button is the second way.
    if (key == "quit") {
        if (knobs.window == nullptr) return false;
        std::printf("[v1] settings: quit\n");
        std::fflush(stdout);
        knobs.window->request_close();
        return true;
    }
    if (key == "noisy_blocks") {
        if (knobs.environment == nullptr) return false;
        // 0..100 on the block makers' scale; zero is the switch off, which the environment
        // derives itself (`effects[1]`). Not a toggle in the schema: it is a slider, because
        // the game's page has the amount and not just an on/off.
        knobs.environment->set_block_noise(static_cast<float>(change.value));
        record([&change](farlands::ui::launcher::V1Settings& s) {
            s.noisy_blocks = static_cast<float>(change.value);
        });
        std::printf("[v1] settings: noisy blocks %.0f\n", change.value);
        std::fflush(stdout);
        return true;
    }
    // `render`/`distance` in settings.cfg: the game's General page row, not V1's own.
    if (key == "distance") {
        if (knobs.streamed == nullptr) return false;
        const int32_t chunks = static_cast<int32_t>(change.value);
        if (!knobs.streamed->set_render_distance(chunks)) return false;
        // The fog ends inside the ring (render::fog_end), so its radius is the new one: a
        // fog that still ended at the old distance would hide the ring's new edge and show
        // the old one, which is the one seam a render distance change would leak.
        if (knobs.environment != nullptr) {
            knobs.environment->set_render_distance_blocks(
                static_cast<float>(chunks) * static_cast<float>(VoxelEngine::CHUNK_WIDTH));
        }
        std::printf("[v1] settings: render distance %d chunks\n", chunks);
        std::fflush(stdout);
        return true;
    }
    if (key == "far_field") {
        if (knobs.streamed == nullptr) return false;
        if (!knobs.streamed->set_far_field(on)) {
            std::printf("[v1] settings: far field %s\n", on ? "would not build" : "off");
            std::fflush(stdout);
            return false;
        }
        record([on](farlands::ui::launcher::V1Settings& s) { s.far_field = on; });
        std::printf("[v1] settings: far field %s\n", on ? "on" : "off");
        std::fflush(stdout);
        return true;
    }
    // V1's binding rows are armed by the HUD (it owns the next key, and the capture), so the
    // only one that reaches this table is Reset All.
    if (key == "reset_bindings") {
        if (knobs.actions == nullptr) return false;
        knobs.actions->reset_to_defaults();
        knobs.actions->save_file();
        std::printf("[v1] settings: bindings back to their defaults\n");
        std::fflush(stdout);
        return true;
    }
    // A row in the list with no knob behind it. Said once per change, so a table the menu
    // grew ahead of the driver is visible in a log rather than silent.
    std::printf("[v1] settings: %s = %.2f has no driver knob yet\n", key.c_str(), change.value);
    std::fflush(stdout);
    return false;
}

int32_t apply_menu_changes(Menu& menu, const MenuKnobs& knobs) {
    std::vector<Menu::Change> changes;
    menu.take_changes(changes);
    int32_t applied = 0;
    for (const Menu::Change& change : changes) {
        if (apply_menu_change(change, knobs)) ++applied;
    }
    return applied;
}

} // namespace detail
} // namespace vk1
