#ifndef FARLANDS_UI_LAUNCHER_CARDS_HPP
#define FARLANDS_UI_LAUNCHER_CARDS_HPP

// -----------------------------------------------------------------------------
// The title screen's right-hand rail: the profile, friends and update-log cards.
//
// The three cards are artwork with words drawn into it, not panels a layout grows:
// `assets/textures/gui/Playercard.png` is 240x100, `Friendscard.png` 240x180 and
// `Patchcard.png` 240x100, and the game draws each at one art pixel per UI unit
// (`title_screen_layout.cpp`, `position_profile`/`position_friends`/`position_log`).
// This header is that placement without a window: the rail is right-aligned to the
// margin, its top is the margin, and it is dropped whole when it would reach the left
// column or run off the bottom -- the game's own rule ("dropped rather than clipped").
//
// The left column's numbers stay in `launcher_state.hpp`; the rail's live here so a
// caller that only wants the column does not have to know how wide a card is.
// -----------------------------------------------------------------------------

#include "ui/widgets.hpp"

#include <algorithm>
#include <cstdint>

namespace farlands {
namespace ui {
namespace launcher {

// The art's own sizes, in GUI units (`title_screen_internal.hpp`): at 2x a 240-unit card is
// 480 px, drawn with the rest of the interface.
inline constexpr float kCardWidth = 240.0f;
inline constexpr float kProfileCardHeight = 100.0f;
inline constexpr float kFriendsCardHeight = 180.0f;
inline constexpr float kLogCardHeight = 100.0f;
// The closest the rail may come to the column: twenty-four units in the game, and the
// card is dropped rather than moved when that air is not there.
inline constexpr float kCardColumnAir = 24.0f;

// The patch card's own numbers, in card pixels: the version right-aligned on its guide,
// the bullet and the text's left edge, the first line's baseline and the pitch. They are
// the game's (`title_screen_internal.hpp`, the update-log block).
inline constexpr float kLogVersionRight = 227.0f;
inline constexpr float kLogBulletX = 12.0f;
inline constexpr float kLogTextX = 18.0f;
inline constexpr float kLogFirstBaseline = 30.0f;
inline constexpr float kLogLineH = 9.0f;
inline constexpr float kLogBottomAir = 8.0f;

// Where the three cards sit, in pixels. `visible` is false when the rail does not fit,
// and then every rectangle is empty.
struct CardLayout {
    Rect profile{};
    Rect friends{};
    Rect log{};
    bool visible = false;
};

// The rail for a window, in GUI units: right-aligned to `margin` from the edge, its top on
// the wordmark's line (`title_screen_layout.cpp`, `position_profile`), one scrim cell of air
// between two cards, and dropped whole when its left edge would land within
// `kCardColumnAir` of `column_right` or its bottom would pass the window's margin.
[[nodiscard]] inline CardLayout compute_cards(float width, float height, float margin,
                                              float column_right, float top, float gap) {
    CardLayout out;
    if (width <= 0.0f || height <= 0.0f) {
        return out;
    }
    const float right = width - margin;
    const float left = right - kCardWidth;
    if (left < column_right + kCardColumnAir) {
        return out;
    }
    out.profile = Rect{left, top, kCardWidth, kProfileCardHeight};
    out.friends = Rect{left, out.profile.y + out.profile.h + gap, kCardWidth,
                       kFriendsCardHeight};
    out.log = Rect{left, out.friends.y + out.friends.h + gap, kCardWidth,
                   kLogCardHeight};
    if (out.log.y + out.log.h > height - margin) {
        return CardLayout{};
    }
    out.visible = true;
    return out;
}

// How many changelog lines the card's body holds: a baseline every `kLogLineH` from
// `kLogFirstBaseline`, with `kLogBottomAir` kept clear at the bottom.
[[nodiscard]] inline int32_t changelog_lines_that_fit(float card_height) {
    if (card_height <= kLogFirstBaseline + kLogBottomAir) {
        return 0;
    }
    const float room = card_height - kLogFirstBaseline - kLogBottomAir;
    return static_cast<int32_t>(room / kLogLineH) + 1;
}

} // namespace launcher
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_LAUNCHER_CARDS_HPP
