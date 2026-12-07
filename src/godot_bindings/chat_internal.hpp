#ifndef FARLANDS_GODOT_BINDINGS_CHAT_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_CHAT_INTERNAL_HPP

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cmath>
#include <limits>

// The chat box's numbers and its lookup tables, shared by the files the port is split
// across. The colours are functions rather than constants: a godot::Color at namespace
// scope is a godot-cpp type built before the extension's init, which is the one thing
// this tree never allows.
namespace chat_detail {

inline constexpr int kMaxMessages = 100;
inline constexpr int kLogFontSize = 20;
inline constexpr int kInputFontSize = 22;
inline constexpr double kInputHeight = 40.0;
inline constexpr double kInputWidthRatio = 1.0;
inline constexpr double kHMargin = 8.0;
// How long Tab (or Up) has to be held before the completion cycles by itself.
inline constexpr double kTabCycleDelay = 0.1875;
inline constexpr int kHistorySize = 64;
inline constexpr int kSummonMax = 500;
// A guard against a file that is not a building at all, not a budget: real builds pass.
inline constexpr int kPasteMaxCells = 2000000;
// Ring 54 of a 16-block walk, the last ring the search's 12,000-probe budget covers whole.
inline constexpr int kBiomeSearchRadiusFallback = 864;
inline constexpr int kClockMinutesPerDay = 1440;
inline constexpr int kTextContentMarginLeft = 12;
inline constexpr int kTextContentMarginTop = 6;

inline godot::Color color_system() {
    return godot::Color(1.0, 0.85, 0.4);
}
inline godot::Color color_player() {
    return godot::Color(1, 1, 1);
}
inline godot::Color color_error() {
    return godot::Color(1.0, 0.45, 0.45);
}
inline godot::Color color_success() {
    return godot::Color(0.6, 0.95, 0.6);
}
inline godot::Color color_shadow() {
    return godot::Color(0.09, 0.09, 0.09);
}

// A line with no place in it: the chat's own `Vector3.INF`.
inline godot::Vector3 no_spot() {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    return godot::Vector3(kInf, kInf, kInf);
}

struct NamedNumber {
    const char* name;
    double value;
};

struct NamedTool {
    const char* name;
    const char* tool;
};

// /time set's names, in the order a day reaches them: day_time 0 is midnight and 0.5 noon,
// so day is the 0.35 a world opens on and night is its mirror.
inline constexpr NamedNumber kTimeOfDay[] = {
    {"dawn", 0.25}, {"day", 0.35},    {"noon", 0.5},
    {"dusk", 0.75}, {"night", 0.85},  {"midnight", 0.0},
};
inline constexpr const char* kBiomeNames[] = {"ocean", "hills", "plains"};
inline constexpr const char* kTimeVerbs[] = {"set", "speed"};
inline constexpr const char* kPasteKeywords[] = {"undo", "fluids", "gaps", "air", "strict"};
// /summon's mobs, by the name the command takes, to the ToolLoader tool that makes one.
// Every mob is the same tool: the body's data/mobs.json entry decides the rest, so nothing
// here knows what a goblin is.
inline constexpr NamedTool kMobs[] = {{"goblin", "goblin"}, {"zombie", "goblin"}};

inline constexpr const char* kCommands[] = {
    "/help",     "/give",     "/tp",       "/up",        "/coords",     "/fly",
    "/time",     "/locatebiome", "/summon", "/clearmobs", "/spikes",   "/paste",
    "/clearchat", "/clearinv", "/version", "/genstats",  "/squish",    "/texturepack",
    "/testicons",
};

// `wrapf(degrees, -180, 180)`: the yaw /coords prints and /tp reads back.
inline double wrap_degrees(double degrees) {
    double wrapped = std::fmod(degrees + 180.0, 360.0);
    if (wrapped < 0.0) {
        wrapped += 360.0;
    }
    return wrapped - 180.0;
}

}  // namespace chat_detail

#endif // FARLANDS_GODOT_BINDINGS_CHAT_INTERNAL_HPP
