#ifndef FARLANDS_UI_DEBUG_SCREEN_HPP
#define FARLANDS_UI_DEBUG_SCREEN_HPP

// -----------------------------------------------------------------------------
// The F3 screen's layout and its words, without a window.
//
// The game builds the screen from three sections: GENERAL (how the game is running),
// PERFORMANCE (what this frame costs) and SPECS (what the machine is)
// (`src/godot_bindings/debug_screen.cpp`, `debug_screen_readings.cpp`,
// `debug_screen_sections.cpp`). The left column holds GENERAL over PERFORMANCE, the right
// column holds SPECS, and every row prints as `Label: value`. The P page replaces all three
// with the report page: two fixed half-width columns, the report from the left margin and
// the right column ending at the right margin with its rows mirrored
// (`debug_screen_report.cpp`). This header is that shape and nothing else: the section
// order, the rows each one holds, the columns' x positions and the line pitch at 1x. The
// drawing and the numbers are `src/client/ui/vk_hud_debug.cpp`'s.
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
enum class Section : std::uint8_t {
    kGeneral = 0,
    kPerformance = 1,
    kSpecs = 2,
    kCount = 3,
};

inline constexpr int32_t kSectionCount = 3;
// The widest section's row count: a caller can hold every section's rows in one array of this
// size without asking which section it is drawing.
inline constexpr int32_t kMaxRows = 7;

// The layout's own units, at 1x (`debug_screen_internal.hpp`): the screen's margin from the
// edge and the gap between sections (and between the report page's two columns). The game draws
// at the HUD's interface scale, so a drawing multiplies these by that scale. There is no row
// pitch here: a section's rows are consecutive lines of one label, so they stand exactly one
// font line apart.
inline constexpr float kMarginUnits = 3.0f;
inline constexpr float kSectionGapUnits = 5.0f;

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
inline constexpr int32_t kSpecsRowCount = 4;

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
                "FPS", "XYZ", "Speed", "Time", "Biome", "Entities", "RD"};
            return row >= 0 && row < kGeneralRowCount ? kLabels[row] : "";
        }
        case Section::kPerformance: {
            static constexpr const char* kLabels[kPerformanceRowCount] = {
                "Frame", "CPU time", "GPU time", "CPU", "GPU", "VRAM", "Mem"};
            return row >= 0 && row < kPerformanceRowCount ? kLabels[row] : "";
        }
        case Section::kSpecs: {
            static constexpr const char* kLabels[kSpecsRowCount] = {"CPU", "GPU", "RAM", "Version"};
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

// The report page's right column mirrors each row (`debug_screen_report.cpp::mirror_report_line`):
// the value first, then the name and its colon ending at the right wall.
[[nodiscard]] inline std::string format_row_mirrored(const std::string& label,
                                                     const std::string& value) {
    return (value.empty() ? std::string("-") : value) + "  " + label + ":";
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

// The report page's two fixed columns (`debug_screen_report.cpp::layout_report`): each a half
// slot of the usable width with the section gap between them, the left one starting at the left
// margin and the right one ending at the right margin. The right column draws right-aligned to
// `right_x`, so the page spans the screen and nothing slides sideways as numbers change width.
struct ReportPlacement {
    float left_x = 0.0f;
    float right_x = 0.0f;
    float top_y = 0.0f;
    float gap = 0.0f;
    float slot_width = 0.0f;
    float line_pitch = 0.0f;
};

[[nodiscard]] inline ReportPlacement place_report(float width, float scale, float line_height) {
    ReportPlacement out;
    out.left_x = kMarginUnits * scale;
    out.right_x = width - kMarginUnits * scale;
    out.top_y = kMarginUnits * scale;
    out.gap = kSectionGapUnits * scale;
    out.line_pitch = line_height;
    const float usable = width - 2.0f * kMarginUnits * scale;
    out.slot_width = (usable - out.gap) / 2.0f;
    return out;
}

} // namespace debug_screen
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_DEBUG_SCREEN_HPP
