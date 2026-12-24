// The title's right-hand rail. See `vk_launcher.hpp` for the contract and
// `src/ui/launcher_cards.hpp` for the placement.
//
// The three cards are the game's own artwork, drawn at the grid the interface uses (240 units
// wide, so 480 px at 2x), with only the words the art cannot know on top: the profile's face,
// name, state and three flat rows; the friends card's heading, state, search field, tabs, Add
// Friend and centred empty list; and the changelog's heading, version and entries. Every
// number inside a card is the game's, in card units, scaled by the card's own width. The game's
// `draw_string` y is a baseline and this batch's `add_text` takes a line's top, so every string
// goes through `card_text`, which subtracts the atlas's ascent at the draw scale.

#include "src/client/ui/vk_launcher.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_ui_atlas.hpp"
#include "src/client/ui/vk_ui_font.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "ui/launcher_cards.hpp"
#include "ui/sheen_math.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::launcher::CardControl;
using farlands::ui::launcher::CardLayout;
using farlands::ui::Changelog;
namespace lc = farlands::ui::launcher;

// The game's card text colours (`title_screen_internal.hpp`): the profile card's bright and
// dim, and the log card's own pair, which is a touch cooler.
constexpr UiColour kProfileText{240, 242, 247, 255};
constexpr UiColour kProfileDim{189, 196, 209, 255};
constexpr UiColour kLogText{232, 237, 245, 255};
constexpr UiColour kLogDim{204, 212, 222, 255};

// The friends card's fallback when a caller passes no query: the field is empty, so the
// card shows its placeholder and the no-friends-yet lines.
const std::string kEmptyQuery;

// The game's own numbers for the cards' sheen (`title_screen_internal.hpp`): a strength of
// 0.21 because a card's face has text on it, and a phase a card so the three bands never
// travel together. The band is ring-only: it catches on a card's frame, not its inside.
constexpr float kSheenCardStrength = 0.21f;
constexpr float kSheenPhase[3] = {0.31f, 0.57f, 0.83f};
constexpr int32_t kSheenSlices = 12;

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

// ---- text placement ----------------------------------------------------------
//
// `card_text` is the one place a card string is placed: `x` and `baseline` are card units
// from the card's top-left, `units` the game's font size, and the y that reaches `add_text`
// is the baseline less the atlas's ascent at the draw scale -- the same conversion the
// chat's own lines make (`vk_hud_chat.cpp`).

float card_k(const farlands::ui::Rect& rect) { return rect.w / lc::kCardWidth; }

void card_text(UiRenderer& ui, const farlands::ui::Rect& card, float x_units,
               float baseline_units, const std::string& text, UiColour colour,
               float font_units) {
    const float k = card_k(card);
    const float draw = k * hud_detail::font_scale(font_units);
    const float top = card.y + baseline_units * k -
                      static_cast<float>(ui.font().ascent) * draw;
    ui.add_text(card.x + x_units * k, top, text, colour, draw);
}

// A string right-aligned so its right edge sits `right_units` from the card's left, on the
// same baseline rule as `card_text`.
void card_text_right(UiRenderer& ui, const farlands::ui::Rect& card, float right_units,
                     float baseline_units, const std::string& text, UiColour colour,
                     float font_units) {
    const float k = card_k(card);
    const float draw = k * hud_detail::font_scale(font_units);
    const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * draw;
    const float top = card.y + baseline_units * k -
                      static_cast<float>(ui.font().ascent) * draw;
    ui.add_text(card.x + right_units * k - width, top, text, colour, draw);
}

// The flat row's label: left-aligned inside its band, vertically centred the way the
// game's Button centres its line, in the row's own colour for its state -- dim at rest,
// the bright text under the pointer, the accent while it is held.
void flat_row_text(UiRenderer& ui, const farlands::ui::Rect& row, float label_inset,
                   const char* label, UiColour rest, UiColour hot, UiColour down,
                   bool hovered, bool held, float font_units, float card_k_scale) {
    const float draw = card_k_scale * hud_detail::font_scale(font_units);
    const float line = static_cast<float>(ui.font().line_height) * draw;
    const float top = row.y + (row.h - line) * 0.5f;
    const UiColour colour = held ? down : (hovered ? hot : rest);
    ui.add_text(row.x + label_inset, top, label != nullptr ? label : "", colour, draw);
}

// ---- the profile card ---------------------------------------------------------

