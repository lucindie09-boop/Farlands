// The GLFW backend of the window seam (vk_window.hpp).
//
// This is the only file in tools/vk that includes a GLFW header. Everything else
// asks `vk1::Window` and never learns which library is underneath; an SDL3
// backend would be the second file of this shape.

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "tools/vk/vk_window.hpp"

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
        case Key::kS: return GLFW_KEY_S;
        case Key::kT: return GLFW_KEY_T;
        case Key::kW: return GLFW_KEY_W;
        case Key::k1: return GLFW_KEY_1;
        case Key::k2: return GLFW_KEY_2;
        case Key::k3: return GLFW_KEY_3;
        case Key::k4: return GLFW_KEY_4;
        case Key::k5: return GLFW_KEY_5;
        case Key::k6: return GLFW_KEY_6;
        case Key::k7: return GLFW_KEY_7;
        case Key::k8: return GLFW_KEY_8;
        case Key::k9: return GLFW_KEY_9;
    }
    return GLFW_KEY_UNKNOWN;
}

int code_for(MouseButton button) {
    return button == MouseButton::kRight ? GLFW_MOUSE_BUTTON_RIGHT : GLFW_MOUSE_BUTTON_LEFT;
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

} // namespace

bool Window::create(uint32_t width, uint32_t height, const char* title) {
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
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    GLFWwindow* window = glfwCreateWindow(static_cast<int>(width), static_cast<int>(height), title,
                                          nullptr, nullptr);
    if (window == nullptr) {
        std::fprintf(stderr, "vulkan_v1: glfwCreateWindow failed (no Vulkan-capable display?)\n");
        glfwTerminate();
        return false;
    }
    native_ = window;
    glfwSetWindowUserPointer(window, this);
    glfwSetFramebufferSizeCallback(window, forward_resize);
    glfwSetCharCallback(window, forward_text);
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
    if (native_ == nullptr) {
        return false;
    }
    return glfwGetKey(static_cast<GLFWwindow*>(native_), code_for(key)) == GLFW_PRESS;
}

bool Window::mouse_down(MouseButton button) const {
    if (native_ == nullptr) {
        return false;
    }
    return glfwGetMouseButton(static_cast<GLFWwindow*>(native_), code_for(button)) == GLFW_PRESS;
}

void Window::cursor_pos(double& x, double& y) const {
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

} // namespace vk1
