#include "tools/vk/vk_skin.hpp"

#include "tools/vk/vk_texture_sources.hpp"
#include "tools/vk/vk_ui.hpp"

#include <cstdio>
#include <filesystem>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// Every `*.png` under `user/skins`, by stem, in name order.
std::vector<farlands::skin::Choice> user_skins() {
    std::vector<farlands::skin::Choice> found;
    std::error_code code;
    const std::filesystem::path root{"user/skins"};
    if (!std::filesystem::is_directory(root, code)) return found;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(root, code)) {
        if (!entry.is_regular_file(code)) continue;
        if (entry.path().extension() != ".png") continue;
        found.push_back(farlands::skin::Choice{entry.path().stem().string(),
                                               entry.path().generic_string(), true});
    }
    std::sort(found.begin(), found.end(),
              [](const farlands::skin::Choice& a, const farlands::skin::Choice& b) {
                  return a.name < b.name;
              });
    return found;
}

bool decode(const farlands::skin::Choice& choice, farlands::skin::Image& image) {
    int width = 0;
    int height = 0;
    if (!decode_image_rgba8(choice.path, width, height, image.pixels)) return false;
    if (width <= 0 || height <= 0) return false;
    image.width = width;
    image.height = height;
    return true;
}

} // namespace

BodySkin load_body_skin(const std::string& preferred, std::string* error) {
    BodySkin skin;
    std::vector<farlands::skin::Choice> files = user_skins();
    files.push_back(farlands::skin::Choice{"skin", farlands::skin::kShippedSkin, false});
    skin.choice = farlands::skin::choose(files, preferred);
    if (!skin.choice.path.empty() && decode(skin.choice, skin.image)) {
        skin.palette = farlands::skin::palette_of(skin.image);
        skin.loaded = true;
        return skin;
    }
    if (error != nullptr) {
        *error = skin.choice.path.empty() ? "no skin file"
                                          : skin.choice.path + " did not decode";
    }
    // A file that would not decode is not the end: the shipped skin is known good, and the
    // built-in palette needs nothing at all.
    const farlands::skin::Choice shipped{"skin", farlands::skin::kShippedSkin, false};
    if (skin.choice.path != shipped.path && decode(shipped, skin.image)) {
        skin.choice = shipped;
        skin.palette = farlands::skin::palette_of(skin.image);
        skin.loaded = true;
        return skin;
    }
    skin.choice = farlands::skin::choose({}, preferred);
    skin.palette = farlands::skin::Palette{};
    return skin;
}

void print_skin_line(const BodySkin& skin) {
    const auto& p = skin.palette;
    std::printf("[v1] skin: %s%s %dx%d, head %u,%u,%u, body %u,%u,%u, arm %u,%u,%u, "
                "leg %u,%u,%u\n",
                skin.choice.name.c_str(), skin.loaded ? "" : " (built-in palette)",
                skin.image.width, skin.image.height, p.head[0], p.head[1], p.head[2],
                p.body[0], p.body[1], p.body[2], p.arm[0], p.arm[1], p.arm[2], p.leg[0],
                p.leg[1], p.leg[2]);
    std::fflush(stdout);
}

std::array<std::array<std::uint8_t, 4>, 64> skin_face(const BodySkin& skin) {
    return farlands::skin::face_texels(skin.image, farlands::skin::kHeadFront);
}

int run_skin_demo(const std::string& preferred) {
    std::string error;
    const BodySkin skin = load_body_skin(preferred, &error);
    if (!error.empty()) std::printf("[v1] skin-demo: %s\n", error.c_str());
    print_skin_line(skin);
    std::printf("[v1] skin-demo: layout %s, face %s\n",
                farlands::skin::layout_supported(skin.image) ? "64x64" : "not 64x64",
                skin.loaded ? "decoded" : "built-in");
    return 0;
}

void draw_skin_face(UiRenderer& ui, std::array<std::array<std::uint8_t, 4>, 64> face,
                    float scale) {
    const float size = scale * 2.0f;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            const auto& texel = face[static_cast<std::size_t>(y) * 8 + static_cast<std::size_t>(x)];
            if (texel[3] == 0) continue;
            ui.add_rect(8.0f + static_cast<float>(x) * size, 8.0f + static_cast<float>(y) * size,
                        size, size, UiColour{texel[0], texel[1], texel[2], texel[3]});
        }
    }
}

} // namespace detail
} // namespace vk1
