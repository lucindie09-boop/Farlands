#ifndef FARLANDS_VK_APPLY_HPP
#define FARLANDS_VK_APPLY_HPP

// -----------------------------------------------------------------------------
// The apply-hook table: for every row of the game's settings table, the object that honours
// it or the plain statement that V1 cannot.
//
// A row a person can move whose value nothing reads is worse than a missing one, so the
// screen reports it: the table below names the rows V1 applies, and every row of the store
// that is not in it is printed as "not applied in V1" -- once, when the settings screen first
// opens, and again in `--settings-demo`'s output.
//
// The hooked rows are one file a page, so two people can edit two pages without meeting:
//
//   vk_apply_general.cpp    General:  distance, scale, fps_cap, fps_counter_interval
//   vk_apply_sky.cpp        Sky:      (waiting on godrays pass in Brief 28)
//   vk_apply_lighting.cpp   Lighting: day/night sky & horizon & cloud colours, cloud_layers, cloud_layer_spacing
//   vk_apply_render.cpp     Render:   fog_mode, textures_enabled
//   vk_apply_gui.cpp        Gui:      crosshair and block outline settings
//   vk_apply_advanced.cpp   Advanced Rendering: ground lights, AO, darkness, grade, smooth
//                           lighting, the four LOD tiers and the far field's three rows
//
// V1's own rows -- frustum_culling, noisy_blocks, far_field, look_sensitivity, quit and the
// bindings -- are not the game's table and stay in vk_menu_apply.cpp.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_menu_apply.hpp"

#include "ui/settings_schema.hpp"
#include "ui/v1_settings_table.hpp"

#include <cstddef>
#include <string_view>

namespace vk1 {
namespace detail {

// What a row's hook does with one value. False when this run cannot honour it after all
// (no streamed world, the far field refuses to build), which the caller reports as a
// refusal rather than as success.
using ApplyFn = bool (*)(const farlands::ui::Value& value, const MenuKnobs& knobs);

// One hooked row: the key the file stores it under and its function.
struct ApplyHook {
    std::string_view key;
    ApplyFn apply;
};

const ApplyHook* general_hooks(size_t& count);
const ApplyHook* sky_hooks(size_t& count);
const ApplyHook* lighting_hooks(size_t& count);
const ApplyHook* render_hooks(size_t& count);
const ApplyHook* gui_hooks(size_t& count);
const ApplyHook* advanced_hooks(size_t& count);
// The makers' three `[gui]` rows: two of them are V1's screens, the third is the game's.
const ApplyHook* maker_hooks(size_t& count);

// The row's hook from any page, or nullptr when V1 has none for it.
[[nodiscard]] const ApplyHook* find_hook(std::string_view key);

// Whether a key is a row of the game's table at all. False for V1's own rows
// (`frustum_culling`, the bindings), which this table does not speak for.
[[nodiscard]] bool is_table_row(std::string_view key);

// How many rows have a hook, all pages added up.
[[nodiscard]] size_t hooked_row_count();

// One `[v1] settings:` line per stored row with no hook, and a closing count. Called once,
// when the settings screen first opens: a table the screen grew ahead of the driver is then
// visible in the log rather than silent.
void print_not_applied(const farlands::ui::table_file::Store& store);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_APPLY_HPP
