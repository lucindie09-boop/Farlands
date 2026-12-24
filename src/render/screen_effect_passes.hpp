#ifndef FARLANDS_RENDER_SCREEN_EFFECT_PASSES_HPP
#define FARLANDS_RENDER_SCREEN_EFFECT_PASSES_HPP

// -----------------------------------------------------------------------------
// The three full-frame colour passes' arithmetic, without a frame: the invert, the sepia
// and the anime.
//
// The game's half is three canvas shaders -- `assets/shaders/invert.gdshader`,
// `sepia.gdshader` and `anime.gdshader` -- each of which reads the screen once and writes it
// back changed. V1's frame walk (`src/client/render/vk_post.cpp`) gives every enabled effect one
// full-screen pass, so the same three are three fragment shaders over the chain's targets
// (`src/client/render/shaders/invert.frag`, `sepia.frag`, `anime.frag`), and this header is the part
// of each that is arithmetic rather than a sample: the mix weights, the sepia matrix, the
// shading bands, the Kuwahara pick and the ink threshold.
//
// The world bend's arithmetic is here too (`bend` below): it is a vertex shader's, not a
// screen pass's, but it is the same brief and the same question -- what does the shader do,
// in numbers a test can hold.
//
// Kept engine-free so a test can pin the numbers a shader cannot be asked for, and so the
// demo `--brief42-demo` can print them with no window.
//
// What V1's version does not carry, and why: there is no depth buffer in the frame walk, so
// the anime's ink is the picture's edges (its banded brightness) and not the world's
// geometry -- the game's pass has the same limit for the same reason, because Godot's canvas
// built-ins give a 2D shader no depth either.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace VoxelEngine {
namespace screen_effect_passes {

// One colour, the same three floats the passes carry. No engine type: this header is read
// by the test binary and by a headless demo.
struct Rgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

// The luma weights the game's CRT and phosphor shaders carry, because a canvas shader has no
// `luminance()` builtin. The sepia's chroma lift and the anime's bands both measure with it.
inline constexpr float kLumaRed = 0.2126f;
inline constexpr float kLumaGreen = 0.7152f;
inline constexpr float kLumaBlue = 0.0722f;

[[nodiscard]] inline float luma(const Rgb& colour) {
    return colour.r * kLumaRed + colour.g * kLumaGreen + colour.b * kLumaBlue;
}

// --- the invert ---------------------------------------------------------------------------

// `mix(here, 1 - here, amount)`: at 0 the picture is itself, at 1 its exact negative, and
// between them a washed grade rather than a half-negative. The clamp is the shader's own
// `hint_range(0, 1)`.
[[nodiscard]] inline float invert_channel(float value, float amount) {
    const float a = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount);
    const float negative = 1.0f - value;
    return value + (negative - value) * a;
}

[[nodiscard]] inline Rgb invert(const Rgb& here, float amount) {
    return Rgb{invert_channel(here.r, amount), invert_channel(here.g, amount),
               invert_channel(here.b, amount)};
}

// --- the sepia ----------------------------------------------------------------------------

// The standard sepia matrix, one row per output channel: `new.red` is the pixel dotted with
// `kSepiaRed`. Written as three rows rather than a matrix so every line says which channel
// it builds, and so there is no column-major order to get wrong.
inline constexpr float kSepiaRed[3] = {0.393f, 0.769f, 0.189f};
inline constexpr float kSepiaGreen[3] = {0.349f, 0.686f, 0.168f};
inline constexpr float kSepiaBlue[3] = {0.272f, 0.534f, 0.131f};

// How far the tone is pushed off its own grey: 1 is the raw matrix, which the shader's own
// comment calls a washed tan, and 1.5 is where the ramp reads as a photograph.
inline constexpr float kToneChroma = 1.5f;

// The toned colour before the mix, with the chroma lift the game's shader carries: the three
// weights alone are close together by design, so the picture comes out nearly grey.
[[nodiscard]] inline Rgb sepia_tone(const Rgb& here) {
    const Rgb toned{here.r * kSepiaRed[0] + here.g * kSepiaRed[1] + here.b * kSepiaRed[2],
                    here.r * kSepiaGreen[0] + here.g * kSepiaGreen[1] + here.b * kSepiaGreen[2],
                    here.r * kSepiaBlue[0] + here.g * kSepiaBlue[1] + here.b * kSepiaBlue[2]};
    const float grey = luma(toned);
    return Rgb{std::fmax(grey + (toned.r - grey) * kToneChroma, 0.0f),
               std::fmax(grey + (toned.g - grey) * kToneChroma, 0.0f),
               std::fmax(grey + (toned.b - grey) * kToneChroma, 0.0f)};
}

