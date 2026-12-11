#ifndef FARLANDS_RENDER_LIQUID_LAB_STATE_HPP
#define FARLANDS_RENDER_LIQUID_LAB_STATE_HPP

// -----------------------------------------------------------------------------
// The Liquid Texture Lab as data: its rows, its ranges and the three rules that decide
// what a tuned strip becomes.
//
// The game's half is `LiquidTextureLab` (`src/godot_bindings/liquid_texture_lab*.cpp`): an
// authoring panel with thirty rows over the generator in `render/liquid_texture.hpp`, three
// previews, eight frame thumbnails, and three ways out -- Save (a strip plus a json sidecar),
// Live (the frames pushed into the world's texture layer) and Bind (saved under the liquid's
// own name for the animator to read on launch).
//
// This header is the panel's table and the three decisions, engine-free so a test can pin
// them: what a row is, where the panel puts it, which file a named strip becomes, and whether
// this build can push a strip into the world at all.
//
// What V1 does not have: the panel itself is drawn by the settings menu, and the world's
// liquid layer is the static atlas row, so a live push is refused by measuring the two widths
// rather than by flipping compression off, which is what the game had to do.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace VoxelEngine::liquid_lab {

// The game's own paths and panel constants (`liquid_texture_lab_internal.hpp`), kept
// unchanged: a port that moves a number moves the panel's layout with it.
inline constexpr const char* kSaveDir = "user://liquids";
inline constexpr const char* kDefaultName = "water_anim";
inline constexpr double kDebounceSeconds = 0.12;
inline constexpr int32_t kThumbnails = 8;
inline constexpr double kRowLabelUnits = 140.0;
inline constexpr double kPreviewW = 140.0;
inline constexpr double kPreviewH = 110.0;
inline constexpr double kThumbSize = 32.0;
inline constexpr double kRowPitch = 24.0;

// One slider. `integral` is a whole-number row: the knob lands on integers, and the label
// prints no decimals.
struct SliderRow {
    const char* key;
    const char* label;
    double low;
    double high;
    double step;
    bool integral;
};

// One checkbox.
struct CheckRow {
    const char* key;
    const char* label;
};

// The panel's sliders in its own order: the nine shape rows (eight, plus the loop window),
// the ten automaton rows, then the two ramp rows. The game builds these from three tables
// (`kIntRows`, `kFloatRows`, `kRampRows`) and concatenates them, so this is the same list
// flattened -- one table, one order, twenty-one rows.
inline constexpr SliderRow kSliders[] = {
    {"resolution", "Resolution", 4.0, 256.0, 1.0, true},
    {"frames", "Frames", 1.0, 256.0, 1.0, true},
    {"frame_time", "Hold (ticks)", 1.0, 40.0, 1.0, true},
    {"interpolate", "Sub-frames", 1.0, 8.0, 1.0, true},
    {"warmup_steps", "Warm-up steps", 0.0, 400.0, 5.0, true},
    {"steps_per_frame", "Steps per frame", 0.0, 8.0, 1.0, true},
    {"shift_rows", "Scroll rows", -16.0, 16.0, 1.0, true},
    {"shift_period", "Scroll every N frames", 1.0, 32.0, 1.0, true},
    {"loop_window", "Blend window (frames)", 1.0, 32.0, 1.0, true},
    {"surface_divisor", "Neighbour divisor", 1.0, 16.0, 0.05, false},
    {"flow_coupling", "Flow coupling", 0.0, 1.0, 0.01, false},
    {"flow_gain", "Surge into flow", 0.0, 0.2, 0.001, false},
    {"surge_decay", "Surge decay", 0.0, 0.5, 0.005, false},
    {"excite_chance", "Excite chance", 0.0, 0.2, 0.001, false},
    {"excite_strength", "Excite strength", 0.0, 4.0, 0.05, false},
    {"warp_shift", "Warp offset", 0.0, 4.0, 0.1, false},
    {"field_scale", "Field scale", 0.0, 4.0, 0.01, false},
    {"ramp_curve", "Ramp curve (gamma)", 0.1, 4.0, 0.05, false},
    {"grain", "Static grain", 0.0, 0.4, 0.01, false},
    {"ramp_stops", "Used stops", 2.0, 4.0, 1.0, true},
    {"posterize", "Posterize (0 = off)", 0.0, 16.0, 1.0, true},
};

inline constexpr int32_t kSliderCount =
    static_cast<int32_t>(sizeof(kSliders) / sizeof(kSliders[0]));

// The two automaton switches, then the loop row in its own section.
inline constexpr CheckRow kChecks[] = {
    {"flow_box", "2x2 flow window"},
    {"wrap", "Wrap (torus, no seams)"},
};
inline constexpr CheckRow kLoopChecks[] = {
    {"loop", "Loop (last frame repeats the first)"},
};
inline constexpr int32_t kCheckCount = static_cast<int32_t>(sizeof(kChecks) / sizeof(kChecks[0]));
inline constexpr int32_t kLoopCheckCount =
    static_cast<int32_t>(sizeof(kLoopChecks) / sizeof(kLoopChecks[0]));

