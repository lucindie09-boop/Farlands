#include "src/client/mobs/vk_mobs_skin.hpp"

#include "src/client/render/vk_texture_sources.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The image beside a model: the same path with its extension replaced by `.png`.
std::string png_beside(const std::string& model_path) {
    const size_t slash = model_path.find_last_of("/\\");
    const size_t dot = model_path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return model_path + ".png";
    }
    return model_path.substr(0, dot) + ".png";
}

// The file's own name, for a line that names the picture rather than the whole path.
std::string file_name_of(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace

MobSkin load_mob_skin(const std::string& model_path, const VoxelEngine::obj::Model& model) {
    MobSkin skin;
    for (const VoxelEngine::obj::Part& part : model.parts) {
        skin.triangles += static_cast<std::int32_t>(part.triangle_count());
        if (part.has_uvs()) skin.uv_triangles += static_cast<std::int32_t>(part.triangle_count());
    }
    const std::string path = png_beside(model_path);
    skin.loaded = decode_image_rgba8(path, skin.width, skin.height, skin.pixels);
    if (!skin.loaded) {
        skin.pixels.clear();
        return skin;
    }
    // A picture with no texel is not a skin: the sampler below would divide by zero. The pixel
    // count is checked too, so a short decode cannot be read past its end.
    if (skin.width <= 0 || skin.height <= 0) {
        skin.loaded = false;
        skin.pixels.clear();
        skin.width = 0;
        skin.height = 0;
        return skin;
    }
    const size_t needed =
        static_cast<size_t>(skin.width) * static_cast<size_t>(skin.height) * 4u;
    if (skin.pixels.size() < needed) {
        skin.loaded = false;
        skin.pixels.clear();
        skin.width = 0;
        skin.height = 0;
    }
    return skin;
}

bool skin_texel(const MobSkin& skin, float u, float v, std::uint8_t out_rgb[3]) {
    if (!skin.loaded || skin.width <= 0 || skin.height <= 0) return false;
    // Wrapping, not clamping: a face's uv may run past 1 on a model whose boxes repeat their
    // picture, and `fmod` keeps a negative uv inside the image too.
    const float uu = u - std::floor(u);
    const float vv = v - std::floor(v);
    int x = static_cast<int>(uu * static_cast<float>(skin.width));
    int row = static_cast<int>((1.0f - vv) * static_cast<float>(skin.height));
    if (x < 0) x = 0;
    if (x >= skin.width) x = skin.width - 1;
    if (row < 0) row = 0;
    if (row >= skin.height) row = skin.height - 1;
    const size_t at = (static_cast<size_t>(row) * static_cast<size_t>(skin.width) +
                       static_cast<size_t>(x)) *
                      4u;
    out_rgb[0] = skin.pixels[at + 0];
    out_rgb[1] = skin.pixels[at + 1];
    out_rgb[2] = skin.pixels[at + 2];
    return true;
}

void print_mob_skin(const MobSkin& skin, const std::string& model_path) {
    const std::string image = file_name_of(png_beside(model_path));
    if (!skin.loaded) {
        std::printf("[v1] mob: %s not loaded, no PNG, a flat tint per part\n", image.c_str());
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] mob: %s %dx%d, %d of %d triangles take its texel\n", image.c_str(),
                skin.width, skin.height, static_cast<int>(skin.uv_triangles),
                static_cast<int>(skin.triangles));
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
