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
// margin, its top is the margin, and each card is dropped on its own when it would
// reach the left column or run off the bottom -- the game's own rule ("dropped rather
// than clipped"), which is per card, not per rail: a window too short for the log
// still shows the profile and friends cards.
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
// The log card's floor is the window's own bottom less two units
// (`position_log`: `top + kLogCardH * s > get_size().y - 2.0 * s`), NOT the margin --
// the footer is on the far left, so the card may run lower than the column does.
inline constexpr float kLogBottomAir = 2.0f;

// The patch card's own numbers, in card pixels: the version right-aligned on its guide,
// the bullet and the text's left edge, the first line's baseline and the pitch. They are
// the game's (`title_screen_internal.hpp`, the update-log block).
inline constexpr float kLogVersionRight = 227.0f;
inline constexpr float kLogBulletX = 12.0f;
inline constexpr float kLogTextX = 18.0f;
inline constexpr float kLogFirstBaseline = 30.0f;
inline constexpr float kLogLineH = 9.0f;
inline constexpr float kLogEntryBottomAir = 8.0f;

// The profile card's portrait and rows (`title_screen_internal.hpp`, the profile block):
// the face is the skin's own 8x8 head at (12, 10), 26 units square; the three flat rows
// are 15-unit bands centred on the art's icons, their labels starting at the guide's bar.
inline constexpr float kProfileHeadX = 12.0f;
inline constexpr float kProfileHeadY = 10.0f;
inline constexpr float kProfileHeadSize = 26.0f;
inline constexpr float kProfileRowInset = 24.0f;
inline constexpr float kProfileRowLabelInset = 6.0f;
inline constexpr float kProfileRowH = 15.0f;
inline constexpr float kProfileRowTops[3] = {47.0f, 62.5f, 78.0f};
inline constexpr float kProfileRowWidth =
    kCardWidth - kProfileRowInset - kProfileRowLabelInset;

// The friends card's controls, in card units (`title_screen_internal.hpp` and
// `position_friends`): the search field's box, the three tab segments, the Add Friend
// row, and the list block the empty text centres itself in.
inline constexpr float kFriendsStatusRight = 219.0f;
inline constexpr float kFriendsSearchX = 10.0f;
inline constexpr float kFriendsSearchY = 26.0f;
inline constexpr float kFriendsSearchW = 220.0f;
inline constexpr float kFriendsSearchH = 14.0f;
// The LineEdit itself is one unit taller than the art's box, so its baseline lands on
// the guide's y 36 (`position_friends`).
inline constexpr float kFriendsSearchFieldH = 15.0f;
inline constexpr float kFriendsSearchTextInset = 14.0f;
inline constexpr float kFriendsSearchBaseline = 36.0f;
inline constexpr float kFriendsTabX = 10.0f;
inline constexpr float kFriendsTabY = 44.0f;
inline constexpr float kFriendsTabW = 72.0f;
inline constexpr float kFriendsTabH = 16.0f;
inline constexpr float kFriendsTabStep = 74.0f;
inline constexpr float kFriendsListTop = 60.0f;
inline constexpr float kFriendsListBottom = 157.0f;
inline constexpr float kFriendsAddX = 84.0f;
inline constexpr float kFriendsAddY = 157.0f;
inline constexpr float kFriendsAddW = 72.0f;
inline constexpr float kFriendsAddH = 15.0f;
inline constexpr float kFriendsAddLabelX = 26.0f;

// The words the cards carry, the game's own (`title_screen_internal.hpp` and
// `title_screen.cpp`'s kProfileRows): the profile's name and state, the three row
// labels and the footer notes they answer with, the friends card's tabs, statuses and
// empty lines, and the patch card's heading.
inline constexpr const char* kProfileName = "VoxelSteve";
inline constexpr const char* kProfileState = "Online";
inline constexpr const char* kProfileRowLabels[3] = {"Change Skin", "Cape",
                                                     "Account Settings"};
inline constexpr const char* kProfileRowNotes[3] = {
    "CHANGE SKIN IS NOT WIRED HERE YET", "CAPES ARE NOT IN THIS BUILD YET",
    "ACCOUNT SETTINGS ARE NOT WIRED HERE YET"};
inline constexpr const char* kFriendsTitle = "FRIENDS";
inline constexpr const char* kFriendsStatus = "Not connected";
inline constexpr const char* kFriendsSearchPlaceholder = "Search friends...";
inline constexpr const char* kFriendsTabs[3] = {"Friends", "Requests", "Blocked"};
inline constexpr const char* kFriendsEmptyTab[2] = {"NO FRIEND REQUESTS",
                                                    "NOBODY IS BLOCKED"};
inline constexpr const char* kFriendsEmpty = "NO FRIENDS YET";
inline constexpr const char* kFriendsReason = "MULTIPLAYER IS NOT IN THIS BUILD";
inline constexpr const char* kFriendsNoMatch = "NO FRIENDS MATCH THAT";
inline constexpr const char* kFriendsAddLabel = "Add Friend";
inline constexpr const char* kFriendsAddNote =
    "FRIENDS NEED MULTIPLAYER, WHICH IS NOT IN THIS BUILD";
inline constexpr const char* kLogTitle = "WHAT'S NEW";

// The font sizes, in units, the cards' text takes (`title_screen_internal.hpp`):
// headings and the profile name at 9, bodies and row labels at 7.
inline constexpr float kCardHeadingUnits = 9.0f;
inline constexpr float kCardNameUnits = 9.0f;
inline constexpr float kCardBodyUnits = 7.0f;
inline constexpr float kCardSmallUnits = 7.0f;

