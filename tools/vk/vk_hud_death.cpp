// The death screen and the Respawn button. Split from vk_hud.cpp with the HUD's own
// batching: the sheet, the line and the button are quads in the one UI batch, and the
// click that ends the screen is the same press-edge rule every other screen uses.
//
// The game's death screen is a dim red sheet, `You died!` and one Respawn button. V1 keeps
// those three things; the button is drawn from the same frame/label pair the menu uses, so
// it reads at every window size and its hit rectangle is the rectangle that was drawn.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_window.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::Rect;

// The button in HUD units: 120 by 18 at a scale of 1, centred, a little below the middle.
constexpr float kButtonWidth = 120.0f;
constexpr float kButtonHeight = 18.0f;
constexpr UiColour kSheetColour{90, 0, 0, 150};
constexpr UiColour kButtonColour{48, 48, 52, 235};
constexpr UiColour kButtonHoverColour{78, 78, 84, 235};

} // namespace

Rect Hud::respawn_button_rect() const {
    const float width = static_cast<float>(extent_.width);
    const float height = static_cast<float>(extent_.height);
    if (width <= 0.0f || height <= 0.0f) {
        return Rect{};
    }
    const float w = kButtonWidth * scale_;
    const float h = kButtonHeight * scale_;
    return Rect{(width - w) * 0.5f, height * 0.55f, w, h};
}

void Hud::handle_death_input(Window* window) {
    if (window == nullptr) {
        return;
    }
    // Enter is the game's own button press; a left click on the drawn button is the pointer
    // equivalent, on the press edge so a held button is one request.
    const bool enter = window->key_down(Key::kEnter);
    if (enter && !death_enter_down_) {
        respawn_requested_ = true;
    }
    death_enter_down_ = enter;

    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    if (win_w == 0 || win_h == 0 || extent_.width == 0 || extent_.height == 0) {
        return;
    }
    double mouse_x = 0.0;
    double mouse_y = 0.0;
    window->cursor_pos(mouse_x, mouse_y);
    // Window pixels to framebuffer pixels: the same conversion every screen's hit test uses.
    const float px = static_cast<float>(mouse_x) * static_cast<float>(extent_.width)
                   / static_cast<float>(win_w);
    const float py = static_cast<float>(mouse_y) * static_cast<float>(extent_.height)
                   / static_cast<float>(win_h);
    death_hover_ = respawn_button_rect().contains(px, py);

    const bool down = window->mouse_down(MouseButton::kLeft);
    if (down && !death_mouse_down_ && death_hover_) {
        respawn_requested_ = true;
    }
    death_mouse_down_ = down;
}

bool Hud::take_respawn_requested() {
    const bool requested = respawn_requested_;
    respawn_requested_ = false;
    return requested;
}

void Hud::draw_death_screen(VkExtent2D extent) {
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    if (width <= 0.0f || height <= 0.0f) {
        return;
    }
    ui_.add_rect(0.0f, 0.0f, width, height, kSheetColour);

    const float title_scale = scale_ * 2.0f;
    const std::string title = "You died!";
    const float title_width = static_cast<float>(text_width(ui_.font(), title.c_str())) * title_scale;
    ui_.add_text((width - title_width) * 0.5f, height * 0.4f, title, UiColour{}, title_scale);

    const Rect button = respawn_button_rect();
    ui_.add_rect(button.x, button.y, button.w, button.h,
                 death_hover_ ? kButtonHoverColour : kButtonColour);
    const float edge = scale_ * 0.5f;
    ui_.add_rect(button.x, button.y, button.w, edge, hud_detail::kFrameColour);
    ui_.add_rect(button.x, button.y + button.h - edge, button.w, edge, hud_detail::kFrameColour);
    ui_.add_rect(button.x, button.y, edge, button.h, hud_detail::kFrameColour);
    ui_.add_rect(button.x + button.w - edge, button.y, edge, button.h, hud_detail::kFrameColour);

    const float text_scale = scale_ * 0.65f;
    const std::string label = "Respawn";
    const float label_width = static_cast<float>(text_width(ui_.font(), label.c_str())) * text_scale;
    ui_.add_text(button.x + (button.w - label_width) * 0.5f,
                 button.y + (button.h - static_cast<float>(ui_.font().line_height) * text_scale) * 0.5f,
                 label, hud_detail::kNameColour, text_scale);
}

} // namespace detail
} // namespace vk1
