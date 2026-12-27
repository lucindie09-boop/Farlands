#ifndef FARLANDS_UI_LAUNCHER_STATE_LAYOUT_HPP
#define FARLANDS_UI_LAUNCHER_STATE_LAYOUT_HPP

// -----------------------------------------------------------------------------
// The title screen's static model: the geometry constants, the row tints, the
// world row's data, the footer lines and the layout they are placed by. Split
// out of `launcher_state.hpp` (the 500-line cap); the screen's state machine
// stays there and includes this.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "ui/widgets.hpp"

namespace farlands {
namespace ui {
namespace launcher {

// The number of rows in the title column. Fixed: the doc's geometry table allows at
// most five, and the column is exactly these.
inline constexpr int32_t kTitleRows = 5;

// The title screen's geometry, in GUI units: at 2x a 40-unit row is 80 px.
inline constexpr float kMargin = 40.0f;          // capped by 8% of the height
inline constexpr float kColumnWidth = 200.0f;    // the column's width
inline constexpr float kRowHeight = 40.0f;
inline constexpr float kRowGap = 5.0f;
inline constexpr float kLabelUnits = 8.0f;       // the row label's size
inline constexpr float kRowLabelInset = 6.0f;    // the button's content margin, left and right
// The wordmark's top (10% of the height, capped at 54) and the two airs the list is placed
// by: the rule sits 14 units under the letters' baseline, and the first row 22 under the
// rule.
inline constexpr float kWordmarkTop = 54.0f;
inline constexpr float kWordmarkRuleAir = 14.0f;  // the air under the wordmark's rule
inline constexpr float kWordmarkAir = 22.0f;
// The first row's cap: the rule usually decides where the list starts, and this only holds
// it up on a tall window.
inline constexpr float kFirstRowUnits = 120.0f;
// The footer's line height, and the lift above the window's margin as a multiple of it.
inline constexpr float kFooterUnits = 7.0f;
inline constexpr float kFooterLift = 1.7f;
// `FARLANDS` fitted to the column's width. The atlas's advances for the eight letters are
// 53 texels at its 14.322-px em, so the size that makes the word 200 units wide is
// 200 * 14.322 / 53 = 54.04.
inline constexpr float kWordmarkUnits = 54.04f;
// munro's ascent over its em (hhea 1854 / 2048): where the rule goes under the wordmark.
inline constexpr float kAscentOfEm = 0.9053f;
// A floor of its own, not a fraction of the row: a window too short for 40-unit rows
// draws shorter ones rather than let QUIT land on the footer.
inline constexpr float kMinRowHeight = 24.0f;
// The ambient backdrop: docs/main-menu.md asks for a slow drift, and the title screen
// drifts at 0.035 rad/s.
inline constexpr float kOrbitRadPerSecond = 0.035f;

// The title column's rows, in drawing order.
enum class Item : uint8_t {
    kPrimary,      // CONTINUE, or PLAY on a first run
    kWorlds,       // SINGLEPLAYER
    kMultiplayer,  // MULTIPLAYER (answers instead of lying; see update())
    kSettings,
    kQuit,
    kCount,
};

// A row's hover colour: the target the button's grey fill is multiplied into while the
// row is the current one. Linear 0..1 rgb; the drawing encodes it against the art's own
// fill.
struct RowTint {
    float r;
    float g;
    float b;
};

// The five row tints.
[[nodiscard]] inline RowTint tint_play() { return {0.407843F, 0.580392F, 0.305882F}; }
[[nodiscard]] inline RowTint tint_settings() { return {0.356863F, 0.450980F, 0.568627F}; }
[[nodiscard]] inline RowTint tint_quit() { return {0.576471F, 0.301961F, 0.278431F}; }
[[nodiscard]] inline RowTint tint_single() { return {0.329412F, 0.564706F, 0.478431F}; }
[[nodiscard]] inline RowTint tint_multi() { return {0.435294F, 0.415686F, 0.549020F}; }

// The tint of a title row, by its item.
[[nodiscard]] inline RowTint item_tint(Item item) {
    switch (item) {
        case Item::kPrimary: return tint_play();
        case Item::kWorlds: return tint_single();
        case Item::kMultiplayer: return tint_multi();
        case Item::kSettings: return tint_settings();
        case Item::kQuit: return tint_quit();
        case Item::kCount: break;
    }
    return tint_play();
}

// The tint of a world-list row: the save (or the empty page's own row) takes play's green,
// an empty page's "NO WORLDS YET" takes multi's violet, and BACK takes settings' blue.
[[nodiscard]] inline RowTint worlds_row_tint(int32_t row, bool world_exists) {
    if (row == 1) return tint_settings();
    return world_exists ? tint_play() : tint_multi();
}

// The save behind the title, as the screen needs it: whether there is one, what it is
// and when it was last played. Filled by the driver from `user://chunks/world.meta`;
// the screen never reads a file.
struct World {
    bool exists = false;
    long long seed = 0;
    std::string name = "MY WORLD";
    // The focused world row's detail, as the footer prints it: "2 h ago". Formatted
    // from the save file's mtime by the driver; coarse units on purpose.
    std::string when;
};

// The footer over the title page: the version, and the seed when there is a world.
[[nodiscard]] inline std::string title_footer(std::string_view version, const World& world) {
    std::string text(version);
    if (world.exists) {
        text += " \xc2\xb7 seed ";
        text += std::to_string(world.seed);
    }
    return text;
}

// The footer over the world list: the focused save's seed and last play.
[[nodiscard]] inline std::string world_footer(const World& world) {
    if (!world.exists) return std::string("NO WORLDS YET");
    std::string text = "seed " + std::to_string(world.seed);
    if (!world.when.empty()) {
        text += " \xc2\xb7 ";
        text += world.when;
    }
    return text;
}

// Where a page's rows sit, in UI pixels. `rows` is filled for `count` entries and the
// rest are empty rectangles.
struct Layout {
    Rect scrim{};
    Rect wordmark{};
    Rect rows[kTitleRows]{};
    int32_t count = 0;
    Rect footer{};
    // The margin this window got (40, or 8% of the height when that is smaller),
    // and the wordmark's rule under the letters' baseline.
    float margin = 0.0f;
    float rule_y = 0.0f;
};

// The layout for a window of `width` x `height`, in GUI units. Two rules keep a short
// window sane: the margin is at most 8% of the height, and the wordmark's top at most
// 10%. The list starts under the wordmark's rule; on a window too short for full rows,
// they shrink to `kMinRowHeight` before anything is allowed onto the footer.
[[nodiscard]] inline Layout compute_layout(float width, float height, int32_t rows) {
    Layout out;
    const int32_t count = std::clamp(rows, 0, kTitleRows);
    out.count = count;
    out.scrim = Rect{0.0f, 0.0f, width, height};
    if (width <= 0.0f || height <= 0.0f) return out;

    out.margin = std::min(kMargin, height * 0.08f);
    const float column = std::min(kColumnWidth, std::max(60.0f, width - out.margin * 2.0f));
    const float wordmark_y = std::min(kWordmarkTop, height * 0.10f);
    out.rule_y = wordmark_y + kWordmarkUnits * kAscentOfEm + kWordmarkRuleAir;
    out.wordmark = Rect{out.margin, wordmark_y, column, kWordmarkUnits};
    out.footer = Rect{out.margin, height - out.margin - kFooterUnits * kFooterLift, column,
                      kFooterUnits};

    const float first = std::ceil(std::max(std::min(kFirstRowUnits, height * 0.34f),
                                           out.rule_y + kWordmarkAir));
    float row_height = kRowHeight;
    if (count > 0) {
        const float available = out.footer.y - first;
        const float gaps = static_cast<float>(count - 1) * kRowGap;
        const float need = static_cast<float>(count) * row_height + gaps;
        if (need > available) {
            row_height = std::max(kMinRowHeight, (available - gaps) / static_cast<float>(count));
        }
    }
    for (int32_t i = 0; i < count; ++i) {
        out.rows[i] = Rect{out.margin, first + static_cast<float>(i) * (row_height + kRowGap),
                           column, row_height};
    }
    return out;
}

} // namespace launcher
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_LAUNCHER_STATE_LAYOUT_HPP
