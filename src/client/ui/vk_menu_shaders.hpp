#ifndef FARLANDS_VK_MENU_SHADERS_HPP
#define FARLANDS_VK_MENU_SHADERS_HPP

// -----------------------------------------------------------------------------
// The Shaders page's rows in V1's settings file.
//
// The game keeps a shader's state in a `[shaders]` section of its own settings file
// (`settings_menu_save.cpp:90-112`) and restores it when the page is built. V1 had the page --
// its rows, its ranges and its own sub-pages -- and wrote none of them, so every run opened on
// the defaults. This pair is that half: the block for the save, and the restore for the load.
//
// The rows are the page's own, by key, so nothing here names a shader: a row added to
// `data/shaders.json` is saved and restored without a change in this file. The block's shape is
// `src/ui/shaders_page.hpp`'s (`format_cfg` / `parse_cfg`), which is engine-free and tested.
// -----------------------------------------------------------------------------

#include <string>
#include <string_view>

namespace vk1 {
namespace detail {

class Menu;

// The page's rows as the file's `[shaders]` block, in the page's own order. A run with no
// shaders page (a bad `data/shaders.json`) writes the header and no rows.
[[nodiscard]] std::string shader_cfg_block(const Menu& menu);

// Restores every row the block names, through `Menu::set_number`, which clamps to the row's own
// range. Returns how many rows were set; a key the page does not hold is counted apart and
// printed once, so a file a newer build wrote is visible rather than silent.
int32_t restore_shader_cfg(std::string_view text, Menu& menu);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_MENU_SHADERS_HPP
