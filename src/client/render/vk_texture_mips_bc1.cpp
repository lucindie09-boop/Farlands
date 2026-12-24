// The Compression row's encoder: BC1 (S3TC/DXT1) for one square level of block art.
//
// The game's own compression is Godot's `Image::compress(S3TC)` on the same 16x16 layers
// (`src/render/texture_array_generator.cpp`), so this is the C++ half of one setting rather than a
// new picture. What matters for a block array is narrower than for a photograph:
//
//   * The art is 16x16 pixel art. A 4x4 block of it holds a handful of colours, so the
//     four-colour endpoint pair is a good fit and no perceptual metric is needed.
//   * The terrain shader DISCARDS below alpha 0.5 (`chunk.frag`), so 1-bit alpha is the same
//     test the uncompressed art gets. That is why BC1 is enough where Godot would reach for
//     DXT5: a soft edge and a cut edge already draw the same.
//
// Both of BC1's modes are used, per block: a block with a texel under 0.5 alpha is encoded in
// the three-colour mode (whose fourth index is transparent) so a plant keeps its hole, and every
// other block is encoded in the four-colour mode so opaque art keeps all four shades. The mode is
// carried by endpoint order, which is the whole trick of the format.

#include "src/client/render/vk_texture_mips_internal.hpp"

#include <algorithm>
#include <cstdio>

namespace vk1 {
namespace texture_mips {
namespace {

// The 5/6/5 endpoint of a texel, so a block's two corners travel in four bytes.
uint16_t pack_565(const uint8_t rgb[3]) {
    return static_cast<uint16_t>(((rgb[0] >> 3) << 11) | ((rgb[1] >> 2) << 5) | (rgb[2] >> 3));
}

// Back to eight bits, which is what the palette is built in.
void unpack_565(uint16_t value, uint8_t rgb[3]) {
    rgb[0] = static_cast<uint8_t>(((value >> 11) & 0x1Fu) * 255u / 31u);
    rgb[1] = static_cast<uint8_t>(((value >> 5) & 0x3Fu) * 255u / 63u);
    rgb[2] = static_cast<uint8_t>((value & 0x1Fu) * 255u / 31u);
}

int distance2(const uint8_t a[3], const uint8_t b[3]) {
    const int dr = static_cast<int>(a[0]) - static_cast<int>(b[0]);
    const int dg = static_cast<int>(a[1]) - static_cast<int>(b[1]);
    const int db = static_cast<int>(a[2]) - static_cast<int>(b[2]);
    return dr * dr + dg * dg + db * db;
}

} // namespace

bool encode_bc1(const uint8_t* rgba, uint32_t size, std::vector<uint8_t>& out) {
    out.clear();
    if (rgba == nullptr || size < 4 || (size % 4u) != 0u) {
        return false;
    }
    const uint32_t blocks = size / 4;
    out.resize(static_cast<std::size_t>(blocks) * blocks * 8u);

    std::size_t at = 0;
    for (uint32_t by = 0; by < blocks; ++by) {
        for (uint32_t bx = 0; bx < blocks; ++bx) {
            uint8_t texels[16][4];
            uint8_t low[3] = {255, 255, 255};
            uint8_t high[3] = {0, 0, 0};
            bool cut = false;
            for (uint32_t y = 0; y < 4; ++y) {
                for (uint32_t x = 0; x < 4; ++x) {
                    const uint8_t* texel = rgba + (static_cast<std::size_t>(by * 4 + y) * size +
                                                   (bx * 4 + x)) * 4u;
                    uint8_t* slot = texels[y * 4 + x];
                    for (int c = 0; c < 4; ++c) slot[c] = texel[c];
                    if (texel[3] < 128) cut = true;
                    for (int c = 0; c < 3; ++c) {
                        low[c] = std::min(low[c], texel[c]);
                        high[c] = std::max(high[c], texel[c]);
                    }
                }
            }

            // Endpoint order picks the mode: c0 > c1 is the four-colour mode, c0 <= c1 the
            // three-colour one with a transparent index 3.
            uint16_t c0 = pack_565(high);
            uint16_t c1 = pack_565(low);
            if (c0 < c1) std::swap(c0, c1);
            if (cut) {
                // Three-colour mode wants c0 <= c1. Swapping the two corners is free; when the
                // block is one flat colour the endpoints are equal, which still selects it.
                std::swap(c0, c1);
            }

            uint8_t palette[4][3];
            unpack_565(c0, palette[0]);
            unpack_565(c1, palette[1]);
            if (c0 > c1) {
                for (int c = 0; c < 3; ++c) {
                    palette[2][c] = static_cast<uint8_t>((2 * palette[0][c] + palette[1][c]) / 3);
                    palette[3][c] = static_cast<uint8_t>((palette[0][c] + 2 * palette[1][c]) / 3);
                }
            } else {
                for (int c = 0; c < 3; ++c) {
                    palette[2][c] = static_cast<uint8_t>((palette[0][c] + palette[1][c]) / 2);
                }
                // Index 3 is the cutout in this mode, not a fourth shade: written to black so the
                // table is fully initialised as well as fully described.
                palette[3][0] = 0;
                palette[3][1] = 0;
                palette[3][2] = 0;
            }

            uint32_t indices = 0;
            const int shades = (c0 > c1) ? 4 : 3;
            for (int i = 0; i < 16; ++i) {
                // The cutout wins over the colour: this index is what draws the hole.
                if (cut && texels[i][3] < 128) {
                    indices |= 3u << (2 * i);
                    continue;
                }
                int best = 0;
                int best_distance = distance2(texels[i], palette[0]);
                for (int s = 1; s < shades; ++s) {
                    const int d = distance2(texels[i], palette[s]);
                    if (d < best_distance) {
                        best_distance = d;
                        best = s;
                    }
                }
                indices |= static_cast<uint32_t>(best) << (2 * i);
            }

            // Little-endian, in the order the format names them: two endpoints, then the
            // sixteen 2-bit indices, texel (0,0) in the lowest bits.
            out[at + 0] = static_cast<uint8_t>(c0 & 0xFFu);
            out[at + 1] = static_cast<uint8_t>(c0 >> 8);
            out[at + 2] = static_cast<uint8_t>(c1 & 0xFFu);
            out[at + 3] = static_cast<uint8_t>(c1 >> 8);
            out[at + 4] = static_cast<uint8_t>(indices & 0xFFu);
            out[at + 5] = static_cast<uint8_t>((indices >> 8) & 0xFFu);
            out[at + 6] = static_cast<uint8_t>((indices >> 16) & 0xFFu);
            out[at + 7] = static_cast<uint8_t>((indices >> 24) & 0xFFu);
            at += 8;
        }
    }
    return true;
}

} // namespace texture_mips
} // namespace vk1
