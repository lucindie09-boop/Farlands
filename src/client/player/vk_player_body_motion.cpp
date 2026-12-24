// The third-person body's motion rules. See the header for what each one is and why.

#include "src/client/player/vk_player_body_motion.hpp"

#include "engine/player_damage.hpp"

namespace vk1 {
namespace detail {

double HurtLean::angle() const {
    // The curve is the view's own (`hurt_lean_angle`): 0 at both ends of the window, peaking
    // partway through, so a body swings out and settles instead of freezing at full tilt. Its
    // peak is the view's 14 degrees, scaled here to a body's 6 and by how hard the hit was.
    const double curve = static_cast<double>(VoxelEngine::hurt_lean_angle(static_cast<float>(window)));
    const double peak = static_cast<double>(VoxelEngine::kHurtLeanMaxRadians);
    if (!(peak > 0.0)) return 0.0;
    return (curve / peak) * kHurtBodyLeanRadians * static_cast<double>(amount);
}

} // namespace detail
} // namespace vk1
