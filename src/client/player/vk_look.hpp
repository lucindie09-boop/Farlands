#ifndef FARLANDS_VK_LOOK_HPP
#define FARLANDS_VK_LOOK_HPP

// -----------------------------------------------------------------------------
// The capture policy and the mouse look, in one place.
//
// The frame loop asks two questions and this file answers them, so the loop stays a loop
// and the rule stays readable:
//
//   update_capture(window, playing, screen_open)
//       -- the cursor is captured while the player is being played and no screen is
//          open, and free otherwise. Opening the inventory, the crafting table, the chat
//          or the pause menu releases it; closing the last one captures it again.
//   apply_mouse_look(window, camera, sensitivity)
//       -- takes whatever movement has arrived since the last frame and applies it once,
//          through `core/look.hpp`. Nothing captured means nothing to take.
//
// The clock is the caller's: both are per-frame calls and neither keeps state of its own
// beyond what the window holds.
// -----------------------------------------------------------------------------

#include "core/look.hpp"
#include "src/client/platform/vk_window.hpp"

namespace vk1 {

namespace detail {

struct Camera;

// The rate a run starts with, before the settings row moves it: the game's own default.
inline constexpr float kDefaultLookSensitivity = farlands::look::kDefaultSensitivity;

// Captures or releases the cursor to match `playing && !screen_open`. A no-op when the
// state already matches, so it is safe to call every frame.
void update_capture(Window& window, bool playing, bool screen_open);

// Applies this frame's accumulated mouse movement, if the cursor is captured, and returns the
// pixel delta it consumed -- the viewmodel's sway reads the same number the camera turned on
// (`Viewmodel::_input`'s `mouse_delta_` is `get_relative()`, pixels, not radians). The arrow
// keys are a separate path (`update_look`) and are not touched here.
[[nodiscard]] Window::LookDelta apply_mouse_look(Window& window, Camera& camera,
                                                 float sensitivity);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LOOK_HPP
