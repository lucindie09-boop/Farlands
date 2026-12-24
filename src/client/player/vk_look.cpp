// The capture policy and the mouse look. See vk_look.hpp.

#include "src/client/player/vk_look.hpp"

#include "core/look.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/platform/vk_window.hpp"

namespace vk1 {
namespace detail {

void update_capture(Window& window, bool playing, bool screen_open) {
    // A window in the background does not take the cursor, however the screens are set: the
    // backend releases it when focus goes, and this keeps it released until focus returns.
    const bool want = playing && !screen_open && window.focused();
    if (want != window.cursor_captured()) {
        window.set_cursor_captured(want);
    }
}

Window::LookDelta apply_mouse_look(Window& window, Camera& camera, float sensitivity) {
    if (!window.cursor_captured()) {
        return {};
    }
    const Window::LookDelta delta = window.take_look_delta();
    if (delta.dx == 0.0 && delta.dy == 0.0) {
        return delta;
    }
    farlands::look::apply_look(camera.yaw, camera.pitch, delta.dx, delta.dy, sensitivity);
    return delta;
}

} // namespace detail
} // namespace vk1
