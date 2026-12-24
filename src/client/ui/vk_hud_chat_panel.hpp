#ifndef FARLANDS_VK_HUD_CHAT_PANEL_HPP
#define FARLANDS_VK_HUD_CHAT_PANEL_HPP

// -----------------------------------------------------------------------------
// The chat panel's drawing half: the log, its four voices, the input line and
// the clickable spans a press can land on. The box itself (`ChatBox`) stays the
// HUD's member -- the driver and the chat commands reach it through
// `Hud::chat()` -- so this class owns only what is drawn and hit-tested:
// `chat_links_`, the rects `draw_chat` records for `chat_pointer` to read.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_hud_internal.hpp"

#include <cstdint>

namespace vk1 {

class Window;

namespace detail {

class Hud;

class HudChatPanel {
public:
    explicit HudChatPanel(Hud* hud) : hud_(hud) {}

    void draw_chat(VkExtent2D extent);
    // `chat_draw.cpp::_gui_input`: a left press on a span `draw_chat` recorded. Copies are
    // tried before spots, each newest first, as the game orders its two lists. The button's
    // edge is tracked here, so a held click does not fire every frame.
    void chat_pointer(float px, float py, bool left_down);
    // A box with a few lines and a half-typed command in it, so a shot can show the log,
    // the four colours and the input line: a shot cannot press T.
    void chat_demo();

private:
    // The HUD this panel borrows its batch, scale and clock from.
    Hud* hud_;
    // The chat's clickable spans and the left button's edge: `hud_detail::HudChatLinks`.
    hud_detail::HudChatLinks chat_links_{};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_CHAT_PANEL_HPP