void draw_profile(UiRenderer& ui, const farlands::ui::Rect& rect, const CardView& view,
                  float seconds, float unit) {
    if (rect.w <= 0.0f) return;
    const float k = card_k(rect);
    sprite_card(ui, card_sprite(0), rect);
    sheen_ring(ui, rect, seconds, unit);
    // The portrait: the skin's own 8x8 head, 26 units square at the art's (12, 10).
    const GuiSprite head = skin_head_sprite();
    if (head.u1 > head.u0) {
        ui.add_gui(rect.x + lc::kProfileHeadX * k, rect.y + lc::kProfileHeadY * k,
                   lc::kProfileHeadSize * k, lc::kProfileHeadSize * k, head.u0, head.v0,
                   head.u1, head.v1, UiColour{});
    }
    card_text(ui, rect, 44.0f, 20.0f, lc::kProfileName, kProfileText, lc::kCardNameUnits);
    card_text(ui, rect, 55.0f, 34.0f, lc::kProfileState, kProfileDim, lc::kCardSmallUnits);
    // The three flat rows over the art's icons: no box, the text is the whole control.
    for (int32_t i = 0; i < 3; ++i) {
        const CardControl control = static_cast<CardControl>(
            static_cast<int32_t>(CardControl::kProfileSkin) + i);
        const farlands::ui::Rect row = view.controls[control];
        if (row.w <= 0.0f) continue;
        const int32_t id = static_cast<int32_t>(control);
        flat_row_text(ui, row, lc::kProfileRowLabelInset * k, lc::kProfileRowLabels[i],
                      kProfileDim, kProfileText, view.accent,
                      view.hover == id, view.held == id, lc::kCardSmallUnits, k);
    }
}

// ---- the friends card ---------------------------------------------------------

void draw_friends(UiRenderer& ui, const farlands::ui::Rect& rect, const CardView& view,
                  float seconds, float unit) {
    if (rect.w <= 0.0f) return;
    const float k = card_k(rect);
    sprite_card(ui, card_sprite(1), rect);
    sheen_ring(ui, rect, seconds, unit);
    card_text(ui, rect, 28.0f, 20.0f, lc::kFriendsTitle, kProfileText, lc::kCardHeadingUnits);
    card_text_right(ui, rect, lc::kFriendsStatusRight, 20.0f, lc::kFriendsStatus, kProfileDim,
                    lc::kCardSmallUnits);

    // The search field: the art draws the box, so the only marks are the accent frame while
    // it has focus and the text (or its placeholder) on the guide's baseline.
    const farlands::ui::Rect search = view.controls[CardControl::kFriendsSearch];
    const float edge = std::max(1.0f, std::round(unit));
    if (search.w > 0.0f) {
        if (view.search_focused) {
            // The accent is the art's own 14-unit box, a `px`-wide outline, not a fill.
            const float bx = rect.x + lc::kFriendsSearchX * k;
            const float by = rect.y + lc::kFriendsSearchY * k;
            const float bw = lc::kFriendsSearchW * k;
            const float bh = lc::kFriendsSearchH * k;
            ui.add_rect(bx, by, bw, edge, view.accent);
            ui.add_rect(bx, by + bh - edge, bw, edge, view.accent);
            ui.add_rect(bx, by, edge, bh, view.accent);
            ui.add_rect(bx + bw - edge, by, edge, bh, view.accent);
        }
        const float tx = rect.x + (lc::kFriendsSearchX + lc::kFriendsSearchTextInset) * k;
        const float ty = rect.y + lc::kFriendsSearchBaseline * k -
                         static_cast<float>(ui.font().ascent) *
                             k * hud_detail::font_scale(lc::kCardSmallUnits);
        const std::string& query =
            view.friends_query != nullptr ? *view.friends_query : kEmptyQuery;
        if (query.empty()) {
            ui.add_text(tx, ty, lc::kFriendsSearchPlaceholder, kProfileDim,
                        k * hud_detail::font_scale(lc::kCardSmallUnits));
        } else {
            ui.add_text(tx, ty, query, kProfileText,
                        k * hud_detail::font_scale(lc::kCardSmallUnits));
            if (view.search_focused) {
                // The caret: one `px`-wide accent bar on the text's baseline, blinking on the
                // same clock the sheen travels on.
                const float draw = k * hud_detail::font_scale(lc::kCardSmallUnits);
                const float width = static_cast<float>(text_width(ui.font(), query.c_str())) *
                                    draw;
                const float caret_h = static_cast<float>(ui.font().ascent) * draw;
                const bool on = std::fmod(sheen_seconds() * 2.0f, 1.0f) < 0.6f;
                if (on) {
                    ui.add_rect(tx + width + edge * 0.5f, ty + caret_h * 0.15f, edge,
                                caret_h * 0.85f, view.accent);
                }
            }
        }
    }

    // The three tab segments: centred labels, the on tab bright with the accent's underline
    // along the segment's bottom edge. The game's tabs take no hover or press tint -- the
    // overrides pin every state to the same colour.
    for (int32_t i = 0; i < 3; ++i) {
        const CardControl control = static_cast<CardControl>(
            static_cast<int32_t>(CardControl::kFriendsTabFriends) + i);
        const farlands::ui::Rect tab = view.controls[control];
        if (tab.w <= 0.0f) continue;
        const bool on = view.friends_tab == i;
        const UiColour colour = on ? kProfileText : kProfileDim;
        const float draw = k * hud_detail::font_scale(lc::kCardSmallUnits);
        const float line = static_cast<float>(ui.font().line_height) * draw;
        const float top = tab.y + (tab.h - line) * 0.5f;
        const float width =
            static_cast<float>(text_width(ui.font(), lc::kFriendsTabs[i])) * draw;
        ui.add_text(tab.x + (tab.w - width) * 0.5f, top, lc::kFriendsTabs[i], colour, draw);
        if (on) {
            ui.add_rect(tab.x + edge, tab.y + tab.h - edge, tab.w - 2.0f * edge, edge,
                        view.accent);
        }
    }

    // Add Friend: a flat row like the profile's, its label on the art's own inset.
    const farlands::ui::Rect add = view.controls[CardControl::kFriendsAdd];
    if (add.w > 0.0f) {
        const int32_t id = static_cast<int32_t>(CardControl::kFriendsAdd);
        flat_row_text(ui, add, lc::kFriendsAddLabelX * k, lc::kFriendsAddLabel, kProfileDim,
                      kProfileText, view.accent, view.hover == id, view.held == id,
                      lc::kCardSmallUnits, k);
    }

    // The list: its lines centre themselves in the art's block, the first bright and the
    // rest dim -- the game's `draw_friends` tail.
    const char* lines[2] = {nullptr, nullptr};
    int32_t count = 0;
    const std::string& query =
        view.friends_query != nullptr ? *view.friends_query : kEmptyQuery;
    if (view.friends_tab == 0) {
        if (!query.empty()) {
            lines[count++] = lc::kFriendsNoMatch;
        } else {
            lines[count++] = lc::kFriendsEmpty;
            lines[count++] = lc::kFriendsReason;
        }
    } else {
        lines[count++] = lc::kFriendsEmptyTab[view.friends_tab - 1];
    }
    const float block_h = (lc::kFriendsListBottom - lc::kFriendsListTop) * k;
    const float step = lc::kLogLineH * k;
    const float first = rect.y + lc::kFriendsListTop * k +
                        (block_h - static_cast<float>(count) * step) * 0.5f;
    const float draw = k * hud_detail::font_scale(lc::kCardSmallUnits);
    const float line = static_cast<float>(ui.font().line_height) * draw;
    for (int32_t i = 0; i < count; ++i) {
        const float width =
            static_cast<float>(text_width(ui.font(), lines[i])) * draw;
        const float top = first + static_cast<float>(i) * step + (line - step) * 0.5f;
        ui.add_text(rect.x + rect.w * 0.5f - width * 0.5f, top, lines[i],
                    i == 0 ? kProfileText : kProfileDim, draw);
    }
}

