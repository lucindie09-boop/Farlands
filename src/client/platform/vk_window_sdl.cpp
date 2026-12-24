// The SDL3 backend of the window seam (vk_window.hpp).
//
// This is the only file in src/client that includes an SDL header. It answers the same
// questions `vk_window_glfw.cpp` answers, so the frame loop, the input and the menu never
// learn which library owns the window: the build picks one of the two files by
// `VK_WINDOW=sdl` at CMake configure time, and the other is not compiled.
//
// The differences from the GLFW backend are SDL3's vocabulary, not its behaviour: keys are
// scancodes, the wheel and the text arrive as events, `now()` reads the performance counter,
// and a close request is a flag the event loop sets (SDL has no per-window close flag to
// query). Relative mouse motion comes from the motion event's `xrel`/`yrel`.

// V1 has its own `main` in `main.cpp`, so SDL must not rename it to `SDL_main`: that would ask
// for the SDL3main entry library, which the plain `SDL3.lib` import library is not.
#define SDL_MAIN_HANDLED 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include "src/client/platform/vk_window.hpp"

#include <cstdio>
#include <cstdint>

namespace vk1 {
namespace {

// The seam's key to the library's scancode. No default branch: a new name in the enum has
// to be answered here before the file compiles, the same rule the GLFW backend keeps.
SDL_Scancode scancode_for(Key key) {
    switch (key) {
        case Key::kUnknown: return SDL_SCANCODE_UNKNOWN;
        case Key::kSpace: return SDL_SCANCODE_SPACE;
        case Key::kEscape: return SDL_SCANCODE_ESCAPE;
        case Key::kEnter: return SDL_SCANCODE_RETURN;
        case Key::kKeypadEnter: return SDL_SCANCODE_KP_ENTER;
        case Key::kTab: return SDL_SCANCODE_TAB;
        case Key::kBackspace: return SDL_SCANCODE_BACKSPACE;
        case Key::kSlash: return SDL_SCANCODE_SLASH;
        case Key::kLeftBracket: return SDL_SCANCODE_LEFTBRACKET;
        case Key::kRightBracket: return SDL_SCANCODE_RIGHTBRACKET;
        case Key::kUp: return SDL_SCANCODE_UP;
        case Key::kDown: return SDL_SCANCODE_DOWN;
        case Key::kLeft: return SDL_SCANCODE_LEFT;
        case Key::kRight: return SDL_SCANCODE_RIGHT;
        case Key::kLeftShift: return SDL_SCANCODE_LSHIFT;
        case Key::kLeftControl: return SDL_SCANCODE_LCTRL;
        case Key::kA: return SDL_SCANCODE_A;
        case Key::kD: return SDL_SCANCODE_D;
        case Key::kE: return SDL_SCANCODE_E;
        case Key::kF: return SDL_SCANCODE_F;
        case Key::kG: return SDL_SCANCODE_G;
        case Key::kH: return SDL_SCANCODE_H;
        case Key::kK: return SDL_SCANCODE_K;
        case Key::kL: return SDL_SCANCODE_L;
        case Key::kP: return SDL_SCANCODE_P;
        case Key::kB: return SDL_SCANCODE_B;
        case Key::kS: return SDL_SCANCODE_S;
        case Key::kT: return SDL_SCANCODE_T;
        case Key::kW: return SDL_SCANCODE_W;
        case Key::kN: return SDL_SCANCODE_N;
        case Key::kZ: return SDL_SCANCODE_Z;
        case Key::kQ: return SDL_SCANCODE_Q;
        case Key::kF1: return SDL_SCANCODE_F1;
        case Key::kF2: return SDL_SCANCODE_F2;
        case Key::kF3: return SDL_SCANCODE_F3;
        case Key::kF4: return SDL_SCANCODE_F4;
        case Key::kF5: return SDL_SCANCODE_F5;
        case Key::k1: return SDL_SCANCODE_1;
        case Key::k2: return SDL_SCANCODE_2;
        case Key::k3: return SDL_SCANCODE_3;
        case Key::k4: return SDL_SCANCODE_4;
        case Key::k5: return SDL_SCANCODE_5;
        case Key::k6: return SDL_SCANCODE_6;
        case Key::k7: return SDL_SCANCODE_7;
        case Key::k8: return SDL_SCANCODE_8;
        case Key::k9: return SDL_SCANCODE_9;
        case Key::kF12: return SDL_SCANCODE_F12;
    }
    return SDL_SCANCODE_UNKNOWN;
}

SDL_MouseButtonFlags mask_for(MouseButton button) {
    switch (button) {
        case MouseButton::kLeft: return SDL_BUTTON_MASK(SDL_BUTTON_LEFT);
        case MouseButton::kRight: return SDL_BUTTON_MASK(SDL_BUTTON_RIGHT);
        case MouseButton::kMiddle: return SDL_BUTTON_MASK(SDL_BUTTON_MIDDLE);
    }
    return SDL_BUTTON_MASK(SDL_BUTTON_LEFT);
}

// The text events carry UTF-8 strings; the seam's callback takes one codepoint at a time.
void forward_text(Window* self, const char* text) {
    if (self == nullptr || text == nullptr) {
        return;
    }
    const unsigned char* at = reinterpret_cast<const unsigned char*>(text);
    while (*at != 0) {
        uint32_t codepoint = 0;
        int extra = 0;
        if (*at < 0x80) {
            codepoint = *at;
        } else if ((*at & 0xE0) == 0xC0) {
            codepoint = *at & 0x1F;
            extra = 1;
        } else if ((*at & 0xF0) == 0xE0) {
            codepoint = *at & 0x0F;
            extra = 2;
        } else if ((*at & 0xF8) == 0xF0) {
            codepoint = *at & 0x07;
            extra = 3;
        } else {
            ++at;
            continue;
        }
        ++at;
        for (int i = 0; i < extra && (*at & 0xC0) == 0x80; ++i, ++at) {
            codepoint = (codepoint << 6) | (*at & 0x3F);
        }
        self->dispatch_text(codepoint);
    }
}

} // namespace

bool Window::create(uint32_t width, uint32_t height, const char* title, bool borderless) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "vulkan_v1: SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    // `SDL_WINDOW_VULKAN` is what makes this a Vulkan window: no graphics API is created
    // beside it, so the surface is the only thing linking the window to the renderer.
    SDL_Window* window = SDL_CreateWindow(title, static_cast<int>(width),
                                          static_cast<int>(height),
                                          SDL_WINDOW_VULKAN |
                                              (borderless ? SDL_WINDOW_FULLSCREEN
                                                          : (SDL_WINDOW_RESIZABLE |
                                                             SDL_WINDOW_HIGH_PIXEL_DENSITY)));
    if (window == nullptr) {
        std::fprintf(stderr, "vulkan_v1: SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return false;
    }
    native_ = window;
    close_requested_ = false;
    focused_ = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    mouse_inside_ = (SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_FOCUS) != 0;
    // Text input has to be asked for: the chat line and the search field take what it sends.
    if (!SDL_StartTextInput(window)) {
        std::fprintf(stderr, "vulkan_v1: SDL_StartTextInput: %s\n", SDL_GetError());
    }
    return true;
}

void Window::destroy() {
    if (native_ != nullptr) {
        SDL_Window* window = static_cast<SDL_Window*>(native_);
        SDL_StopTextInput(window);
        SDL_DestroyWindow(window);
        native_ = nullptr;
    }
    SDL_Quit();
}

const char* const* Window::instance_extensions(uint32_t& count) const {
    Uint32 n = 0;
    char const* const* names = SDL_Vulkan_GetInstanceExtensions(&n);
    count = static_cast<uint32_t>(n);
    return names;
}

VkResult Window::create_surface(VkInstance instance, VkSurfaceKHR* surface) const {
    if (native_ == nullptr || surface == nullptr) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (!SDL_Vulkan_CreateSurface(static_cast<SDL_Window*>(native_), instance, nullptr, surface)) {
        std::fprintf(stderr, "vulkan_v1: SDL_Vulkan_CreateSurface: %s\n", SDL_GetError());
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return VK_SUCCESS;
}

void Window::poll_events() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                close_requested_ = true;
                break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                if (event.window.data1 > 0 && event.window.data2 > 0) {
                    dispatch_resize(static_cast<uint32_t>(event.window.data1),
                                    static_cast<uint32_t>(event.window.data2));
                }
                break;
            case SDL_EVENT_WINDOW_MOUSE_ENTER:
                dispatch_cursor_enter(true);
                break;
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                dispatch_cursor_enter(false);
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                // Losing the keyboard's attention gives the cursor back, as the GLFW backend
                // does: a captured pointer in a window nobody is looking at is a trap.
                set_cursor_captured(false);
                dispatch_focus(false);
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                dispatch_focus(true);
                break;
            case SDL_EVENT_TEXT_INPUT:
                forward_text(this, event.text.text);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (captured_) {
                    dispatch_relative_motion(static_cast<double>(event.motion.xrel),
                                             static_cast<double>(event.motion.yrel));
                } else {
                    dispatch_cursor(static_cast<double>(event.motion.x),
                                    static_cast<double>(event.motion.y));
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (event.wheel.y != 0.0f) {
                    dispatch_wheel(static_cast<double>(event.wheel.y));
                }
                break;
            default:
                break;
        }
    }
}

