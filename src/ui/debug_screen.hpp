#ifndef FARLANDS_UI_DEBUG_SCREEN_HPP
#define FARLANDS_UI_DEBUG_SCREEN_HPP

// -----------------------------------------------------------------------------
// The F3 screen's layout and its words, without a window.
//
// The game builds the screen from three sections: GENERAL (how the game is running),
// PERFORMANCE (what this frame costs) and SPECS (what the machine is)
// (`src/godot_bindings/debug_screen.cpp`). The left column holds the first two, the right
// column holds SPECS, and every row prints as `Label: value`. This header is that shape and
// nothing else: the section order, the rows each one holds, the two columns' x positions and
// the line pitch at 1x. The drawing and the numbers are `tools/vk/vk_hud_debug.cpp`'s.
//
// Engine-free on purpose, so a test can pin the order a reader sees -- a section that moved is
// a reading that now says something else.
// -----------------------------------------------------------------------------

#include <cstdint>

#include <string>

namespace farlands {
namespace ui {
namespace debug_screen {

// The three sections, in the order the game shows them. The left column is the first two,
// the right column is SPECS.
enum class Section : int32_t {
    kGeneral = 0,
    kPerformance = 1,
    kSpecs = 2,
    kCount = 3,
};

inline constexpr int32_t kSectionCount = 3;
// The widest section's row count: a caller can hold every section's rows in one array of this
// size without asking which section it is drawing.
inline constexpr int32_t kMaxRows = 7;

// The layout's own units, at 1x: the screen's margin from the top-left corner and the gap
// between sections. The game's screen is drawn at the HUD's interface scale, so a drawing
// multiplies these by that scale. There is no row pitch here: a section's rows are consecutive
// lines of one label (`debug_screen_sections.cpp`), so they stand exactly one font line apart.
inline constexpr float kMarginUnits = 4.0f;
inline constexpr float kSectionGapUnits = 4.0f;

// The name over a section's rows: upper case, the game's own words.
[[nodiscard]] inline const char* section_name(Section section) {
    switch (section) {
        case Section::kGeneral: return "GENERAL";
        case Section::kPerformance: return "PERFORMANCE";
        case Section::kSpecs: return "SPECS";
        case Section::kCount: break;
    }
    return "";
}

// Every section's headers are fixed even when a run has no reading for one: the row prints a
// dash rather than disappearing, because a row that vanishes changes what the screen says.
inline constexpr int32_t kGeneralRowCount = 7;
inline constexpr int32_t kPerformanceRowCount = 7;
inline constexpr int32_t kSpecsRowCount = 3;

[[nodiscard]] inline int32_t row_count(Section section) {
    switch (section) {
        case Section::kGeneral: return kGeneralRowCount;
        case Section::kPerformance: return kPerformanceRowCount;
        case Section::kSpecs: return kSpecsRowCount;
        case Section::kCount: break;
    }
    return 0;
}

// One row's label, which is the word before the colon. The order is the reading's order: the
// frame rate first, the machine last.
[[nodiscard]] inline const char* row_label(Section section, int32_t row) {
    switch (section) {
        case Section::kGeneral: {
            static constexpr const char* kLabels[kGeneralRowCount] = {
                "FPS", "XYZ", "Speed", "Time", "Biome", "RD", "Chunks"};
            return row >= 0 && row < kGeneralRowCount ? kLabels[row] : "";
        }
        case Section::kPerformance: {
            static constexpr const char* kLabels[kPerformanceRowCount] = {
                "Frame", "GPU", "CPU", "VRAM", "Mem", "Draws", "Surfaces"};
            return row >= 0 && row < kPerformanceRowCount ? kLabels[row] : "";
        }
        case Section::kSpecs: {
            static constexpr const char* kLabels[kSpecsRowCount] = {
                "Version", "Workers", "Seed"};
            return row >= 0 && row < kSpecsRowCount ? kLabels[row] : "";
        }
        case Section::kCount: break;
    }
    return "";
}

// `Label: value`, the one format every row uses. An empty value is a dash, so a missing
// reading is visible rather than a bare colon.
[[nodiscard]] inline std::string format_row(const std::string& label, const std::string& value) {
    return label + ": " + (value.empty() ? "-" : value);
}

// The two columns, in pixels: the left one starts at the margin, the right one ends at the
// window's own margin, and both start at the top margin. The row pitch is the line height
// times the caller's scale.
struct Placement {
    float left_x = 0.0f;
    float right_x = 0.0f;
    float top_y = 0.0f;
    float line_pitch = 0.0f;
};

[[nodiscard]] inline Placement place(float width, float scale, float line_height) {
    Placement out;
    out.left_x = kMarginUnits * scale;
    out.right_x = width - kMarginUnits * scale;
    out.top_y = kMarginUnits * scale;
    // A row is a line of its section's label, so the pitch is the line's own height and nothing
    // is added to it (`debug_screen_sections.cpp` gives every section VBox a 0 separation).
    out.line_pitch = line_height;
    return out;
}

} // namespace debug_screen
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_DEBUG_SCREEN_HPP
