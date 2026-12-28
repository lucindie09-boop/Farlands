#ifndef FARLANDS_VK_PLAYER_BODY_HPP
#define FARLANDS_VK_PLAYER_BODY_HPP

// -----------------------------------------------------------------------------
// The third-person body: the player seen from outside.
//
// The body is the model in `assets/models/player.glb`: six boxes -- two legs, a
// torso, two arms and a head -- and `tools/bake_player_model.py` bakes its nodes and accessor
// bounds into `src/render/player_model.hpp` at build time, so V1 needs no glTF reader at run
// time. The boxes are the file's sizes and pivots and the walk is the clip blend: the
// baked `Run.anim` at the walk's phase, slerped out of rest, with the baked `Idle.anim` delta
// multiplied over it. Every face of every box samples its own island of the 64x64 skin
// atlas (`vk_player_body_skin.cpp`); the four palette
// colours are what a face falls back to where the skin has no painted texel. Over that walk the
// body adds the idle's arm roll, the torso's lag behind the body's yaw and a hit's lean
// (`vk_player_body_motion.hpp`) -- the torso's lag and the hurt lean. The clips themselves are
// baked by `tools/bake_player_animations.py` into `render/player_animations.hpp`, so no Godot
// resource is read at run time. The boxes are drawn through the textured body pass
// (`vk_skin_pass.*`), which tests and writes depth, so the body hides its own far faces and is
// hidden by terrain like any other geometry.
//
// The body is only drawn when the camera is outside the player (third person); the caller
// owns that decision and says so with `set_visible`.
// -----------------------------------------------------------------------------

#include "core/item_pose_table.hpp"
#include "core/skin_manager.hpp"
#include "core/viewmodel_math.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/player/vk_player_body_motion.hpp"

#include <array>
#include <cstdint>

namespace vk1 {

class SkinPass;

namespace detail {

class ThirdPersonBody {
public:
    // Once a frame. `yaw` is in radians and `speed` in blocks per second. `grounded` is not
    // read: the walk blend takes the speed alone (`PlayerModel::animate_body`), so the legs
    // keep cycling in a jump, and it is kept for the caller's shape.
    void update(double dt, float x, float y, float z, float yaw, float speed, bool grounded,
                const farlands::Vec3& move_direction = farlands::Vec3{});
    // The same, with the aim's pitch: the head turns with it, matching
    // `PlayerModel::track_head_look` and its `aim_pitch()` -- the head takes the aim's own
    // elevation about the neck, not the camera's. `pitch` is in radians, positive up, the same
    // value the camera carries. The shorter form keeps the head level.
    //
    // `move_direction` is the world XZ wish the sim moved by: the body's yaw eases toward it
    // through the shared rule (`engine/body_yaw.hpp`), exactly as Godot's body does.
    void update(double dt, float x, float y, float z, float yaw, float pitch, float speed,
                bool grounded, const farlands::Vec3& move_direction = farlands::Vec3{});
    // The textured pass: the skin atlas supplies every face, the block array the thing in the
    // hand. The pass writes depth, so the body hides its own far faces.
    void draw(SkinPass& skins, const farlands::Vec3& eye) const;
    // A punch at the signal's own strength: the third-person strike the hand's `swung` signal
    // plays, one curve over 0.3 s (`PlayerModel::on_swung` / `apply_hand_swing`).
    void punch() { swing_hand(1.0); }
    // The weaker stroke a `block_placed` / `crafting_table_used` signal plays: the same
    // curve at the place weight, as `Viewmodel::place` does for the first-person hand.
    void place() { swing_hand(VoxelEngine::kSwingPlaceStrength); }
    void swing_hand(double strength);
    // A hit's lean: `amount` is 0..1, the same number `Hud::set_hurt` takes, and it restarts the
    // ten-tick hurt window. The body tips back along its own axis and settles, by
    // `src/engine/player_damage.hpp`'s curve scaled to a body's six degrees, so a hit seen from
    // outside lasts exactly as long as the view's own lean. A zero is not a hit: it is ignored.
    void set_hurt(float amount);
    [[nodiscard]] float hurt() const { return hurt_lean_.amount; }
    // The hit flash's 0..1, fed every frame from the body's own hurt clocks (NOT the
    // HUD's hurt amount, which the low-health beat also drives): the model floods red
    // while a hit's window is open, the same flash a mob's body takes.
    void set_hurt_flash(float fraction) {
        hurt_flash_ = fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
    }
    // What the main hand holds, from the hotbar: 0 is an empty hand. The mesh is the block's
    // own cube, coloured from its texture layer's mean, and it swings with the arm.
    void set_held(int32_t block_id) { held_ = block_id; }
    [[nodiscard]] int32_t held() const { return held_; }
    // The other hand: the offhand slot (`PlayerModel::hold_offhand`), drawn in the left
    // hand and swung with that arm. 0 is an empty hand.
    void set_offhand(int32_t block_id) { offhand_ = block_id; }
    [[nodiscard]] int32_t offhand() const { return offhand_; }
    // The inspect pose (`PlayerModel::set_inspect_pose`): the held item comes up and
    // forward to be read. The 18-degree lift itself is the HELD hand's, not the inspect pose's
    // (`PlayerModel::pose_held_arm` raises it whenever the main hand holds something), so this
    // switch only says which pose the hand is in.
    void set_inspect(bool on) { inspect_ = on; }
    [[nodiscard]] bool inspecting() const { return inspect_; }
    [[nodiscard]] double punch_amount() const { return punch_; }

