// The body's boxes: see vk_player_body_geometry.hpp. Split out at the 500-line cap.

#include "src/client/player/vk_player_body_geometry.hpp"

#include "src/client/mobs/vk_mobs_shade.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {

using farlands::Vec3;

BodyXform body_xform(const Turn& turn, const Vec3& pivot, const Vec3& origin,
                     const Vec3& rot_centre, const double* local_rot) {
    BodyXform xf;
    xf.pivot[0] = pivot.x;
    xf.pivot[1] = pivot.y;
    xf.pivot[2] = pivot.z;
    xf.centre[0] = rot_centre.x;
    xf.centre[1] = rot_centre.y;
    xf.centre[2] = rot_centre.z;
    xf.origin[0] = origin.x;
    xf.origin[1] = origin.y;
    xf.origin[2] = origin.z;
    xf.lean = turn.lean;
    xf.has_quat = turn.has_quat;
    for (int i = 0; i < 4; ++i) xf.quat[i] = turn.quat[i];
    xf.local_rot = local_rot;
    if (local_rot != nullptr) {
        xf.cos_lx = std::cos(local_rot[0]);
        xf.sin_lx = std::sin(local_rot[0]);
        xf.cos_ly = std::cos(local_rot[1]);
        xf.sin_ly = std::sin(local_rot[1]);
        xf.cos_lz = std::cos(local_rot[2]);
        xf.sin_lz = std::sin(local_rot[2]);
    }
    xf.cos_swing = std::cos(turn.swing);
    xf.sin_swing = std::sin(turn.swing);
    xf.cos_roll = std::cos(turn.roll);
    xf.sin_roll = std::sin(turn.roll);
    xf.cos_yaw = std::cos(turn.yaw);
    xf.sin_yaw = std::sin(turn.yaw);
    xf.cos_turn = std::cos(turn.turn);
    xf.sin_turn = std::sin(turn.turn);
    xf.cos_lean = std::cos(turn.lean);
    xf.sin_lean = std::sin(turn.lean);
    return xf;
}

Vec3 body_place(const BodyXform& xf, double x, double y, double z) {
    const double* pivot = xf.pivot;
    if (xf.local_rot != nullptr) {
        const double lx = x - xf.centre[0];
        const double ly = y - xf.centre[1];
        const double lz = z - xf.centre[2];
        // The game's own turn order for a held item: `Basis::from_euler` YXZ is
        // ymat * xmat * zmat, so the point sees Z, then X, then Y -- the same order
        // `player_grip::turn_point` uses for the seat's centre.
        const double zx = lx * xf.cos_lz - ly * xf.sin_lz;
        const double zy = lx * xf.sin_lz + ly * xf.cos_lz;
        const double yx = zy * xf.cos_lx - lz * xf.sin_lx;
        const double zx2 = zy * xf.sin_lx + lz * xf.cos_lx;
        // `set_euler`'s ymat: x' = c*x + s*z, z' = -s*x + c*z (the signs the
        // `mat_rot_y` port in `vk_viewmodel_rig.cpp` carries).
        x = xf.centre[0] + zx * xf.cos_ly + zx2 * xf.sin_ly;
        y = xf.centre[1] + yx;
        z = xf.centre[2] - zx * xf.sin_ly + zx2 * xf.cos_ly;
    }
    if (xf.has_quat) {
        const double rx = x - pivot[0];
        const double ry = y - pivot[1];
        const double rz = z - pivot[2];
        const double qx = xf.quat[0];
        const double qy = xf.quat[1];
        const double qz = xf.quat[2];
        const double qw = xf.quat[3];
        // v' = v + 2w(q x v) + 2 q x (q x v): the clip's own turn about the pivot.
        const double tx = 2.0 * (qy * rz - qz * ry);
        const double ty = 2.0 * (qz * rx - qx * rz);
        const double tz = 2.0 * (qx * ry - qy * rx);
        x = pivot[0] + rx + qw * tx + (qy * tz - qz * ty);
        y = pivot[1] + ry + qw * ty + (qz * tx - qx * tz);
        z = pivot[2] + rz + qw * tz + (qx * ty - qy * tx);
    }
    double rx = x - pivot[0];
    double ry = y - pivot[1];
    double rz = z - pivot[2];
    // Roll about Z first (innermost), then yaw about Y, then pitch about X.
    {
        const double rolled_x = rx * xf.cos_roll - ry * xf.sin_roll;
        const double rolled_y = rx * xf.sin_roll + ry * xf.cos_roll;
        rx = rolled_x;
        ry = rolled_y;
    }
    {
        // Positive turns the front (-Z) toward +X, which is V1's own yaw: the look ray is
        // `(sin yaw, sin pitch, -cos yaw)` and the camera's yaw grows to the right.
        const double yawed_x = rx * xf.cos_yaw - rz * xf.sin_yaw;
        const double yawed_z = rx * xf.sin_yaw + rz * xf.cos_yaw;
        rx = yawed_x;
        rz = yawed_z;
    }
    {
        const double swung_y = ry * xf.cos_swing - rz * xf.sin_swing;
        const double swung_z = ry * xf.sin_swing + rz * xf.cos_swing;
        ry = swung_y;
        rz = swung_z;
    }
    // Main.tscn's own transform of the rig: a 180-degree turn about Y, because `player.glb`
    // faces +Z and the player faces -Z, and then the +0.0844 z that puts the body back on
    // the axis it turns about (the file's boxes sit 0.084375 toward its own face).
    const double model_x = -(pivot[0] + rx);
    const double model_y = pivot[1] + ry;
    const double model_z = kModelZ - (pivot[2] + rz);
    const double turned_x = model_x * xf.cos_turn - model_z * xf.sin_turn;
    const double body_z = model_x * xf.sin_turn + model_z * xf.cos_turn;
    // The hit's lean is the last turn, about the body's own feet: positive leans toward +Z,
    // which is backwards for a body that faces -Z, so the top of the figure goes away from
    // the blow and its feet stay where they are.
    double lean_y = model_y;
    double lean_z = body_z;
    if (xf.lean != 0.0) {
        lean_y = model_y * xf.cos_lean - body_z * xf.sin_lean;
        lean_z = model_y * xf.sin_lean + body_z * xf.cos_lean;
    }
    return Vec3{static_cast<float>(turned_x + xf.origin[0]),
                static_cast<float>(lean_y + xf.origin[1]),
                static_cast<float>(lean_z + xf.origin[2])};
}

