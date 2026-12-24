#ifndef FARLANDS_UI_VITALS_BAR_HPP
#define FARLANDS_UI_VITALS_BAR_HPP

// -----------------------------------------------------------------------------
// The two rows above the hotbar: ten hearts on the left, ten bubbles on the right.
//
// The numbers were the native `Healthbar` and `Airbar` classes' -- a 9-texel sprite on an 8-unit
// pitch, so neighbours share their outline column instead of showing a two-pixel gap, two units
// above the bar, ten of each -- and they are here because V1 draws the same rows from the same art
// and a second copy of the layout is how the two drift.
//
// Health is in HALF-HEARTS, 0..20: a heart is full at two halves of its own, half at one, empty at
// none. Air is in ticks, 0..MAX_AIR (300): a bubble is one tenth of the maximum, and the row shows
// only while the breath is not full -- i.e. while the eye is under a liquid.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cstdint>

namespace farlands {
namespace ui {
namespace vitals {

// --- health -----------------------------------------------------------------
inline constexpr int32_t kHeartCount = 10;
inline constexpr int32_t kMaxHealth = 20;

// --- breath -----------------------------------------------------------------
inline constexpr int32_t kBubbleCount = 10;
// The sim's own maximum, in ticks: `PlayerSim::MAX_AIR`.
inline constexpr int32_t kMaxAir = 300;

// --- the rows' own grid -----------------------------------------------------
// A sprite is 9 art units wide on an 8-unit pitch, and the rows sit this far above the bar.
inline constexpr int32_t kSpriteTexels = 9;
inline constexpr int32_t kSpritePitchTexels = 8;
inline constexpr double kGapAboveHotbar = 2.0;

enum class Heart : std::uint8_t { kEmpty = 0, kHalf = 1, kFull = 2 };

// One heart of the row for a health of `half_hearts`: two halves fill it, one leaves it half.
// Index 0 is the leftmost heart, so a row that loses a heart loses its rightmost one.
[[nodiscard]] constexpr Heart heart_state(int32_t half_hearts, int32_t index) noexcept {
    const int32_t filled = half_hearts - index * 2;
    if (filled >= 2) return Heart::kFull;
    if (filled == 1) return Heart::kHalf;
    return Heart::kEmpty;
}

// How many of the ten hearts are not empty: the number a line about a hit can quote.
[[nodiscard]] constexpr int32_t hearts_left(int32_t half_hearts) noexcept {
    return (std::clamp(half_hearts, 0, kMaxHealth) + 1) / 2;
}

// Where sprite `index` of a row starts, in art units from the bar's own edge. The pitch is the
// sprite's width less one: the outline column is shared.
[[nodiscard]] constexpr double sprite_offset(int32_t index) noexcept {
    return static_cast<double>(index) * kSpritePitchTexels;
}

// Where sprite `index` ends, in the same units: the last one is a whole sprite wide.
[[nodiscard]] constexpr double sprite_end(int32_t index) noexcept {
    return sprite_offset(index) + kSpriteTexels;
}

// --- breath, per bubble -----------------------------------------------------
// A bubble is one tenth of the maximum, and the row fills from the left: the tick a bubble
// counts as full is the top of its own tenth.
[[nodiscard]] constexpr bool bubble_filled(int32_t air_ticks, int32_t max_air,
                                           int32_t index) noexcept {
    if (max_air <= 0) return false;
    const int32_t per_bubble = (max_air + kBubbleCount - 1) / kBubbleCount;
    return air_ticks >= (index + 1) * per_bubble;
}

// The row is drawn only while the breath is not full: a player on dry land shows no bubbles.
[[nodiscard]] constexpr bool air_visible(int32_t air_ticks, int32_t max_air) noexcept {
    return air_ticks < max_air;
}

} // namespace vitals
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_VITALS_BAR_HPP