// ---- the patch card -----------------------------------------------------------

void draw_log(UiRenderer& ui, const farlands::ui::Rect& rect, const CardView& view,
              const Changelog& changelog, float seconds, float unit) {
    (void)view;
    if (rect.w <= 0.0f) return;
    const float k = card_k(rect);
    sprite_card(ui, card_sprite(2), rect);
    sheen_ring(ui, rect, seconds, unit);
    card_text(ui, rect, 28.0f, 18.0f, lc::kLogTitle, kLogText, lc::kCardHeadingUnits);
    if (!changelog.version.empty()) {
        card_text_right(ui, rect, lc::kLogVersionRight, 18.0f, "v" + changelog.version,
                        kLogDim, lc::kCardBodyUnits);
    }
    // The body: a baseline every `kLogLineH` from `kLogFirstBaseline`, a two-unit bullet, and
    // the last entry that would run into the frame stops -- the card's height is the art's.
    const float draw = k * hud_detail::font_scale(lc::kCardBodyUnits);
    const int32_t count = static_cast<int32_t>(changelog.entries.size());
    for (int32_t i = 0; i < count; ++i) {
        const float baseline = lc::kLogFirstBaseline +
                               static_cast<float>(i) * lc::kLogLineH;
        if (baseline > rect.h / k - lc::kLogEntryBottomAir) break;
        const float by = rect.y + baseline * k;
        const float top = by - static_cast<float>(ui.font().ascent) * draw;
        ui.add_rect(rect.x + lc::kLogBulletX * k, by - 4.0f * k, 2.0f * k, 2.0f * k, kLogDim);
        ui.add_text(rect.x + lc::kLogTextX * k, top, changelog.entries[i], kLogText, draw);
    }
}

} // namespace

void draw_title_cards(UiRenderer& ui, const CardLayout& cards, const CardView& view,
                      const Changelog& changelog, float unit) {
    if (!cards.visible) {
        return;
    }
    // One clock for the three bands, each one shifted by its card's own phase: the run's
    // when the caller has one (`--clock` holds it still), the title's wall clock else.
    const float seconds = view.seconds >= 0.0f ? view.seconds : sheen_seconds();
    print_sheen_once();
    draw_profile(ui, cards.profile, view, seconds + phase_seconds(kSheenPhase[0]), unit);
    draw_friends(ui, cards.friends, view, seconds + phase_seconds(kSheenPhase[1]), unit);
    draw_log(ui, cards.log, view, changelog, seconds + phase_seconds(kSheenPhase[2]), unit);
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
