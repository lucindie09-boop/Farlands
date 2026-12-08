#pragma once

// The RGBA8 bytes of the two synthetic layers both texture arrays build: the
// magenta/black checker worn when real textures are off, and the solid black a
// missing emissive texture means ("no glow"). Engine-free and byte-exact, so the
// content of an array's synthetic layers can be read without creating an Image --
// and there is one definition of each instead of a copy per fallback path.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace VoxelEngine {
namespace render {

// Fills `out` with width*height*4 RGBA8 bytes of one colour. False for a
// non-positive size, having cleared `out` (an Image cannot be made from it).
[[nodiscard]] inline bool filled_rgba8(int width, int height, uint8_t r, uint8_t g, uint8_t b,
                                       uint8_t a, std::vector<uint8_t>& out) {
    out.clear();
    if (width <= 0 || height <= 0) return false;
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    out.resize(pixels * 4u);
    for (std::size_t i = 0; i < pixels; ++i) {
        const std::size_t at = i * 4u;
        out[at] = r;
        out[at + 1] = g;
        out[at + 2] = b;
        out[at + 3] = a;
    }
    return true;
}

// The magenta/black checker: `cell`-sized squares, magenta (255,0,255) where
// (x/cell + y/cell) is even and black otherwise, alpha 255 everywhere. This is
// what every layer is when block textures are switched off, so a missing texture
// is loud rather than an invisible black face.
[[nodiscard]] inline bool checker_rgba8(int width, int height, std::vector<uint8_t>& out,
                                        int cell = 4) {
    out.clear();
    if (width <= 0 || height <= 0 || cell <= 0) return false;
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    out.assign(pixels * 4u, 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t at =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) * 4u;
            // Red and blue for magenta; green stays 0 for both squares.
            if (((x / cell) + (y / cell)) % 2 == 0) {
                out[at] = 255;
                out[at + 2] = 255;
            }
            out[at + 3] = 255;
        }
    }
    return true;
}

// Solid black with a LIVE alpha: an emissive layer that contributes nothing.
// Alpha 255 rather than 0 because the shaders multiply rgb by a, and a zero alpha
// is the edge case the emissive pass deliberately avoids.
[[nodiscard]] inline bool emissive_black_rgba8(int width, int height,
                                               std::vector<uint8_t>& out) {
    return filled_rgba8(width, height, 0, 0, 0, 255, out);
}

} // namespace render
} // namespace VoxelEngine
