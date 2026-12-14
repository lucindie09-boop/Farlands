#ifndef FARLANDS_VK_PLAYER_BODY_HPP
#define FARLANDS_VK_PLAYER_BODY_HPP

// -----------------------------------------------------------------------------
// The third-person body: the player seen from outside.
//
// The body is the game's own model: `assets/models/player.glb` is six boxes -- two legs, a
// torso, two arms and a head -- and `tools/bake_player_model.py` bakes its nodes and accessor
// bounds into `src/render/player_model.hpp` at build time, so V1 needs no glTF reader at run
// time. The boxes are the file's sizes and pivots; the colours are the body's skin palette's
// (the glb has no texture), and the swing is the rig's own pose table: legs and arms in
// opposition. The clips (`Idle.anim`, `Run.anim`) are still the baked approximation, not
// sampled, and the body has no bob of its own: the game's clips carry no root motion. The boxes are drawn through the Overlay's world-space triangles,
// so the body costs no pipeline of its own and is hidden by terrain like any other geometry.
//
// The body is only drawn when the camera is outside the player (third person); the caller
// owns that decision and says so with `set_visible`.
// -----------------------------------------------------------------------------

#include "core/pose_table.hpp"
#include "core/skin_manager.hpp"
#include "tools/vk/vk_overlay.hpp"

#include <array>
#include <cstdint>

namespace vk1 {
namespace detail {

class ThirdPersonBody {
public:
    // Once a frame. `yaw` is in radians and `speed` in blocks per second. `grounded` is not
    // read: the game's walk blend takes the speed alone (`PlayerModel::animate_body`), so the legs
    // keep cycling in a jump, and it is kept for the caller's shape.
    void update(double dt, float x, float y, float z, float yaw, float speed, bool grounded);
    // The same, with the aim's pitch: the head turns with it, which is the game's
    // `PlayerModel::track_head_look` and its `aim_pitch()` -- the head takes the aim's own
    // elevation about the neck, not the camera's. `pitch` is in radians, positive up, the same
    // value the camera carries. The shorter form keeps the head level.
    void update(double dt, float x, float y, float z, float yaw, float pitch, float speed,
                bool grounded);
    // `eye` is the camera's position: the overlay's batch tests depth but never writes it, so
    // the body culls its own back faces against the eye and stays a solid box.
    void draw(Overlay& overlay, const farlands::Vec3& eye) const;
    // A punch at the signal's own strength: the third-person strike the hand's `swung` signal
    // plays, one curve over the game's 0.3 s (`PlayerModel::on_swung` / `apply_hand_swing`).
    void punch() { swing_hand(1.0); }
    void swing_hand(double strength);
    // What the main hand holds, from the hotbar: 0 is an empty hand. The mesh is the block's
    // own cube, coloured from its texture layer's mean, and it swings with the arm.
    void set_held(int32_t block_id) { held_ = block_id; }
    [[nodiscard]] int32_t held() const { return held_; }
    // The other hand: the game's offhand slot (`PlayerModel::hold_offhand`), drawn in the left
    // hand and swung with that arm. 0 is an empty hand.
    void set_offhand(int32_t block_id) { offhand_ = block_id; }
    [[nodiscard]] int32_t offhand() const { return offhand_; }
    // The game's inspect pose (`PlayerModel::set_inspect_pose`): the main arm lifts by
    // `PlayerModelDetail::kHeldArmPitch`, 18 degrees, times the player's `inspect_sign` of -1,
    // so the held item comes up and forward to be read.
    void set_inspect(bool on) { inspect_ = on; }
    [[nodiscard]] bool inspecting() const { return inspect_; }
    [[nodiscard]] double punch_amount() const { return punch_; }

    void set_visible(bool visible) { visible_ = visible; }
    [[nodiscard]] bool visible() const { return visible_; }
    // The skin this body wears, loaded from disk (`--skin` picks the name): its head, torso,
    // arms and legs take the palette's four colours, and the HUD's preview takes the head's
    // own texels. A body that never loads one keeps the built-in tan-and-blue set.
    void load_skin(const std::string& preferred);
    void set_palette(const farlands::skin::Palette& palette) { palette_ = palette; }
    [[nodiscard]] const farlands::skin::Palette& palette() const { return palette_; }
    [[nodiscard]] std::array<std::array<std::uint8_t, 4>, 64> skin_face() const { return face_; }

    // The walk phase the last update produced, for the run's own line.
    [[nodiscard]] double phase() const { return phase_; }
    // The walk blend (0 at rest, 1 at full speed), for a caller that reports it.
    [[nodiscard]] double swing() const { return swing_; }

private:
    bool visible_ = false;
    float x_ = 0.0f;
    float y_ = 0.0f;
    float z_ = 0.0f;
    float yaw_ = 0.0f;
    // The aim's elevation the head takes, in radians, positive up.
    float pitch_ = 0.0f;
    double phase_ = 0.0;
    double swing_ = 0.0;

    // The limb swing the last update produced, in radians: legs +-, arms the other way.
    double leg_swing_ = 0.0;
    // The strike's own clock, 1 at the press down to 0 over its 0.3 s, and the strength the
    // press carried: every turn of the stroke is scaled by it.
    double punch_ = 0.0;
    double punch_strength_ = 1.0;
    int32_t held_ = 0;
    int32_t offhand_ = 0;
    bool inspect_ = false;
    // The walk's pose, baked once: the legs read the table at the phase instead of a cosine
    // per frame, which is the form a crowd's pass would read.
    VoxelEngine::mob_rig::PoseTable walk_ = VoxelEngine::mob_rig::bake_pose_table();
    farlands::skin::Palette palette_{};
    std::array<std::array<std::uint8_t, 4>, 64> face_{};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_HPP
