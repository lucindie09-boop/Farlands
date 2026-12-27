#ifndef FARLANDS_RENDER_CROSSHAIR_PREVIEW_HPP
#define FARLANDS_RENDER_CROSSHAIR_PREVIEW_HPP

// -----------------------------------------------------------------------------
// The reticle as a settings page shows it: the same spans, in a card, and when to redraw.
//
// `src/client/app/vk_hud_overlay.cpp` draws the live crosshair's own shape in a card at
// the middle of the card, with the settings' pixel values read at 1:1 -- a preview is the mark
// the player will get, not a scaled picture of it. It also keeps a signature of every field the
// card draws, so the card is rebuilt only when one of them moved.
//
// Both halves are arithmetic over the same inputs the shape takes, so a test can pin the spans
// and the signature without a window. The shape itself is `crosshair_shape.hpp`'s.
// -----------------------------------------------------------------------------

#include "render/crosshair_shape.hpp"

#include <cmath>
#include <cstdint>

namespace VoxelEngine::crosshair_preview {

// The card's side in GUI units. The game's card takes its size from the layout; the client draws one
// square card under the page's rows, and 64 units is the width of the panel's body.
inline constexpr int32_t kCardUnits = 64;

// Every field the card draws, in the settings' own units (pixels for the lengths, degrees for
// the turns). `dot_reference` is the game's `cross_dot_collision`.
struct Settings {
    bool cross_on = true;
    int32_t thickness = 2;
    int32_t segment = 9;
    int32_t gap = 0;
    bool top_line = true;
    bool dot_on = false;
    int32_t dot_size = 3;
    double cross_degrees = 0.0;
    double dot_degrees = 0.0;
    bool dot_reference = true;
};

// The spans for a card whose top-left corner is (x, y) and whose side is `side` pixels. The
// mark is centred and its own pixel values are used as they are, which is the game's rule.
[[nodiscard]] inline CrosshairShape shape_in(int32_t x, int32_t y, int32_t side,
                                             const Settings& settings) {
    const int32_t centre_x = x + side / 2;
    const int32_t centre_y = y + side / 2;
    const int32_t thickness = settings.thickness < 1 ? 1 : settings.thickness;
    return shape_of(centre_x, centre_y, settings.cross_on, thickness, settings.segment,
                    settings.gap, settings.top_line, settings.dot_on, settings.dot_size,
                    settings.cross_degrees, settings.dot_degrees, settings.dot_reference);
}

// The card's top-left corner inside a panel body: centred across it, `top` pixels down from the
// body's own top, and dropped to no lower than the body's last `side` pixels.
[[nodiscard]] inline int32_t card_top(int32_t body_top, int32_t body_height, int32_t side,
                                      int32_t top) {
    const int32_t lowest = body_top + body_height - side;
    const int32_t wanted = body_top + top;
    return wanted > lowest ? (lowest < body_top ? body_top : lowest) : wanted;
}

// The signature: one prime per field, so a change to any of them moves it. The primes are the
// game's, and the only thing they have to be is distinct.
[[nodiscard]] inline int64_t signature(const Settings& s, int32_t side) {
    constexpr int64_t kSidePrime = 73856093;
    constexpr int64_t kCrossEnabledPrime = 104729;
    constexpr int64_t kThicknessPrime = 4051;
    constexpr int64_t kLengthPrime = 521;
    constexpr int64_t kSpacingPrime = 3329;
    constexpr int64_t kTopLinePrime = 3559;
    constexpr int64_t kCrossRotationPrime = 8929;
    constexpr int64_t kDotEnabledPrime = 10037;
    constexpr int64_t kDotSizePrime = 577;
    constexpr int64_t kCollisionPrime = 6221;
    constexpr int64_t kDotRotationPrime = 4967;
    const auto scaled = [](double value, double factor) {
        return static_cast<int64_t>(std::round(value * factor));
    };
    int64_t hash = static_cast<int64_t>(side) * kSidePrime;
    hash ^= (s.cross_on ? 1 : 0) * kCrossEnabledPrime;
    hash ^= scaled(static_cast<double>(s.thickness), 8.0) * kThicknessPrime;
    hash ^= scaled(static_cast<double>(s.segment), 8.0) * kLengthPrime;
    hash ^= scaled(static_cast<double>(s.gap), 8.0) * kSpacingPrime;
    hash ^= (s.top_line ? 1 : 0) * kTopLinePrime;
    hash ^= scaled(s.cross_degrees, 8.0) * kCrossRotationPrime;
    hash ^= (s.dot_on ? 1 : 0) * kDotEnabledPrime;
    hash ^= scaled(static_cast<double>(s.dot_size), 8.0) * kDotSizePrime;
    hash ^= (s.dot_reference ? 1 : 0) * kCollisionPrime;
    hash ^= scaled(s.dot_degrees, 8.0) * kDotRotationPrime;
    return hash;
}

}  // namespace VoxelEngine::crosshair_preview

#endif  // FARLANDS_RENDER_CROSSHAIR_PREVIEW_HPP
