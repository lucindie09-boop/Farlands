#ifndef FARLANDS_VK_MAKER_ROWS_HPP
#define FARLANDS_VK_MAKER_ROWS_HPP

// -----------------------------------------------------------------------------
// The makers' own rows, as the settings file carries them.
//
// `src/ui/v1_settings_table.hpp`'s `kMakerRows` names the three `[gui]` keys the game saves with
// the settings table and no page holds: the Skin Maker's dark mode and noise, and the block
// maker's noise. V1 draws those two screens, so it has to write them, or the next run opens on
// off and on 25 whatever the last one chose.
//
// The screen is the state's home (the makers are process-wide singletons), so this file is the
// bridge: the screens say when a row moved, the save asks for the current values, and the apply
// hooks (`vk_apply_maker.cpp`) put a stored value back into the screen.
// -----------------------------------------------------------------------------

#include "ui/v1_settings_table.hpp"

namespace vk1 {
namespace detail {

// A maker's stored row moved: the file has to be written after this frame.
void maker_row_changed();

// Whether a maker moved a row since the last ask, and clears it. The run's own save asks once a
// frame next to the menu's dirty flag, because the makers change values the menu never sees.
[[nodiscard]] bool take_maker_row_change();

// The two rows V1 has a control for, written into `store` from the live screens: `gui/skin_dark_mode`
// and `gui/block_noise`. A row the run never touched is left alone, so a value only the game's own
// page can set (`gui/skin_noise`) survives a V1 save instead of being reset to the default.
void collect_maker_rows(farlands::ui::table_file::Store& store);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_MAKER_ROWS_HPP
