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

#include "src/client/ui/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_shatter.hpp"
#include "ui/hurt_beat.hpp"
#include "ui/shatter_motion.hpp"
#include "ui/vitals_bar.hpp"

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

void HudEffects::set_hurt(float amount) {
    hurt_amount_ = std::clamp(amount, 0.0f, 1.0f);
}

// A hit's red shatters: see vk_hud_shatter.hpp for the masks and the game's own rule behind
// them. One strength is rolled for the whole event and scaled by the size of the hit, so every
// freed texel of one blow travels together and a bigger blow throws further; the size also
// rides on the intensity, so a bigger hit lives longer too -- `Healthbar::shatter`'s two calls.
void HudEffects::shatter_hearts(int32_t old_health, int32_t new_health) {
    namespace vitals = farlands::ui::vitals;
    // The row's own death burst already covers a body that reaches zero (`draw_vitals`), so a hit
    // that ends the row does not also break the last heart twice.
    if (new_health <= 0) return;
    if (!hurt_.masks_asked) {
        hurt_.masks_asked = true;
        (void)load_heart_masks(hurt_.masks);
    }
    if (!hurt_.masks.loaded) return;
    float strip_x = 0.0f;
    float strip_y = 0.0f;
    hud_->hotbar_origin(strip_x, strip_y);
    // The row's own geometry, exactly as `draw_vitals` lays the hearts out: a shard has to start
    // where its texel was drawn or the break reads as a jump.
    const float size = static_cast<float>(vitals::kSpriteTexels) * hud_->scale_;
    const float pitch = static_cast<float>(vitals::kSpritePitchTexels) * hud_->scale_;
    const float row_y = strip_y - static_cast<float>(vitals::kGapAboveHotbar +
                                                     vitals::kSpriteTexels) * hud_->scale_;
    const float texel = size / static_cast<float>(vitals::kSpriteTexels);
    const float intensity = static_cast<float>(std::max(old_health - new_health, 1));
    // The freed texels land on the bar's top edge -- the art's own edge per column, the way
    // `Healthbar::hotbar_floor` hands its surface to the burst -- and ONE strength is rolled
    // for this hit: the game rolls once per hit, so two hearts lost together travel the same
    // way. The size of the hit rides on `intensity`, which `burst_mask` multiplies in.
    apply_hotbar_floor(hurt_.shatter, strip_x, strip_y);
    const float strength = farlands::ui::shatter::roll_strength(hurt_.shatter);
    // The game's own shard colour: `Color(1.0, 0.0, 0.0)`. The art's own texels would be the
    // mask's colours, and every one of them is red by the mask's definition.
    constexpr uint8_t kInk[4] = {255, 0, 0, 255};
    for (int32_t index = 0; index < vitals::kHeartCount; ++index) {
        const int32_t before = static_cast<int32_t>(vitals::heart_state(old_health, index));
        const int32_t after = static_cast<int32_t>(vitals::heart_state(new_health, index));
        if (after >= before) continue;
        // The red that was there and is not any more: `UIShatter::freed`, as a mask.
        uint8_t freed[HeartMasks::kTexels]{};
        int32_t lost = 0;
        for (int32_t cell = 0; cell < HeartMasks::kTexels; ++cell) {
            if (hurt_.masks.red[before][cell] != 0 && hurt_.masks.red[after][cell] == 0) {
                freed[cell] = 1;
                ++lost;
            }
        }
        if (lost == 0) continue;
        const int32_t was = hurt_.shatter.count;
        farlands::ui::shatter::burst_mask(hurt_.shatter, freed, vitals::kSpriteTexels,
                                          vitals::kSpriteTexels,
                                          strip_x + pitch * static_cast<float>(index), row_y, texel,
                                          kInk, nullptr, strength, intensity);
        std::printf("[v1] hurt: heart %d shattered into %d shards (health %d -> %d)\n",
                    index + 1, hurt_.shatter.count - was, old_health, new_health);
        std::fflush(stdout);
    }
}

