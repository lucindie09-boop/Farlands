#ifndef FARLANDS_DAY_NIGHT_CYCLE_HPP
#define FARLANDS_DAY_NIGHT_CYCLE_HPP
#include <cmath>
#include <algorithm>

#include "core/base_types.hpp"

namespace VoxelEngine {

// godot::Color::lerp, written out once: linear per channel, alpha included, no
// clamp on the weight. The colour type in core/base_types.hpp is a POD with no
// methods (it is the shape the boundary converts), so the blend lives here where
// the only caller is.
[[nodiscard]] inline farlands::Color lerp_color(farlands::Color from, farlands::Color to,
                                                float weight) {
    return farlands::Color{from.r + (to.r - from.r) * weight,
                           from.g + (to.g - from.g) * weight,
                           from.b + (to.b - from.b) * weight,
                           from.a + (to.a - from.a) * weight};
}

#ifndef FARLANDS_SMOOTHSTEP_DEFINED
#define FARLANDS_SMOOTHSTEP_DEFINED
inline float smoothstep(float edge0, float edge1, float x) {
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
#endif

// The hour of the world: two clocks, a blend, and the colours the sky, the sun
// and the ground light are drawn with. Every colour and vector here is
// farlands::, so the cycle can be built, read and tested without the engine;
// EnvironmentController converts once at the boundary.
class DayNightCycle {
public:
    void update(double delta) {
        if (enabled) {
            time += delta / duration;
            if (time >= 1.0) {
                time -= 1.0;
            }
            moon_time += delta / (duration * 8.0);
            if (moon_time >= 1.0) {
                moon_time -= 1.0;
            }
        }
    }

    [[nodiscard]] float get_sun_elevation() const {
        if (!enabled) return 1.0f;
        return std::sin(static_cast<float>(time - 0.25) * 3.14159265f * 2.0f);
    }

    [[nodiscard]] float get_moon_phase() const {
        if (!enabled) return 0.5f;
        return static_cast<float>(moon_time);
    }

    [[nodiscard]] float get_blend() const {
        if (!enabled) return 1.0f;
        const float elevation = get_sun_elevation();
        return std::clamp((elevation + 0.08f) / 0.16f, 0.0f, 1.0f);
    }

    [[nodiscard]] float get_sky_intensity() const {
        if (!enabled) return day_intensity;
        const float blend = get_blend();
        return night_intensity + (day_intensity - night_intensity) * blend;
    }

    [[nodiscard]] farlands::Color get_sky_color() const {
        if (!enabled) return day_color;
        const float blend = get_blend();
        const float elevation = get_sun_elevation();
        float derivative = std::cos(static_cast<float>(time - 0.25) * 3.14159265f * 2.0f);
        float abs_el = std::abs(elevation);
        bool is_sunrise = (derivative > 0.0f && abs_el < 0.15f && time < 0.5f);
        bool is_sunset = (derivative < 0.0f && abs_el < 0.15f && time > 0.5f);
        bool is_dawn_dusk = is_sunrise || is_sunset;

        if (is_dawn_dusk) {
            float dawn_dusk_t = std::clamp(1.0f - abs_el / 0.15f, 0.0f, 1.0f);
            if (is_sunrise) {
                return lerp_color(lerp_color(night_color, dawn_color, dawn_dusk_t), day_color, blend);
            } else {
                return lerp_color(lerp_color(night_color, dusk_color, dawn_dusk_t), day_color, blend);
            }
        }
        return lerp_color(night_color, day_color, blend);
    }

    // The same raw horizon the sky and fog use. There is deliberately no
    // dawn/dusk override: the fog edge cannot pick a colour the sky is not drawing.
    [[nodiscard]] farlands::Color get_horizon_color() const {
        if (!enabled) return day_horizon_color;
        return lerp_color(night_horizon_color, day_horizon_color, get_blend());
    }

    // The sun's own warm light, used for the sun light, the fog edge and the
    // scatter: a warm CREAM even at the zenith (1.0, 0.85, 0.60), warming to
    // orange as the sun drops, and exactly orange by the horizon. The world's
    // sky-lit tint is the neutral curve below, not this one.
    [[nodiscard]] farlands::Color get_sun_color() const {
        if (!enabled) return day_color;
        const float elevation = get_sun_elevation();
        float horizon_factor = std::clamp(1.0f - std::abs(elevation) * 2.0f, 0.0f, 1.0f);
        const farlands::Color warm_sun{1.0f, 0.60f, 0.18f, 1.0f};
        const farlands::Color zenith_sun{1.0f, 0.85f, 0.60f, 1.0f};
        return lerp_color(zenith_sun, warm_sun, horizon_factor * horizon_factor);
    }

    // The world's sky-light tint, and it is WHITE at every hour. This used to
    // warm toward the sun's orange as the sun reached the horizon, which
    // multiplied every grass, sand and stone face by it and turned the ground
    // yellow at sunrise and sunset. The sun's own warmth still reaches the sky,
    // its disc and the fog's glow through get_sun_color(); the surfaces are not
    // tinted by the height of the sun any more.
    // EnvironmentController hands this to the terrain, water and every item (the
    // body included) as `sky_light_warmth`, and probes/probe_body_light.gd reads
    // it off both materials, at noon and at the horizon.
    [[nodiscard]] farlands::Color get_sun_color_neutral() const {
        return farlands::Color{1.0f, 1.0f, 1.0f, 1.0f};
    }

    [[nodiscard]] farlands::Vec3 get_sun_direction() const {
        float angle = static_cast<float>(time - 0.25) * 3.14159265f * 2.0f;
        return farlands::Vec3{std::cos(angle), std::sin(angle), 0.0f};
    }

    [[nodiscard]] farlands::Vec3 get_moon_direction() const {
        return -get_sun_direction();
    }

    [[nodiscard]] float get_ambient_intensity() const {
        if (!enabled) return day_intensity * 0.4f;
        const float blend = get_blend();
        float night_ambient = night_intensity * 0.15f;
        float day_ambient = day_intensity * 0.42f;
        return night_ambient + (day_ambient - night_ambient) * blend;
    }

    [[nodiscard]] farlands::Color get_ambient_color() const {
        if (!enabled) return farlands::Color{1.0f, 1.0f, 1.0f, 1.0f};
        const float elevation = get_sun_elevation();
        const float blend = get_blend();
        const farlands::Color sky_ambient_day{1.0f, 1.0f, 1.0f, 1.0f};
        const farlands::Color sky_ambient_night{0.0f, 0.0f, 0.0f, 1.0f};
        const farlands::Color sky_ambient = lerp_color(sky_ambient_night, sky_ambient_day, blend);
        const farlands::Color ground_ambient_day{1.0f, 1.0f, 1.0f, 1.0f};
        const farlands::Color ground_ambient_night{0.0f, 0.0f, 0.0f, 1.0f};
        const farlands::Color ground_ambient =
            lerp_color(ground_ambient_night, ground_ambient_day, blend);
        float ground_factor = std::clamp(elevation * 0.5f + 0.5f, 0.0f, 1.0f);
        return lerp_color(sky_ambient, ground_ambient, ground_factor * 0.3f);
    }

    [[nodiscard]] float get_sky_turbidity() const {
        if (!enabled) return 0.25f;
        const float elevation = get_sun_elevation();
        float sunset_turbidity = smoothstep(0.0f, 0.5f, 1.0f - std::abs(elevation)) * 0.4f;
        return 0.25f + sunset_turbidity;
    }

    [[nodiscard]] float get_fog_scatter() const {
        if (!enabled) return 0.0f;
        const float elevation = get_sun_elevation();
        return smoothstep(0.0f, 0.4f, 1.0f - std::abs(elevation)) * 0.6f;
    }

    [[nodiscard]] double get_raw_time() const { return time; }
    [[nodiscard]] double get_moon_time() const { return moon_time; }

    void set_enabled(bool v) { enabled = v; }
    [[nodiscard]] bool get_enabled() const { return enabled; }

    void set_time(double t) { time = t; }
    [[nodiscard]] double get_time() const { return time; }

    void set_duration(double d) { duration = std::max(d, MIN_DURATION); }
    [[nodiscard]] double get_duration() const { return duration; }

    // A day's length (twenty minutes, 00:00 to 24:00) and the shortest day set_duration
    // accepts. Both are read back through ChunkManager's get_default_day_duration() and
    // get_min_day_duration() rather than restated, so the GDScript that speaks in day
    // speeds cannot drift from them.
    static constexpr double DEFAULT_DURATION = 1200.0;
    static constexpr double MIN_DURATION = 0.1;

    void set_day_intensity(float v) { day_intensity = std::clamp(v, 0.0f, 1.0f); }
    [[nodiscard]] float get_day_intensity() const { return day_intensity; }

    void set_night_intensity(float v) { night_intensity = std::clamp(v, 0.0f, 1.0f); }
    [[nodiscard]] float get_night_intensity() const { return night_intensity; }

    void set_day_color(const farlands::Color& c) { day_color = c; }
    [[nodiscard]] farlands::Color get_day_color() const { return day_color; }

    void set_night_color(const farlands::Color& c) { night_color = c; }
    [[nodiscard]] farlands::Color get_night_color() const { return night_color; }

    void set_dawn_color(const farlands::Color& c) { dawn_color = c; }
    [[nodiscard]] farlands::Color get_dawn_color() const { return dawn_color; }

    void set_dusk_color(const farlands::Color& c) { dusk_color = c; }
    [[nodiscard]] farlands::Color get_dusk_color() const { return dusk_color; }

    void set_day_horizon_color(const farlands::Color& c) { day_horizon_color = c; }
    [[nodiscard]] farlands::Color get_day_horizon_color() const { return day_horizon_color; }

    void set_night_horizon_color(const farlands::Color& c) { night_horizon_color = c; }
    [[nodiscard]] farlands::Color get_night_horizon_color() const { return night_horizon_color; }

private:
    // A world opens in the morning, not at midnight: 0 is midnight, 0.25 sunrise,
    // so 0.35 starts the day with the sun already up (and the sky's blend at full
    // day) instead of a first frame of night sky.
    double time = 0.35;
    double duration = DEFAULT_DURATION;
    double moon_time = 0.0;
    bool enabled = true;
    float day_intensity = 1.0f;
    float night_intensity = 0.18f;
    farlands::Color day_color{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Color night_color{0.0f, 0.0f, 0.0f, 1.0f};
    farlands::Color dawn_color{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Color dusk_color{1.0f, 1.0f, 1.0f, 1.0f};
    // Default day horizon: #2652a6.
    farlands::Color day_horizon_color{0.1490196f, 0.3215686f, 0.6509804f, 1.0f};
    farlands::Color night_horizon_color{0.0f, 0.0f, 0.0f, 1.0f};
};

} // namespace VoxelEngine

#endif // FARLANDS_DAY_NIGHT_CYCLE_HPP