// The three option buttons' items, in the game's order.
inline constexpr const char* kKernels[] = {"row", "box", "warp", "plus"};
inline constexpr const char* kStyles[] = {"water", "lava", "acid"};
inline constexpr const char* kTargets[] = {"water", "lava", "acid"};
inline constexpr int32_t kKernelCount = 4;
inline constexpr int32_t kStyleCount = 3;
inline constexpr int32_t kTargetCount = 3;

// The sliders grouped the way the panel draws them: the shape rows, the automaton's own
// rows, then the two look rows. `first` is an index into `kSliders`.
struct Section {
    const char* title;
    int32_t first;
    int32_t count;
};
inline constexpr Section kSections[] = {
    {"Shape", 0, 9},
    {"Physics", 9, 10},
    {"Look", 19, 2},
};
inline constexpr int32_t kSectionCount =
    static_cast<int32_t>(sizeof(kSections) / sizeof(kSections[0]));

// The row at a flat index, or null past the end.
[[nodiscard]] inline const SliderRow* slider_at(int32_t index) {
    if (index < 0 || index >= kSliderCount) return nullptr;
    return &kSliders[index];
}

// The row a settings key names, or null.
[[nodiscard]] inline const SliderRow* slider_by_key(const char* key) {
    if (key == nullptr) return nullptr;
    for (int32_t i = 0; i < kSliderCount; ++i) {
        const char* a = kSliders[i].key;
        const char* b = key;
        while (*a != '\0' && *a == *b) {
            ++a;
            ++b;
        }
        if (*a == '\0' && *b == '\0') return &kSliders[i];
    }
    return nullptr;
}

// The value a knob lands on: clamped to the row's range, then snapped to its step from the
// row's own low end -- never from zero, or a row that starts at 0.1 would land off its marks.
[[nodiscard]] inline double snapped(const SliderRow& row, double value) {
    const double clamped = std::clamp(value, row.low, row.high);
    if (row.step <= 0.0) return clamped;
    const double steps = std::round((clamped - row.low) / row.step);
    const double landed = row.low + steps * row.step;
    const double inside = std::clamp(landed, row.low, row.high);
    return row.integral ? std::round(inside) : inside;
}

// A name with its edges trimmed. A strip's name is what the player typed, and a name of
// only spaces is no name at all.
[[nodiscard]] inline std::string trimmed(std::string_view text) {
    size_t first = 0;
    size_t last = text.size();
    const auto space = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    while (first < last && space(text[first])) ++first;
    while (last > first && space(text[last - 1])) --last;
    return std::string(text.substr(first, last - first));
}

// The name a strip is saved under: the trimmed name, or the game's own fallback.
[[nodiscard]] inline std::string save_base(std::string_view name) {
    const std::string trimmed_name = trimmed(name);
    return trimmed_name.empty() ? std::string(kDefaultName) : trimmed_name;
}

// Where a named strip's two files go: V1 writes the pixels as `.rgba` (the game wrote a
// png) and the settings as the same `.json` sidecar the game wrote.
[[nodiscard]] inline std::string strip_path(const std::string& base, const char* extension) {
    std::string path = std::string(kSaveDir) + "/" + base;
    if (extension != nullptr && extension[0] != '\0') {
        path += ".";
        path += extension;
    }
    return path;
}

// The frame after `frame`. A looping strip's last frame IS the first frame's image, so the
// frame after it is index 1: showing index 0 again would hold that image for two frame
// times, which is the visible hitch at the seam. This is the game's own rule, and the one
// V1's animator plays.
[[nodiscard]] inline int32_t next_frame(int32_t frame, int32_t frames, bool looped) {
    if (frames <= 1) return 0;
    const int32_t next = frame + 1;
    if (next < frames) return next;
    return looped ? 1 : 0;
}

// Whether a strip of `strip_width` cells can go into the world's layer of `layer_width`.
// V1's liquid layer is the atlas row the chunk shader samples, so the two have to be the
// same size; the game's own refusal was about a compressed layer, which V1 has not.
[[nodiscard]] inline bool live_fits(int32_t layer_width, int32_t strip_width) {
    return layer_width > 0 && layer_width == strip_width;
}

// The sentence the Live row answers with, either way.
[[nodiscard]] inline std::string live_answer(int32_t layer_width, int32_t strip_width) {
    if (live_fits(layer_width, strip_width)) {
        return "Live: the strip's " + std::to_string(strip_width) + " px goes into the world's " +
               std::to_string(layer_width) + " px layer";
    }
    return "Live refused: the world's layer is " + std::to_string(layer_width) +
           " px, the strip is " + std::to_string(strip_width);
}

}  // namespace VoxelEngine::liquid_lab

#endif  // FARLANDS_RENDER_LIQUID_LAB_STATE_HPP
