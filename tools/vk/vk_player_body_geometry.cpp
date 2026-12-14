// The body's boxes: see vk_player_body_geometry.hpp. Split out at the 500-line cap.

#include "tools/vk/vk_player_body_geometry.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {

using farlands::Vec3;

void add_box_faces(std::vector<BodyFace>& out, const Vec3& centre, const Vec3& half,
                   const PartSkin& skin, const Vec3& pivot, const Turn& turn,
                   const Vec3& origin, const Vec3& eye, const double* local_rot) {
    // The held thing's own turn, about its centre, before the arm carries it.
    const double cos_lx = local_rot != nullptr ? std::cos(local_rot[0]) : 1.0;
    const double sin_lx = local_rot != nullptr ? std::sin(local_rot[0]) : 0.0;
    const double cos_ly = local_rot != nullptr ? std::cos(local_rot[1]) : 1.0;
    const double sin_ly = local_rot != nullptr ? std::sin(local_rot[1]) : 0.0;
    const double cos_lz = local_rot != nullptr ? std::cos(local_rot[2]) : 1.0;
    const double sin_lz = local_rot != nullptr ? std::sin(local_rot[2]) : 0.0;
    const double cos_swing = std::cos(turn.swing);
    const double sin_swing = std::sin(turn.swing);
    const double cos_roll = std::cos(turn.roll);
    const double sin_roll = std::sin(turn.roll);
    const double cos_yaw = std::cos(turn.yaw);
    const double sin_yaw = std::sin(turn.yaw);
    const double cos_turn = std::cos(turn.turn);
    const double sin_turn = std::sin(turn.turn);

    // One body-local point to the world: up on X about the pivot, out on Z about the pivot,
    // across on Y about the pivot, then the body's turn about its vertical axis, then the
    // body's own position.
    const auto place = [&](double x, double y, double z) {
        if (local_rot != nullptr) {
            const double lx = x - centre.x;
            const double ly = y - centre.y;
            const double lz = z - centre.z;
            // X, then Y, then Z: the game's own turn order for a held item.
            const double ay = ly * cos_lx - lz * sin_lx;
            const double az = ly * sin_lx + lz * cos_lx;
            const double bx = lx * cos_ly + az * sin_ly;
            const double bz = -lx * sin_ly + az * cos_ly;
            x = centre.x + bx * cos_lz - ay * sin_lz;
            y = centre.y + bx * sin_lz + ay * cos_lz;
            z = centre.z + bz;
        }
        if (turn.has_quat) {
            const double rx = x - pivot.x;
            const double ry = y - pivot.y;
            const double rz = z - pivot.z;
            const double qx = turn.quat[0];
            const double qy = turn.quat[1];
            const double qz = turn.quat[2];
            const double qw = turn.quat[3];
            // v' = v + 2w(q x v) + 2 q x (q x v): the clip's own turn about the pivot.
            const double tx = 2.0 * (qy * rz - qz * ry);
            const double ty = 2.0 * (qz * rx - qx * rz);
            const double tz = 2.0 * (qx * ry - qy * rx);
            x = pivot.x + rx + qw * tx + (qy * tz - qz * ty);
            y = pivot.y + ry + qw * ty + (qz * tx - qx * tz);
            z = pivot.z + rz + qw * tz + (qx * ty - qy * tx);
        }
        const double dy = y - pivot.y;
        const double dz = z - pivot.z;
        const double swung_y = pivot.y + dy * cos_swing - dz * sin_swing;
        const double swung_z = pivot.z + dy * sin_swing + dz * cos_swing;
        const double rx = x - pivot.x;
        const double ry = swung_y - pivot.y;
        const double rolled_x = pivot.x + rx * cos_roll - ry * sin_roll;
        const double rolled_y = pivot.y + rx * sin_roll + ry * cos_roll;
        const double lx = rolled_x - pivot.x;
        const double lz = swung_z - pivot.z;
        // Positive turns the front (-Z) toward +X, which is V1's own yaw: the look ray is
        // `(sin yaw, sin pitch, -cos yaw)` and the camera's yaw grows to the right.
        const double yawed_x = pivot.x + lx * cos_yaw - lz * sin_yaw;
        const double yawed_z = pivot.z + lx * sin_yaw + lz * cos_yaw;
        const double turned_x = yawed_x * cos_turn - yawed_z * sin_turn;
        const double body_z = yawed_x * sin_turn + yawed_z * cos_turn;
        // The hit's lean is the last turn, about the body's own feet: positive leans toward +Z,
        // which is backwards for a body that faces -Z, so the top of the figure goes away from
        // the blow and its feet stay where they are.
        double lean_y = rolled_y;
        double lean_z = body_z;
        if (turn.lean != 0.0) {
            const double cos_lean = std::cos(turn.lean);
            const double sin_lean = std::sin(turn.lean);
            lean_y = rolled_y * cos_lean - body_z * sin_lean;
            lean_z = rolled_y * sin_lean + body_z * cos_lean;
        }
        return Vec3{static_cast<float>(turned_x + origin.x), static_cast<float>(lean_y + origin.y),
                    static_cast<float>(lean_z + origin.z)};
    };

    Vec3 corners[8];
    for (int i = 0; i < 8; ++i) {
        const double sx = (i & 1) != 0 ? 1.0 : -1.0;
        const double sy = (i & 2) != 0 ? 1.0 : -1.0;
        const double sz = (i & 4) != 0 ? 1.0 : -1.0;
        corners[i] = place(centre.x + sx * half.x, centre.y + sy * half.y,
                           centre.z + sz * half.z);
    }
    const Vec3 middle = place(centre.x, centre.y, centre.z);

    struct Face {
        int a, b, c, d;
        float shade;
    };
    // The six faces, each as four corners in order AROUND the quad -- not corner to corner across
    // it. `add_quad` splits a face as (a, b, c) and (a, c, d), so a pair that is stored as
    // bottom-left, bottom-right, top-left, top-right makes two triangles that cross instead of
    // tiling the quad, and the face is drawn with a triangular hole in its right half.
    // The model faces -Z (the player's own forward), so the -Z face is the front -- the side the
    // head's face is on -- and it takes the brighter shade.
    static const Face kFaces[6] = {
        {3, 7, 6, 2, 1.00f},  // top
        {0, 1, 5, 4, 0.50f},  // bottom
        {0, 1, 3, 2, 0.80f},  // front, -Z
        {4, 5, 7, 6, 0.70f},  // back, +Z
        {1, 5, 7, 3, 0.75f},  // right, +X
        {0, 4, 6, 2, 0.75f},  // left, -X
    };
    for (int face_index = 0; face_index < 6; ++face_index) {
        const Face& face = kFaces[face_index];
        const Vec3& a = corners[face.a];
        const Vec3& b = corners[face.b];
        const Vec3& c = corners[face.c];
        const Vec3& d = corners[face.d];
        const Vec3 face_middle{(a.x + b.x + c.x + d.x) * 0.25f,
                               (a.y + b.y + c.y + d.y) * 0.25f,
                               (a.z + b.z + c.z + d.z) * 0.25f};
        // Outward is the face's own offset from the box's centre; the face is seen when the
        // eye is on that side of it.
        const float outward_x = face_middle.x - middle.x;
        const float outward_y = face_middle.y - middle.y;
        const float outward_z = face_middle.z - middle.z;
        const float to_eye_x = eye.x - face_middle.x;
        const float to_eye_y = eye.y - face_middle.y;
        const float to_eye_z = eye.z - face_middle.z;
        if (outward_x * to_eye_x + outward_y * to_eye_y + outward_z * to_eye_z <= 0.0f) {
            continue;
        }
        // A textured face reads white times the shade; a fallback face reads the palette's
        // colour times it. The head's brow is darker than its crown because the shade is per
        // face, and the skin island supplies the pixels.
        const float* face_rgb = skin.face[face_index];
        BodyFace built{a, b, c, d,
                       {face_rgb[0] * face.shade, face_rgb[1] * face.shade,
                        face_rgb[2] * face.shade},
                       {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}},
                       skin.layer[face_index], skin.source[face_index]};
        if (built.source != 2) {
            for (int corner = 0; corner < 4; ++corner) {
                built.uv[corner][0] = skin.uv[face_index][corner][0];
                built.uv[corner][1] = skin.uv[face_index][corner][1];
            }
            built.rgb[0] = face.shade;
            built.rgb[1] = face.shade;
            built.rgb[2] = face.shade;
        }
        out.push_back(built);
    }
}

} // namespace detail
} // namespace vk1
