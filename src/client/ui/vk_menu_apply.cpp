// The settings screen's rows, applied to the objects that honour them. See
// vk_menu_apply.hpp for the table.

#include "src/client/ui/vk_menu_apply.hpp"

#include "core/look.hpp"
#include "core/platform.hpp"
#include "src/client/platform/vk_apply.hpp"
#include "src/client/platform/vk_apply_shaders.hpp"
#include "src/client/ui/vk_menu_shaders.hpp"
#include "src/client/player/vk_actions.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/render/vk_stream.hpp"
#include "src/client/platform/vk_window.hpp"
#include "ui/v1_settings_file.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// A menu change as the table's own value: the number is the slider's, the flag is a toggle's
// reading of the same number, and the choice is the nearest option. A hook reads the field
// its row's kind uses.
farlands::ui::Value change_value(const Menu::Change& change) {
    farlands::ui::Value value = farlands::ui::Value::of_number(change.value);
    value.flag = change.value != 0.0;
    value.choice = static_cast<int32_t>(change.value + (change.value < 0.0 ? -0.5 : 0.5));
    // A colour row's change carries all four channels; the numeric fields above are only
    // what the other kinds read.
    if (change.has_colour) value.colour = change.colour;
    return value;
}

// The row a change names, and the address the file stores it under. The pointer is into the
// table's own `constexpr` arrays, so it outlives the call.
const farlands::ui::Row* row_for_key(std::string_view key, std::string& path) {
    const farlands::ui::Row* found = nullptr;
    farlands::ui::table_file::for_each_row(
        [&key, &path, &found](const farlands::ui::Row& row, const std::string& where) {
            if (row.key != key) return;
            found = &row;
            path = where;
        });
    return found;
}

} // namespace

// The rows a previous run saved, applied once, before the menu is touched: a stored render
// distance is then the distance the run starts with, not the one until the screen opens.
void apply_saved_table(const farlands::ui::table_file::Store& table, const MenuKnobs& knobs) {
    size_t applied = 0;
    size_t saved = 0;
    farlands::ui::table_file::for_each_row(
        [&](const farlands::ui::Row& row, const std::string& path) {
            const farlands::ui::table_file::Entry* entry = table.find(path);
            // Only what the file carried: a default applied here would undo the run's own
            // flag (`--chunks 6`) on the first frame.
            if (entry == nullptr || !entry->stored) return;
            ++saved;
            const ApplyHook* hook = find_hook(row.key);
            if (hook == nullptr) return;
            farlands::ui::Value value;
            if (!farlands::ui::table_file::parse_value(row, entry->text, value)) return;
            if (hook->apply(value, knobs)) ++applied;
        });
    std::printf("[v1] settings: %d of %d saved rows applied at startup\n",
                static_cast<int>(applied), static_cast<int>(saved));
    std::fflush(stdout);
}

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
    if (key == "hiz_occlusion") {
        if (knobs.device == nullptr) return false;
        // The Hi-Z pass's own switch: the pyramid and the verdict consult are both
        // gated on it, so the row takes effect on the next frame.
        knobs.device->set_hiz_occlusion(on);
        record([on](farlands::ui::launcher::V1Settings& s) { s.hiz_occlusion = on; });
        std::printf("[v1] settings: hi-z occlusion %s\n", on ? "on" : "off");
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
    // A row of the game's own table: the apply-hook table knows which of them V1 honours, and
    // which it cannot yet (vk_apply.hpp, one file a page).
    if (const ApplyHook* hook = find_hook(key); hook != nullptr) {
        const farlands::ui::Value value = change_value(change);
        const bool applied = hook->apply(value, knobs);
        if (applied) {
            // The row is the file's now: its text, written by the row's own formatter, so a
            // value the menu snapped is the value the next run reads.
            std::string path;
            if (knobs.table != nullptr) {
                if (const farlands::ui::Row* row = row_for_key(key, path); row != nullptr) {
                    knobs.table->set(path, farlands::ui::table_file::format_value(*row, value));
                }
            }
            if (knobs.v1_settings_dirty != nullptr) *knobs.v1_settings_dirty = true;
        }
        return applied;
    }
    // A binding row is armed by the HUD (it owns the next key, and the capture), so the only one
    // that reaches this table is Reset All -- the game's own key for it, and V1's older one.
    if (key == "reset_all" || key == "reset_bindings") {
        if (knobs.actions == nullptr) return false;
        knobs.actions->reset_to_defaults();
        knobs.actions->save_file();
        std::printf("[v1] settings: bindings back to their defaults\n");
        std::fflush(stdout);
        return true;
    }
    // A row of the table with no hook at all. Said once per change, so a table the menu grew
    // ahead of the driver is visible in a log rather than silent -- and said in the screen
    // too, by `print_not_applied` when the page first opens.
    std::printf("[v1] settings: %s = %.2f is not applied in V1\n", key.c_str(), change.value);
    std::fflush(stdout);
    return false;
}

int32_t apply_menu_changes(Menu& menu, const MenuKnobs& knobs) {
    // The file's rows first, once: what a previous run saved is what this run starts with.
    if (knobs.table != nullptr && knobs.table_applied != nullptr && !*knobs.table_applied) {
        *knobs.table_applied = true;
        apply_saved_table(*knobs.table, knobs);
        // The Shaders page's rows are not in the table's flat store: they ride in the `[shaders]`
        // block of the same file, which is the game's own shape for them.
        std::string text;
        if (farlands::active_platform().read_text(farlands::ui::launcher::kV1SettingsPath, text)) {
            restore_shader_cfg(text, menu);
        }
        // Restoring only puts the numbers in the page; this hands them to the things that
        // honour them, so a saved switch is on before the first frame.
        apply_shader_state(menu, knobs);
    }
    std::vector<Menu::Change> changes;
    menu.take_changes(changes);
    int32_t applied = 0;
    for (const Menu::Change& change : changes) {
        // A Shaders page row has no apply hook: its state is the page's, saved in the stack's own
        // `[shaders]` block (`vk_menu_shaders.cpp`). Marking the file dirty is what writes it,
        // and the next run restores it from that block. The change's own page decides it: the CRT
        // shader's `contrast` and `saturation` share their keys with the game's Image rows, and a
        // key alone would send the world's row to the shader stack and the shader's to the world.
        // A switch row has no other home, so a key that is not the table's still counts as the
        // stack's.
        if (change.shader ||
            (!is_table_row(change.key) && menu.is_shader_row(change.key.c_str()))) {
            // Applied first, then saved: a run shows the effect now, and the file keeps it for
            // the next one.
            const bool honoured = apply_shader_row(menu, change.key, true, change.value, knobs);
            if (knobs.v1_settings_dirty != nullptr) *knobs.v1_settings_dirty = true;
            std::printf("[v1] settings: %s = %.2f %s the shader stack\n", change.key.c_str(),
                        change.value, honoured ? "applied by" : "saved for");
            std::fflush(stdout);
            ++applied;
            continue;
        }
        if (apply_menu_change(change, knobs)) ++applied;
    }
    return applied;
}

} // namespace detail
} // namespace vk1
