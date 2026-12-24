// The GLFW backend of the window seam (vk_window.hpp).
//
// This is the only file in src/client that includes a GLFW header. Everything else
// asks `vk1::Window` and never learns which library is underneath; an SDL3
// backend would be the second file of this shape.

#define GLFW_INCLUDE_NONE
#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include "src/client/platform/vk_window.hpp"

#include <cstdio>

namespace vk1 {
namespace {

void report_error(int code, const char* description) {
    std::fprintf(stderr, "vulkan_v1: GLFW error %d: %s\n", code, description);
}

// The seam's key to the library's. No default branch: a new name in the enum has
// to be answered here before the file compiles.
int code_for(Key key) {
    switch (key) {
        case Key::kUnknown: return GLFW_KEY_UNKNOWN;
        case Key::kSpace: return GLFW_KEY_SPACE;
        case Key::kEscape: return GLFW_KEY_ESCAPE;
        case Key::kEnter: return GLFW_KEY_ENTER;
        case Key::kKeypadEnter: return GLFW_KEY_KP_ENTER;
        case Key::kTab: return GLFW_KEY_TAB;
        case Key::kBackspace: return GLFW_KEY_BACKSPACE;
        case Key::kSlash: return GLFW_KEY_SLASH;
        case Key::kLeftBracket: return GLFW_KEY_LEFT_BRACKET;
        case Key::kRightBracket: return GLFW_KEY_RIGHT_BRACKET;
        case Key::kUp: return GLFW_KEY_UP;
        case Key::kDown: return GLFW_KEY_DOWN;
        case Key::kLeft: return GLFW_KEY_LEFT;
        case Key::kRight: return GLFW_KEY_RIGHT;
        case Key::kLeftShift: return GLFW_KEY_LEFT_SHIFT;
        case Key::kLeftControl: return GLFW_KEY_LEFT_CONTROL;
        case Key::kA: return GLFW_KEY_A;
        case Key::kD: return GLFW_KEY_D;
        case Key::kE: return GLFW_KEY_E;
        case Key::kF: return GLFW_KEY_F;
        case Key::kG: return GLFW_KEY_G;
        case Key::kH: return GLFW_KEY_H;
        case Key::kK: return GLFW_KEY_K;
        case Key::kL: return GLFW_KEY_L;
        case Key::kP: return GLFW_KEY_P;
        case Key::kB: return GLFW_KEY_B;
        case Key::kS: return GLFW_KEY_S;
        case Key::kT: return GLFW_KEY_T;
        case Key::kW: return GLFW_KEY_W;
        case Key::kN: return GLFW_KEY_N;
        case Key::kZ: return GLFW_KEY_Z;
        case Key::kQ: return GLFW_KEY_Q;
        case Key::kF1: return GLFW_KEY_F1;
        case Key::kF2: return GLFW_KEY_F2;
        case Key::kF3: return GLFW_KEY_F3;
        case Key::kF4: return GLFW_KEY_F4;
        case Key::kF5: return GLFW_KEY_F5;
        case Key::k1: return GLFW_KEY_1;
        case Key::k2: return GLFW_KEY_2;
        case Key::k3: return GLFW_KEY_3;
        case Key::k4: return GLFW_KEY_4;
        case Key::k5: return GLFW_KEY_5;
        case Key::k6: return GLFW_KEY_6;
        case Key::k7: return GLFW_KEY_7;
        case Key::k8: return GLFW_KEY_8;
        case Key::k9: return GLFW_KEY_9;
        case Key::kF12: return GLFW_KEY_F12;
    }
    return GLFW_KEY_UNKNOWN;
}

int code_for(MouseButton button) {
    switch (button) {
        case MouseButton::kLeft: return GLFW_MOUSE_BUTTON_LEFT;
        case MouseButton::kRight: return GLFW_MOUSE_BUTTON_RIGHT;
        case MouseButton::kMiddle: return GLFW_MOUSE_BUTTON_MIDDLE;
    }
    return GLFW_MOUSE_BUTTON_LEFT;
}

// The window keeps itself in the platform's user pointer, so the two callbacks
// reach it without a global.
Window* self_of(GLFWwindow* window) {
    return window != nullptr ? static_cast<Window*>(glfwGetWindowUserPointer(window)) : nullptr;
}

void forward_resize(GLFWwindow* window, int width, int height) {
    if (Window* self = self_of(window)) {
        if (width > 0 && height > 0) {
            self->dispatch_resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
        }
    }
}

void forward_text(GLFWwindow* window, unsigned int codepoint) {
    if (Window* self = self_of(window)) {
        self->dispatch_text(codepoint);
    }
}

// The cursor's position, which is where mouse look comes from. A captured cursor is not
// clamped to the window, so the difference between two callback positions is the movement;
// the first one after a capture only says where the cursor already was.
void forward_cursor(GLFWwindow* window, double x, double y) {
    Window* self = self_of(window);
    if (self == nullptr) {
        return;
    }
    self->dispatch_cursor(x, y);
}

// The wheel: added notches, so two small scrolls in one frame are two notches rather
// than one.
void forward_scroll(GLFWwindow* window, double dx, double dy) {
    Window* self = self_of(window);
    if (self == nullptr) {
        return;
    }
    if (dy != 0.0) {
        self->dispatch_wheel(dy);
    }
    (void)dx;
}

// The pointer entering or leaving the window. The position callback keeps its last value after
// the pointer leaves, so a hover that read only the position would never clear.
void forward_cursor_enter(GLFWwindow* window, int entered) {
    Window* self = self_of(window);
    if (self == nullptr) {
        return;
    }
    self->dispatch_cursor_enter(entered == GLFW_TRUE);
}

void forward_focus(GLFWwindow* window, int focused) {
    Window* self = self_of(window);
    if (self == nullptr) {
        return;
    }
    // Losing the keyboard's attention gives the cursor back: a captured pointer in a window
    // nobody is looking at cannot be recovered by moving the mouse, so it is released and
    // the frame loop captures it again when the window is back.
    if (focused == 0) {
        self->set_cursor_captured(false);
    }
    self->dispatch_focus(focused != 0);
}

} // namespace

bool Window::create(uint32_t width, uint32_t height, const char* title, bool borderless) {
    static bool error_callback_set = false;
    if (!error_callback_set) {
        glfwSetErrorCallback(report_error);
        error_callback_set = true;
    }
    if (glfwInit() != GLFW_TRUE) {
        std::fprintf(stderr, "vulkan_v1: glfwInit failed (no display?)\n");
        return false;
    }
    // GLFW_NO_API is what makes this a Vulkan window: no OpenGL context is created,
    // so the surface is the only thing linking the window to the renderer.
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, borderless ? GLFW_FALSE : GLFW_TRUE);
    if (borderless) {
        glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    }
    GLFWwindow* window = glfwCreateWindow(static_cast<int>(width), static_cast<int>(height), title,
                                          nullptr, nullptr);
    if (window == nullptr) {
        std::fprintf(stderr, "vulkan_v1: glfwCreateWindow failed (no Vulkan-capable display?)\n");
        glfwTerminate();
        return false;
    }
    if (borderless) {
        // Borderless fullscreen: an undecorated window parked on the primary display's
        // origin at its video-mode size. No SetWindowMonitor -- a mode switch asks the
        // WSI for a new surface while the swapchain is being rebuilt, and the extent
        // comes back zero; covering the screen is what earns the independent flip.
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = glfwGetVideoMode(monitor);
        glfwSetWindowPos(window, 0, 0);
        glfwSetWindowSize(window, mode->width, mode->height);
    }
    native_ = window;
    glfwSetWindowUserPointer(window, this);
    glfwSetFramebufferSizeCallback(window, forward_resize);
    glfwSetCharCallback(window, forward_text);
    glfwSetCursorPosCallback(window, forward_cursor);
    glfwSetCursorEnterCallback(window, forward_cursor_enter);
    glfwSetScrollCallback(window, forward_scroll);
    glfwSetWindowFocusCallback(window, forward_focus);
    return true;
}

