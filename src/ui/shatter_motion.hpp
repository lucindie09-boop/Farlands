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
#include <cstddef>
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
// What a shard does when it reaches the floor it was given (`Burst::floor_y`, or the
// per-column `floor_top` table when the caller scanned the art's top edge): it bounces with
// this share of the speed it landed at, and comes to rest (sideways travel included) once it
// is slower than `kRestSpeed` a second. The game has no drag on the floor. A burst with no
// floor (the default) keeps falling. These are `ui_shatter_internal.hpp`'s numbers.
inline constexpr float kBounce = 0.35f;
inline constexpr float kRestSpeed = 14.0f;
// The floor table's bound: the hotbar's art is 182 columns wide, so 256 leaves room for a
// wider strip without ever allocating.
inline constexpr int32_t kMaxFloorColumns = 256;
// `rest_in`'s answer for a column with no floor (a gap in the art, or off its edge): the
// shard falls through it, which is what the game's `UIShatterSurface::rest_in` returns for
// a `top_` entry of -1.
inline constexpr float kFloorNone = 1.0e30f;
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
    // The floor column it last touched, -1 while it is still looking for one. The game keeps
    // a settled shard in its column so it cannot drift onto a neighbour's lip
    // (`UIShatter::bounce`); `advance` forgets it the moment the shard is moving vertically.
    int32_t column = -1;
    // The shard's own `UIShatterSurface::box`: a flat rest line plus the side walls that turn
    // it off, in the caller's units. The game keeps the surface per shard, so one `Burst` can
    // hold debris from several slots at once; `has_box` false keeps the burst-level floor
    // rules (`floor_y`/`floor_top`), which is what the hearts use.
    bool has_box = false;
    float box_floor_y = 0.0f;
    float box_x0 = 0.0f;
    float box_x1 = 0.0f;
    // The caller's draw grouping: true draws the shard beneath screen overlays (the hotbar's
    // own bursts, which the game's HUD node keeps under every screen's scrim), false over
    // them (a panel cell's). `draw_spend_shards` splits on it.
    bool under_overlay = false;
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
    // The floor's own shape, when the caller scanned the art it lands on -- the game's
    // `UIShatterSurface::from_top_edge`. `floor_top[c]` is the art row, in floor texels below
    // `floor_origin_y` spaced `floor_texel` apart, of column c's first opaque texel, or -1 for
    // a column that is all gap (a shard over it falls through). The table spans
    // `floor_columns` columns from `floor_origin_x`. With `floor_columns` 0 the flat `floor_y`
    // is the whole floor, as before.
    int32_t floor_columns = 0;
    float floor_origin_x = 0.0f;
    float floor_origin_y = 0.0f;
    float floor_texel = 1.0f;
    int32_t floor_top[kMaxFloorColumns] = {};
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
    // The slot may be a recycled one: a shard that died left its resting flag, floor column
    // and box behind, and a fresh shard is none of those.
    shard.resting = false;
    shard.column = -1;
    shard.has_box = false;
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

// The floor column a shard at `x` belongs to, the game's `UIShatterSurface::column_at`: the
// column its middle stands in, clamped to the table, -1 when the shard is wholly off the
// art's span. With no table the whole width is one floor, so 0.
[[nodiscard]] inline int32_t floor_column_at(const Burst& burst, float x, float size) {
    if (burst.floor_columns <= 0) return 0;
    const float left = burst.floor_origin_x;
    const float right = left + static_cast<float>(burst.floor_columns) * burst.floor_texel;
    if (x + size <= left || x >= right) return -1;
    const int32_t column = static_cast<int32_t>(
        std::floor((x + size * 0.5f - left) / burst.floor_texel));
    if (column < 0) return 0;
    if (column >= burst.floor_columns) return burst.floor_columns - 1;
    return column;
}

// The y a shard's bottom rests at in `column`, the game's `UIShatterSurface::rest_in`:
// `kFloorNone` where the art has a gap or the column is off the table, so the shard falls
// through it. With no table the flat `floor_y` answers for every column.
[[nodiscard]] inline float floor_rest_in(const Burst& burst, int32_t column) {
    if (burst.floor_columns <= 0) return burst.floor_y;
    if (column < 0 || column >= burst.floor_columns) return kFloorNone;
    const int32_t row = burst.floor_top[column];
    if (row < 0) return kFloorNone;
    return burst.floor_origin_y + static_cast<float>(row) * burst.floor_texel;
}

// `max(size.y * 0.5, 0.5)`, the game's `UIShatter::texel_epsilon`: how close to the rest
// line a landed shard has to be before a small bounce is the last one.
[[nodiscard]] inline float floor_epsilon(float size) {
    return size * 0.5f > 0.5f ? size * 0.5f : 0.5f;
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
        // The floor, when the caller gave one. A shard carrying its own box answers to that
        // alone -- flat rest line and side walls, `UIShatterSurface::box`'s whole rule --
        // while the rest read the burst's flat `floor_y` or per-column `floor_top` table
        // (the game's own rule in `UIShatter::bounce`): the column is asked
        // once and kept while the shard is on the floor, so a settled shard cannot drift
        // into the next column and snap up onto its lip; it is forgotten the moment the
        // shard is moving vertically again, because where it comes down next is wherever
        // it happens to be by then.
        if (shard.has_box) {
            if (shard.y + shard.size > shard.box_floor_y) {
                shard.y = shard.box_floor_y - shard.size;
                shard.vy = -shard.vy * kBounce;
            }
            // The walls are asked every frame, not just on landing: a fast shard crosses a
            // side mid-air and turns there.
            if (shard.x < shard.box_x0) {
                shard.x = shard.box_x0;
                shard.vx = std::fabs(shard.vx) * kBounce;
            } else if (shard.x + shard.size > shard.box_x1) {
                shard.x = shard.box_x1 - shard.size;
                shard.vx = -std::fabs(shard.vx) * kBounce;
            }
            if (std::fabs(shard.y + shard.size - shard.box_floor_y) < floor_epsilon(shard.size) &&
                std::fabs(shard.vy) < kRestSpeed) {
                shard.vy = 0.0f;
                shard.vx = 0.0f;
                shard.resting = true;
            }
            continue;
        }
        if (shard.column < 0) {
            shard.column = floor_column_at(burst, shard.x, shard.size);
        }
        const float rest = floor_rest_in(burst, shard.column);
        if (rest < kFloorNone && shard.y + shard.size > rest) {
            shard.y = rest - shard.size;
            shard.vy = -shard.vy * kBounce;
        }
        if (rest < kFloorNone &&
            std::fabs(shard.y + shard.size - rest) < floor_epsilon(shard.size) &&
            std::fabs(shard.vy) < kRestSpeed) {
            // Settled is settled sideways too: a shard resting on an edge with nothing to
            // stop it walks along the edge, out of its dip and into the next one.
            shard.vy = 0.0f;
            shard.vx = 0.0f;
            shard.resting = true;
        } else if (std::fabs(shard.vy) > 1e-6f) {
            shard.column = -1;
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