    // The strike's own five angles for the state of the stroke, as `PlayerModel::apply_hand_swing`
    // computes them. It reads the clock, the strength, the aim and the hand and writes nothing, so
    // the pose a re-punch interrupted can be rebuilt from it.
    struct Stroke {
        double pitch = 0.0;  // about X: the rise, and the aim the blow is made at
        double yaw = 0.0;    // about Y: the body's twist, which the attacking arm takes twice
        double roll = 0.0;   // about Z: the elbow leading through the middle of the stroke
        double chest = 0.0;  // the chest's twist, which the other arm answers
        double other = 0.0;  // the other arm's own pitch
    };
    [[nodiscard]] Stroke stroke() const;

    void set_visible(bool visible) { visible_ = visible; }
    [[nodiscard]] bool visible() const { return visible_; }
    // The skin this body wears, loaded from disk (`--skin` picks the name): every face of every
    // box samples its island of the 64x64 atlas, the four palette colours stand in on a face the
    // skin leaves unpainted, and the HUD's preview takes the head's own texels. A body that never
    // loads one keeps the built-in tan-and-blue set.
    void load_skin(const std::string& preferred);
    // The atlas the body wears, so the first-person hand can wear the same one (`--skin` moves
    // both): an empty image when no skin was loaded.
    [[nodiscard]] const farlands::skin::Image& skin_image() const { return skin_image_; }
    void set_palette(const farlands::skin::Palette& palette) { palette_ = palette; }
    [[nodiscard]] const farlands::skin::Palette& palette() const { return palette_; }
    [[nodiscard]] std::array<std::array<std::uint8_t, 4>, 64> skin_face() const { return face_; }

    // The run clip's phase (0..1) the last update produced, for the run's own line and the
    // footfall's two plants a cycle.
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

    // The idle clip's own clock, in seconds. It runs at one second a second whether the body
    // walks or stands, which is what keeps a stop from restarting the hang.
    double idle_time_ = 0.0;
    // The strike's own clock, 1 at the press down to 0 over its 0.3 s, and the strength the
    // press carried: every turn of the stroke is scaled by it.
    double punch_ = 0.0;
    double punch_strength_ = 1.0;
    // A punch that lands while one is still playing blends out of the pose it interrupted over
    // 0.05 s (`kHandSwingBlend`) instead of snapping to the stroke's start.
    double restart_blend_ = 1.0;
    double restart_quat_[4] = {0.0, 0.0, 0.0, 1.0};  // x, y, z, w: the stroke at the press
    double restart_chest_ = 0.0;
    double restart_other_ = 0.0;
    int32_t held_ = 0;
    int32_t offhand_ = 0;
    bool inspect_ = false;
    // The held item's pose name (ITEM2 and ITEM3 change the seat).
    VoxelEngine::ItemPoseTable item_poses_;
    // The skin array layer this body registered; -1 until the first draw.
    mutable int32_t skin_layer_ = -1;
    // One line a run with the held item's seat, said by the first draw that has one.
    mutable bool grip_reported_ = false;
    farlands::skin::Palette palette_{};
    std::array<std::array<std::uint8_t, 4>, 64> face_{};
    // The 64x64 atlas itself, so a face can be sampled where it stands: the palette is four
    // colours for six boxes, and a skin's head is not one colour. Empty until a skin loads.
    farlands::skin::Image skin_image_{};
    // The hit's lean (`vk_player_body_motion.hpp`). The idle is part of the baked blend now.
    HurtLean hurt_lean_{};
    // The hit flash's 0..1, set a frame from the body's hurt clocks.
    float hurt_flash_ = 0.0f;
    // The body's own yaw, eased toward the travel direction by the shared rule. V1's yaw is
    // the mirror of the engine's, so `update` negates it in and out.
    float body_yaw_ = 0.0f;
    bool body_started_ = false;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_HPP
