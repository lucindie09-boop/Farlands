#ifndef FARLANDS_GODOT_BINDINGS_UI_SHATTER_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_UI_SHATTER_INTERNAL_HPP

#include <cstdint>

// The shatter's motion, in GUI units (one unit is one art texel of the art being drawn) and
// seconds. A hit throws the art's pixels up and out: POP is a lift every shard gets, the
// pulse from the art's middle fans it outward, and only a share of the pulse acts
// vertically or the top of the art would go up and the bottom down.
namespace VoxelEngine::ui_shatter {

inline constexpr double kGravity = 420.0;
inline constexpr double kPop = 52.5;
inline constexpr double kPopVary = 0.50;
inline constexpr double kPulse = 40.0;
inline constexpr double kPulseFloor = 0.30;
inline constexpr double kPulseRise = 0.35;
inline constexpr double kSprayAngle = 0.90;
inline constexpr double kSpraySpeed = 0.50;
inline constexpr double kBurstVary = 0.20;
inline constexpr double kLife = 0.95;
inline constexpr double kLifeVary = 0.75;
inline constexpr double kFade = 0.15;
// A death drops 340 pixels (ten hearts); the cap is only a bound on a pathological pile-up
// of bursts while older pixels are still in the air.
inline constexpr int32_t kMaxFragments = 512;
// How much of its speed a shard keeps when it hits the side or the floor of a box.
inline constexpr double kRestitution = 0.35;
// Below this speed a shard that has hit a wall or the floor stops instead of bouncing again.
inline constexpr double kRestSpeed = 14.0;

} // namespace VoxelEngine::ui_shatter

#endif // FARLANDS_GODOT_BINDINGS_UI_SHATTER_INTERNAL_HPP
