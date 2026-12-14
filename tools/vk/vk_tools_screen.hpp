#ifndef FARLANDS_VK_TOOLS_SCREEN_HPP
#define FARLANDS_VK_TOOLS_SCREEN_HPP

// -----------------------------------------------------------------------------
// The Tools page, as a screen: the game's four rows, each opening the maker it names.
//
// The game's page is `SettingsMenu::build_tools_page` (`settings_menu_pages.cpp`): Block Maker,
// Skin Maker, Liquid Lab, and Spawn a Goblin, in that order, each a button. The rows are data in
// `src/ui/tools_page.hpp`, and until now V1 drew none of them: the pause column's Tools entry
// opened the block gallery straight away and the other two makers had no way in.
//
// This is the page. The pause column opens it, a press opens the screen the row names, and a
// maker that closes comes back here rather than to the world -- which is what the game's own
// Back does. The spawn row is the one V1 cannot finish here: the world owns the crowd, so the
// HUD prints what the press asked for and leaves it.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_ui.hpp"

#include "ui/widgets.hpp"

#include <cstdint>

namespace vk1 {
class Window;
}

namespace vk1 {
namespace detail {

class ToolsScreen {
public:
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }
    // The pointer, once a frame while open, in framebuffer pixels. The left button's press edge
    // opens the row under it; nothing is held, so a drag does nothing.
    void pointer(Window& window, float px, float py);
    // One frame: the plate, the four rows, and the hint line.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);

private:
    void layout(VkExtent2D extent, float scale);

    bool open_ = false;
    bool left_down_ = false;
    int32_t hover_ = -1;
    farlands::ui::Rect panel_{};
    farlands::ui::Rect rows_[4] = {};
    float hint_y_ = 0.0f;
};

// The process's one page: the pause column's Tools entry opens it, and a maker it opened comes
// back to it.
ToolsScreen& tools_screen();

// The HUD's own call: nothing while the page is closed.
void draw_tools_screen(UiRenderer& ui, VkExtent2D extent, float scale);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_TOOLS_SCREEN_HPP