// The hotbar art's top edge as a shatter floor (`vk_hud_shatter.hpp`), applied to a burst
// the way `Healthbar::hotbar_floor` applies its surface: per-column when the art scanned,
// the flat line when it did not.
void HudEffects::apply_hotbar_floor(farlands::ui::shatter::Burst& burst, float strip_x,
                                    float strip_y) {
    if (!hurt_.floor_asked) {
        hurt_.floor_asked = true;
        (void)load_hotbar_floor(hurt_.floor);
    }
    if (hurt_.floor.columns > 0) {
        // The game's `UIShatterSurface::from_top_edge`: the art's own top edge per column,
        // placed where the bar was drawn. The hotbar's texel is one `scale_` of GUI space.
        burst.floor_columns = hurt_.floor.columns;
        for (int32_t c = 0; c < hurt_.floor.columns; ++c) {
            burst.floor_top[c] = hurt_.floor.top[c];
        }
        burst.floor_origin_x = strip_x;
        burst.floor_origin_y = strip_y;
        burst.floor_texel = hud_->scale_;
    } else {
        burst.floor_y = strip_y;
    }
}

// The shards, as the batch's own flat quads: the rule says a texel-sized square covers the same
// pixels at every angle, which is why the HUD's unrotated quads can draw them.
void HudEffects::draw_hurt_shards() {
    for (int32_t i = 0; i < hurt_.shatter.count; ++i) {
        const farlands::ui::shatter::Shard& shard = hurt_.shatter.shards[i];
        const auto alpha = static_cast<uint8_t>(
            static_cast<float>(shard.a) * farlands::ui::shatter::fade_of(shard));
        if (alpha == 0) continue;
        // Floor, so a shard lands on the same pixel grid the art was drawn on instead of
        // smearing its square across two rows of them.
        hud_->ui_.add_rect(std::floor(shard.x), std::floor(shard.y), shard.size, shard.size,
                     UiColour{shard.r, shard.g, shard.b, alpha});
    }
}

void HudEffects::draw_hurt(VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0) {
        return;
    }
    // The hearts' shatter runs FIRST, before any early return below: the shards outlive the
    // edge's one-frame flag, so they must age and draw on a frame that raises no red edge.
    const double now = hud_->now_;
    // Named apart from the rim's `step` below: the two are a shard clock and a band's width.
    double shard_step = 0.0;
    if (hurt_.shards_at >= 0.0 && now > hurt_.shards_at) shard_step = now - hurt_.shards_at;
    // A stall (a load, a debugger) must not run the pixels a second's worth of falling at once.
    if (shard_step > 0.25) shard_step = 0.25;
    hurt_.shards_at = now;
    if (hurt_.health_seen < 0) {
        hurt_.health_seen = health_for_hurt_;  // the first frame of a run is not a hit
    } else if (health_for_hurt_ < hurt_.health_seen) {
        shatter_hearts(hurt_.health_seen, health_for_hurt_);
        hurt_.health_seen = health_for_hurt_;
    } else {
        // A heart regained never shatters, and a heal is not a hit.
        hurt_.health_seen = health_for_hurt_;
    }
    if (shard_step > 0.0) farlands::ui::shatter::advance(hurt_.shatter, shard_step);
    // The shards themselves are drawn by `draw_vitals`, after the hearts they broke:
    // `Healthbar::_draw` calls `shards_->draw` last, so the pixels sit over the row.
    // The low-health beat is the game's own rule (`ui/hurt_beat.hpp`, transcribed from
    // hurt_overlay.gd): two thumps a period, the second softer, and harder nearer death. It
    // was a sine here, which is a metronome -- a heart is told apart by the second thump.
    const double phase = std::fmod(hurt_.seconds, VoxelEngine::kHurtBeatPeriod) /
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
    if (showing != hurt_.edge_shown) {
        hurt_.edge_shown = showing;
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
        hud_->ui_.add_rect(0.0f, 0.0f, w, h, UiColour{red, green, blue, alpha_byte(wash)});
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
        hud_->ui_.add_rect(0.0f, inset_y, w, band_y, colour);                     // top
        hud_->ui_.add_rect(0.0f, h - inset_y - band_y, w, band_y, colour);        // bottom
        hud_->ui_.add_rect(inset_x, 0.0f, band_x, h, colour);                     // left
        hud_->ui_.add_rect(w - inset_x - band_x, 0.0f, band_x, h, colour);        // right
    }
}

} // namespace detail
} // namespace vk1