// Where the three cards sit, in pixels. `visible` is false when the profile card does
// not fit, and then every rectangle is empty; a card that does not fit on its own is
// simply an empty rectangle while the rest of the rail still draws.
struct CardLayout {
    Rect profile{};
    Rect friends{};
    Rect log{};
    bool visible = false;
};

// The rail for a window, in GUI units: right-aligned to `margin` from the edge, its top on
// the wordmark's line (`title_screen_layout.cpp`, `position_profile`), one scrim cell of air
// between two cards. Each card follows the game's own rule: the profile needs the column
// air, the friends card needs the profile, and the log needs an anchor and the window's
// two-unit floor -- dropped alone, never the whole rail.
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
    out.visible = true;
    out.profile = Rect{left, top, kCardWidth, kProfileCardHeight};
    // The friends card sits one cell under the profile and, like it, has no bottom rule of
    // its own in the game -- the window's edge is the only floor it could hit.
    out.friends = Rect{left, out.profile.y + out.profile.h + gap, kCardWidth,
                       kFriendsCardHeight};
    // The log anchors on the friends card (which is always there once the profile is) one
    // cell lower, and is the only card with a bottom rule: two units off the window's own
    // floor, not the margin.
    out.log = Rect{left, out.friends.y + out.friends.h + gap, kCardWidth,
                   kLogCardHeight};
    if (out.log.y + out.log.h > height - kLogBottomAir) {
        out.log = Rect{};
    }
    return out;
}

// How many changelog lines the card's body holds: a baseline every `kLogLineH` from
// `kLogFirstBaseline`, with `kLogEntryBottomAir` kept clear at the bottom. The game's own
// clip is the same rule read off the baseline (`title_screen_draw.cpp`, `draw_log`).
[[nodiscard]] inline int32_t changelog_lines_that_fit(float card_height) {
    if (card_height <= kLogFirstBaseline + kLogEntryBottomAir) {
        return 0;
    }
    const float room = card_height - kLogFirstBaseline - kLogEntryBottomAir;
    return static_cast<int32_t>(room / kLogLineH) + 1;
}

// ---- the cards' controls -----------------------------------------------------
//
// The cards are not only words: the profile card carries three flat row buttons, the
// friends card a search field, three tab segments and an Add Friend row. They are real
// Buttons in the game (`title_screen_rows.cpp`), so this header gives their rectangles
// in the same card units the art is drawn in, and `compute_card_controls` turns a
// `CardLayout` into the absolute rectangles a hit test and a draw can both use.

enum class CardControl : std::uint8_t {
    kProfileSkin = 0,   // "Change Skin"
    kProfileCape,       // "Cape"
    kProfileAccount,    // "Account Settings"
    kFriendsSearch,     // the search field
    kFriendsTabFriends, // tab 0, on by default
    kFriendsTabRequests,
    kFriendsTabBlocked,
    kFriendsAdd,
    kCount,
};

inline constexpr int32_t kCardControlCount =
    static_cast<int32_t>(CardControl::kCount);

// Every control's rectangle, in the layout's own units, indexed by `CardControl`. An
// empty rectangle means its card (or the rail) is not there.
struct CardControls {
    bool visible = false;
    Rect rects[kCardControlCount]{};

    [[nodiscard]] const Rect& operator[](CardControl control) const {
        return rects[static_cast<int32_t>(control)];
    }
    [[nodiscard]] Rect& operator[](CardControl control) {
        return rects[static_cast<int32_t>(control)];
    }
};

// The controls for a laid-out rail, in GUI units. The profile rows are the only ones on
// their card; the friends card's five sit where the art's own boxes are.
[[nodiscard]] inline CardControls compute_card_controls(const CardLayout& cards) {
    CardControls out;
    if (!cards.visible || cards.profile.w <= 0.0f) {
        return out;
    }
    out.visible = true;
    const float px = cards.profile.x;
    const float py = cards.profile.y;
    for (int32_t i = 0; i < 3; ++i) {
        out[static_cast<CardControl>(static_cast<int32_t>(CardControl::kProfileSkin) + i)] =
            Rect{px + kProfileRowInset, py + kProfileRowTops[i], kProfileRowWidth,
                 kProfileRowH};
    }
    if (cards.friends.w <= 0.0f) {
        return out;
    }
    const float fx = cards.friends.x;
    const float fy = cards.friends.y;
    out[CardControl::kFriendsSearch] =
        Rect{fx + kFriendsSearchX, fy + kFriendsSearchY, kFriendsSearchW,
             kFriendsSearchFieldH};
    // The segment the game gives a tab is the art's 16-unit box less its bottom border,
    // which is where the active tab's accent underline goes.
    for (int32_t i = 0; i < 3; ++i) {
        out[static_cast<CardControl>(static_cast<int32_t>(CardControl::kFriendsTabFriends) +
                                     i)] =
            Rect{fx + kFriendsTabX + kFriendsTabStep * static_cast<float>(i),
                 fy + kFriendsTabY, kFriendsTabW, kFriendsTabH - 1.0f};
    }
    out[CardControl::kFriendsAdd] =
        Rect{fx + kFriendsAddX, fy + kFriendsAddY, kFriendsAddW, kFriendsAddH};
    return out;
}

} // namespace launcher
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_LAUNCHER_CARDS_HPP
