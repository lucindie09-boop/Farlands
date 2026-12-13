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

#include "ui/sheen_math.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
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

// The game's own numbers for the cards' sheen (`title_screen_internal.hpp`): a strength of
// 0.21 because a card's face has text on it, and a phase a card so the three bands never
// travel together. The band is ring-only: it catches on a card's frame, not its inside.
constexpr float kSheenCardStrength = 0.21f;
constexpr float kSheenPhase[3] = {0.31f, 0.57f, 0.83f};
constexpr int32_t kSheenSlices = 12;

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

namespace sheen = farlands::ui::sheen;

// The run's clock for the band, in seconds. V1's title reads the wall clock here rather than a
// frame clock because `Launcher::advance` is the only place a delta reaches the screen and it
// lives in `vk_launcher_scrim.cpp`. The band's speed is the game's own, so a run shows it
// travelling either way.
float sheen_seconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
}

// One card's phase, as the seconds a band is shifted by: the game passes a phase in periods,
// and a period is `kPeriod / kTravel` seconds of travel.
float phase_seconds(float phase) {
    return phase * sheen::kPeriod / sheen::kTravel;
}

// A strip of the card's frame, sliced along its long axis: the band's weight at the middle of
// each slice, the band's own tone as the colour and its strength as the alpha.
void sheen_strip(UiRenderer& ui, const farlands::ui::Rect& card, float x, float y, float w,
                 float h, bool horizontal, float seconds, float unit) {
    if (w <= 0.0f || h <= 0.0f || !(unit > 0.0f)) return;
    const float span = horizontal ? w : h;
    const float slice = span / static_cast<float>(kSheenSlices);
    if (!(slice > 0.0f)) return;
    for (int32_t i = 0; i < kSheenSlices; ++i) {
        const float centre = (static_cast<float>(i) + 0.5f) * slice;
        const float cx = horizontal ? x + centre : x + w * 0.5f;
        const float cy = horizontal ? y + h * 0.5f : y + centre;
        const float weight = sheen::band_at(cx - card.x, cy - card.y, card.w, seconds, unit,
                                            sheen::kWarp * unit);
        if (weight <= 0.001f) continue;
        float rgb[3] = {};
        sheen::band_tone(weight, rgb);
        const auto byte = [](float value) {
            const float v = value * 255.0f;
            return static_cast<uint8_t>(v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v));
        };
        const auto alpha = static_cast<uint8_t>(
            std::min(255.0f, weight * kSheenCardStrength * 255.0f));
        if (alpha == 0) continue;
        ui.add_rect(horizontal ? x + static_cast<float>(i) * slice : x, horizontal ? y : y + static_cast<float>(i) * slice,
                    horizontal ? slice : w, horizontal ? h : slice,
                    UiColour{byte(rgb[0]), byte(rgb[1]), byte(rgb[2]), alpha});
    }
}

// The ring around one card: four strips inside the frame, `ring` pixels wide, which is the
// game's `2 * round(scale)` measured from the card's own edge.
void sheen_ring(UiRenderer& ui, const farlands::ui::Rect& card, float seconds, float unit) {
    const float ring = 2.0f * std::max(1.0f, std::round(unit));
    if (card.w <= 0.0f || card.h <= 0.0f) return;
    sheen_strip(ui, card, card.x, card.y, card.w, ring, true, seconds, unit);
    sheen_strip(ui, card, card.x, card.y + card.h - ring, card.w, ring, true, seconds, unit);
    sheen_strip(ui, card, card.x, card.y + ring, ring, card.h - 2.0f * ring, false, seconds, unit);
    sheen_strip(ui, card, card.x + card.w - ring, card.y + ring, ring,
                card.h - 2.0f * ring, false, seconds, unit);
}

void print_sheen_once() {
    static bool printed = false;
    if (printed) return;
    printed = true;
    std::printf("[v1] sheen: 3 cards, strength %.2f, phase %.2f %.2f %.2f\n",
                static_cast<double>(kSheenCardStrength), static_cast<double>(kSheenPhase[0]),
                static_cast<double>(kSheenPhase[1]), static_cast<double>(kSheenPhase[2]));
    std::fflush(stdout);
}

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

void draw_profile(UiRenderer& ui, const farlands::ui::Rect& rect, float seconds, float unit) {
    const float k = rect.w / farlands::ui::launcher::kCardWidth;
    sprite_card(ui, card_sprite(0), rect);
    sheen_ring(ui, rect, seconds, unit);
    ui.add_text(rect.x + 44.0f * k, rect.y + 16.0f * k, kProfileName, kText,
                k * hud_detail::font_scale(kHeadingUnits));
    ui.add_text(rect.x + 55.0f * k, rect.y + 32.0f * k, kProfileState, kDim,
                k * hud_detail::font_scale(kBodyUnits));
}

void draw_friends(UiRenderer& ui, const farlands::ui::Rect& rect, float seconds, float unit) {
    const float k = rect.w / farlands::ui::launcher::kCardWidth;
    sprite_card(ui, card_sprite(1), rect);
    sheen_ring(ui, rect, seconds, unit);
    ui.add_text(rect.x + 28.0f * k, rect.y + 16.0f * k, kFriendsTitle, kText,
                k * hud_detail::font_scale(kHeadingUnits));
    right_aligned(ui, rect.x + 219.0f * k, rect.y + 18.0f * k, kFriendsStatus, kDim,
                  k * hud_detail::font_scale(kBodyUnits));
    centred(ui, rect, rect.y + 64.0f * k, kFriendsEmpty, kText,
            k * hud_detail::font_scale(kBodyUnits));
    centred(ui, rect, rect.y + 76.0f * k, kFriendsReason, kDim,
            k * hud_detail::font_scale(kBodyUnits));
}

void draw_log(UiRenderer& ui, const farlands::ui::Rect& rect, const Changelog& changelog,
              float seconds, float unit) {
    const float k = rect.w / farlands::ui::launcher::kCardWidth;
    sprite_card(ui, card_sprite(2), rect);
    sheen_ring(ui, rect, seconds, unit);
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

void draw_title_cards(UiRenderer& ui, const CardLayout& cards, const Changelog& changelog,
                      float unit) {
    if (!cards.visible) {
        return;
    }
    // One clock for the three bands, each one shifted by its card's own phase.
    const float seconds = sheen_seconds();
    print_sheen_once();
    draw_profile(ui, cards.profile, seconds + phase_seconds(kSheenPhase[0]), unit);
    draw_friends(ui, cards.friends, seconds + phase_seconds(kSheenPhase[1]), unit);
    draw_log(ui, cards.log, changelog, seconds + phase_seconds(kSheenPhase[2]), unit);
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
