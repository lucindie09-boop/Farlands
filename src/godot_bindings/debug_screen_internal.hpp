#ifndef FARLANDS_GODOT_BINDINGS_DEBUG_SCREEN_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_DEBUG_SCREEN_INTERNAL_HPP

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/string.hpp>

#include <vector>

// The debug screen, native. Replaces the F3 script.
//
// F3 in three sections -- GENERAL, PERFORMANCE and SPECS -- with P replacing the whole page with
// the engine's own performance report. The cadence is the script's: GENERAL and PERFORMANCE are
// recomposed once per simulation tick (20 a second), the frame rate and the two time rows once
// per second-long window, and SPECS once in `_ready`.
//
// The layout maths, the row text and the report's two-column search are copied as they stood, so
// the numbers a screenshot used to show are the numbers this prints.
namespace debug_screen {

// The keys: F3, and P while the screen is up.
inline constexpr const char* kToggleAction = "toggle_debug_screen";
inline constexpr const char* kReportAction = "toggle_perf_report";

// The engine divides its chunks-per-second figure by this interval (2.0 s, hardcoded in
// `src/engine/voxel_engine_report.cpp`), so asking at another rate would make that one number
// lie; every call also resets the phase timers it averages over.
inline constexpr double kReportInterval = 2.0;
// Two columns: the report is ~80 fixed-width lines and a screen holds about 40 rows at the F3
// size, so the layout search reaches two at every GUI scale.
inline constexpr int32_t kReportColumnsMax = 2;
// Pieces a column can hold, made up front: a Label added this frame reports the minimum size of
// its empty self until the tree lays it out, which is how a 78-line report once chose font 16 and
// clipped.
inline constexpr int32_t kReportPartsMax = 24;

// The text in GUI units: 8 is the settings menu's label size and a whole number of pixels at
// every GUI scale (the font is the project's own munro).
inline constexpr double kFontUnits = 8.0;
inline constexpr double kOutlineUnits = 1.0;
inline constexpr double kMarginUnits = 3.0;
inline constexpr double kSectionGapUnits = 5.0;

inline constexpr double kFpsWindow = 1.0;
inline constexpr double kTicksPerSecond = 20.0;
inline constexpr double kReadoutInterval = 1.0 / kTicksPerSecond;
// How many seconds of ticks the "World tick" row averages over: one tick is too noisy at 20
// refreshes a second, and half a second is ~30 ticks at the engine's 60.
inline constexpr double kTickWindow = 0.5;

inline constexpr const char* kFontPath = "res://assets/fonts/munro.ttf";

// A section's title is dimmer than its rows: the break has to read without competing with the
// numbers under it. Functions rather than namespace-scope values: a godot type is not a static
// here, however plainly Color is spelled.
[[nodiscard]] inline godot::Color row_color() {
    return godot::Color(1.0F, 1.0F, 1.0F, 1.0F);
}
[[nodiscard]] inline godot::Color heading_color() {
    return godot::Color(0.70F, 0.74F, 0.80F, 1.0F);
}
[[nodiscard]] inline godot::Color outline_color() {
    return godot::Color(0.0F, 0.0F, 0.0F, 0.85F);
}

// What the Entities row counts, by group: a crowd body is in `goblin`, a stack on the ground is in
// `dropped_item`. A new countable joins its own group and is listed here.
inline constexpr const char* kEntityGroups[] = {"goblin", "dropped_item"};

// One `--- Title ---` section of the report and the rows under it.
struct ReportRun {
    godot::String title;
    std::vector<godot::String> rows;
};

} // namespace debug_screen

#endif // FARLANDS_GODOT_BINDINGS_DEBUG_SCREEN_INTERNAL_HPP
