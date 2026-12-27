// The combat dummy. See vk_dummy.hpp for what it is and why it is one object a process.

#include "src/client/mobs/vk_dummy.hpp"

#include "src/client/render/vk_overlay.hpp"

#include "render/player_model.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// Twenty half-hearts, the player's own number: a dummy that takes forty punches is the same
// number the game's dummy carries (`PoseCloneDebug`'s health), and the line says how far in
// the count the player is.
constexpr float kFullHealth = 20.0f;

// Its box, in world blocks: the game's own hitbox for the dummy, which is the vanilla player's
// 0.6 wide by 0.6 deep by 1.8 tall. The drawn figure is wider than that at the arms, but the
// target is the box the game gives a body, not its picture.
// The box does not turn with `facing`: it is square on the ground plane, so a turn would cost the
// ray a matrix and change no answer.
constexpr float kHalfWidth = 0.3f;
constexpr float kHalfDepth = 0.3f;
constexpr float kHeight = 1.8f;

// One object a process, as the header says. A plain struct with no Vulkan or Godot member, so
// a function-local static is safe (`AGENTS.md`'s rule is about godot-cpp types only).
//
// The game's dummy is a moving entity and its node renders between two tick positions
// (`dummy.cpp`'s `_physics_process`: `prev_pos_.lerp(pos_, accum_ / kTick)`). This one has no
// motion at all -- a hit only takes health -- so its feet are the same on every frame and there
// is nothing to interpolate. If knockback is added here, add the two samples with it.
struct Dummy {
    bool alive = false;
    farlands::Vec3 feet{};
    float facing = 0.0f;
    float health = kFullHealth;
    int32_t hits = 0;
};

Dummy& state() {
    static Dummy instance;
    return instance;
}

// The ray against the body's box: the slab test, in three axes, with the exit distance
// compared against the nearer entrance so a box behind the eye cannot pass.
bool ray_box(const float origin[3], const float direction[3], const float lo[3],
             const float hi[3], double& distance) {
    double enter = 0.0;
    double exit = 1.0e30;
    for (int32_t axis = 0; axis < 3; ++axis) {
        if (std::abs(static_cast<double>(direction[axis])) < 1.0e-8) {
            // Parallel to this slab: either the ray is inside it for its whole length or it
            // never is.
            if (origin[axis] < lo[axis] || origin[axis] > hi[axis]) return false;
            continue;
        }
        const double inverse = 1.0 / static_cast<double>(direction[axis]);
        double near_hit = (static_cast<double>(lo[axis]) - origin[axis]) * inverse;
        double far_hit = (static_cast<double>(hi[axis]) - origin[axis]) * inverse;
        if (near_hit > far_hit) {
            const double swap = near_hit;
            near_hit = far_hit;
            far_hit = swap;
        }
        if (near_hit > enter) enter = near_hit;
        if (far_hit < exit) exit = far_hit;
        if (enter > exit) return false;
    }
    distance = enter;
    return exit >= 0.0;
}

// Its box in world space, for the aim test and for the egg's own "is this spot free" check.
void body_box(const Dummy& dummy, float lo[3], float hi[3]) {
    lo[0] = dummy.feet.x - kHalfWidth;
    lo[1] = dummy.feet.y;
    lo[2] = dummy.feet.z - kHalfDepth;
    hi[0] = dummy.feet.x + kHalfWidth;
    hi[1] = dummy.feet.y + kHeight;
    hi[2] = dummy.feet.z + kHalfDepth;
}

// The two tones the game's dummy reads as: a straw body and a slightly darker head, so the
// figure has a top and a bottom from a distance. The glb carries no texture (see
// `render/player_model.hpp`), so a colour a part is the whole of its albedo.
const float kBodyColour[3] = {0.82f, 0.72f, 0.48f};
const float kHeadColour[3] = {0.72f, 0.61f, 0.39f};

// One face's shade, the same table the terrain and the body use: top full, bottom half, the
// four sides between.
float face_shade(int32_t face) {
    switch (face) {
        case 0: return 1.00f;  // top
        case 1: return 0.50f;  // bottom
        case 2: return 0.80f;  // front, -Z (the side the face is on)
        case 3: return 0.70f;  // back, +Z
        default: return 0.75f; // the two sides
    }
}

} // namespace

bool dummy_spawn(const float feet[3], float facing) {
    // The only refusal there is: a position the geometry cannot hold. The cell itself is the
    // caller's pick -- the body's own feet, or the cell the ray would have placed into -- so a
    // spot the world would not take is not something this file can see.
    for (int32_t axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(feet[axis])) return false;
    }
    if (!std::isfinite(facing)) return false;
    Dummy& dummy = state();
    dummy.alive = true;
    dummy.feet = farlands::Vec3{feet[0], feet[1], feet[2]};
    dummy.facing = facing;
    dummy.health = kFullHealth;
    dummy.hits = 0;
    std::printf("[v1] dummy: placed at %.2f,%.2f,%.2f, %.0f of %.0f half-hearts\n",
                static_cast<double>(dummy.feet.x), static_cast<double>(dummy.feet.y),
                static_cast<double>(dummy.feet.z), static_cast<double>(dummy.health),
                static_cast<double>(kFullHealth));
    std::fflush(stdout);
    return true;
}

void dummy_clear() { state().alive = false; }

bool dummy_alive() { return state().alive; }

bool dummy_feet(float out[3]) {
    const Dummy& dummy = state();
    if (!dummy.alive) return false;
    out[0] = dummy.feet.x;
    out[1] = dummy.feet.y;
    out[2] = dummy.feet.z;
    return true;
}

float dummy_health() { return state().alive ? state().health : 0.0f; }

