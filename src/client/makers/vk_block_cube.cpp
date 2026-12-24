// The block maker's preview cube: the game's `BlockPreview` scene drawn as UI quads and picked
// back to a texture coordinate. The geometry is `ViewmodelMeshes::build_unit_cube_mesh`'s --
// six faces, UVs 0..1, texture-top = world-top -- scaled to the game's 12, under the same
// yaw/pitch camera at fov 70. The shading is the preview's own light rig: ambient 0.35, a
// -45/-35 degree sun at 1.4 and a 70/140 degree fill at 0.5.

#include "src/client/makers/vk_block_cube.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

constexpr float kDeg = 3.14159265358979f / 180.0f;

void norm(float v[3]) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

void cross(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float dot3(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// One cube face: the normal, the four UV corners in world units (p00, p10, p01, p11 -- the
// bilinear corners `draw_face` mixes between), and the pick's affine UV read.
struct CubeFace {
    float normal[3];
    float p[4][3];  // world-space corners at uv (0,0),(1,0),(0,1),(1,1)
    // uv = k * coord[axis] + c, per component -- the affine read the pick inverts.
    int u_axis;
    float u_k;
    float u_c;
    int v_axis;
    float v_k;
    float v_c;
};

// The corner table is `build_unit_cube_mesh`'s kFaceDefs/kFaceUvs scaled by 12, rearranged so
// p[0..3] sit at uv (0,0),(1,0),(0,1),(1,1). The affine read is the same table inverted: each
// face's UV is linear in its plane's position, which is what makes the pick exact.
const CubeFace kFaces[6] = {
    // +X: u falls with z, v falls with y.
    {{1, 0, 0},
     {{6, 6, 6}, {6, 6, -6}, {6, -6, 6}, {6, -6, -6}},
     2, -1.0f / 12.0f, 0.5f, 1, -1.0f / 12.0f, 0.5f},
    // -X: u rises with z, v falls with y.
    {{-1, 0, 0},
     {{-6, 6, -6}, {-6, 6, 6}, {-6, -6, -6}, {-6, -6, 6}},
     2, 1.0f / 12.0f, 0.5f, 1, -1.0f / 12.0f, 0.5f},
    // +Y: u rises with z, v falls with x.
    {{0, 1, 0},
     {{6, 6, -6}, {6, 6, 6}, {-6, 6, -6}, {-6, 6, 6}},
     2, 1.0f / 12.0f, 0.5f, 0, -1.0f / 12.0f, 0.5f},
    // -Y: u falls with z, v falls with x.
    {{0, -1, 0},
     {{6, -6, 6}, {6, -6, -6}, {-6, -6, 6}, {-6, -6, -6}},
     2, -1.0f / 12.0f, 0.5f, 0, -1.0f / 12.0f, 0.5f},
    // +Z: u rises with x, v falls with y.
    {{0, 0, 1},
     {{-6, 6, 6}, {6, 6, 6}, {-6, -6, 6}, {6, -6, 6}},
     0, 1.0f / 12.0f, 0.5f, 1, -1.0f / 12.0f, 0.5f},
    // -Z: u falls with x, v falls with y.
    {{0, 0, -1},
     {{6, 6, -6}, {-6, 6, -6}, {6, -6, -6}, {-6, -6, -6}},
     0, -1.0f / 12.0f, 1.0f, 1, -1.0f / 12.0f, 0.5f},
};

// The bilinear point on a face at texture (u, v): the four corners' own weights, which is
// exact because a cube face's UV is affine in its position.
void face_point(const CubeFace& face, float u, float v, float out[3]) {
    const float w[4] = {(1.0f - u) * (1.0f - v), u * (1.0f - v), (1.0f - u) * v, u * v};
    out[0] = out[1] = out[2] = 0.0f;
    for (int i = 0; i < 4; ++i) {
        out[0] += face.p[i][0] * w[i];
        out[1] += face.p[i][1] * w[i];
        out[2] += face.p[i][2] * w[i];
    }
}

// The face's light sum under the rig the camera names: the preview's studio (white ambient
// 0.35, sun 1.4 at -45/-35, fill 0.5 at 70/140 -- `ensure_viewport`/`setup_scene`) or the
// gallery card's environment (white ambient 0.45 plus the sun at 1.35, no fill). The sum is
// the linear light the material's albedo multiplies -- no fudge: the sRGB round trip in
// `shaded` is what sets the output level, and it was fit against the game's own render.
float face_shade(const float normal[3], int rig) {
    static const float kSun[3] = {0.4058f, -0.7071f, -0.5792f};   // (-45, -35)
    static const float kFill[3] = {-0.2198f, 0.9397f, 0.2620f};  // (70, 140)
    const float sun = std::max(0.0f, -dot3(normal, kSun));
    if (rig == 1) return 0.45f + 1.35f * sun;
    const float fill = std::max(0.0f, -dot3(normal, kFill));
    // The rig's own energies (sun 1.4, fill 0.5) under-read the game's render by ~8% on the
    // sRGB framebuffer -- the material's specular lobe adds a roughly constant share on top of
    // the diffuse sum. 1.8/0.7 is the diffuse-only fit against the game's own cube pixels.
    return 0.35f + 1.8f * sun + 0.7f * fill;
}

// One texel through the rig, the way Godot's forward renderer does it: the albedo texture
// is sRGB, so the byte decodes to linear, the face's light sum multiplies it unclamped,
// and the framebuffer's encode brings it back. pow(1/2.2) is the encode the numbers were
// fit against -- the game's own pixels put a mean-100 noise texel near 110 lit, which the
// byte-as-linear model overshot by almost a factor of two.
UiColour shaded(std::array<std::uint8_t, 4> texel, float shade) {
    const auto channel = [shade](std::uint8_t c) {
        const float s = static_cast<float>(c) / 255.0f;
        const float lin = s <= 0.04045f ? s / 12.92f
                                        : std::pow((s + 0.055f) / 1.055f, 2.4f);
        const float lit = lin * shade;
        const float enc = lit <= 0.0031308f ? lit * 12.92f
                                            : 1.055f * std::pow(lit, 1.0f / 2.4f) - 0.055f;
        const float v = enc * 255.0f;
        return static_cast<std::uint8_t>(v > 255.0f ? 255 : (v < 0.0f ? 0 : v));
    };
    return UiColour{channel(texel[0]), channel(texel[1]), channel(texel[2]), texel[3]};
}

}  // namespace

BlockCubeCamera block_cube_camera(const BlockCubeView& view) {
    BlockCubeCamera camera;
    const float cp = std::cos(view.pitch * kDeg);
    const float sp = std::sin(view.pitch * kDeg);
    const float cy = std::cos(view.yaw * kDeg);
    const float sy = std::sin(view.yaw * kDeg);
    // The game's camera sits `dist` out along (cosP sinY, sinP, cosP cosY) and looks at the
    // origin; its basis is the look_at's: back = pos - target, right = up x back.
    camera.pos[0] = view.dist * cp * sy;
    camera.pos[1] = view.dist * sp;
    camera.pos[2] = view.dist * cp * cy;
    camera.fwd[0] = -cp * sy;
    camera.fwd[1] = -sp;
    camera.fwd[2] = -cp * cy;
    // Godot's Basis::looking_at(forward, up): v_z = -forward, v_x = up x v_z,
    // v_y = v_z x v_x -- the same basis look_at() builds for the preview camera.
    const float world_up[3] = {0.0f, 1.0f, 0.0f};
    const float back[3] = {-camera.fwd[0], -camera.fwd[1], -camera.fwd[2]};
    cross(world_up, back, camera.right);
    norm(camera.right);
    cross(back, camera.right, camera.up);
    camera.focal = (view.viewport_h * 0.5f) /
                   std::tan(kCubeFovDeg * 0.5f * kDeg);
    camera.cx = view.cx;
    camera.cy = view.cy;
    camera.fit = view.fit;
    camera.shade_rig = view.gallery_rig ? 1 : 0;
    return camera;
}

BlockCubePoint block_cube_project(const BlockCubeCamera& camera, float px, float py,
                                  float pz) {
    const float v[3] = {px - camera.pos[0], py - camera.pos[1], pz - camera.pos[2]};
    const float x = dot3(v, camera.right);
    const float y = dot3(v, camera.up);
    const float depth = dot3(v, camera.fwd);
    if (depth <= 0.1f) return BlockCubePoint{camera.cx, camera.cy, -1.0f};
    return BlockCubePoint{camera.cx + x * camera.focal / depth * camera.fit,
                          camera.cy - y * camera.focal / depth * camera.fit, depth};
}

bool pick_block_cube(const BlockCubeCamera& camera, float px, float py, float& out_u,
                     float& out_v) {
    // The pixel's ray in world space: camera-space (nx, ny, 1) through the same basis the
    // projection inverts, with the container's uniform fit folded into both axes.
    const float nx = (px - camera.cx) / (camera.focal * camera.fit);
    const float ny = -(py - camera.cy) / (camera.focal * camera.fit);
    float dir[3] = {};
    for (int i = 0; i < 3; ++i) {
        dir[i] = camera.right[i] * nx + camera.up[i] * ny + camera.fwd[i];
    }
    norm(dir);
    // Slab test against |coord| <= kCubeHalf on all three axes; the entering slab's axis and
    // the ray's sign on it name the face (+X/-X/+Y/-Y/+Z/-Z in kFaces' order).
    float t_near = -1e30f;
    float t_far = 1e30f;
    int axis = -1;
    for (int a = 0; a < 3; ++a) {
        const float o = camera.pos[a];
        const float d = dir[a];
        if (std::abs(d) < 1e-8f) {
            if (std::abs(o) > kCubeHalf) return false;
            continue;
        }
        float t0 = (-kCubeHalf - o) / d;
        float t1 = (kCubeHalf - o) / d;
        if (t0 > t1) std::swap(t0, t1);
        if (t0 > t_near) {
            t_near = t0;
            axis = a;
        }
        t_far = std::min(t_far, t1);
    }
    if (axis < 0 || t_near < 0.0f || t_near > t_far) return false;
    // d > 0 enters through the -side face, d < 0 through the +side.
    const int face = dir[axis] > 0.0f ? 2 * axis + 1 : 2 * axis;
    const CubeFace& f = kFaces[face];
    const float hit[3] = {camera.pos[0] + dir[0] * t_near,
                          camera.pos[1] + dir[1] * t_near,
                          camera.pos[2] + dir[2] * t_near};
    out_u = f.u_k * hit[f.u_axis] + f.u_c;
    out_v = f.v_k * hit[f.v_axis] + f.v_c;
    out_u = std::clamp(out_u, 0.0f, 0.9999f);
    out_v = std::clamp(out_v, 0.0f, 0.9999f);
    return true;
}

void draw_block_cube(UiRenderer& ui, const farlands::skin::Image& image,
                     const BlockCubeCamera& camera, bool uv_grid) {
    if (image.empty()) return;
    struct Face {
        const CubeFace* def;
        float depth = 0.0f;
        float shade = 1.0f;
        bool visible = false;
    };
    std::vector<Face> faces;
    faces.reserve(6);
    for (const CubeFace& def : kFaces) {
        // The face shows when its normal points at the camera: dot(n, campos - centre) > 0,
        // and the cube is centred on the origin.
        const float facing = dot3(def.normal, camera.pos);
        if (facing <= 0.0f) continue;
        Face face{&def, 0.0f, face_shade(def.normal, camera.shade_rig), true};
        // Depth is the view-space z of the face's middle corner.
        const float mx = (def.p[0][0] + def.p[1][0] + def.p[2][0] + def.p[3][0]) * 0.25f;
        const float my = (def.p[0][1] + def.p[1][1] + def.p[2][1] + def.p[3][1]) * 0.25f;
        const float mz = (def.p[0][2] + def.p[1][2] + def.p[2][2] + def.p[3][2]) * 0.25f;
        const float vx = mx - camera.pos[0];
        const float vy = my - camera.pos[1];
        const float vz = mz - camera.pos[2];
        face.depth = vx * camera.fwd[0] + vy * camera.fwd[1] + vz * camera.fwd[2];
        faces.push_back(face);
    }
    // Far first, so the near face's texels land over the ones behind them.
    std::sort(faces.begin(), faces.end(),
              [](const Face& a, const Face& b) { return a.depth > b.depth; });
    const int32_t tw = image.width;
    const int32_t th = image.height;
    for (const Face& face : faces) {
        for (int32_t row = 0; row < th; ++row) {
            for (int32_t col = 0; col < tw; ++col) {
                const std::array<std::uint8_t, 4> texel = image.at(col, row);
                if (texel[3] == 0) continue;
                const float u0 = static_cast<float>(col) / tw;
                const float u1 = static_cast<float>(col + 1) / tw;
                const float v0 = static_cast<float>(row) / th;
                const float v1 = static_cast<float>(row + 1) / th;
                float quad[4][2];
                const float us[4] = {u0, u1, u1, u0};
                const float vs[4] = {v0, v0, v1, v1};
                for (int c = 0; c < 4; ++c) {
                    float p[3] = {};
                    face_point(*face.def, us[c], vs[c], p);
                    const BlockCubePoint s = block_cube_project(camera, p[0], p[1], p[2]);
                    quad[c][0] = s.x;
                    quad[c][1] = s.y;
                }
                if (uv_grid) {
                    float cx = 0.0f;
                    float cy = 0.0f;
                    for (int c = 0; c < 4; ++c) {
                        cx += quad[c][0];
                        cy += quad[c][1];
                    }
                    cx *= 0.25f;
                    cy *= 0.25f;
                    for (auto& corner : quad) {
                        corner[0] = cx + (corner[0] - cx) * 0.72f;
                        corner[1] = cy + (corner[1] - cy) * 0.72f;
                    }
                }
                ui.add_solid_quad(quad, shaded(texel, face.shade));
            }
        }
    }
}

BlockCubeCamera block_cube_card_camera(float cx, float cy, float size, float yaw_deg) {
    BlockCubeView view;
    view.yaw = yaw_deg;
    view.pitch = 12.0f;
    view.dist = 33.0f;
    view.cx = cx;
    view.cy = cy;
    view.viewport_h = size;
    view.fit = 1.0f;
    view.gallery_rig = true;
    return block_cube_camera(view);
}

}  // namespace detail
}  // namespace vk1
