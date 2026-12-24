#ifndef FARLANDS_VK_SKIN_BODY_INTERNAL_HPP
#define FARLANDS_VK_SKIN_BODY_INTERNAL_HPP

// The player body's box model and its screen projection, shared by vk_skin.cpp's
// draw_skin_body/draw_inventory_preview and pick_skin_body's ray cast. Split out of
// vk_skin.cpp's anonymous namespace when the pick needed the same geometry; the text
// is the same, `inline` because a header cannot hold an anonymous namespace's copy.

#include "src/client/ui/vk_ui.hpp"

#include "core/skin_pixels.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {
namespace skin_body {

// ---- The game's player body, as boxes ---------------------------------------------
//
// The game's preview is a real `player_model` under a camera (`skin_preview.hpp`: yaw -35,
// pitch 14, 34 units back). The boxes below are that model's parts in its own units: an 8x8x8
// head, an 8x12x4 body and 4x12x4 arms and legs, standing on y = 0 and 32 units tall. Every box
// has its own island of the 64x64 atlas, and the six rects are front, back, right, left, top and
// bottom -- the classic packing, with the front ones the rects `core/skin_pixels.hpp` names.
struct BodyBox {
    float centre_x = 0.0f;
    float centre_z = 0.0f;
    float bottom_y = 0.0f;
    float half_w = 0.0f;
    float half_d = 0.0f;
    float height = 0.0f;
    farlands::skin::Rect faces[6];
};

constexpr farlands::skin::Rect atlas_rect(int x, int y, int w, int h) {
    return farlands::skin::Rect{x, y, w, h};
}

// The boxes are `assets/models/player.glb`'s own parts, read off the file: legs and torso
// are the classic 4/8-wide boxes, but the arms are the slim 3x12x4 kind -- node 3 and 4's
// meshes measure x -1.5..1.5 at pivots -+5.5, not the 4-wide arms a classic skin layout
// assumes. Their atlas regions pack the same way: the front and back faces are 3 texels
// wide, the sides 4, and the top/bottom 3x4. x centres are the glb's, so the figure is
// not mirrored against the game the way the old table was.
constexpr BodyBox kBodyBoxes[] = {
    // The right leg and the left, then the body, the right arm and the left, then the head.
    {-2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 12.0f,
     {atlas_rect(4, 20, 4, 12), atlas_rect(12, 20, 4, 12), atlas_rect(8, 20, 4, 12),
      atlas_rect(0, 20, 4, 12), atlas_rect(4, 16, 4, 4), atlas_rect(8, 16, 4, 4)}},
    {2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 12.0f,
     {atlas_rect(20, 52, 4, 12), atlas_rect(28, 52, 4, 12), atlas_rect(24, 52, 4, 12),
      atlas_rect(16, 52, 4, 12), atlas_rect(20, 48, 4, 4), atlas_rect(24, 48, 4, 4)}},
    {0.0f, 0.0f, 12.0f, 4.0f, 2.0f, 12.0f,
     {atlas_rect(20, 20, 8, 12), atlas_rect(32, 20, 8, 12), atlas_rect(28, 20, 4, 12),
      atlas_rect(16, 20, 4, 12), atlas_rect(20, 16, 8, 4), atlas_rect(28, 16, 8, 4)}},
    {-5.5f, 0.0f, 12.0f, 1.5f, 2.0f, 12.0f,
     {atlas_rect(44, 20, 3, 12), atlas_rect(51, 20, 3, 12), atlas_rect(47, 20, 4, 12),
      atlas_rect(40, 20, 4, 12), atlas_rect(44, 16, 3, 4), atlas_rect(47, 16, 3, 4)}},
    {5.5f, 0.0f, 12.0f, 1.5f, 2.0f, 12.0f,
     {atlas_rect(36, 52, 3, 12), atlas_rect(43, 52, 3, 12), atlas_rect(39, 52, 4, 12),
      atlas_rect(32, 52, 4, 12), atlas_rect(36, 48, 3, 4), atlas_rect(39, 48, 3, 4)}},
    {0.0f, 0.0f, 24.0f, 4.0f, 4.0f, 8.0f,
     {atlas_rect(8, 8, 8, 8), atlas_rect(24, 8, 8, 8), atlas_rect(16, 8, 8, 8),
      atlas_rect(0, 8, 8, 8), atlas_rect(8, 0, 8, 8), atlas_rect(16, 0, 8, 8)}},
};

constexpr float kDegrees = 3.14159265358979f / 180.0f;

struct Projected {
    float x = 0.0f;
    float y = 0.0f;
    // How far into the screen the point is: larger is nearer, which is the order the faces are
    // drawn in.
    float depth = 0.0f;
};

// The camera the whole figure is seen from: the game's yaw and pitch, and the framing a box
// `focal` pixels tall gives the body's 34 units.
struct View {
    float cos_yaw = 1.0f;
    float sin_yaw = 0.0f;
    float cos_pitch = 1.0f;
    float sin_pitch = 0.0f;
    float dist = 34.0f;
    float focal = 1.0f;
    float cx = 0.0f;
    float cy = 0.0f;
    // The inventory preview's camera is orthographic (`Camera3D::PROJECTION_ORTHOGONAL`):
    // depth still sorts the faces but no longer shrinks them.
    bool ortho = false;
};

// One model point on the screen. The body stands on y = 0 and is 32 units tall, so y is taken
// from its middle and the figure comes out centred in the box.
inline Projected project(const View& view, float px, float py, float pz) {
    const float centred = py - 16.0f;
    const float xr = px * view.cos_yaw + pz * view.sin_yaw;
    const float zr = -px * view.sin_yaw + pz * view.cos_yaw;
    const float yr = centred * view.cos_pitch - zr * view.sin_pitch;
    const float depth = centred * view.sin_pitch + zr * view.cos_pitch;
    const float from_camera = view.dist - depth;
    const float scale = view.ortho ? view.focal / view.dist
                                   : view.focal / (from_camera > 1.0f ? from_camera : 1.0f);
    return Projected{view.cx + xr * scale, view.cy - yr * scale, depth};
}

// The four corners of one face of a box, top-left first and round the face: the order the texels
// run in and the order `add_solid_quad` fills.
inline void face_corners(const BodyBox& box, int32_t face, float out[4][3]) {
    const float x0 = box.centre_x - box.half_w;
    const float x1 = box.centre_x + box.half_w;
    const float y0 = box.bottom_y;
    const float y1 = box.bottom_y + box.height;
    const float z0 = box.centre_z - box.half_d;
    const float z1 = box.centre_z + box.half_d;
    switch (face) {
        case 0:  // front
            out[0][0] = x0; out[0][1] = y1; out[0][2] = z1;
            out[1][0] = x1; out[1][1] = y1; out[1][2] = z1;
            out[2][0] = x1; out[2][1] = y0; out[2][2] = z1;
            out[3][0] = x0; out[3][1] = y0; out[3][2] = z1;
            break;
        case 1:  // back
            out[0][0] = x1; out[0][1] = y1; out[0][2] = z0;
            out[1][0] = x0; out[1][1] = y1; out[1][2] = z0;
            out[2][0] = x0; out[2][1] = y0; out[2][2] = z0;
            out[3][0] = x1; out[3][1] = y0; out[3][2] = z0;
            break;
        case 2:  // right
            out[0][0] = x1; out[0][1] = y1; out[0][2] = z0;
            out[1][0] = x1; out[1][1] = y1; out[1][2] = z1;
            out[2][0] = x1; out[2][1] = y0; out[2][2] = z1;
            out[3][0] = x1; out[3][1] = y0; out[3][2] = z0;
            break;
        case 3:  // left
            out[0][0] = x0; out[0][1] = y1; out[0][2] = z1;
            out[1][0] = x0; out[1][1] = y1; out[1][2] = z0;
            out[2][0] = x0; out[2][1] = y0; out[2][2] = z0;
            out[3][0] = x0; out[3][1] = y0; out[3][2] = z1;
            break;
        case 4:  // top
            out[0][0] = x0; out[0][1] = y1; out[0][2] = z0;
            out[1][0] = x1; out[1][1] = y1; out[1][2] = z0;
            out[2][0] = x1; out[2][1] = y1; out[2][2] = z1;
            out[3][0] = x0; out[3][1] = y1; out[3][2] = z1;
            break;
        default:  // bottom
            out[0][0] = x0; out[0][1] = y0; out[0][2] = z1;
            out[1][0] = x1; out[1][1] = y0; out[1][2] = z1;
            out[2][0] = x1; out[2][1] = y0; out[2][2] = z0;
            out[3][0] = x0; out[3][1] = y0; out[3][2] = z0;
            break;
    }
}

// True when the face's normal turns towards the camera at (0, 16, dist): a face turned away is
// behind the body and is not drawn. `head_pitch`/`head_yaw` (radians, 0 for none) turn the
// normal the way the inventory preview turns the head's corners, so a face the look swung
// towards the camera is not culled.
inline bool turned_to_camera(const View& view, const BodyBox& box, int32_t face, float head_pitch,
                      float head_yaw) {
    float normal[3] = {0.0f, 0.0f, 0.0f};
    static constexpr float kNormals[6][3] = {{0, 0, 1},  {0, 0, -1}, {1, 0, 0},
                                            {-1, 0, 0}, {0, 1, 0},  {0, -1, 0}};
    for (int32_t i = 0; i < 3; ++i) normal[i] = kNormals[face][i];
    if (head_pitch != 0.0f || head_yaw != 0.0f) {
        // The same Ry(yaw) * Rx(pitch) the corners take, minus the pivot a normal does not need.
        const float x0 = normal[0];
        const float y0 = normal[1];
        const float z0 = normal[2];
        const float cy = std::cos(head_pitch);
        const float sy = std::sin(head_pitch);
        const float y1 = y0 * cy - z0 * sy;
        const float z1 = y0 * sy + z0 * cy;
        const float cx = std::cos(head_yaw);
        const float sx = std::sin(head_yaw);
        normal[0] = x0 * cx + z1 * sx;
        normal[1] = y1;
        normal[2] = -x0 * sx + z1 * cx;
    }
    const float nx = normal[0] * view.cos_yaw + normal[2] * view.sin_yaw;
    const float nz = -normal[0] * view.sin_yaw + normal[2] * view.cos_yaw;
    const float ny = normal[1] * view.cos_pitch - nz * view.sin_pitch;
    const float nz2 = normal[1] * view.sin_pitch + nz * view.cos_pitch;
    // The view vector is the camera less the face's own middle.
    const float vx = -box.centre_x;
    const float vy = 16.0f - (box.bottom_y + box.height * 0.5f);
    const float vz = view.dist - box.centre_z;
    return nx * vx + ny * vy + nz2 * vz > 0.0f;
}

// A point on a face from its own (u, v): 0..1 across the texels and 0..1 down them.
inline Projected mix(const Projected (&corners)[4], float u, float v) {
    const float tu = 1.0f - u;
    const float tv = 1.0f - v;
    return Projected{corners[0].x * tu * tv + corners[1].x * u * tv + corners[2].x * u * v +
                         corners[3].x * tu * v,
                     corners[0].y * tu * tv + corners[1].y * u * tv + corners[2].y * u * v +
                         corners[3].y * tu * v,
                     0.0f};
}

// One face, texel by texel: a transparent texel is a hole, which is how a modern skin paints
// only the faces it uses.
inline void draw_face(UiRenderer& ui, const farlands::skin::Image& image, const Projected (&corners)[4],
               farlands::skin::Rect rect, bool uv_grid = false) {
    if (!rect.valid()) return;
    for (int32_t row = 0; row < rect.h; ++row) {
        for (int32_t col = 0; col < rect.w; ++col) {
            const std::array<std::uint8_t, 4> texel = image.at(rect.x + col, rect.y + row);
            if (texel[3] == 0) continue;
            const float u0 = static_cast<float>(col) / static_cast<float>(rect.w);
            const float u1 = static_cast<float>(col + 1) / static_cast<float>(rect.w);
            const float v0 = static_cast<float>(row) / static_cast<float>(rect.h);
            const float v1 = static_cast<float>(row + 1) / static_cast<float>(rect.h);
            const Projected p00 = mix(corners, u0, v0);
            const Projected p10 = mix(corners, u1, v0);
            const Projected p11 = mix(corners, u1, v1);
            const Projected p01 = mix(corners, u0, v1);
            float quad[4][2] = {{p00.x, p00.y}, {p10.x, p10.y}, {p11.x, p11.y}, {p01.x, p01.y}};
            if (uv_grid) {
                // The game's UV overlay reads as wireframe: each texel pulled a step in
                // from its edges so the page's own ink shows through the gaps.
                const float cx = (p00.x + p10.x + p11.x + p01.x) * 0.25f;
                const float cy = (p00.y + p10.y + p11.y + p01.y) * 0.25f;
                for (auto& corner : quad) {
                    corner[0] = cx + (corner[0] - cx) * 0.72f;
                    corner[1] = cy + (corner[1] - cy) * 0.72f;
                }
            }
            ui.add_solid_quad(quad, UiColour{texel[0], texel[1], texel[2], texel[3]});
        }
    }
}

// The neck the inventory preview's head turns about: the head box's bottom face, where the
// body's top is (the last of kBodyBoxes stands on y = 24).
constexpr float kNeck[3] = {0.0f, 24.0f, 0.0f};
constexpr std::size_t kHeadBox = 5;

// One corner of the head, turned by the preview's look: Ry(yaw) * Rx(pitch) about the neck,
// the euler order the game's `Node3D::set_rotation` gives the head node (YXZ).
inline void turn_head_corner(float& x, float& y, float& z, float pitch, float yaw) {
    const float vx = x - kNeck[0];
    const float vy = y - kNeck[1];
    const float vz = z - kNeck[2];
    const float cy = std::cos(pitch);
    const float sy = std::sin(pitch);
    const float y1 = vy * cy - vz * sy;
    const float z1 = vy * sy + vz * cy;
    const float cx = std::cos(yaw);
    const float sx = std::sin(yaw);
    x = kNeck[0] + vx * cx + z1 * sx;
    y = kNeck[1] + y1;
    z = kNeck[2] - vx * sx + z1 * cx;
}

// Every visible face of the figure, far to near, each texel its own quad. `head_pitch` and
// `head_yaw` are radians; zero leaves the head box standing as authored.
inline void draw_figure(UiRenderer& ui, const farlands::skin::Image& image, const View& view,
                 float head_pitch, float head_yaw, bool uv_grid = false) {
    struct Face {
        Projected corners[4];
        float depth = 0.0f;
        farlands::skin::Rect rect;
    };
    std::vector<Face> faces;
    faces.reserve(sizeof(kBodyBoxes) / sizeof(kBodyBoxes[0]) * 6u);
    const bool head_turns = head_pitch != 0.0f || head_yaw != 0.0f;
    for (std::size_t bi = 0; bi < sizeof(kBodyBoxes) / sizeof(kBodyBoxes[0]); ++bi) {
        const BodyBox& box = kBodyBoxes[bi];
        const bool head = head_turns && bi == kHeadBox;
        for (int32_t f = 0; f < 6; ++f) {
            if (!turned_to_camera(view, box, f, head ? head_pitch : 0.0f,
                                  head ? head_yaw : 0.0f)) {
                continue;
            }
            float raw[4][3] = {};
            face_corners(box, f, raw);
            if (head) {
                for (int32_t c = 0; c < 4; ++c) {
                    turn_head_corner(raw[c][0], raw[c][1], raw[c][2], head_pitch, head_yaw);
                }
            }
            Face face;
            for (int32_t c = 0; c < 4; ++c) {
                face.corners[c] = project(view, raw[c][0], raw[c][1], raw[c][2]);
            }
            // Far to near, so a limb in front of the body stands over it.
            face.depth = (face.corners[0].depth + face.corners[1].depth + face.corners[2].depth +
                          face.corners[3].depth) *
                         0.25f;
            face.rect = farlands::skin::scaled(box.faces[f], image.width);
            faces.push_back(face);
        }
    }
    // Far first: a face nearest the camera is drawn last, over the body behind it.
    std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) {
        return a.depth < b.depth;
    });
    for (const Face& face : faces) {
        draw_face(ui, image, face.corners, face.rect, uv_grid);
    }
}

} // namespace skin_body
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SKIN_BODY_INTERNAL_HPP
