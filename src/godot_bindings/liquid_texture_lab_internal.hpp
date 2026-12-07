#ifndef FARLANDS_GODOT_BINDINGS_LIQUID_TEXTURE_LAB_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_LIQUID_TEXTURE_LAB_INTERNAL_HPP

// The lab's own constants, in one place because the panel builder, the playback and
// the save/load half all read the same tables. Everything here is `constexpr` over POD
// types only: no godot-cpp type may be a namespace-scope static (its constructor calls
// into the extension table before `gdextension_init` has run and crashes the load).
namespace VoxelEngine::liquid_lab {

inline constexpr const char* kSaveDir = "user://liquids";
inline constexpr const char* kFontPath = "res://assets/fonts/munro.ttf";
// UIArt stays GDScript: its 9-slice art is shared with the makers and the settings
// menu, and a second copy of the slicing is what would drift. Called through the
// Script resource, exactly as the script's `preload` did.
inline constexpr const char* kUiArtPath = "res://scripts/ui_art.gd";
inline constexpr const char* kSettingsMenuPath = "/root/Main/HUD/SettingsMenu";
inline constexpr const char* kPlayerPath = "/root/Main/Player";
inline constexpr const char* kChunkManagerPath = "/root/Main/ChunkManager";
inline constexpr const char* kAnimatorPath = "/root/LiquidAnimator";

// Frames are held for `frame_time` game ticks, the same clock the world animator runs.
inline constexpr double kTickRate = 20.0;
// The row label's column: wide enough for `Scroll every N frames` at 13 px, so every
// slider starts at the same x and the labels sit flush with the sections.
inline constexpr double kRowLabelW = 140.0;
inline constexpr int32_t kThumbnails = 8;
inline constexpr double kDebounceSeconds = 0.12;

struct SliderRow {
    const char* key;
    const char* label;
    double low;
    double high;
    double step;
    bool integral;
};

struct CheckRow {
    const char* key;
    const char* label;
};

// 8 shape rows + loop window + 10 automaton rows + used stops + posterize = 21 sliders,
// which is what `probes/probe_liquid_lab.gd` holds the panel to.
inline constexpr SliderRow kIntRows[] = {
    {"resolution", "Resolution", 4.0, 256.0, 1.0, true},
    {"frames", "Frames", 1.0, 256.0, 1.0, true},
    {"frame_time", "Hold (ticks)", 1.0, 40.0, 1.0, true},
    {"interpolate", "Sub-frames", 1.0, 8.0, 1.0, true},
    {"warmup_steps", "Warm-up steps", 0.0, 400.0, 5.0, true},
    {"steps_per_frame", "Steps per frame", 0.0, 8.0, 1.0, true},
    {"shift_rows", "Scroll rows", -16.0, 16.0, 1.0, true},
    {"shift_period", "Scroll every N frames", 1.0, 32.0, 1.0, true},
    {"loop_window", "Blend window (frames)", 1.0, 32.0, 1.0, true},
};

inline constexpr SliderRow kFloatRows[] = {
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
};

inline constexpr SliderRow kRampRows[] = {
    {"ramp_stops", "Used stops", 2.0, 4.0, 1.0, true},
    {"posterize", "Posterize (0 = off)", 0.0, 16.0, 1.0, true},
};

inline constexpr CheckRow kCheckRows[] = {
    {"flow_box", "2x2 flow window"},
    {"wrap", "Wrap (torus, no seams)"},
};

// The loop rows get their own section: they are about the strip as a whole, not about
// the automaton.
inline constexpr CheckRow kLoopChecks[] = {
    {"loop", "Loop (last frame repeats the first)"},
};

inline constexpr const char* kKernels[] = {"row", "box", "warp", "plus"};
inline constexpr const char* kStyles[] = {"water", "lava", "acid"};
inline constexpr const char* kTargets[] = {"water", "lava", "acid"};

}  // namespace VoxelEngine::liquid_lab

#endif  // FARLANDS_GODOT_BINDINGS_LIQUID_TEXTURE_LAB_INTERNAL_HPP
