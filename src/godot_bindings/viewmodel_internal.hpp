#ifndef FARLANDS_GODOT_BINDINGS_VIEWMODEL_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_VIEWMODEL_INTERNAL_HPP

#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/vector3.hpp>

// The numbers scripts/viewmodel.gd kept as `const`, shared by the port's TUs.
//
// A godot-cpp type may not be a namespace-scope static: its constructor calls the
// gdextension table, which is null until the engine inits, and the DLL crashes at load
// (AGENTS.md). So every Vector3/Basis constant here is an inline function that builds
// one on call, and the plain numbers are constexpr.
namespace viewmodel {

// player.glb px -> meters (0.9 / 16).
constexpr double kModelScale = 0.05625;

// One swing's clock and its two endpoints. player_model.gd plays the same stroke off
// the `swung` signal, so these are shared by the two hands.
constexpr double kSwingSeconds = 0.225;
constexpr double kSwingPunch = 1.0;
constexpr double kSwingPlace = 0.75;

// The eye cell's light is a step function of position; this is the time constant of
// the ease that turns the step into a short fade. dropped_items.cpp runs the same ease.
constexpr double kLightEaseTime = 0.15;

// ITEM2 and ITEM3 are ITEM with only their Z term lowered, rest and peak alike.
constexpr double kItem2ZDelta = -90.0;
constexpr double kItem3ZDelta = -40.0;

// The punch's peak poses, tuned with the F12 HUD (see the script's comment).
inline godot::Vector3 peak_rot() { return godot::Vector3(10.0, 30.0, -5.0); }
inline godot::Vector3 peak_pos() { return godot::Vector3(0.1, 0.19, -1.59); }
inline godot::Vector3 peak_rot_block() { return godot::Vector3(-70.0, 30.0, 45.0); }
inline godot::Vector3 peak_pos_block() { return godot::Vector3(-0.65, -0.02, -0.16); }

// Vanilla 1.8.8's empty-hand arm: Y+45 * Z+120 * X+200 * Y-135, applied as a matrix
// rather than Euler angles (Godot's Euler order is ambiguous here, and an off-by-one
// made the arm spin the wrong way). Columns are the images of the world axes.
inline godot::Basis mc_arm_basis() {
    return godot::Basis(godot::Vector3(-0.3679, -0.7333, -0.5717),
                        godot::Vector3(0.3336, 0.4698, -0.8173),
                        godot::Vector3(0.8679, -0.4915, 0.0717));
}

} // namespace viewmodel

#endif // FARLANDS_GODOT_BINDINGS_VIEWMODEL_INTERNAL_HPP
