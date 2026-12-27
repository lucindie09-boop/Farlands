#ifndef FARLANDS_VK_TOOLS_SCREEN_HPP
#define FARLANDS_VK_TOOLS_SCREEN_HPP

// -----------------------------------------------------------------------------
// The Tools page, as a screen: the game's five rows and its Back and Done.
//
// The game's page is `SettingsMenu::build_tools_page` (`settings_menu_pages.cpp`): Skin Maker,
// Block Maker, Liquid Texture Lab, Spawn Goblin, Spawn Zombie, in that order -- five 200-unit
// buttons, one column, with the page's own Back and Done under them. The rows are data in
// `src/ui/tools_page.hpp`, and V1 draws them through the same plate and text every other screen
// uses.
//
// The pause column opens this page, a press opens the screen the row names, and a maker that
// closes comes back here rather than to the world -- which is what the game's own Back does. A
// spawn row asks the spawn path the driver hands the page -- the same call the chat's `/summon`
// runs -- so the body it places is the game's own.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_ui.hpp"

#include "ui/tools_page.hpp"
#include "ui/widgets.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace vk1 {
class Window;
}

namespace vk1 {
namespace detail {

class ToolsScreen {
public:
    // The two footer buttons, by the name the game's page gives them.
    enum class Footer : std::uint8_t { kNone, kBack, kDone };

    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }
    // The pointer, once a frame while open, in framebuffer pixels. The left button's press edge
    // opens the row under it or names the footer button under it; nothing is held, so a drag
    // does nothing.
    void pointer(Window& window, float px, float py);
    // One frame: the dim and vignette, the section plate, the title, the five rows and the two
    // footer buttons -- the game's chromeless `build_scrolling_page`, not a panel.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);
    // The footer button the last press named, once: the HUD owns where Back and Done go, so the
    // page only says which one was asked for.
    [[nodiscard]] Footer take_footer();
    // The world's spawn path, handed over by the driver: the page does not own the crowd, so a
    // spawn row asks this and prints the sentence it returns. Empty until the driver sets it.
    void set_summon(std::function<std::string(const std::string&, int32_t)> summon) {
        summon_ = std::move(summon);
    }

private:
    void layout(VkExtent2D extent, float scale);

    bool open_ = false;
    bool left_down_ = false;
    int32_t hover_ = -1;
    int32_t hover_footer_ = -1;
    Footer pending_footer_ = Footer::kNone;
    // What a spawn row calls: the chat's `/summon`, in one place, so a press and a command put
    // the same body at the same feet.
    std::function<std::string(const std::string&, int32_t)> summon_;
    // The content box (the plate's clip), the button column's own rect (the plate's section)
    // and the footer band, all in pixels, filled by `layout`.
    farlands::ui::Rect box_{};
    farlands::ui::Rect section_{};
    farlands::ui::Rect
        rows_[farlands::ui::tools_page::kEntryCount] = {};
    farlands::ui::Rect footer_[2] = {};
};

// The process's one page: the pause column's Tools entry opens it, and a maker it opened comes
// back to it.
ToolsScreen& tools_screen();

// The HUD's own call: nothing while the page is closed.
void draw_tools_screen(UiRenderer& ui, VkExtent2D extent, float scale);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_TOOLS_SCREEN_HPP
