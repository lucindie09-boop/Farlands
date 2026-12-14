// The hurt overlay: the red edge a hit raises and the low-health beat. See vk_hud.hpp.
//
// The game draws this as `hurt_vignette.gdshader` over the frame: `p = UV * 2 - 1`,
// `edge = pow(clamp(length(p), 0, 1), 2.4)`, and `amount = flash * mix(0.22, 1, edge) +
// pulse * edge`, over the tint 0.62/0.04/0.03. The middle of the screen is not untinted:
// `wash` is 0.22, so a heavy blow is felt in the centre as well as at the rim.
//
// V1 has no screen pass in the HUD's own batch, so the same field is drawn with the quads the
// HUD already has. The field is separable: `flash * 0.22` is a constant over the screen, so it
// is one rect, and the rest is `(flash * 0.78 + pulse) * edge`, which depends on the distance
// from the centre alone. `edge` is taken on rectangles -- the same normalised distance a
// screen-space length would give, and the reason a wide window is not oval -- so each step
// inwards is four rects, with the shader's own alpha at that step's radius.
//
// What is not a port: the hit's own flash is the game's, and this reads the window's amount
// the driver hands in (`set_hurt`), so the rise and the fade are the window's, not a timer
// invented here.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "ui/hurt_beat.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The shader's two constants: how sharply the rim fills in, and how much of a hit tints the
// middle too (`hurt_vignette.gdshader`'s `edge_power` and `wash` defaults).
constexpr float kEdgePower = 2.4f;
constexpr float kWash = 0.22f;
// Steps from the outer edge inwards: 48 steps is a 6 px band at 648 lines, which reads as a
// falloff rather than as steps, and it is 192 quads.
constexpr int32_t kSteps = 48;
// The faintest alpha worth a quad. `edge` below this is the same as no edge at all.
constexpr float kFloor = 0.002f;

// The game's `edge` term: the normalised distance from the centre, raised to `kEdgePower`,
// clamped the way the shader clamps it (everything past r = 1, which is only the four
// corners, is saturated).
[[nodiscard]] float edge_at(float radius) {
    const float r = std::clamp(radius, 0.0f, 1.0f);
    return std::pow(r, kEdgePower);
}

// The radius where the edge term falls under `kFloor`, so the steps stop there instead of
// drawing 48 empty bands at the centre.
[[nodiscard]] float rim_radius(float coefficient) {
    if (coefficient <= kFloor) return 1.0f;
    return std::clamp(std::pow(kFloor / coefficient, 1.0f / kEdgePower), 0.4f, 1.0f);
}

[[nodiscard]] uint8_t alpha_byte(float amount) {
    return static_cast<uint8_t>(std::clamp(amount, 0.0f, 1.0f) * 255.0f);
}

} // namespace

void Hud::set_hurt(float amount) {
    hurt_amount_ = std::clamp(amount, 0.0f, 1.0f);
}

void Hud::draw_hurt(VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0) {
        return;
    }
    // The low-health beat is the game's own rule (`ui/hurt_beat.hpp`, transcribed from
    // hurt_overlay.gd): two thumps a period, the second softer, and harder nearer death. It
    // was a sine here, which is a metronome -- a heart is told apart by the second thump.
    const double phase = std::fmod(hurt_seconds_, VoxelEngine::kHurtBeatPeriod) /
                         VoxelEngine::kHurtBeatPeriod;
    const double amplitude = VoxelEngine::hurt_beat_amplitude(health_for_hurt_);
    const float low = static_cast<float>(amplitude * VoxelEngine::hurt_beat(phase));
    // The two are added, which is the shader's own line: `flash` and the low-health `pulse`
    // both raise the same edge. The beat's own floor keeps it visible on a still frame, which
    // is how `--hurt 16` proves the edge in a shot.
    const float flash = hurt_amount_;
    const float pulse = low;
    // The shader's own amount, taken where it is largest -- `edge` is 1 at the screen's edge
    // midpoints -- so the line below prints what the frame really draws.
    const float strength = std::clamp(flash + pulse, 0.0f, 1.0f);
    // The shader's fields, kept apart only by which term they multiply: the wash is the whole
    // screen at `flash * wash`, and the rim carries the rest.
    const float wash = flash * kWash;
    const float rim = std::clamp(flash * (1.0f - kWash) + pulse, 0.0f, 1.0f);
    // One line per edge, not per frame: a run with no words about the edge proves nothing, and
    // a line every frame would bury the rest of the log.
    const bool showing = strength > 0.002f;
    if (showing != hurt_edge_shown_) {
        hurt_edge_shown_ = showing;
        std::printf("[v1] hurt: vignette %d quads, edge r %.2f to 1.00, wash %.2f, "
                    "strength %.2f (flash %.2f, beat %.2f)\n",
                    kSteps * 4, static_cast<double>(rim_radius(rim)), static_cast<double>(wash),
                    static_cast<double>(showing ? strength : 0.0f),
                    static_cast<double>(flash), static_cast<double>(low));
        std::fflush(stdout);
    }
    if (!showing) {
        return;
    }
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    // The game's red, from `hurt_vignette.gdshader`'s tint.
    constexpr float kR = 0.62f;
    constexpr float kG = 0.04f;
    constexpr float kB = 0.03f;
    const auto red = static_cast<uint8_t>(kR * 255.0f);
    const auto green = static_cast<uint8_t>(kG * 255.0f);
    const auto blue = static_cast<uint8_t>(kB * 255.0f);
    // The wash first, under the rim: the game adds them, and src-alpha over an opaque frame
    // adds them here in the same order.
    if (alpha_byte(wash) > 0) {
        ui_.add_rect(0.0f, 0.0f, w, h, UiColour{red, green, blue, alpha_byte(wash)});
    }
    if (rim <= kFloor) {
        return;
    }
    const float inner = rim_radius(rim);
    const float step = (1.0f - inner) / static_cast<float>(kSteps);
    // Outermost step first: the corner region past r = 1 is saturated, so it takes the edge's
    // own alpha.
    for (int32_t i = 0; i < kSteps; ++i) {
        const float outer = 1.0f - static_cast<float>(i) * step;
        const float at = 1.0f - (static_cast<float>(i) + 0.5f) * step;
        const uint8_t alpha = alpha_byte(rim * edge_at(at));
        if (alpha == 0) continue;
        const UiColour colour{red, green, blue, alpha};
        // The band's inset on each axis is the same normalised radius, so the rim is as thick
        // at the top as at the side whatever the window's shape.
        const float inset_y = (1.0f - outer) * 0.5f * h;
        const float inset_x = (1.0f - outer) * 0.5f * w;
        const float band_y = step * 0.5f * h;
        const float band_x = step * 0.5f * w;
        ui_.add_rect(0.0f, inset_y, w, band_y, colour);                     // top
        ui_.add_rect(0.0f, h - inset_y - band_y, w, band_y, colour);        // bottom
        ui_.add_rect(inset_x, 0.0f, band_x, h, colour);                     // left
        ui_.add_rect(w - inset_x - band_x, 0.0f, band_x, h, colour);        // right
    }
}

} // namespace detail
} // namespace vk1
