// The third-person body's skin atlas. See the header for the layout and why a face is one colour.

#include "src/client/player/vk_player_body_skin.hpp"

namespace vk1 {
namespace detail {

namespace {

using farlands::skin::Image;
using farlands::skin::Rect;

// The 64x64 layout, one row a part, in the model's own node order. Each row is top, bottom, front,
// back, right, left -- the order the boxes' faces are built in. The torso's top and bottom are 8
// wide by 4 deep (it is wider than it is deep); a leg's are 4x4 and its sides 4x12. The head, the
// one cube, is 8x8 all round.
//
// The ARMS are the slim ones, because the body's arms are 3 wide (`player.glb`: 3 units by 12 by
// 4, where a leg is 4 by 12 by 4). A slim arm's top and bottom are 3x4, its front and back 3x12,
// and its two sides 4x12 -- the depth, not the width -- so the four islands are 4+3+4+3 wide and
// the classic 4-wide squares read one texel of the next face on every arm. The shipped skin is
// painted this way: its arm tops are 3 texels each at 44 and 47, and its arm sides end at 53, not
// 55.
//
// The wearer's right side is the model's +X, so the "right" islands here are the model's right
// arm and leg (nodes 1 and 4) and the "left" ones are its 0 and 3. The left arm's own islands are
// at 32..45 (the 1.8 layout), not in the 48..63 block below the right one, which no modern skin
// paints.
struct PartLayout {
    Rect face[6];
};

constexpr PartLayout kLayouts[] = {
    // 0: the wearer's LEFT leg (the model's -X side).
    {{Rect{20, 48, 4, 4}, Rect{24, 48, 4, 4}, Rect{20, 52, 4, 12}, Rect{28, 52, 4, 12},
      Rect{16, 52, 4, 12}, Rect{24, 52, 4, 12}}},
    // 1: the wearer's RIGHT leg.
    {{Rect{4, 16, 4, 4}, Rect{8, 16, 4, 4}, Rect{4, 20, 4, 12}, Rect{12, 20, 4, 12},
      Rect{0, 20, 4, 12}, Rect{8, 20, 4, 12}}},
    // 2: the torso.
    {{Rect{20, 16, 8, 4}, Rect{28, 16, 8, 4}, Rect{20, 20, 8, 12}, Rect{32, 20, 8, 12},
      Rect{16, 20, 4, 12}, Rect{28, 20, 4, 12}}},
    // 3: the wearer's LEFT arm -- slim: top and bottom 3 wide, front and back 3 wide, sides 4.
    {{Rect{36, 48, 3, 4}, Rect{39, 48, 3, 4}, Rect{36, 52, 3, 12}, Rect{43, 52, 3, 12},
      Rect{32, 52, 4, 12}, Rect{39, 52, 4, 12}}},
    // 4: the wearer's RIGHT arm -- the main hand, the one that holds the block. Slim too.
    {{Rect{44, 16, 3, 4}, Rect{47, 16, 3, 4}, Rect{44, 20, 3, 12}, Rect{51, 20, 3, 12},
      Rect{40, 20, 4, 12}, Rect{47, 20, 4, 12}}},
    // 5: the head.
    {{Rect{8, 0, 8, 8}, Rect{16, 0, 8, 8}, Rect{8, 8, 8, 8}, Rect{24, 8, 8, 8},
      Rect{0, 8, 8, 8}, Rect{16, 8, 8, 8}}},
};

constexpr int kPartCount = static_cast<int>(sizeof(kLayouts) / sizeof(kLayouts[0]));

} // namespace

void body_part_skin(const Image& image, int part, const std::array<std::uint8_t, 4>& fallback,
                    PartSkin& out) {
    for (int face = 0; face < 6; ++face) {
        out.face[face][0] = static_cast<float>(fallback[0]) / 255.0f;
        out.face[face][1] = static_cast<float>(fallback[1]) / 255.0f;
        out.face[face][2] = static_cast<float>(fallback[2]) / 255.0f;
        out.from_atlas[face] = false;
        out.source[face] = 2;
        out.layer[face] = 0;
        out.uv[face][0][0] = 0.0f;
        out.uv[face][0][1] = 1.0f;
        out.uv[face][1][0] = 1.0f;
        out.uv[face][1][1] = 1.0f;
        out.uv[face][2][0] = 1.0f;
        out.uv[face][2][1] = 0.0f;
        out.uv[face][3][0] = 0.0f;
        out.uv[face][3][1] = 0.0f;
    }
    if (part < 0 || part >= kPartCount || !farlands::skin::layout_supported(image)) {
        return;
    }
    const float inv_width = 1.0f / static_cast<float>(image.width);
    const float inv_height = 1.0f / static_cast<float>(image.height);
    for (int face = 0; face < 6; ++face) {
        // The rects are written for the 64-wide layout and an HD skin scales the same islands,
        // which is the core's own rule (`scaled`).
        const Rect rect = farlands::skin::scaled(kLayouts[part].face[face], image.width);
        const std::array<std::uint8_t, 4> mean = farlands::skin::mean_colour(image, rect);
        // No painted texel: keep the palette, the way `palette_of` does for a half-drawn skin.
        if (mean[3] == 0) continue;
        out.face[face][0] = static_cast<float>(mean[0]) / 255.0f;
        out.face[face][1] = static_cast<float>(mean[1]) / 255.0f;
        out.face[face][2] = static_cast<float>(mean[2]) / 255.0f;
        out.from_atlas[face] = true;
        out.source[face] = 0;
        const float u0 = static_cast<float>(rect.x) * inv_width;
        const float v0 = static_cast<float>(rect.y) * inv_height;
        const float u1 = static_cast<float>(rect.x + rect.w) * inv_width;
        const float v1 = static_cast<float>(rect.y + rect.h) * inv_height;
        // The quad's corners are bottom-left, bottom-right, top-right, top-left.
        out.uv[face][0][0] = u0;
        out.uv[face][0][1] = v1;
        out.uv[face][1][0] = u1;
        out.uv[face][1][1] = v1;
        out.uv[face][2][0] = u1;
        out.uv[face][2][1] = v0;
        out.uv[face][3][0] = u0;
        out.uv[face][3][1] = v0;
    }
}

} // namespace detail
} // namespace vk1
