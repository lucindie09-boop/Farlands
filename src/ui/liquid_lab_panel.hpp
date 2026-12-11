#ifndef FARLANDS_UI_LIQUID_LAB_PANEL_HPP
#define FARLANDS_UI_LIQUID_LAB_PANEL_HPP

// -----------------------------------------------------------------------------
// The Liquid Texture Lab's panel as a picture of itself: where the three previews, the eight
// frame thumbnails and the row labels sit, and where a slider's knob is.
//
// The game's half is `liquid_texture_lab_panel.cpp` and `liquid_texture_lab_ui.cpp`: a
// scrolling column of thirty rows on the left and a preview column on the right holding
// LIVE, TILED 3x3 (the seam check) and SHEET (what gets saved), each a 140x110 rect at the
// panel's scale, with eight 32x32 thumbnails under the sheet. The row labels take a 140-unit
// column so every slider starts at the same x.
//
// V1 has no Godot containers, so the layout is arithmetic over a panel's own rect and a
// scale: the same numbers, in the same places, so a drawn panel is the game's panel and not
// an approximation of it.
// -----------------------------------------------------------------------------

#include "render/liquid_lab_state.hpp"

#include <algorithm>
#include <cstdint>

namespace farlands::ui::liquid_lab_panel {

namespace lab = VoxelEngine::liquid_lab;

// A rect in the panel's own units.
struct Placement {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

// The captions over the previews, in the game's own words: they are what makes the tiled
// view a seam check and the sheet a picture of the file rather than two more previews.
inline constexpr const char* kCaptions[] = {
    "LIVE",
    "TILED 3x3 (seam check)",
    "SHEET (what gets saved)",
};
inline constexpr int32_t kPreviewCount = 3;
// The thumbnails' grid: eight cells, four across, as the game's `GridContainer` with four
// columns gives them.
inline constexpr int32_t kThumbColumns = 4;

// Where everything sits for a panel at (x, y) of size (w, h) at `scale`. The previews take
// the right half: LIVE and TILED share a row, SHEET sits under them with the thumbnails
// beside it, and the left half is the rows' own column.
struct Layout {
    Placement previews[kPreviewCount];
    Placement thumbs[lab::kThumbnails];
    Placement rows;      // the scrolling column the sliders are drawn in
    float label_w = 0.0f;
    float row_pitch = 0.0f;
};

[[nodiscard]] inline Layout layout_of(float x, float y, float w, float h, float scale) {
    Layout out;
    const float label = static_cast<float>(lab::kRowLabelUnits) * scale;
    const float pitch = static_cast<float>(lab::kRowPitch) * scale;
    const float preview_w = static_cast<float>(lab::kPreviewW) * scale;
    const float preview_h = static_cast<float>(lab::kPreviewH) * scale;
    const float thumb = static_cast<float>(lab::kThumbSize) * scale;
    const float gap = 8.0f * scale;
    // The preview column is as wide as its widest row: two previews side by side, or the
    // sheet with the thumbnails beside it. Taking only one of the two would push the other
    // past the panel's edge.
    const float thumbs_w = 4.0f * thumb + 3.0f * gap;
    const float column = std::max(2.0f * preview_w + gap, preview_w + gap + thumbs_w);
    const float left_x = x + label + gap;
    const float right_x = x + w - column;
    const float top = y + pitch;

    out.label_w = label;
    out.row_pitch = pitch;
    out.rows = Placement{left_x, top, std::max(0.0f, right_x - gap - left_x),
                         std::max(0.0f, h - 2.0f * pitch)};

    // The previews: two across, then the sheet under them.
    out.previews[0] = Placement{right_x, top, preview_w, preview_h};
    out.previews[1] = Placement{right_x + preview_w + gap, top, preview_w, preview_h};
    out.previews[2] = Placement{right_x, top + preview_h + gap, preview_w, preview_h};
    // The thumbnails: four across, two down, beside the sheet.
    for (int32_t i = 0; i < lab::kThumbnails; ++i) {
        const int32_t column_index = i % kThumbColumns;
        const int32_t row_index = i / kThumbColumns;
        out.thumbs[i] = Placement{right_x + preview_w + gap + static_cast<float>(column_index) *
                                                                  (thumb + gap),
                                  top + preview_h + gap + static_cast<float>(row_index) *
                                                             (thumb + gap),
                                  thumb, thumb};
    }
    return out;
}

// Where a slider's knob is along its track, 0 at the row's low end and 1 at its high end.
[[nodiscard]] inline float knob_fraction(const lab::SliderRow& row, double value) {
    const double span = row.high - row.low;
    if (!(span > 0.0)) return 0.0f;
    const double fraction = (value - row.low) / span;
    return static_cast<float>(std::clamp(fraction, 0.0, 1.0));
}

// The value a track's position lands on: the row's own snap and clamp, so dragging and
// typing a number cannot disagree.
[[nodiscard]] inline double value_at(const lab::SliderRow& row, float fraction) {
    const double clamped = std::clamp(static_cast<double>(fraction), 0.0, 1.0);
    return lab::snapped(row, row.low + clamped * (row.high - row.low));
}

// The label a row prints: an integral row has no decimals, a fractional one shows as many
// as its step needs.
[[nodiscard]] inline int32_t label_decimals(const lab::SliderRow& row) {
    if (row.integral) return 0;
    if (row.step >= 0.1) return 1;
    if (row.step >= 0.01) return 2;
    return 3;
}

}  // namespace farlands::ui::liquid_lab_panel

#endif  // FARLANDS_UI_LIQUID_LAB_PANEL_HPP
