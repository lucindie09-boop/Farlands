// The break crack's geometry. See vk_overlay_internal.hpp for what this is and why.

#include "src/client/render/vk_overlay_internal.hpp"

#include "core/mining_progress.hpp"
#include "src/client/base/vk_texture_sources.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace overlay_crack {

namespace {

// How far off the face the crack sits, in blocks: enough that it is not z-fighting with
// the block it marks, small enough that it does not float. The game's overlay lifts its
// cube by the same kind of hair.
constexpr float kLift = 0.002f;

// A texel is drawn if the picture has an opaque one there. The game's crack art is a
// soft grey, so "more than a quarter opaque" is the threshold that keeps the faint
// corners of a stage without drawing its fully transparent margin.
constexpr uint8_t kOpaque = 64;

// Where a picture coordinate lands on one face of the unit block. `u` runs left to right
// and `v` top to bottom, the way the sprite is authored; the block's cell is the unit
// cube, so a face's plane sits at 0 or 1 and the lift pushes it just outside.
void face_point(int32_t face, float u, float v, float& x, float& y, float& z) {
    switch (face) {
        case 0:  // +Y, the top: the picture lies flat, read from the north edge
            x = u;
            y = 1.0f + kLift;
            z = 1.0f - v;
            break;
        case 1:  // -Y, the bottom
            x = u;
            y = -kLift;
            z = v;
            break;
        case 2:  // +Z
            x = u;
            y = 1.0f - v;
            z = 1.0f + kLift;
            break;
        case 3:  // -Z
            x = 1.0f - u;
            y = 1.0f - v;
            z = -kLift;
            break;
        case 4:  // +X
            x = 1.0f + kLift;
            y = 1.0f - v;
            z = 1.0f - u;
            break;
        default:  // -X
            x = -kLift;
            y = 1.0f - v;
            z = u;
            break;
    }
}

// One quad a visible texel, on each of the six faces: a face of the block is exactly one
// picture, which is what the game's own overlay does with the same art.
void append_quads(int32_t width, int32_t height, const std::vector<uint8_t>& pixels,
                  std::vector<float>& positions, std::vector<uint32_t>& indices) {
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    for (int32_t face = 0; face < 6; ++face) {
        for (int32_t py = 0; py < height; ++py) {
            for (int32_t px = 0; px < width; ++px) {
                const size_t at = (static_cast<size_t>(py) * static_cast<size_t>(width) +
                                   static_cast<size_t>(px)) * 4;
                if (at + 3 >= pixels.size() || pixels[at + 3] < kOpaque) {
                    continue;
                }
                const float u0 = static_cast<float>(px) / w;
                const float u1 = static_cast<float>(px + 1) / w;
                const float v0 = static_cast<float>(py) / h;
                const float v1 = static_cast<float>(py + 1) / h;
                const float corners[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
                const uint32_t base = static_cast<uint32_t>(positions.size() / 3);
                for (int32_t corner = 0; corner < 4; ++corner) {
                    float x = 0.0f;
                    float y = 0.0f;
                    float z = 0.0f;
                    face_point(face, corners[corner][0], corners[corner][1], x, y, z);
                    positions.push_back(x);
                    positions.push_back(y);
                    positions.push_back(z);
                }
                const uint32_t order[6] = {0, 1, 2, 0, 2, 3};
                for (const uint32_t index : order) {
                    indices.push_back(base + index);
                }
            }
        }
    }
}

} // namespace

int32_t load(std::vector<std::vector<float>>& positions,
             std::vector<std::vector<uint32_t>>& indices) {
    positions.clear();
    indices.clear();
    positions.resize(static_cast<size_t>(VoxelEngine::kBreakStages));
    indices.resize(static_cast<size_t>(VoxelEngine::kBreakStages));
    int32_t loaded = 0;
    for (int32_t stage = 0; stage < VoxelEngine::kBreakStages; ++stage) {
        char path[160];
        std::snprintf(path, sizeof(path), "%s%02d.png", "assets/textures/animated/l0_sprite_",
                      stage + 1);
        int32_t width = 0;
        int32_t height = 0;
        std::vector<uint8_t> pixels;
        const size_t slot = static_cast<size_t>(stage);
        if (!decode_image_rgba8(path, width, height, pixels) || width <= 0 || height <= 0) {
            // A missing picture is a stage that draws nothing, not a failed launch.
            std::fprintf(stderr, "overlay: crack stage %d not readable (%s)\n", stage + 1, path);
            continue;
        }
        append_quads(width, height, pixels, positions[slot], indices[slot]);
        ++loaded;
    }
    return loaded;
}

} // namespace overlay_crack
} // namespace vk1
