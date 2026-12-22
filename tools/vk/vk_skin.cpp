#include "tools/vk/vk_skin.hpp"

#include "tools/vk/vk_skin_body_internal.hpp"
#include "tools/vk/vk_texture_sources.hpp"
#include "tools/vk/vk_ui.hpp"
#include "ui/inventory_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <vector>

namespace vk1 {
namespace detail {

using namespace skin_body;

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
    // The preview's figure, as the boxes it is drawn from: the game's camera sees this many of
    // their faces at yaw -35 and pitch 14.
    View view;
    view.cos_yaw = std::cos(-35.0f * kDegrees);
    view.sin_yaw = std::sin(-35.0f * kDegrees);
    view.cos_pitch = std::cos(14.0f * kDegrees);
    view.sin_pitch = std::sin(14.0f * kDegrees);
    int32_t seen = 0;
    for (const BodyBox& box : kBodyBoxes) {
        for (int32_t f = 0; f < 6; ++f) {
            if (turned_to_camera(view, box, f, 0.0f, 0.0f)) ++seen;
        }
    }
    std::printf("[v1] skin-demo: preview body %d boxes, 32 units tall, %d faces seen\n",
                static_cast<int>(sizeof(kBodyBoxes) / sizeof(kBodyBoxes[0])),
                static_cast<int>(seen));
    return 0;
}

void draw_skin_body(UiRenderer& ui, const farlands::skin::Image& image, float x, float y,
                    float height, float yaw, float pitch, bool uv_grid) {
    if (image.empty() || height <= 1.0f) return;
    View view;
    view.cos_yaw = std::cos(yaw * kDegrees);
    view.sin_yaw = std::sin(yaw * kDegrees);
    view.cos_pitch = std::cos(pitch * kDegrees);
    view.sin_pitch = std::sin(pitch * kDegrees);
    // A box `height` pixels tall frames the body's 34 units: the figure is 32 tall and 16 wide,
    // so it stands centred in a box a little wider than half its height.
    view.focal = height;
    view.cx = x + height * 0.31f;
    view.cy = y + height * 0.5f;
    draw_figure(ui, image, view, 0.0f, 0.0f, uv_grid);
}

// The pointer's ray through the same camera `draw_skin_body` sets up, slab-tested against the
// body's boxes: the atlas texel under (px, py) and the face rectangle it belongs to, which is
// what the skin maker's painter needs -- the game's `SkinPreview::raycast_uv` hit the same
// triangles this inverts. `out_face` is the hit face's atlas rect, the fill and box tools'
// bound.
bool pick_skin_body(float px, float py, const farlands::skin::Image& image, float x, float y,
                    float height, float yaw, float pitch, int32_t& out_tx, int32_t& out_ty,
                    farlands::skin::Rect& out_face) {
    if (image.empty() || height <= 1.0f) return false;
    View view;
    view.cos_yaw = std::cos(yaw * kDegrees);
    view.sin_yaw = std::sin(yaw * kDegrees);
    view.cos_pitch = std::cos(pitch * kDegrees);
    view.sin_pitch = std::sin(pitch * kDegrees);
    view.focal = height;
    view.cx = x + height * 0.31f;
    view.cy = y + height * 0.5f;

    // project()'s inverse: screen offset (a, b) is camera-space (X, Y) over depth Z, and the
    // world point at depth Z is P(Z) = O + Z * D with O the camera and D the ray direction.
    const float a = (px - view.cx) / view.focal;
    const float b = (view.cy - py) / view.focal;
    const float cyw = view.cos_yaw;
    const float syw = view.sin_yaw;
    const float cp = view.cos_pitch;
    const float sp = view.sin_pitch;
    const float ox = -view.dist * cp * syw;
    const float oy = view.dist * sp + 16.0f;
    const float oz = view.dist * cp * cyw;
    const float dx = a * cyw + (b * sp + cp) * syw;
    const float dy = b * cp - sp;
    const float dz = a * syw - (b * sp + cp) * cyw;

    // The nearest box the ray enters, and which axis it entered through.
    float best_t = 1.0e30f;
    const BodyBox* hit = nullptr;
    int32_t axis = -1;
    float sign = 0.0f;
    for (const BodyBox& box : kBodyBoxes) {
        const float lo[3] = {box.centre_x - box.half_w, box.bottom_y,
                             box.centre_z - box.half_d};
        const float hi[3] = {box.centre_x + box.half_w, box.bottom_y + box.height,
                             box.centre_z + box.half_d};
        const float o[3] = {ox, oy, oz};
        const float d[3] = {dx, dy, dz};
        float t0 = -1.0e30f;
        float t1 = 1.0e30f;
        int32_t enter_axis = -1;
        float enter_sign = 0.0f;
        for (int32_t i = 0; i < 3; ++i) {
            if (std::fabs(d[i]) < 1.0e-9f) {
                if (o[i] < lo[i] || o[i] > hi[i]) {
                    t0 = 1.0f;
                    t1 = -1.0f;
                    break;
                }
                continue;
            }
            float ta = (lo[i] - o[i]) / d[i];
            float tb = (hi[i] - o[i]) / d[i];
            float s = -1.0f;
            if (ta > tb) {
                std::swap(ta, tb);
                s = 1.0f;
            }
            if (ta > t0) {
                t0 = ta;
                enter_axis = i;
                enter_sign = s;
            }
            t1 = std::min(t1, tb);
        }
        if (enter_axis < 0 || t0 > t1 || t0 <= 0.0f || t0 >= best_t) continue;
        best_t = t0;
        hit = &box;
        axis = enter_axis;
        sign = enter_sign;
    }
    if (hit == nullptr) return false;

    const float hx = ox + best_t * dx;
    const float hy = oy + best_t * dy;
    const float hz = oz + best_t * dz;
    const float x0 = hit->centre_x - hit->half_w;
    const float x1 = hit->centre_x + hit->half_w;
    const float y0 = hit->bottom_y;
    const float y1 = hit->bottom_y + hit->height;
    const float z0 = hit->centre_z - hit->half_d;
    const float z1 = hit->centre_z + hit->half_d;
    const float w = x1 - x0;
    const float h = y1 - y0;
    const float dpt = z1 - z0;
    // The entry axis and direction name the face the ray met first: +z is the front the
    // camera looks at, matching face_corners' order front, back, right, left, top, bottom.
    int32_t face = 0;
    float u = 0.0f;
    float v = 0.0f;
    if (axis == 2) {
        face = sign > 0.0f ? 0 : 1;
        u = face == 0 ? (hx - x0) / w : (x1 - hx) / w;
        v = (y1 - hy) / h;
    } else if (axis == 0) {
        face = sign < 0.0f ? 3 : 2;
        u = face == 2 ? (hz - z0) / dpt : (z1 - hz) / dpt;
        v = (y1 - hy) / h;
    } else {
        face = sign > 0.0f ? 4 : 5;
        u = (hx - x0) / w;
        v = face == 4 ? (hz - z0) / dpt : (z1 - hz) / dpt;
    }
    u = std::clamp(u, 0.0f, 1.0f);
    v = std::clamp(v, 0.0f, 1.0f);

    const farlands::skin::Rect rect = farlands::skin::scaled(hit->faces[face], image.width);
    if (!rect.valid()) return false;
    const int32_t col = std::clamp(static_cast<int32_t>(u * rect.w), 0, rect.w - 1);
    const int32_t row = std::clamp(static_cast<int32_t>(v * rect.h), 0, rect.h - 1);
    out_tx = rect.x + col;
    out_ty = rect.y + row;
    out_face = rect;
    return true;
}

void draw_inventory_preview(UiRenderer& ui, const farlands::skin::Image& image, float x,
                            float y, float w, float h, float turn, float head_yaw,
                            float head_pitch) {
    if (image.empty() || w < 2.0f || h < 2.0f) return;
    namespace layout = farlands::ui::inventory_layout;
    // The game's SubViewport camera is orthographic and fits the body's own box: the figure
    // is 16 wide, 32 tall and 8 deep, the field's aspect decides which side binds, and
    // kPreviewScale draws it a step inside that fit (`inventory_preview.cpp`'s camera size).
    const float aspect = w / h;
    const float across = 16.0f * static_cast<float>(layout::kPreviewFit);
    const float down = 32.0f * static_cast<float>(layout::kPreviewFit);
    const float cam_units =
        std::max(down, across / aspect) / static_cast<float>(layout::kPreviewScale);
    View view;
    view.ortho = true;
    view.dist = 34.0f;
    view.focal = h / cam_units * view.dist;
    view.cx = x + w * 0.5f;
    view.cy = y + h * 0.5f;
    view.cos_yaw = std::cos(turn * kDegrees);
    view.sin_yaw = std::sin(turn * kDegrees);
    draw_figure(ui, image, view, head_pitch * kDegrees, head_yaw * kDegrees);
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