[[nodiscard]] inline Rgb sepia(const Rgb& here, float amount) {
    const float a = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount);
    const Rgb toned = sepia_tone(here);
    return Rgb{here.r + (toned.r - here.r) * a, here.g + (toned.g - here.g) * a,
               here.b + (toned.b - here.b) * a};
}

// --- the anime ----------------------------------------------------------------------------

// The bands the shading is stepped into: `anime_bands` is a float slider 2..8 at step 1, and
// the shader rounds it, so 5.4 is five flats and never four-and-a-bit.
inline constexpr int32_t kMinBands = 2;
inline constexpr int32_t kMaxBands = 8;

[[nodiscard]] inline int32_t band_count(float bands) {
    const int32_t rounded = static_cast<int32_t>(std::floor(bands + 0.5f));
    if (rounded < kMinBands) return kMinBands;
    return rounded > kMaxBands ? kMaxBands : rounded;
}

// The flat a brightness belongs to, from the bottom: `floor(l * bands)`, held inside the
// range so a value of 1.0 lands in the top flat rather than one past it.
[[nodiscard]] inline int32_t band_of(float brightness, int32_t bands) {
    const int32_t count = bands < 1 ? 1 : bands;
    const float clamped = brightness < 0.0f ? 0.0f : (brightness > 1.0f ? 1.0f : brightness);
    const int32_t band = static_cast<int32_t>(std::floor(clamped * static_cast<float>(count)));
    return band >= count ? count - 1 : band;
}

// The brightness a band is drawn at: its own middle, which is what makes the flats evenly
// spaced rather than all pushed to the top.
[[nodiscard]] inline float band_brightness(int32_t band, int32_t bands) {
    const int32_t count = bands < 1 ? 1 : bands;
    const int32_t held = band < 0 ? 0 : (band >= count ? count - 1 : band);
    return (static_cast<float>(held) + 0.5f) / static_cast<float>(count);
}

// The stepped brightness of a pixel, softened by `shading`: 0 is the frame's own gradient, 1
// is the flats. The step is a smoothstep across a third of a band, because a hard step
// through a gradient whose sides are nearly equal reads as banding and not as shading.
[[nodiscard]] inline float shaded(float brightness, int32_t bands, float shading) {
    const float amount = shading < 0.0f ? 0.0f : (shading > 1.0f ? 1.0f : shading);
    const int32_t count = bands < 1 ? 1 : bands;
    const float scaled = (brightness < 0.0f ? 0.0f : (brightness > 1.0f ? 1.0f : brightness)) *
                         static_cast<float>(count);
    const float lower = std::floor(scaled);
    const float fraction = scaled - lower;
    const float soft = fraction < 1.0f / 3.0f ? 0.0f : (fraction - 1.0f / 3.0f) * 1.5f;
    const float flat = (lower + (soft > 1.0f ? 1.0f : soft)) / static_cast<float>(count);
    return brightness + (flat - brightness) * amount;
}

// The flattest quadrant of four windows around a pixel: the Kuwahara pick. `spread` is each
// window's own variance (or any spread measure); ties go to the first, which is the
// top-left, so the choice is stable across a flat patch. -1 for an empty set.
[[nodiscard]] inline int32_t flattest(const float* spread, int32_t count) {
    if (spread == nullptr || count <= 0) return -1;
    int32_t best = 0;
    for (int32_t i = 1; i < count; ++i) {
        if (spread[i] < spread[best]) best = i;
    }
    return best;
}

// The colour punch: `mix(grey, colour, saturation)`, the picture's own hue stretched away
// from its grey. 1 is the frame, 0.5 is half the colour, 1.15 the game's default.
[[nodiscard]] inline Rgb punch(const Rgb& colour, float saturation) {
    const float grey = luma(colour);
    return Rgb{grey + (colour.r - grey) * saturation, grey + (colour.g - grey) * saturation,
               grey + (colour.b - grey) * saturation};
}

// The ink's floor and ceiling, in bands of the shading: a line has to jump 0.35 of a band
// before it starts to draw and is fully drawn at 1.6, so a texture that stays inside one
// flat draws no line and a block edge across several draws a black one.
inline constexpr float kInkFloor = 0.35f;
inline constexpr float kInkCeil = 1.6f;
// The ink never reaches black: a line that does loses the colour of the shadowed side it is
// drawn along, which is what makes an outline look like a sticker.
inline constexpr float kInkDarkest = 0.12f;

// How much ink a brightness edge of `bands` carries, 0..1.
[[nodiscard]] inline float ink(float edge_bands) {
    if (!(edge_bands > kInkFloor)) return 0.0f;
    if (edge_bands >= kInkCeil) return 1.0f;
    const float t = (edge_bands - kInkFloor) / (kInkCeil - kInkFloor);
    return t * t * (3.0f - 2.0f * t);
}

