#ifndef FARLANDS_RENDER_CAMERA_JITTER_HPP
#define FARLANDS_RENDER_CAMERA_JITTER_HPP

#include <cmath>
#include <cstdint>

namespace farlands {
namespace render {

// The camera effect's arithmetic: a small offset that holds for a step and then jumps to a
// new one, so the picture shakes at a rate rather than at the frame rate.
//
// Transcribed from `shader_overlay.gd`'s camera case: the effect writes the camera's own
// offset, the frame is drawn with it, and the offset is taken back before the next one. The
// step is a whole number of `rate` per second, so a 144 fps run and a 30 fps run shake the
// same way; a per-frame random offset would be a different effect at every frame rate.

// A whole-numbered step hashed to -1..1. The multiply-and-fract mix, not sin(): a sine's
// argument loses its last bits on a long run and the shake settles into a pattern.
[[nodiscard]] inline double jitter_hash(uint32_t step, uint32_t salt) {
    uint32_t x = step * 747796405u + salt * 2891336453u;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return static_cast<double>(x) / 2147483647.5 - 1.0;
}

// The offset in metres, x and y. `strength` is the largest offset either axis may take, and
// `rate` the shakes a second; a zero strength or rate is no offset at all.
inline void camera_jitter_offset(double seconds, double strength, double rate, float out[2]) {
    out[0] = 0.0f;
    out[1] = 0.0f;
    if (!(strength > 0.0) || !(rate > 0.0)) {
        return;
    }
    const double at = seconds > 0.0 ? seconds : 0.0;
    const auto step = static_cast<uint32_t>(std::floor(at * rate));
    out[0] = static_cast<float>(strength * jitter_hash(step, 1u));
    out[1] = static_cast<float>(strength * jitter_hash(step, 2u));
}

} // namespace render
} // namespace farlands

#endif // FARLANDS_RENDER_CAMERA_JITTER_HPP