void Window::destroy() {
    if (native_ != nullptr) {
        glfwDestroyWindow(static_cast<GLFWwindow*>(native_));
        native_ = nullptr;
    }
    glfwTerminate();
}

const char* const* Window::instance_extensions(uint32_t& count) const {
    count = 0;
    return glfwGetRequiredInstanceExtensions(&count);
}

VkResult Window::create_surface(VkInstance instance, VkSurfaceKHR* surface) const {
    if (native_ == nullptr) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return glfwCreateWindowSurface(instance, static_cast<GLFWwindow*>(native_), nullptr, surface);
}

void Window::poll_events() { glfwPollEvents(); }

bool Window::should_close() const {
    return native_ != nullptr && glfwWindowShouldClose(static_cast<GLFWwindow*>(native_)) != 0;
}

void Window::request_close() {
    if (native_ != nullptr) {
        glfwSetWindowShouldClose(static_cast<GLFWwindow*>(native_), GLFW_TRUE);
    }
}

void Window::window_size(uint32_t& width, uint32_t& height) const {
    int w = 0;
    int h = 0;
    if (native_ != nullptr) {
        glfwGetWindowSize(static_cast<GLFWwindow*>(native_), &w, &h);
    }
    width = static_cast<uint32_t>(w > 0 ? w : 0);
    height = static_cast<uint32_t>(h > 0 ? h : 0);
}

void Window::set_size(uint32_t width, uint32_t height) {
    if (native_ != nullptr && width > 0 && height > 0) {
        glfwSetWindowSize(static_cast<GLFWwindow*>(native_), static_cast<int>(width),
                          static_cast<int>(height));
    }
}