bool dummy_aimed(const float origin[3], const float direction[3], double reach) {
    return dummy_aimed_at(origin, direction, reach) >= 0.0f;
}

float dummy_aimed_at(const float origin[3], const float direction[3], double reach) {
    const Dummy& dummy = state();
    if (!dummy.alive) return -1.0f;
    float lo[3];
    float hi[3];
    body_box(dummy, lo, hi);
    double distance = 0.0;
    if (!ray_box(origin, direction, lo, hi, distance) || distance > reach) return -1.0f;
    return static_cast<float>(distance);
}

float dummy_swing(const float origin[3], const float direction[3], double reach,
                  float half_hearts) {
    Dummy& dummy = state();
    if (!dummy.alive) return 0.0f;
    float lo[3];
    float hi[3];
    body_box(dummy, lo, hi);
    double distance = 0.0;
    if (!ray_box(origin, direction, lo, hi, distance) || distance > reach) return 0.0f;
    if (!(half_hearts > 0.0f)) return 0.0f;
    dummy.health -= half_hearts;
    ++dummy.hits;
    if (dummy.health <= 0.0f) {
        dummy.alive = false;
        dummy.health = 0.0f;
        std::printf("[v1] dummy: hit for %.1f half-hearts, gone after %d hit(s)\n",
                    static_cast<double>(half_hearts), dummy.hits);
        std::fflush(stdout);
        return half_hearts;
    }
    std::printf("[v1] dummy: hit for %.1f half-hearts, %.0f of %.0f left\n",
                static_cast<double>(half_hearts), static_cast<double>(dummy.health),
                static_cast<double>(kFullHealth));
    std::fflush(stdout);
    return half_hearts;
}

void dummy_draw(Overlay& overlay, const farlands::Vec3& eye) {
    const Dummy& dummy = state();
    if (!dummy.alive) return;
    // The body's own six boxes (`render/player_model.hpp`, baked from `player.glb`): the box is
    // the accessor's bounds around the node's pivot, and the whole figure is turned by `facing`
    // about the feet's vertical axis -- the dummy is stood where it was put, looking at whoever
    // put it there.
    const double cos_turn = std::cos(static_cast<double>(dummy.facing));
    const double sin_turn = std::sin(static_cast<double>(dummy.facing));
    for (int32_t part = 0; part < VoxelEngine::player_model::kPartCount; ++part) {
        const VoxelEngine::player_model::Part& box = VoxelEngine::player_model::kParts[part];
        const bool head = part == 5;
        const float* base = head ? kHeadColour : kBodyColour;
        // The box's eight corners, in body-local blocks, turned and moved into the world.
        farlands::Vec3 corners[8];
        for (int32_t i = 0; i < 8; ++i) {
            const double x = box.pivot[0] + ((i & 1) != 0 ? box.max[0] : box.min[0]);
            const double y = box.pivot[1] + ((i & 2) != 0 ? box.max[1] : box.min[1]);
            const double z = box.pivot[2] + ((i & 4) != 0 ? box.max[2] : box.min[2]);
            const double turned_x = x * cos_turn + z * sin_turn;
            const double turned_z = -x * sin_turn + z * cos_turn;
            corners[i] = farlands::Vec3{static_cast<float>(dummy.feet.x + turned_x),
                                        static_cast<float>(dummy.feet.y + y),
                                        static_cast<float>(dummy.feet.z + turned_z)};
        }
        const farlands::Vec3 middle{
            (corners[0].x + corners[1].x + corners[2].x + corners[3].x + corners[4].x +
             corners[5].x + corners[6].x + corners[7].x) / 8.0f,
            (corners[0].y + corners[1].y + corners[2].y + corners[3].y + corners[4].y +
             corners[5].y + corners[6].y + corners[7].y) / 8.0f,
            (corners[0].z + corners[1].z + corners[2].z + corners[3].z + corners[4].z +
             corners[5].z + corners[6].z + corners[7].z) / 8.0f};
        // The six faces, each as four corners in order AROUND the quad: `add_solid_quad` splits
        // (a, b, c) and (a, c, d), so corners stored across the quad would leave a triangular
        // hole (the same trap `vk_player_body.cpp` names).
        static const int32_t kFaces[6][4] = {{3, 7, 6, 2}, {0, 1, 5, 4}, {0, 1, 3, 2},
                                             {4, 5, 7, 6}, {1, 5, 7, 3}, {0, 4, 6, 2}};
        for (int32_t face = 0; face < 6; ++face) {
            const farlands::Vec3& a = corners[kFaces[face][0]];
            const farlands::Vec3& b = corners[kFaces[face][1]];
            const farlands::Vec3& c = corners[kFaces[face][2]];
            const farlands::Vec3& d = corners[kFaces[face][3]];
            const farlands::Vec3 centre{(a.x + b.x + c.x + d.x) * 0.25f,
                                        (a.y + b.y + c.y + d.y) * 0.25f,
                                        (a.z + b.z + c.z + d.z) * 0.25f};
            // Outward is the face's own offset from the box's centre; the face is drawn when
            // the eye is on that side of it.
            const float outward[3] = {centre.x - middle.x, centre.y - middle.y,
                                      centre.z - middle.z};
            const float to_eye[3] = {eye.x - centre.x, eye.y - centre.y, eye.z - centre.z};
            if (outward[0] * to_eye[0] + outward[1] * to_eye[1] + outward[2] * to_eye[2] <=
                0.0f) {
                continue;
            }
            const float shade = face_shade(face);
            const float colour[3] = {base[0] * shade, base[1] * shade, base[2] * shade};
            overlay.add_solid_quad(a, b, c, d, colour);
        }
    }
}

} // namespace detail
} // namespace vk1
