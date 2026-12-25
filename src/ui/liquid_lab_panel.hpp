#ifndef FARLANDS_UI_LIQUID_LAB_PANEL_HPP
#define FARLANDS_UI_LIQUID_LAB_PANEL_HPP

// -----------------------------------------------------------------------------
// The Liquid Texture Lab's panel as a picture of itself: the game's own container
// arithmetic, in pixels.
//
// The game's half is `liquid_texture_lab_ui.cpp` + `liquid_texture_lab_panel.cpp`:
// a CanvasLayer at z=100 with a black 0.55 backdrop, a MarginContainer of 16 px, and
// inside it a PanelContainer wearing `UIArt::panel(1.0, white, 10.0)` -- the framed
// box filling the window. Its column (separation 8) holds the 18 px title, an
// expanding HBox body (separation 12) and the footer rows (separation 3).
//
// The body's left share (stretch 1.0) is a ScrollContainer holding two VBox columns
// (separation 14 between them, 4 inside each): STYLE/SHAPE/LOOP on the left,
// AUTOMATON/RAMP on the right. The right share (stretch 1.5) is the preview column
// (separation 9): a framed live panel with the LIVE/TILED row over the SHEET row and
// the eight thumbnails, then the status/live/world lines.
//
// The lab keeps its own 1:1 unit grid (`scale_ = 1.0` in build_ui), so nothing here
// takes a scale: the numbers are the game's pixels, and a window that is not 1280x720
// simply gets a smaller panel, the way the game's does.
// -----------------------------------------------------------------------------

#include "render/liquid_lab_state.hpp"

#include <algorithm>
#include <cstdint>

