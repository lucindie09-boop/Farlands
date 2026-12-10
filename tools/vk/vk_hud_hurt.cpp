// The hurt overlay: the red edge a hit raises and the low-health beat. See vk_hud.hpp.
//
// The game draws this as `hurt_vignette.gdshader` over the frame: a red edge whose strength
// comes from the hurt window and from health. V1 has no screen pass in the HUD's own batch,
// so the edge is a stack of flat red bands, each one fainter than the one outside it -- the
// same falloff, drawn with the quads the HUD already has rather than a second pipeline.
//
// What is not a port: the hit's own flash is the game's, and this reads the window's amount
// the driver hands in (`set_hurt`), so the rise and the fade are the window's, not a timer
// invented here.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {

namespace {

// Five bands a side: each one 1% of the screen's shorter edge (the UI batch is drawn at
// the HUD's scale), so the five reach about 15% of a side -- an edge, not a wash.
constexpr int32_t kBands = 5;
constexpr float kBandFraction = 0.01f;
constexpr float kMaxAlpha = 0.55f;
// The health at which the beat starts: three hearts, the game's own low-health warning.
constexpr int32_t kLowHealthHalfHearts = 6;

} // namespace

void Hud::set_hurt(float amount) {
    hurt_amount_ = std::clamp(amount, 0.0f, 1.0f);
}

void Hud::draw_hurt(VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0) {
        return;
    }
    // The low-health beat, from the same 0..1 as the game's `low_health_vignette`: a full
    // screen edge at zero hearts, none above three.
    const float low = health_for_hurt_ > 0 && health_for_hurt_ <= kLowHealthHalfHearts
                          ? 1.0f - static_cast<float>(health_for_hurt_) /
                                        static_cast<float>(kLowHealthHalfHearts)
                          : 0.0f;
    const float beat = 0.55f + 0.45f * std::sin(static_cast<float>(hurt_seconds_) * 4.0f);
    // The two are not added: a hit's flash and the low-health beat are the same edge, and
    // the stronger one is what shows. The beat's own floor keeps it visible on a still
    // frame, which is how `--hurt 16` proves the edge in a shot.
    const float strength = std::clamp(std::max(hurt_amount_ * 0.85f, low * 0.70f * beat), 0.0f,
                                      kMaxAlpha);
    if (strength <= 0.002f) {
        return;
    }
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    const float band = std::min(w, h) * kBandFraction;
    // The game's red, a little darker at the edge: `hurt_vignette.gdshader`'s own tint.
    constexpr float kR = 0.62f;
    constexpr float kG = 0.03f;
    constexpr float kB = 0.03f;
    for (int32_t i = 0; i < kBands; ++i) {
        const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(kBands);
        const auto alpha = static_cast<uint8_t>(
            std::clamp(strength * fade * fade, 0.0f, 1.0f) * 255.0f);
        const UiColour colour{static_cast<uint8_t>(kR * 255.0f), static_cast<uint8_t>(kG * 255.0f),
                              static_cast<uint8_t>(kB * 255.0f), alpha};
        // The shorter edge sets the band, but a wide screen's top and bottom edges are the
        // screen's full width, so they are drawn as one band each side and the sides as
        // full height bands. Four sides, `kBands` steps inwards.
        const float inset = static_cast<float>(i) * band;
        ui_.add_rect(0.0f, inset, w, band, colour);                  // top
        ui_.add_rect(0.0f, h - inset - band, w, band, colour);       // bottom
        ui_.add_rect(inset, 0.0f, band, h, colour);                  // left
        ui_.add_rect(w - inset - band, 0.0f, band, h, colour);       // right
    }
}

} // namespace detail
} // namespace vk1
