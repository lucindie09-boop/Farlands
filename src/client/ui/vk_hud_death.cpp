// The death screen and the Respawn button. Split from vk_hud.cpp with the HUD's own
// batching: the sheet, the line and the button are quads in the one UI batch, and the
// click that ends the screen is the same press-edge rule every other screen uses.
//
// The game's death screen is a dim red sheet, `You died!` and one Respawn button. V1 keeps
// those three things; the button is drawn from the same frame/label pair the menu uses, so
// it reads at every window size and its hit rectangle is the rectangle that was drawn.

#include "src/client/ui/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_widgets.hpp"
#include "src/client/platform/vk_window.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::Rect;

// `death_screen.cpp`, in GUI units: a 24-unit caption, 12 units of space and a 200 x 20
// button, stacked in the middle of the screen over dark red at 55%.
constexpr float kTitleUnits = 24.0f;
constexpr float kSeparationUnits = 12.0f;
constexpr float kButtonWidth = 200.0f;
constexpr float kButtonHeight = 20.0f;
// The caption's line height: the atlas's line over its em, at the caption's size.
constexpr float kTitleLineUnits = kTitleUnits * 36.0f / hud_detail::kFontEmPixels;
constexpr UiColour kSheetColour{115, 0, 0, 140};

} // namespace

Rect HudEffects::respawn_button_rect() const {
    const float width = static_cast<float>(hud_->extent_.width);
    const float height = static_cast<float>(hud_->extent_.height);
    if (width <= 0.0f || height <= 0.0f) {
        return Rect{};
    }
    const float w = kButtonWidth * hud_->scale_;
    const float h = kButtonHeight * hud_->scale_;
    const float above = (kTitleLineUnits + kSeparationUnits) * hud_->scale_;
    return Rect{std::floor((width - w) * 0.5f), std::floor((height - above - h) * 0.5f + above),
                w, h};
}

void HudEffects::handle_death_input(Window* window) {
    if (window == nullptr) {
        return;
    }
    // Enter is the game's own button press; a left click on the drawn button is the pointer
    // equivalent, on the press edge so a held button is one request.
    const bool enter = window->key_down(Key::kEnter);
    if (enter && !hud_->requests_.death_enter_down) {
        hud_->requests_.respawn = true;
    }
    hud_->requests_.death_enter_down = enter;

    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    if (win_w == 0 || win_h == 0 || hud_->extent_.width == 0 || hud_->extent_.height == 0) {
        return;
    }
    double mouse_x = 0.0;
    double mouse_y = 0.0;
    window->cursor_pos(mouse_x, mouse_y);
    // Window pixels to framebuffer pixels: the same conversion every screen's hit test uses.
    const float px = static_cast<float>(mouse_x) * static_cast<float>(hud_->extent_.width)
                   / static_cast<float>(win_w);
    const float py = static_cast<float>(mouse_y) * static_cast<float>(hud_->extent_.height)
                   / static_cast<float>(win_h);
    hud_->requests_.death_hover = respawn_button_rect().contains(px, py);

    const bool down = window->mouse_down(MouseButton::kLeft);
    if (down && !hud_->requests_.death_mouse_down && hud_->requests_.death_hover) {
        hud_->requests_.respawn = true;
    }
    hud_->requests_.death_mouse_down = down;
}

bool HudEffects::take_respawn_requested() {
    const bool requested = hud_->requests_.respawn;
    hud_->requests_.respawn = false;
    return requested;
}

void HudEffects::draw_death_screen(VkExtent2D extent) {
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    if (width <= 0.0f || height <= 0.0f) {
        return;
    }
    hud_->ui_.add_rect(0.0f, 0.0f, width, height, kSheetColour);

    const Rect button = respawn_button_rect();
    const float title_scale = hud_->scale_ * hud_detail::font_scale(kTitleUnits);
    const std::string title = "You died!";
    const float title_width =
        static_cast<float>(text_width(hud_->ui_.font(), title.c_str())) * title_scale;
    const float title_x = std::floor((width - title_width) * 0.5f);
    const float title_y = button.y - (kTitleLineUnits + kSeparationUnits) * hud_->scale_;
    hud_->ui_.add_text(title_x + hud_->scale_, title_y + hud_->scale_, title, UiColour{0, 0, 0, 153}, title_scale);
    hud_->ui_.add_text(title_x, title_y, title, UiColour{}, title_scale);

    draw_button_plate(hud_->ui_, button, hud_->requests_.death_hover, false);
    const float text_scale = hud_->scale_ * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const std::string label = "Respawn";
    const float label_width =
        static_cast<float>(text_width(hud_->ui_.font(), label.c_str())) * text_scale;
    hud_->ui_.add_text(button.x + (button.w - label_width) * 0.5f,
                 button.y + (button.h - static_cast<float>(hud_->ui_.font().line_height) * text_scale) *
                                0.5f,
                 label, UiColour{}, text_scale);
}

} // namespace detail
} // namespace vk1