void Window::framebuffer_size(uint32_t& width, uint32_t& height) const {
    int w = 0;
    int h = 0;
    if (native_ != nullptr) {
        glfwGetFramebufferSize(static_cast<GLFWwindow*>(native_), &w, &h);
    }
    width = static_cast<uint32_t>(w > 0 ? w : 0);
    height = static_cast<uint32_t>(h > 0 ? h : 0);
}

void Window::set_resize_callback(ResizeCallback fn, void* user) {
    resize_fn_ = fn;
    resize_user_ = user;
}

void Window::set_text_callback(TextCallback fn, void* user) {
    text_fn_ = fn;
    text_user_ = user;
}

double Window::now() const { return glfwGetTime(); }

bool Window::key_down(Key key) const {
    const auto index = static_cast<size_t>(key);
    if (key != Key::kUnknown && index < virtual_keys_.size() && virtual_keys_[index]) {
        return true;
    }
    if (native_ == nullptr) {
        return false;
    }
    // `code_for` answers GLFW_KEY_UNKNOWN (-1) for kUnknown, kKeyCount and any key the
    // switch does not name, and glfwGetKey(-1) is an invalid-enum error -- thousands a
    // frame while ActionMap polls every unbound action.
    const int code = code_for(key);
    if (code < 0) {
        return false;
    }
    return glfwGetKey(static_cast<GLFWwindow*>(native_), code) == GLFW_PRESS;
}

bool Window::mouse_down(MouseButton button) const {
    const auto index = static_cast<size_t>(button);
    if (index < virtual_mouse_.size() && virtual_mouse_[index]) {
        return true;
    }
    if (native_ == nullptr) {
        return false;
    }
    return glfwGetMouseButton(static_cast<GLFWwindow*>(native_), code_for(button)) == GLFW_PRESS;
}

void Window::set_clipboard(const char* text) {
    if (native_ != nullptr && text != nullptr) {
        glfwSetClipboardString(static_cast<GLFWwindow*>(native_), text);
    }
}

void Window::cursor_pos(double& x, double& y) const {
    if (virtual_cursor_) {
        x = virtual_x_;
        y = virtual_y_;
        return;
    }
    x = 0.0;
    y = 0.0;
    if (native_ != nullptr) {
        glfwGetCursorPos(static_cast<GLFWwindow*>(native_), &x, &y);
    }
}

void Window::dispatch_resize(uint32_t width, uint32_t height) {
    if (resize_fn_ != nullptr) {
        resize_fn_(resize_user_, width, height);
    }
}

void Window::dispatch_text(uint32_t codepoint) {
    if (text_fn_ != nullptr) {
        text_fn_(text_user_, codepoint);
    }
}

void Window::dispatch_cursor_enter(bool inside) {
    mouse_inside_ = inside;
}

void Window::dispatch_focus(bool focused) {
    focused_ = focused;
    if (focus_fn_ != nullptr) {
        focus_fn_(focus_user_, focused);
    }
}

void Window::dispatch_wheel(double notches) { wheel_pending_ += notches; }

double Window::take_wheel() {
    const double notches = wheel_pending_;
    wheel_pending_ = 0.0;
    return notches;
}

void Window::dispatch_relative_motion(double dx, double dy) {
    // GLFW reports the cursor's positions, not its motion, so the delta comes from
    // `dispatch_cursor`; this entry point is SDL3's.
    (void)dx;
    (void)dy;
}

void Window::dispatch_cursor(double x, double y) {
    // A free cursor is the player's own business, and so is whatever moves it.
    if (!captured_) {
        return;
    }
    if (discard_next_) {
        last_x_ = x;
        last_y_ = y;
        discard_next_ = false;
        return;
    }
    pending_dx_ += x - last_x_;
    pending_dy_ += y - last_y_;
    last_x_ = x;
    last_y_ = y;
}

void Window::set_cursor_captured(bool captured) {
    if (captured_ == captured) {
        return;
    }
    captured_ = captured;
    pending_dx_ = 0.0;
    pending_dy_ = 0.0;
    if (native_ == nullptr) {
        return;
    }
    GLFWwindow* window = static_cast<GLFWwindow*>(native_);
    glfwSetInputMode(window, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    // Raw motion is the driver's own counts, with the pointer's acceleration taken out; a
    // backend without it still reports positions, which is what the callback differences are.
    if (glfwRawMouseMotionSupported() == GLFW_TRUE) {
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, captured ? GLFW_TRUE : GLFW_FALSE);
    }
    // The next position is the cursor's old place, not the player's movement.
    discard_next_ = captured;
}

Window::LookDelta Window::take_look_delta() {
    LookDelta delta;
    delta.dx = pending_dx_;
    delta.dy = pending_dy_;
    pending_dx_ = 0.0;
    pending_dy_ = 0.0;
    return delta;
}

void Window::set_focus_callback(FocusCallback fn, void* user) {
    focus_fn_ = fn;
    focus_user_ = user;
}

} // namespace vk1
