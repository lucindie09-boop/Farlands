#ifndef FARLANDS_UI_TITLE_WIND_HPP
#define FARLANDS_UI_TITLE_WIND_HPP

// -----------------------------------------------------------------------------
// The plate behind the title screen, and the wind that lifts its squares.
//
// The game (`src/godot_bindings/title_screen_scrim.cpp`) draws the scrim as a grid of SQUARES:
// one cell size on both axes, a tone sampled once per cell and filled flat, a little per-square
// noise keyed on (col, row) so the plate reads as a surface, and a wind that every so often
// lifts one square and carries it right, leaving the world showing through the hole until it
// fades back in.
//
// This is that rule as arithmetic: the cell size from the height, the tone's smoothstep ramp,
// the noise hash, the emit clock, the lifts with their own life and the heal that fades a hole
// shut. The colours and the drawing are the caller's, because a `Color` is the engine's type.
//
// The numbers are the game's (`title_screen_internal.hpp`), named as they were.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace farlands::ui::title_wind {

inline constexpr float kPlateAlpha = 0.58f;
inline constexpr float kColumn = 200.0f;   // the plate's reach past the margin, in units
inline constexpr float kPlateTail = 36.0f;
inline constexpr float kNoiseAlpha = 0.06f;
inline constexpr float kLiftEvery = 0.09f;  // seconds between two launches
inline constexpr float kLiftLife = 1.1f;
inline constexpr float kLiftFade = 0.45f;  // the share of the life it fades over
inline constexpr float kLiftCellsPerSec = 7.0f;
inline constexpr float kLiftDrift = 1.2f;
inline constexpr float kHealTime = 0.5f;
// How many squares may be in the air at once, and how many holes may be healing. The emit clock
// can outrun neither: a launch skips a square that is up or healing.
inline constexpr int32_t kMaxLifts = 48;
inline constexpr int32_t kMaxHeals = 48;

// One cell's side, in pixels: square by construction, whole pixels, and the same on both axes.
[[nodiscard]] inline float cell_size(float height) {
    const float size = std::round(height / 40.0f);
    return size < 2.0f ? 2.0f : size;
}

// A stable 0..1 for a cell: the noise has to be the same every build, or the plate would
// reshuffle on a window resize.
[[nodiscard]] inline float hash01(int32_t x, int32_t y) {
    int64_t h = static_cast<int64_t>(x) * 374761393 + static_cast<int64_t>(y) * 668265263;
    h = (h ^ (h >> 13)) * 1274126177;
    h = h ^ (h >> 16);
    return static_cast<float>(h & 0x7fffffff) / 2147483647.0f;
}

// The tone at a point, as an alpha: one plate, from the left edge to nothing just past the
// column, eased at both ends so the labels sit on the full strength and the last of it
// disappears past the buttons.
[[nodiscard]] inline float scrim_shade(float x, float margin, float scale) {
    const float reach = (margin + kColumn + kPlateTail) * scale;
    float t = reach > 0.0f ? x / reach : 1.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    // smoothstep(0, 1, t)
    const float eased = t * t * (3.0f - 2.0f * t);
    return kPlateAlpha * (1.0f - eased);
}

// One square's own share of the noise, scaled by the plate so the lit end is not noisy and the
// dark end is not patchy.
[[nodiscard]] inline float jitter_at(int32_t col, int32_t row, float shade) {
    const float base = shade / kPlateAlpha;
    const float amount = kNoiseAlpha * (base < 0.0f ? 0.0f : (base > 1.0f ? 1.0f : base));
    return (hash01(col, row) * 2.0f - 1.0f) * amount;
}

// One square in the air: where it left, how fast it is carried, and how far along it is.
struct Lift {
    int32_t index = -1;
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float alpha = 0.0f;
    float age = 0.0f;
};

struct Heal {
    int32_t index = -1;
    float age = 0.0f;
};

// The wind's state: what is up, what is healing, the grid, and the two clocks. `margin` and
// `scale` are the layout's own numbers, so a square is only launched where the plate has tone.
struct Wind {
    Lift lifts[kMaxLifts];
    Heal heals[kMaxHeals];
    int32_t lift_count = 0;
    int32_t heal_count = 0;
    int32_t grid_w = 0;
    int32_t grid_h = 0;
    float cell = 2.0f;
    float margin = 40.0f;
    float scale = 1.0f;
    float emit = 0.0f;
    uint32_t seed = 0x717E5711u;
};

