// The title's right-hand rail. See `vk_launcher.hpp` for the contract and
// `src/ui/launcher_cards.hpp` for the placement.
//
// The three cards are the game's own artwork, drawn at the grid the interface uses (240 units
// wide, so 480 px at 2x), with only the words the art cannot know on top: the profile's name,
// the friends card's empty list, and the changelog's version and entries. Every number inside
// a card is the game's, in card units, scaled by the card's own width. V1 has no player name,
// no service and no friends, so the profile says who is playing and the friends card says what
// is true.

#include "tools/vk/vk_launcher.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_ui_atlas.hpp"
#include "tools/vk/vk_ui_font.hpp"
#include "tools/vk/vk_widgets.hpp"

#include <algorithm>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::launcher::CardLayout;
using farlands::ui::Changelog;

// The game's card text, in units: a heading at 9 and a body line at 7
// (`title_screen_internal.hpp`, kLogHeadingUnits and the friends/profile sizes).
constexpr float kHeadingUnits = 9.0f;
constexpr float kBodyUnits = 7.0f;

constexpr UiColour kText{240, 242, 247, 255};
constexpr UiColour kDim{189, 196, 209, 255};

// The card's words, from the game's own title screen (title_screen_internal.hpp).
constexpr const char* kProfileName = "PLAYER";
constexpr const char* kProfileState = "Offline";
constexpr const char* kFriendsTitle = "FRIENDS";
constexpr const char* kFriendsStatus = "Not connected";
constexpr const char* kFriendsEmpty = "NO FRIENDS YET";
constexpr const char* kFriendsReason = "MULTIPLAYER IS NOT IN THIS BUILD";
constexpr const char* kLogTitle = "WHAT'S NEW";

void sprite_card(UiRenderer& ui, const GuiSprite& sprite, const farlands::ui::Rect& rect) {
    ui.add_gui(rect.x, rect.y, rect.w, rect.h, sprite.u0, sprite.v0, sprite.u1, sprite.v1,
               UiColour{});
}

// A string right-aligned against `right`, a card's own units.
void right_aligned(UiRenderer& ui, float right, float y, const std::string& text,
                   UiColour colour, float scale) {
    const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * scale;
    ui.add_text(right - width, y, text, colour, scale);
}

void centred(UiRenderer& ui, const farlands::ui::Rect& rect, float y, const std::string& text,
             UiColour colour, float scale) {
    const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * scale;
    ui.add_text(rect.x + (rect.w - width) * 0.5f, y, text, colour, scale);
}

void draw_profile(UiRenderer& ui, const farlands::ui::Rect& rect) {
    const float k = rect.w / farlands::ui::launcher::kCardWidth;
    sprite_card(ui, card_sprite(0), rect);
    ui.add_text(rect.x + 44.0f * k, rect.y + 16.0f * k, kProfileName, kText,
                k * hud_detail::font_scale(kHeadingUnits));
    ui.add_text(rect.x + 55.0f * k, rect.y + 32.0f * k, kProfileState, kDim,
                k * hud_detail::font_scale(kBodyUnits));
}

void draw_friends(UiRenderer& ui, const farlands::ui::Rect& rect) {
    const float k = rect.w / farlands::ui::launcher::kCardWidth;
    sprite_card(ui, card_sprite(1), rect);
    ui.add_text(rect.x + 28.0f * k, rect.y + 16.0f * k, kFriendsTitle, kText,
                k * hud_detail::font_scale(kHeadingUnits));
    right_aligned(ui, rect.x + 219.0f * k, rect.y + 18.0f * k, kFriendsStatus, kDim,
                  k * hud_detail::font_scale(kBodyUnits));
    centred(ui, rect, rect.y + 64.0f * k, kFriendsEmpty, kText,
            k * hud_detail::font_scale(kBodyUnits));
    centred(ui, rect, rect.y + 76.0f * k, kFriendsReason, kDim,
            k * hud_detail::font_scale(kBodyUnits));
}

void draw_log(UiRenderer& ui, const farlands::ui::Rect& rect, const Changelog& changelog) {
    const float k = rect.w / farlands::ui::launcher::kCardWidth;
    sprite_card(ui, card_sprite(2), rect);
    const float heading = k * hud_detail::font_scale(kHeadingUnits);
    const float body = k * hud_detail::font_scale(kBodyUnits);
    ui.add_text(rect.x + 28.0f * k, rect.y + 14.0f * k, kLogTitle, kText, heading);
    if (!changelog.version.empty()) {
        right_aligned(ui, rect.x + 227.0f * k, rect.y + 16.0f * k, "v" + changelog.version,
                      kDim, body);
    }
    // The body: one bullet and one line a pitch, and the last line that would run into the
    // frame stops -- the card's height is the art's.
    const int32_t capacity =
        farlands::ui::launcher::changelog_lines_that_fit(rect.h / k);
    const int32_t count =
        std::min(static_cast<int32_t>(changelog.entries.size()), capacity);
    const float first = farlands::ui::launcher::kLogFirstBaseline * k;
    const float pitch = farlands::ui::launcher::kLogLineH * k;
    for (int32_t i = 0; i < count; ++i) {
        const float y = rect.y + first + static_cast<float>(i) * pitch;
        ui.add_rect(rect.x + farlands::ui::launcher::kLogBulletX * k, y + 2.0f * k, 2.0f * k,
                    2.0f * k, kDim);
        ui.add_text(rect.x + farlands::ui::launcher::kLogTextX * k, y, changelog.entries[i],
                    kText, body);
    }
}

} // namespace

void draw_title_cards(UiRenderer& ui, const CardLayout& cards, const Changelog& changelog) {
    if (!cards.visible) {
        return;
    }
    draw_profile(ui, cards.profile);
    draw_friends(ui, cards.friends);
    draw_log(ui, cards.log, changelog);
}

void draw_title_status(UiRenderer& ui, const farlands::ui::Rect& footer, float scale,
                       bool world_ready, farlands::ui::BootPhase phase) {
    if (world_ready) {
        return;
    }
    const std::string line = std::string(farlands::ui::boot_phase_label(phase)) + " " +
                             std::to_string(farlands::ui::boot_phase_index(phase)) + "/5";
    draw_line(ui, footer.x, footer.y + footer.h + 2.0f * scale, line,
              UiColour{189, 196, 209, 255},
              scale * hud_detail::font_scale(hud_detail::kFooterFontUnits));
}

} // namespace detail
} // namespace vk1