// The inked colour: the ink multiplied in rather than laid on, so what is under it keeps its
// hue.
[[nodiscard]] inline Rgb inked(const Rgb& colour, float weight) {
    const float w = weight < 0.0f ? 0.0f : (weight > 1.0f ? 1.0f : weight);
    const float dark = 1.0f - kInkDarkest;
    const float scale = 1.0f - w * dark;
    return Rgb{colour.r * scale, colour.g * scale, colour.b * scale};
}

// --- the world bend -----------------------------------------------------------------------

// The ground bends around the camera: the world's own vertices move, so the ground curves up
// and away and the far field climbs over the horizon. Ported from
// `assets/shaders/world_bend.gdshaderinc`, which the game includes in its terrain and water
// materials. V1's chunk and water vertex shaders call the same function from
// `src/client/render/shaders/environment.glslinc`; the numbers below are what a test pins and what the
// demo prints.
//
// It is not a projection and it is not collision: the vertices move where they are, so
// walking, culling and the camera's own matrices go on working, and the blocks a player can
// reach stay where they are. Past a few dozen blocks the world is drawn somewhere other than
// where it is, which is why this is a look and not a lie.
namespace bend {

// The registry's own defaults (`data/shaders.json`'s `bend` entry): 0.7 of the bend, measured
// against a 256 block radius, rising to 1 radius. The shader's own fallbacks are 0.6 and the
// same radius, which is why the two numbers appear in both places.
inline constexpr float kDefaultAmount = 0.7f;
inline constexpr float kDefaultRadius = 256.0f;
inline constexpr float kDefaultRise = 1.0f;
// The water's ripple: how fast it rolls and how many waves fit up a mountain. Fixed, because
// they are the shape of the wave rather than a look of its own.
inline constexpr float kSwayRate = 0.6f;
inline constexpr float kSwayWaves = 0.35f;

struct Point {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// How far out the ground ends up, horizontally: the distance mixed with the same distance
// wrapped onto a cylinder of `radius`, so endless world folds into a disc of (pi/2)*radius.
// The mix is convex, so the map stays monotone and two vertices can never trade places.
[[nodiscard]] inline float closed(float horizontal, float radius, float amount) {
    const float r = radius < 1.0f ? 1.0f : radius;
    const float a = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount);
    const float wrapped = std::atan(horizontal / r) * r;
    return horizontal + (wrapped - horizontal) * a;
}

// How far it climbs: distance squared over the radius at first, levelling off at
// `rise * radius` rather than running away. A vertex sent to infinity is a broken frame.
[[nodiscard]] inline float lift(float horizontal, float radius, float amount, float rise) {
    const float r = radius < 1.0f ? 1.0f : radius;
    const float a = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount);
    const float ratio = horizontal / r;
    return a * rise * r * (1.0f - 1.0f / std::sqrt(1.0f + ratio * ratio));
}

// Where a world position ends up. `sway` is the water's ripple in blocks and the terrain
// passes 0; `seconds` is the run's clock, which the ripple travels with.
[[nodiscard]] inline Point position(const Point& world, const Point& eye, float radius,
                                    float amount, float rise, float sway, float seconds) {
    if (!(amount > 0.0f)) return world;
    const float dx = world.x - eye.x;
    const float dz = world.z - eye.z;
    const float horizontal = std::sqrt(dx * dx + dz * dz);
    // Directly under or over the eye: the bend is nothing there, and the direction it needs
    // is undefined.
    if (horizontal < 1.0e-4f) return world;
    const float out = closed(horizontal, radius, amount);
    const float scale = out / horizontal;
    Point moved{eye.x + dx * scale, world.y + lift(horizontal, radius, amount, rise),
                eye.z + dz * scale};
    if (sway > 0.0f) {
        const float phase = seconds * 6.28318530718f * kSwayRate + moved.y * kSwayWaves;
        moved.x += std::sin(phase) * sway;
        moved.z += std::cos(phase * 0.9f) * sway * 0.7f;
    }
    return moved;
}

}  // namespace bend

// --- the pass order -----------------------------------------------------------------------

// The order the frame walk gives the three, when a run asks for all of them: the game's file
// order in `data/shaders.json` (invert, sepia, anime), because two screen passes stack in
// the order a person put them in. Exposed so the demo can print it and a test can pin it.
inline constexpr int32_t kPassCount = 3;
inline constexpr const char* kPassIds[kPassCount] = {"invert", "sepia", "anime"};

}  // namespace screen_effect_passes
}  // namespace VoxelEngine

#endif  // FARLANDS_RENDER_SCREEN_EFFECT_PASSES_HPP
