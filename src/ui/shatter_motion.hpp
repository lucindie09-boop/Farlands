#ifndef FARLANDS_UI_SHATTER_MOTION_HPP
#define FARLANDS_UI_SHATTER_MOTION_HPP

// -----------------------------------------------------------------------------
// A piece of HUD art breaking apart, without a canvas.
//
// The game (`src/godot_bindings/ui_shatter*`) throws the pixels of an icon or a panel up and
// out when it is consumed: the art's own texels become squares, each placed where the art drew
// it, each with its own velocity from the middle, its own life and its own fade. A death drops
// ten hearts that way, 340 pixels of art.
//
// The motion is here as arithmetic over a fixed array: a lift every shard gets, a pulse fanning
// out from the art's middle with only a share of it vertical, gravity, and a fade over the last
// of the life. The squares do not turn -- at a texel's size a square covers the same pixels at
// every angle -- which is also why V1's UI batch, which has no rotated quad, can draw them.
//
// The numbers are the game's (`ui_shatter_internal.hpp`), named as they were. Units are GUI
// units (one unit is one art texel of the art being drawn) and seconds.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace farlands::ui::shatter {

inline constexpr float kGravity = 420.0f;
inline constexpr float kPop = 52.5f;
inline constexpr float kPopVary = 0.50f;
inline constexpr float kPulse = 40.0f;
inline constexpr float kPulseFloor = 0.30f;
inline constexpr float kPulseRise = 0.35f;
inline constexpr float kSprayAngle = 0.90f;
inline constexpr float kSpraySpeed = 0.50f;
inline constexpr float kBurstVary = 0.20f;
inline constexpr float kLife = 0.95f;
inline constexpr float kLifeVary = 0.75f;
inline constexpr float kFade = 0.15f;
// What a shard does when it reaches the floor it was given (`Burst::floor_y`): it bounces with
// this share of the speed it landed at, and comes to rest (sideways travel included) once it
// is slower than `kRestSpeed` a second. The game has no drag on the floor. A burst with no
// floor (the default) keeps falling. These are `ui_shatter_internal.hpp`'s numbers.
inline constexpr float kBounce = 0.35f;
inline constexpr float kRestSpeed = 14.0f;
// A death drops 340 pixels (ten hearts); the cap is only a bound on a pathological pile-up of
// bursts while older pixels are still in the air.
inline constexpr int32_t kMaxFragments = 512;