bool Window::should_close() const { return native_ != nullptr && close_requested_; }

void Window::request_close() {
    if (native_ != nullptr) {
        close_requested_ = true;
    }
}

void Window::window_size(uint32_t& width, uint32_t& height) const {
    int w = 0;
    int h = 0;
    if (native_ != nullptr) {
        SDL_GetWindowSize(static_cast<SDL_Window*>(native_), &w, &h);
    }
    width = static_cast<uint32_t>(w > 0 ? w : 0);
    height = static_cast<uint32_t>(h > 0 ? h : 0);
}

void Window::set_size(uint32_t width, uint32_t height) {
    if (native_ != nullptr && width > 0 && height > 0) {
        SDL_SetWindowSize(static_cast<SDL_Window*>(native_), static_cast<int>(width),
                          static_cast<int>(height));
    }
}

void Window::framebuffer_size(uint32_t& width, uint32_t& height) const {
    int w = 0;
    int h = 0;
    if (native_ != nullptr) {
        SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(native_), &w, &h);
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

double Window::now() const {
    const Uint64 frequency = SDL_GetPerformanceFrequency();
    if (frequency == 0) {
        return 0.0;
    }
    // The base is the first reading, so `now()` starts at zero whatever the machine's uptime.
    static const Uint64 base = SDL_GetPerformanceCounter();
    return static_cast<double>(SDL_GetPerformanceCounter() - base) /
           static_cast<double>(frequency);
}

bool Window::key_down(Key key) const {
    const auto index = static_cast<size_t>(key);
    if (key != Key::kUnknown && index < virtual_keys_.size() && virtual_keys_[index]) {
        return true;
    }
    if (native_ == nullptr) {
        return false;
    }
    int count = 0;
    const bool* state = SDL_GetKeyboardState(&count);
    const SDL_Scancode scancode = scancode_for(key);
    if (state == nullptr || scancode < 0 || static_cast<int>(scancode) >= count) {
        return false;
    }
    return state[scancode];
}

bool Window::mouse_down(MouseButton button) const {
    const auto index = static_cast<size_t>(button);
    if (index < virtual_mouse_.size() && virtual_mouse_[index]) {
        return true;
    }
    if (native_ == nullptr) {
        return false;
    }
    return (SDL_GetMouseState(nullptr, nullptr) & mask_for(button)) != 0;
}

void Window::set_clipboard(const char* text) {
    // SDL's clipboard is the desktop's, not the window's: no native handle needed.
    if (text != nullptr) {
        (void)SDL_SetClipboardText(text);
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
        float px = 0.0f;
        float py = 0.0f;
        SDL_GetMouseState(&px, &py);
        x = static_cast<double>(px);
        y = static_cast<double>(py);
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

void Window::dispatch_cursor_enter(bool inside) { mouse_inside_ = inside; }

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

void Window::dispatch_relative_motion(double dx, double dy) {
    // Relative mode reports the movement itself, so there is no cursor jump to throw away
    // beyond the first event, which is the one `discard_next_` marks.
    if (!captured_) {
        return;
    }
    if (discard_next_) {
        discard_next_ = false;
        return;
    }
    pending_dx_ += dx;
    pending_dy_ += dy;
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
    SDL_Window* window = static_cast<SDL_Window*>(native_);
    // Relative mode hides the cursor, keeps it in the window and reports the motion; the grab
    // is belt and braces, so a click on another window cannot take the pointer while playing.
    SDL_SetWindowRelativeMouseMode(window, captured);
    SDL_SetWindowMouseGrab(window, captured);
    // The next event is the cursor's jump to the centre, not the player's movement.
    discard_next_ = captured;
    last_x_ = 0.0;
    last_y_ = 0.0;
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