namespace farlands::ui::liquid_lab_panel {

namespace lab = VoxelEngine::liquid_lab;

// A rect in pixels, y down from the top left.
struct Placement {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
};

// The row kinds the two settings columns are built from, in the game's own order
// (`build_settings_column`): a section header, the style-cycle button, the seed row,
// a slider row, a check toggle, the kernel OptionButton row and the ramp-stops row.
// `slider` indexes `lab::kSliders`, `check` is 0 flow_box / 1 wrap / 2 loop.
enum class RowKind : uint8_t { kSection, kPreset, kSeed, kSlider, kCheck, kKernel, kStops };

struct ColumnRow {
    RowKind kind = RowKind::kSection;
    const char* header = "";
    int32_t slider = -1;
    int32_t check = -1;
};

// The left column: STYLE (preset + seed), SHAPE (the eight shape sliders), LOOP (the
// loop check and its blend window).
inline constexpr ColumnRow kLeftRows[] = {
    {RowKind::kSection, "STYLE"},
    {RowKind::kPreset},
    {RowKind::kSeed},
    {RowKind::kSection, "SHAPE"},
    {RowKind::kSlider, "", 0}, {RowKind::kSlider, "", 1}, {RowKind::kSlider, "", 2},
    {RowKind::kSlider, "", 3}, {RowKind::kSlider, "", 4}, {RowKind::kSlider, "", 5},
    {RowKind::kSlider, "", 6}, {RowKind::kSlider, "", 7},
    {RowKind::kSection, "LOOP"},
    {RowKind::kCheck, "", -1, 2},
    {RowKind::kSlider, "", 8},
};
inline constexpr int32_t kLeftRowCount =
    static_cast<int32_t>(sizeof(kLeftRows) / sizeof(kLeftRows[0]));

// The right column: AUTOMATON (kernel + the ten physics/field sliders + the two
// switches) and RAMP (the four stop pickers, then the two ramp rows).
inline constexpr ColumnRow kRightRows[] = {
    {RowKind::kSection, "AUTOMATON"},
    {RowKind::kKernel},
    {RowKind::kSlider, "", 9},  {RowKind::kSlider, "", 10}, {RowKind::kSlider, "", 11},
    {RowKind::kSlider, "", 12}, {RowKind::kSlider, "", 13}, {RowKind::kSlider, "", 14},
    {RowKind::kSlider, "", 15}, {RowKind::kSlider, "", 16}, {RowKind::kSlider, "", 17},
    {RowKind::kSlider, "", 18},
    {RowKind::kCheck, "", -1, 0},
    {RowKind::kCheck, "", -1, 1},
    {RowKind::kSection, "RAMP"},
    {RowKind::kStops},
    {RowKind::kSlider, "", 19},
    {RowKind::kSlider, "", 20},
};
inline constexpr int32_t kRightRowCount =
    static_cast<int32_t>(sizeof(kRightRows) / sizeof(kRightRows[0]));

// The captions over the previews, in the game's own words: they are what makes the tiled
// view a seam check and the sheet a picture of the file rather than two more previews.
inline constexpr const char* kCaptions[] = {
    "LIVE",
    "TILED 3x3 (seam check)",
    "SHEET (what gets saved)",
};
inline constexpr int32_t kPreviewCount = 3;

// The row heights, in the game's pixels: a section header is its 13 px label, a slider
// row its 20 px track stack, a button/toggle/edit row the 22 px minimum the house
// styling gives every control (`style_house_controls`), and the seed/kernel/stops rows
// the LineEdit/OptionButton height beside it.
inline constexpr float kSectionH = 16.0f;
inline constexpr float kSliderH = 20.0f;
inline constexpr float kButtonH = 22.0f;
inline constexpr float kEditH = 24.0f;
inline constexpr float kColumnSep = 4.0f;
// The label column every settings row opens with (`kRowLabelW`).
inline constexpr float kRowLabelW = 140.0f;
// The live panel's own content margin (`UIArt::panel(..., 8.0)`), the gap between the
// two preview rows (5), between a row's two boxes (5), and the caption band over a
// preview box (its 11 px line plus the 1 px box separation).
inline constexpr float kPanelContent = 8.0f;
inline constexpr float kPreviewSep = 9.0f;
inline constexpr float kRowSep = 5.0f;
inline constexpr float kCaptionBand = 15.0f;
// An OptionButton popup's row height, shared by the draw and the pointer's hit test.
inline constexpr float kDropItemH = 22.0f;

[[nodiscard]] inline float row_height(const ColumnRow& row) {
    switch (row.kind) {
        case RowKind::kSection: return kSectionH;
        case RowKind::kSlider: return kSliderH;
        case RowKind::kPreset:
        case RowKind::kCheck:
        case RowKind::kStops: return kButtonH;
        case RowKind::kSeed:
        case RowKind::kKernel: return kEditH;
    }
    return kButtonH;
}

// One column's scrollable content height: the rows and the 4 px between them.
[[nodiscard]] inline float column_height(const ColumnRow* rows, int32_t count) {
    float h = 0.0f;
    for (int32_t i = 0; i < count; ++i) {
        h += row_height(rows[i]);
        if (i + 1 < count) h += kColumnSep;
    }
    return h;
}

// Where row `index` of a column sits inside the column's content, before scrolling.
[[nodiscard]] inline Placement column_row_rect(float x, float w, const ColumnRow* rows,
                                               int32_t count, int32_t index) {
    float y = 0.0f;
    for (int32_t i = 0; i < index && i < count; ++i) {
        y += row_height(rows[i]) + kColumnSep;
    }
    return Placement{x, y, w, index < count ? row_height(rows[index]) : 0.0f};
}

// The whole panel for a window of (width, height) pixels. Everything the draw and the
// pointer share comes out of this one call, so a press can only land where the picture
// put the control.
struct Layout {
    Placement panel;        // the shell: the window less its 16 px margin
    Placement content;      // inside the stylebox's 10 px content margin
    Placement title;        // the title line's band
    Placement body;         // the HBox: settings scroll + preview column
    Placement settings;     // the ScrollContainer's viewport
    Placement preview;      // the preview column
    Placement footer;       // the footer HBox's band
    // The settings columns inside the scroll: two VBox columns, 14 px apart.
    float column_x[2] = {0.0f, 0.0f};
    float column_w = 0.0f;
    float column_content_h = 0.0f;  // the taller column's height, for the scroll range
    // The preview column's insides. Each `*_box` is the texture area; its caption band
    // (kCaptionH + kBoxSep above it) is drawn by the same arithmetic.
    Placement live_panel;   // the framed panel around the three previews
    Placement live_box;     // the LIVE preview's texture area
    Placement tiled_box;    // TILED 3x3's
    Placement sheet_box;    // SHEET's
    Placement thumbs_label; // "FRAMES 0-7" over the thumbnail grid
    Placement thumbs_box;   // the grid cell beside the sheet
    Placement thumbs[lab::kThumbnails];
    Placement status;
    Placement live_label;
    Placement world_label;
};

[[nodiscard]] inline Layout layout_of(float width, float height) {
    Layout out;
    // MarginContainer: 16 px on every side.
    out.panel = Placement{16.0f, 16.0f, width - 32.0f, height - 32.0f};
    // UIArt::panel's 10 px content margin.
    out.content = Placement{out.panel.x + 10.0f, out.panel.y + 10.0f,
                            out.panel.w - 20.0f, out.panel.h - 20.0f};

    // The column's three bands: an 18 px title, the expanding body, the footer rows.
    // Godot's Label at font_size 18 stands about 22 px tall; the footer's tallest
    // control is the 24 px LineEdit.
    constexpr float kTitleH = 22.0f;
    constexpr float kFooterH = 24.0f;
    constexpr float kColumnGap = 8.0f;
    out.title = Placement{out.content.x, out.content.y, out.content.w, kTitleH};
    out.footer = Placement{out.content.x, out.content.y + out.content.h - kFooterH,
                           out.content.w, kFooterH};
    out.body = Placement{out.content.x,
                         out.content.y + kTitleH + kColumnGap,
                         out.content.w,
                         out.footer.y - kColumnGap -
                             (out.content.y + kTitleH + kColumnGap)};

    // The body: settings scroll (stretch 1.0) and preview column (stretch 1.5), 12 apart.
    constexpr float kBodySep = 12.0f;
    const float settings_w = (out.body.w - kBodySep) * (1.0f / 2.5f);
    out.settings = Placement{out.body.x, out.body.y, settings_w, out.body.h};
    out.preview = Placement{out.body.x + settings_w + kBodySep,
                            out.body.y,
                            out.body.w - settings_w - kBodySep,
                            out.body.h};

    // Inside the scroll: an HBox, 14 px apart, two expanding VBoxes 4 px apart.
    constexpr float kColumnsSep = 14.0f;
    out.column_w = (out.settings.w - kColumnsSep) * 0.5f;
    out.column_x[0] = out.settings.x;
    out.column_x[1] = out.settings.x + out.column_w + kColumnsSep;
    out.column_content_h = std::max(column_height(kLeftRows, kLeftRowCount),
                                    column_height(kRightRows, kRightRowCount));

    // The preview column: separation 9 -- the framed live panel (expand), then the
    // three status lines. The status line is the game's two-line readout (style, size,
    // frames, strip, loop, ms, then the flatness pair), so it stands twice a line tall.
    constexpr float kLineH = 15.0f;
    constexpr float kStatusH = 30.0f;
    const float labels_h = kStatusH + 2.0f * kLineH + 2.0f * kPreviewSep;
    out.live_panel = Placement{out.preview.x, out.preview.y, out.preview.w,
                               out.preview.h - labels_h - kPreviewSep};
    const float line_y = out.live_panel.y + out.live_panel.h + kPreviewSep;
    out.status = Placement{out.preview.x, line_y, out.preview.w, kStatusH};
    out.live_label = Placement{out.preview.x, line_y + kStatusH + kPreviewSep,
                               out.preview.w, kLineH};
    out.world_label = Placement{out.preview.x,
                                line_y + kStatusH + kPreviewSep + kLineH + kPreviewSep,
                                out.preview.w, kLineH};

    // Inside the live panel: its 8 px content margin, then separation 9 between the
    // live row (stretch 1.7) and the sheet row.
    const float inner_x = out.live_panel.x + kPanelContent;
    const float inner_y = out.live_panel.y + kPanelContent;
    const float inner_w = out.live_panel.w - 2.0f * kPanelContent;
    const float inner_h = out.live_panel.h - 2.0f * kPanelContent;
    const float rows_h = inner_h - kPreviewSep;
    const float live_row_h = rows_h * (1.7f / 2.7f);
    const float sheet_row_h = rows_h - live_row_h;

    // A preview box is its caption band over the texture rect, 1 px apart. `*_box`
    // fields hold the texture area; the caption sits directly above it.
    constexpr float kBoxSep = 1.0f;
    const float live_box_w = (inner_w - kRowSep) * 0.5f;
    const float sheet_row_y = inner_y + live_row_h + kPreviewSep;
    const float live_box_h = live_row_h - kCaptionBand - kBoxSep;
    const float sheet_box_h = sheet_row_h - kCaptionBand - kBoxSep;
    out.live_box = Placement{inner_x, inner_y + kCaptionBand + kBoxSep, live_box_w,
                             live_box_h};
    out.tiled_box = Placement{inner_x + live_box_w + kRowSep,
                              inner_y + kCaptionBand + kBoxSep,
                              inner_w - live_box_w - kRowSep, live_box_h};
    // The thumbs box is as wide as its grid: four 32 px thumbs and three 2 px gaps,
    // under a "FRAMES 0-7" label, centred in the sheet row's height.
    const float thumbs_w = 4.0f * 32.0f + 3.0f * 2.0f;
    const float grid_h = 2.0f * 32.0f + 1.0f * 2.0f;
    const float label_h = 15.0f;
    const float thumbs_box_h = label_h + 2.0f + grid_h;
    out.sheet_box = Placement{inner_x, sheet_row_y + kCaptionBand + kBoxSep,
                              inner_w - kRowSep - thumbs_w, sheet_box_h};
    out.thumbs_box = Placement{inner_x + out.sheet_box.w + kRowSep,
                               sheet_row_y + (sheet_row_h - thumbs_box_h) * 0.5f,
                               thumbs_w, thumbs_box_h};
    out.thumbs_label = Placement{out.thumbs_box.x, out.thumbs_box.y, out.thumbs_box.w,
                                 label_h};
    const float grid_y = out.thumbs_box.y + label_h + 2.0f;
    for (int32_t i = 0; i < lab::kThumbnails; ++i) {
        const int32_t cx = i % 4;
        const int32_t cy = i / 4;
        out.thumbs[i] = Placement{out.thumbs_box.x + static_cast<float>(cx) * 34.0f,
                                  grid_y + static_cast<float>(cy) * 34.0f, 32.0f, 32.0f};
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

// The label a row prints: an integral row has no decimals; a fractional one prints the
// game's `String::num(value, 3)` -- always three, trailing zeros kept.
[[nodiscard]] inline int32_t label_decimals(const lab::SliderRow& row) {
    return row.integral ? 0 : 3;
}

}  // namespace farlands::ui::liquid_lab_panel

#endif  // FARLANDS_UI_LIQUID_LAB_PANEL_HPP