struct Shard {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float size = 1.0f;
    float life = 0.0f;
    float age = 0.0f;
    // It has landed on the burst's floor and stays there until its life ends.
    bool resting = false;
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

// The live shards, in a fixed array: a burst is bounded, so nothing allocates per frame. The
// order is free to change -- every shard is drawn on its own -- which is how a dead one is
// swapped out in constant time.
struct Burst {
    Shard shards[kMaxFragments];
    int32_t count = 0;
    uint32_t seed = 0x5EED1234u;
    // The line the shards land on, in the caller's own y (the hotbar's top edge for the hearts).
    // Far below everything by default, so a burst with no floor keeps falling, as it did.
    float floor_y = -1.0e30f;
};

// A small deterministic generator: two runs of the same demo must throw the same shards, or a
// recorded run cannot be compared with the next one.
[[nodiscard]] inline uint32_t next_random(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

// 0..1.
[[nodiscard]] inline float random_unit(uint32_t& state) {
    return static_cast<float>(next_random(state) & 0xFFFFFFu) / 16777215.0f;
}

// `-vary..vary`.
[[nodiscard]] inline float random_range(uint32_t& state, float vary) {
    return (random_unit(state) * 2.0f - 1.0f) * vary;
}

// One texel's shard: its place from the art's own corner grid, its speed from how far it is
// from the middle (the middle barely moves, the edge flies), and its lift from the pop.
inline void drop_shard(Burst& burst, int32_t index, int32_t art_w, int32_t art_h, float origin_x,
                       float origin_y, float texel, float hit, float intensity, uint8_t r,
                       uint8_t g, uint8_t b, uint8_t a) {
    if (burst.count >= kMaxFragments || art_w <= 0 || art_h <= 0) return;
    const int32_t tx = index % art_w;
    const int32_t ty = index / art_w;
    const float from_cx = static_cast<float>(tx) - static_cast<float>(art_w - 1) * 0.5f;
    const float from_cy = static_cast<float>(ty) - static_cast<float>(art_h - 1) * 0.5f;
    float angle = (from_cx * from_cx + from_cy * from_cy) > 0.01f
                      ? std::atan2(from_cy, from_cx)
                      : random_unit(burst.seed) * 6.283185307179586f;
    angle += random_range(burst.seed, kSprayAngle);
    const float shortest = static_cast<float>(art_w < art_h ? art_w : art_h);
    float reach = shortest > 0.0f ? std::sqrt(from_cx * from_cx + from_cy * from_cy) /
                                        (shortest * 0.5f)
                                  : 1.0f;
    if (reach > 1.0f) reach = 1.0f;
    float speed = kPulse * (kPulseFloor + (1.0f - kPulseFloor) * reach);
    speed *= 1.0f - kSpraySpeed + random_unit(burst.seed) * kSpraySpeed * 2.0f;
    speed *= hit;
    const float lift = kPop * (1.0f + random_range(burst.seed, kPopVary)) * hit;

    Shard& shard = burst.shards[burst.count++];
    shard.x = origin_x + static_cast<float>(tx) * texel;
    shard.y = origin_y + static_cast<float>(ty) * texel;
    shard.size = texel;
    shard.vx = std::cos(angle) * speed;
    shard.vy = std::sin(angle) * speed * kPulseRise - lift;
    shard.life = kLife * intensity * (kLifeVary + random_unit(burst.seed) * (1.0f - kLifeVary));
    if (shard.life <= 0.0f) shard.life = 0.01f;
    shard.age = 0.0f;
    shard.r = r;
    shard.g = g;
    shard.b = b;
    shard.a = a;
}

// One roll of the throw's own strength, for a caller that fans several pieces of art out of ONE
// hit: the game rolls once per hit, so every heart of a death travels on the same number. 0 is
// the burst's own roll; `scale` multiplies it. The game does NOT scale the roll: a bigger hit
// throws further because `burst_mask` multiplies the roll by the hit's `intensity`.
[[nodiscard]] inline float roll_strength(Burst& burst, float scale = 1.0f) {
    const float hit = 1.0f + random_range(burst.seed, kBurstVary);
    return hit > 0.0f ? hit * scale : 0.01f;
}

// Every texel of a `mask` (one byte a texel, 1 = part of the art) becomes a shard. `strength`
// is one roll for the whole event, so two pieces of art thrown by the same hit travel together;
// 0 rolls its own. Colours are one per texel when `colours` is long enough, else `colour`.
inline void burst_mask(Burst& burst, const uint8_t* mask, int32_t art_w, int32_t art_h,
                       float origin_x, float origin_y, float texel, const uint8_t colour[4],
                       const uint8_t* colours, float strength, float intensity) {
    if (mask == nullptr || art_w <= 0 || art_h <= 0) return;
    float hit = strength > 0.0f ? strength : 1.0f + random_range(burst.seed, kBurstVary);
    if (hit <= 0.0f) hit = 0.01f;
    // The game's own `hit = strength * intensity` (`UIShatter::burst`): the size of the blow
    // multiplies the throw as well as the shards' lives.
    if (intensity > 0.0f) hit *= intensity;
    const int32_t texels = art_w * art_h;
    for (int32_t i = 0; i < texels; ++i) {
        if (mask[i] == 0) continue;
        const uint8_t* ink = colours != nullptr ? colours + static_cast<size_t>(i) * 4 : colour;
        drop_shard(burst, i, art_w, art_h, origin_x, origin_y, texel, hit, intensity, ink[0],
                   ink[1], ink[2], ink[3]);
    }
}

// One step: age every shard, and move the live ones. True while anything is still in the air.
inline bool advance(Burst& burst, double delta) {
    const float step = static_cast<float>(delta);
    for (int32_t i = burst.count - 1; i >= 0; --i) {
        Shard& shard = burst.shards[i];
        shard.age += step;
        if (shard.age >= shard.life) {
            burst.shards[i] = burst.shards[burst.count - 1];
            --burst.count;
            continue;
        }
        if (shard.resting) continue;
        shard.vy += kGravity * step;
        shard.x += shard.vx * step;
        shard.y += shard.vy * step;
        // The floor, when the caller gave one: the shard lands on it, bounces with a share of
        // the speed it came down at, and settles there once the bounce is small.
        if (shard.y + shard.size >= burst.floor_y) {
            shard.y = burst.floor_y - shard.size;
            if (shard.vy > 0.0f) shard.vy = -shard.vy * kBounce;
            // Up the screen is negative y: a bounce that is no faster than the settle speed is
            // the last one, whatever its sign.
            if (std::fabs(shard.vy) < kRestSpeed) {
                shard.vy = 0.0f;
                shard.vx = 0.0f;
                shard.resting = true;
            }
        }
    }
    return burst.count > 0;
}

// The alpha a shard is drawn at: whole until the last `kFade` seconds of its life.
[[nodiscard]] inline float fade_of(const Shard& shard) {
    const float left = shard.life - shard.age;
    if (left >= kFade) return 1.0f;
    if (left <= 0.0f) return 0.0f;
    return left / kFade;
}

// A filled mask for a plain rectangle of art: what a caller with no per-texel painting (V1's
// hearts, which are one colour each) hands in.
inline void fill_mask(uint8_t* mask, int32_t texels) {
    for (int32_t i = 0; i < texels; ++i) mask[i] = 1;
}

}  // namespace farlands::ui::shatter

#endif  // FARLANDS_UI_SHATTER_MOTION_HPP
