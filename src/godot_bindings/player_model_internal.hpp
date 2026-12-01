#ifndef FARLANDS_GODOT_BINDINGS_PLAYER_MODEL_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_PLAYER_MODEL_INTERNAL_HPP

#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>

namespace PlayerModelDetail {

// Every number the script owned, under the same name it had there.
// The five parts every clip may turn, shared by the rig and clip halves so the two cannot
// disagree about which limbs a cache key or a rest clip covers.
inline constexpr const char* kRigParts[] = {"arm", "arm2", "leg", "leg2", "torso"};

constexpr double kTickRate = 20.0;
constexpr double kFullSwingSpeed = 5.0;
constexpr double kCycleSeconds = 0.4716;
constexpr double kSwingEase = 0.4;
constexpr double kStandSpeed = 0.15;
constexpr double kLightEaseTime = 0.15;
constexpr double kLightRefreshSeconds = 0.25;
constexpr double kLightSnap = 1.0 / 512.0;
constexpr int32_t kPoseSamples = 32;
constexpr double kHandFeedSeconds = 0.1;

constexpr double kHeldArmPitch = 18.0;
constexpr double kHeldArmSwing = 0.5;
constexpr double kHandSwingSeconds = 0.3;
constexpr double kHandSwingBlend = 0.05;
constexpr double kChestTwist = 0.2;
constexpr double kHandSwingPitch = 1.2;
constexpr double kHandSwingYaw = 0.2;
constexpr double kHandSwingRoll = 0.4;
constexpr double kHandSwingAim = 0.75;
constexpr double kHandSwingRiseMax = 2.6;
constexpr double kHandSwingLateral = -1.0;
constexpr double kHandSwingStartOut = 0.15;
constexpr double kHandSwingStartSpan = 0.2;
constexpr double kHandSwingReleaseStart = 0.45;
constexpr double kHandSwingReleaseEnd = 0.8;
constexpr double kAimLevel = 0.7;
constexpr double kInspectLowerSeconds = 0.28;
constexpr double kInspectRaiseSeconds = 0.2;
constexpr int32_t kTreePriority = -1;

constexpr double kHeldItemArmLengths = 0.855712 / 0.675;
constexpr double kHeldBlockArmLengths = 0.3588 / 0.675;
constexpr double kHeldItem2ArmLengths = 0.52 / 0.675;
constexpr double kHeldBlockRise = 1.0 / 6.0;
constexpr double kHeldBlockBack = 0.05 / 0.675;
constexpr double kHeldSpriteForward = 0.48;
constexpr double kHeldSpriteRise = 0.05 / 0.675;
constexpr double kHeldItem2Forward = 0.22;
constexpr double kHeldMirrorYaw = 180.0;

inline godot::Quaternion rest_of(const godot::Dictionary& rest, const godot::String& part,
                                 const godot::Quaternion& fallback = godot::Quaternion()) {
    const godot::Variant value = rest.get(part, fallback);
    return value.get_type() == godot::Variant::NIL ? fallback : godot::Quaternion(value);
}

// The body material -> the frame it was last fed on. A mob's crowd shares one material,
// so the feed is once a frame per material rather than once a frame per body.
void forget_material(int64_t id);

}  // namespace PlayerModelDetail

#endif // FARLANDS_GODOT_BINDINGS_PLAYER_MODEL_INTERNAL_HPP
