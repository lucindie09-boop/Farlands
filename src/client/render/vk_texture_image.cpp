// The decoder behind vk1::decode_image_rgba8: stb_image, so the block textures and the gui art load
// on every platform the client is meant to reach.
//
// This file used Windows Imaging Component until the platform step, on the argument that a 16x16
// pixel-art PNG did not justify an image library. That argument stopped holding when the target
// became more than one platform: a non-Windows build had no decoder at all, and every layer fell
// back to the checker. stb_image is one public-domain header in `third_party/stb/`, decoded here and
// compiled in this translation unit only, and it reads PNG, TGA and JPEG with no COM apartment and
// no link library.

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#include "third_party/stb/stb_image.h"

#include "src/client/render/vk_texture_sources.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

bool decode_image_rgba8(const std::string& path, int& width, int& height,
                        std::vector<uint8_t>& out) {
    width = 0;
    height = 0;
    out.clear();

    int file_width = 0;
    int file_height = 0;
    int channels = 0;
    // Four channels whatever the file holds: the fragment shader cuts out on alpha (a plant's
    // crossed planes, a glass frame's holes), so a missing alpha channel becomes opaque rather
    // than a missing fourth byte.
    stbi_uc* pixels = stbi_load(path.c_str(), &file_width, &file_height, &channels, 4);
    if (pixels == nullptr) {
        return false;
    }
    if (file_width <= 0 || file_height <= 0) {
        stbi_image_free(pixels);
        return false;
    }
    const std::size_t bytes =
        static_cast<std::size_t>(file_width) * static_cast<std::size_t>(file_height) * 4u;
    out.assign(pixels, pixels + bytes);
    stbi_image_free(pixels);
    width = file_width;
    height = file_height;
    return true;
}

} // namespace vk1
