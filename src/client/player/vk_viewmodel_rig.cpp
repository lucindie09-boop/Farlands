// The hand's node chain as matrices, and the MeshGeometry -> packed-vertex walk.
// See vk_viewmodel_rig.hpp for what is being reproduced and why.

#include "src/client/player/vk_viewmodel_rig.hpp"

#include <cmath>
#include <cstring>

namespace vk1 {
namespace detail {
namespace viewmodel_rig {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kModelScale = 0.05625;  // player.glb px -> blocks (0.9 / 16)

// Vanilla 1.8.8's empty-hand arm basis, the game's own numbers
// (viewmodel_internal.hpp): columns are the images of the world axes.
constexpr double kMcArmBasis[9] = {
    -0.3679, -0.7333, -0.5717,  // image of world X
    0.3336, 0.4698, -0.8173,    // image of world Y
    0.8679, -0.4915, 0.0717,    // image of world Z
};

// viewmodel.hpp's tuning, the same numbers the game's defaults carry. `hold_from` is
// the item's fixed grip point; the shoulder itself is adjustable and comes in through
// HandPose::arm_shoulder.
constexpr double kHoldFrom[3] = {0.42, 0.10, -0.55};
constexpr double kItemYawDeg = 45.0;
constexpr double kItemParentScale = 0.4;

// T * R * S for one node; a null rotation is identity, a null scale is 1.
void compose_node(Mat4 out, const double pos[3], const double rot_rad[3],
                  const double scale[3]) {
    Mat4 t, r, s, tmp;
    if (pos != nullptr) {
        mat_translate(t, pos[0], pos[1], pos[2]);
    } else {
        mat_identity(t);
    }
    if (rot_rad != nullptr) {
        mat_euler(r, rot_rad[0], rot_rad[1], rot_rad[2]);
    } else {
        mat_identity(r);
    }
    if (scale != nullptr) {
        mat_scale(s, scale[0], scale[1], scale[2]);
    } else {
        mat_identity(s);
    }
    mat_multiply(tmp, r, s);
    mat_multiply(out, t, tmp);
}

} // namespace

void mat_identity(Mat4 out) {
    std::memset(out, 0, 16 * sizeof(float));
    out[0] = out[5] = out[10] = out[15] = 1.0f;
}

void mat_multiply(Mat4 out, const Mat4 a, const Mat4 b) {
    float r[16];
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[k * 4 + row] * b[column * 4 + k];
            }
            r[column * 4 + row] = sum;
        }
    }
    std::memcpy(out, r, sizeof(r));
}

void mat_translate(Mat4 out, double x, double y, double z) {
    mat_identity(out);
    out[12] = static_cast<float>(x);
    out[13] = static_cast<float>(y);
    out[14] = static_cast<float>(z);
}

void mat_scale(Mat4 out, double sx, double sy, double sz) {
    mat_identity(out);
    out[0] = static_cast<float>(sx);
    out[5] = static_cast<float>(sy);
    out[10] = static_cast<float>(sz);
}

void mat_rot_x(Mat4 out, double radians) {
    const double c = std::cos(radians), s = std::sin(radians);
    const float m[16] = {1, 0, 0, 0, 0, static_cast<float>(c), static_cast<float>(s), 0,
                         0, static_cast<float>(-s), static_cast<float>(c), 0, 0, 0, 0, 1};
    std::memcpy(out, m, sizeof(m));
}

void mat_rot_y(Mat4 out, double radians) {
    const double c = std::cos(radians), s = std::sin(radians);
    const float m[16] = {static_cast<float>(c), 0, static_cast<float>(-s), 0, 0, 1, 0, 0,
                         static_cast<float>(s), 0, static_cast<float>(c), 0, 0, 0, 0, 1};
    std::memcpy(out, m, sizeof(m));
}

void mat_rot_z(Mat4 out, double radians) {
    const double c = std::cos(radians), s = std::sin(radians);
    const float m[16] = {static_cast<float>(c), static_cast<float>(s), 0, 0,
                         static_cast<float>(-s), static_cast<float>(c), 0, 0, 0, 0, 1, 0,
                         0, 0, 0, 1};
    std::memcpy(out, m, sizeof(m));
}

void mat_euler(Mat4 out, double rx, double ry, double rz) {
    // `Basis::set_euler` with the default EULER_ORDER_YXZ: ymat * xmat * zmat, so the
    // point sees Z first, then X, then Y -- verified against godot-cpp's basis.cpp.
    Mat4 mx, my, mz, tmp;
    mat_rot_x(mx, rx);
    mat_rot_y(my, ry);
    mat_rot_z(mz, rz);
    mat_multiply(tmp, my, mx);
    mat_multiply(out, tmp, mz);
}

void mat_basis(Mat4 out, const double col_x[3], const double col_y[3], const double col_z[3]) {
    mat_identity(out);
    out[0] = static_cast<float>(col_x[0]);
    out[1] = static_cast<float>(col_x[1]);
    out[2] = static_cast<float>(col_x[2]);
    out[4] = static_cast<float>(col_y[0]);
    out[5] = static_cast<float>(col_y[1]);
    out[6] = static_cast<float>(col_y[2]);
    out[8] = static_cast<float>(col_z[0]);
    out[9] = static_cast<float>(col_z[1]);
    out[10] = static_cast<float>(col_z[2]);
}