void add_box_faces(std::vector<BodyFace>& out, const Vec3& centre, const Vec3& half,
                   const PartSkin& skin, const Vec3& pivot, const Turn& turn,
                   const Vec3& origin, const Vec3& eye, const double* local_rot) {
    // One body-local point to the world: the turns come in the order the game's own body
    // composes them -- the clip's quaternion about the pivot, then the strike's ROLL about Z,
    // its yaw about Y and its pitch about X (the game's own Qx * Qy * Qz, so the roll is
    // innermost) -- and then Main.tscn's transform of `player.glb`, the body's turn about its
    // vertical axis and the hit's lean. `body_place` is the same map a held item's mesh takes.
    const BodyXform xf = body_xform(turn, pivot, origin, centre, local_rot);
    const auto place = [&xf](double x, double y, double z) { return body_place(xf, x, y, z); };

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
    };
    // The six faces, each as four corners in order AROUND the quad -- not corner to corner across
    // it. `add_quad` splits a face as (a, b, c) and (a, c, d), so a pair that is stored as
    // bottom-left, bottom-right, top-left, top-right makes two triangles that cross instead of
    // tiling the quad, and the face is drawn with a triangular hole in its right half.
    // The DRAWN body faces the player's own forward (-Z, at a body yaw of 0) and its right side is
    // +X, so the -Z side is the front -- the side the head's face is on. The corner numbers are
    // the FILE's, and `place` turns every point 180 degrees about Y on the way out, so a face of
    // the drawn body is the file's opposite one: a corner's index changes by 0b101 = 5, which
    // flips its x and its z. The front is therefore the file's +Z corners and the right side its
    // -X ones.
    static const Face kFaces[6] = {
        {6, 2, 3, 7},  // top
        {5, 4, 0, 1},  // bottom
        {5, 4, 6, 7},  // front, the file's +Z
        {1, 0, 2, 3},  // back, the file's -Z
        {4, 0, 2, 6},  // right, the file's -X
        {5, 1, 3, 7},  // left, the file's +X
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
        // The game's face shade, a continuous function of the outward normal -- the same
        // weights `item_lighting.gdshaderinc` gives a body whose normals turn with its pose,
        // so a swung arm slides between the table's six values instead of stepping.
        const float outward_length =
            std::sqrt(outward_x * outward_x + outward_y * outward_y + outward_z * outward_z);
        const float shade =
            outward_length > 1.0e-6f
                ? mob_shade::face_shade(Vec3{outward_x / outward_length,
                                             outward_y / outward_length,
                                             outward_z / outward_length})
                : 1.0f;
        // A textured face reads white times the shade; a fallback face reads the palette's
        // colour times it. The head's brow is darker than its crown because the shade is per
        // face, and the skin island supplies the pixels.
        const float* face_rgb = skin.face[face_index];
        BodyFace built{a, b, c, d,
                       {face_rgb[0] * shade, face_rgb[1] * shade, face_rgb[2] * shade},
                       {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}},
                       skin.layer[face_index], skin.source[face_index]};
        if (built.source != 2) {
            for (int corner = 0; corner < 4; ++corner) {
                built.uv[corner][0] = skin.uv[face_index][corner][0];
                built.uv[corner][1] = skin.uv[face_index][corner][1];
            }
            built.rgb[0] = shade;
            built.rgb[1] = shade;
            built.rgb[2] = shade;
        }
        out.push_back(built);
    }
}

} // namespace detail
} // namespace vk1