[[nodiscard]] inline uint32_t next_random(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

[[nodiscard]] inline float random_unit(uint32_t& state) {
    return static_cast<float>(next_random(state) & 0xFFFFFFu) / 16777215.0f;
}

[[nodiscard]] inline bool lifted(const Wind& wind, int32_t index) {
    for (int32_t i = 0; i < wind.lift_count; ++i) {
        if (wind.lifts[i].index == index) return true;
    }
    return false;
}

[[nodiscard]] inline bool healing(const Wind& wind, int32_t index) {
    for (int32_t i = 0; i < wind.heal_count; ++i) {
        if (wind.heals[i].index == index) return true;
    }
    return false;
}

// How much of a hole's tone has come back: 0 at once, 1 after the heal.
[[nodiscard]] inline float heal_share(const Wind& wind, int32_t index) {
    for (int32_t i = 0; i < wind.heal_count; ++i) {
        if (wind.heals[i].index != index) continue;
        const float share = wind.heals[i].age / kHealTime;
        return share < 0.0f ? 0.0f : (share > 1.0f ? 1.0f : share);
    }
    return 1.0f;
}

// Rebuild the grid for a window: the cells are a function of the height, so a resize changes
// every one of them. Flights are dropped rather than teleported, and the plate refills within a
// second.
inline void build(Wind& wind, float width, float height) {
    wind.cell = cell_size(height);
    wind.grid_w = static_cast<int32_t>(std::ceil(width / wind.cell));
    if (wind.grid_w < 1) wind.grid_w = 1;
    wind.grid_h = static_cast<int32_t>(std::ceil(height / wind.cell));
    if (wind.grid_h < 1) wind.grid_h = 1;
    wind.lift_count = 0;
    wind.heal_count = 0;
}

// One square off the plate, given a velocity: picks over the whole plate rather than along an
// edge, so the wind arrives from everywhere at once. A square already up, or still fading back,
// is skipped, so the plate never tears open; a square past the plate's reach has no tone to
// lift, so it is skipped too.
inline void launch_one(Wind& wind) {
    if (wind.grid_w <= 0 || wind.grid_h <= 0) return;
    if (wind.lift_count >= kMaxLifts) return;
    for (int32_t attempt = 0; attempt < 8; ++attempt) {
        const int32_t col = static_cast<int32_t>(next_random(wind.seed) %
                                                 static_cast<uint32_t>(wind.grid_w));
        const int32_t row = static_cast<int32_t>(next_random(wind.seed) %
                                                 static_cast<uint32_t>(wind.grid_h));
        const int32_t index = row * wind.grid_w + col;
        if (lifted(wind, index) || healing(wind, index)) continue;
        const float shade = scrim_shade((static_cast<float>(col) + 0.5f) * wind.cell,
                                        wind.margin, wind.scale);
        if (shade <= 0.02f) continue;
        const float speed = wind.cell * kLiftCellsPerSec * (0.7f + random_unit(wind.seed) * 0.6f);
        const float drift = wind.cell * kLiftDrift * (random_unit(wind.seed) * 2.0f - 1.0f);
        Lift& lift = wind.lifts[wind.lift_count++];
        lift.index = index;
        lift.x = static_cast<float>(col) * wind.cell;
        lift.y = static_cast<float>(row) * wind.cell;
        lift.vx = speed;
        lift.vy = drift;
        lift.alpha = shade;
        lift.age = 0.0f;
        return;
    }
}

// One step, corrected for the delta rather than for a frame count: a square's life is in
// seconds, so a hitch moves it further rather than for longer.
inline void advance(Wind& wind, double delta) {
    const float step = static_cast<float>(delta);
    for (int32_t i = wind.heal_count - 1; i >= 0; --i) {
        wind.heals[i].age += step;
        if (wind.heals[i].age >= kHealTime) {
            wind.heals[i] = wind.heals[wind.heal_count - 1];
            --wind.heal_count;
        }
    }
    for (int32_t i = wind.lift_count - 1; i >= 0; --i) {
        Lift& lift = wind.lifts[i];
        lift.age += step;
        if (lift.age >= kLiftLife) {
            const int32_t index = lift.index;
            wind.lifts[i] = wind.lifts[wind.lift_count - 1];
            --wind.lift_count;
            if (wind.heal_count < kMaxHeals) {
                wind.heals[wind.heal_count].index = index;
                wind.heals[wind.heal_count].age = 0.0f;
                ++wind.heal_count;
            }
            continue;
        }
        lift.x += lift.vx * step;
        lift.y += lift.vy * step;
    }
    wind.emit += step;
    while (wind.emit >= kLiftEvery) {
        wind.emit -= kLiftEvery;
        launch_one(wind);
    }
}

// A lifted square's fade: whole for most of the flight, then out over the last of it.
[[nodiscard]] inline float lift_fade(const Lift& lift) {
    const float left = kLiftLife - lift.age;
    const float span = kLiftLife * kLiftFade;
    if (left >= span) return 1.0f;
    if (left <= 0.0f) return 0.0f;
    return left / span;
}

}  // namespace farlands::ui::title_wind

#endif  // FARLANDS_UI_TITLE_WIND_HPP