void mat_node(Mat4 out, const double pos[3], const double rot_rad[3],
              const double scale[3]) {
    compose_node(out, pos, rot_rad, scale);
}

void arm_model_matrix(Mat4 out, const HandPose& pose) {
    // hand_bob: rotation = sway + bob rotation (radians), position = hand_bob_pos.
    Mat4 chain, step;
    compose_node(chain, pose.bob_pos, pose.bob_rot, nullptr);

    // arm_root: the animated arm_pos, no rotation of its own.
    Mat4 root;
    compose_node(root, pose.arm_pos, nullptr, nullptr);
    mat_multiply(step, chain, root);

    // arm_pivot: `Basis::rotated` PRE-multiplies (`Basis(axis,angle) * this`,
    // godot-cpp basis.cpp:357), so the chain mc.rotated(X,-rx).rotated(Y,ry)
    // .rotated(Z,rz) is Rz * Ry * Rx * mc -- the deltas lead, the vanilla basis trails.
    Mat4 pivot, rx, ry, rz, delta, tmp;
    mat_basis(pivot, kMcArmBasis, kMcArmBasis + 3, kMcArmBasis + 6);
    mat_rot_x(rx, -pose.arm_rot_deg[0] * kPi / 180.0);
    mat_rot_y(ry, pose.arm_rot_deg[1] * kPi / 180.0);
    mat_rot_z(rz, pose.arm_rot_deg[2] * kPi / 180.0);
    mat_multiply(tmp, rz, ry);
    mat_multiply(delta, tmp, rx);
    Mat4 composed;
    mat_multiply(composed, delta, pivot);
    std::memcpy(pivot, composed, sizeof(pivot));
    mat_multiply(step, step, pivot);

    // The arm node itself: position (0,-12,0)*kModelScale, uniform scale
    // kModelScale*arm_scale_ -- `update_arm_rotation`'s two lines, verbatim.
    const double arm_pos[3] = {0.0, -12.0 * kModelScale, 0.0};
    const double arm_scale[3] = {kModelScale * pose.arm_scale, kModelScale * pose.arm_scale,
                                 kModelScale * pose.arm_scale};
    Mat4 arm_node;
    compose_node(arm_node, arm_pos, nullptr, arm_scale);
    mat_multiply(out, step, arm_node);
}

void item_model_matrix(Mat4 out, const HandPose& pose) {
    // hand_bob -> swing_pivot (the adjustable arm_position_*, held at rest) ->
    // item_root offset -> Ry(45 deg) -> S(0.4) -> item_scale_node (pos, euler rot,
    // scale).
    Mat4 chain, step;
    compose_node(chain, pose.bob_pos, pose.bob_rot, nullptr);

    Mat4 shoulder;
    compose_node(shoulder, pose.arm_shoulder, nullptr, nullptr);
    mat_multiply(step, chain, shoulder);

    // `hold_from - shoulder - (0, 0.15, 0)`, the game's own offset expression.
    const double item_root[3] = {kHoldFrom[0] - pose.arm_shoulder[0],
                                 kHoldFrom[1] - pose.arm_shoulder[1] - 0.15,
                                 kHoldFrom[2] - pose.arm_shoulder[2]};
    Mat4 root;
    compose_node(root, item_root, nullptr, nullptr);
    mat_multiply(chain, step, root);

    // var45's yaw and scale04's 0.4, multiplied into one wrap.
    Mat4 yaw, parent_scale, wrap;
    mat_euler(yaw, 0.0, kItemYawDeg * kPi / 180.0, 0.0);
    mat_scale(parent_scale, kItemParentScale, kItemParentScale, kItemParentScale);
    mat_multiply(wrap, yaw, parent_scale);
    mat_multiply(chain, chain, wrap);

    // item_scale_node: T(pos) * R(euler deg->rad) * S(pose scale).
    const double rot_rad[3] = {pose.item_rot_deg[0] * kPi / 180.0,
                               pose.item_rot_deg[1] * kPi / 180.0,
                               pose.item_rot_deg[2] * kPi / 180.0};
    const double scale[3] = {pose.item_scale, pose.item_scale, pose.item_scale};
    Mat4 node;
    compose_node(node, pose.item_pos, rot_rad, scale);
    mat_multiply(out, chain, node);
}

std::vector<float> pack_geometry(const VoxelEngine::MeshGeometry& geometry, float face) {
    std::vector<float> out;
    out.reserve(geometry.indices.size() * 9);
    for (const int32_t index : geometry.indices) {
        const std::size_t v = static_cast<std::size_t>(index) * 3;
        const std::size_t t = static_cast<std::size_t>(index) * 2;
        out.push_back(geometry.verts[v + 0]);
        out.push_back(geometry.verts[v + 1]);
        out.push_back(geometry.verts[v + 2]);
        out.push_back(geometry.normals[v + 0]);
        out.push_back(geometry.normals[v + 1]);
        out.push_back(geometry.normals[v + 2]);
        out.push_back(geometry.uvs[t + 0]);
        out.push_back(geometry.uvs[t + 1]);
        out.push_back(face);
    }
    return out;
}

} // namespace viewmodel_rig
} // namespace detail
} // namespace vk1
