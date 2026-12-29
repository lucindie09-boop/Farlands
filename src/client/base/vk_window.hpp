#ifndef FARLANDS_VK_WINDOW_HPP
#define FARLANDS_VK_WINDOW_HPP

// -----------------------------------------------------------------------------
// The window and the input, as V1 needs them. One opaque handle, one poll, one
// question per thing the frame loop asks. Nothing above this header names the
// library that owns the window: one backend file implements this header and is
// the only file in src/client that includes that library's header, and a second
// backend would be a second file of the same shape.
//
// This is not vk_platform.hpp: that one answers `user://` and `res://` and has
// nothing to do with the window.
//
// The keys are V1's own list, not the library's, and they live in vk_keys.hpp with their
// names and their text form -- that header is readable without Vulkan, which is what lets the
// action map and its tests speak the same words. The backend's mapping has no default branch
// on purpose, so a key added there does not compile until the backend answers it.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

#include "src/client/base/vk_keys.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vk1 {

// A resize callback is told the new framebuffer size. The text callback gets one
// Unicode codepoint at a time, which is what the chat line takes. The focus callback is
// told when the window gains or loses the keyboard's attention; losing it releases a
// captured cursor, because a hidden cursor in a window nobody is typing into is a trap.
using ResizeCallback = void (*)(void* user, uint32_t width, uint32_t height);
using TextCallback = void (*)(void* user, uint32_t codepoint);
using FocusCallback = void (*)(void* user, bool focused);

// One window, created once. A Vulkan window has no graphics API of its own: the
// surface is the only thing that links it to the renderer.
class Window {
public:
    Window() = default;
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Starts the platform and creates the window. False means nothing was left
    // half-made and `destroy()` is still safe: the backend tears down what it
    // started before returning.
    bool create(uint32_t width, uint32_t height, const char* title,
                bool borderless = false);
    void destroy();
    [[nodiscard]] bool valid() const { return native_ != nullptr; }

    // The Vulkan instance extensions this window's surface needs. The driver
    // asks before it builds the instance.
    [[nodiscard]] const char* const* instance_extensions(uint32_t& count) const;
    [[nodiscard]] VkResult create_surface(VkInstance instance, VkSurfaceKHR* surface) const;

    void poll_events();
    [[nodiscard]] bool should_close() const;
    void request_close();

    // Window size in screen coordinates (where the cursor is measured) and
    // framebuffer size in pixels (what the swapchain is). They differ on a
    // display with a scale factor.
    void window_size(uint32_t& width, uint32_t& height) const;
    void framebuffer_size(uint32_t& width, uint32_t& height) const;
    // Asks the platform for a new window size. The framebuffer follows it, and the next
    // `begin_frame` rebuilds the swapchain and the scene pass for the new extent.
    void set_size(uint32_t width, uint32_t height);

    void set_resize_callback(ResizeCallback fn, void* user);
    void set_text_callback(TextCallback fn, void* user);

    // Seconds since the platform started, monotonic.
    [[nodiscard]] double now() const;

    [[nodiscard]] bool key_down(Key key) const;
    [[nodiscard]] bool mouse_down(MouseButton button) const;
    // Whether ANY key or mouse button went down since the last call, edges only. The
    // curtain's skip is the "any press" rule, which no single binding answers.
    [[nodiscard]] bool any_press_edge();
    // Synthetic input for scripts (`vk_input_script.cpp`): held keys/buttons and a
    // pointer position the frame loop reads through the same methods as the device's.
    // The backends OR these with their own state, so a script reaches every reader.
    void set_virtual_key(Key key, bool down) {
        const auto index = static_cast<size_t>(key);
        if (key != Key::kUnknown && index < virtual_keys_.size()) {
            virtual_keys_[index] = down;
        }
    }
    void set_virtual_mouse(MouseButton button, bool down) {
        const auto index = static_cast<size_t>(button);
        if (index < virtual_mouse_.size()) {
            virtual_mouse_[index] = down;
        }
    }
    void set_virtual_cursor(double x, double y) {
        virtual_cursor_ = true;
        virtual_x_ = x;
        virtual_y_ = y;
    }
    // The system clipboard, for the chat's click-to-copy lines (`chat_draw.cpp::copy_line`)
    // and its Ctrl+C/V/X editing. `get_clipboard` answers the text or an empty string when
    // the clipboard holds nothing readable as text.
    void set_clipboard(const char* text);
    [[nodiscard]] std::string get_clipboard() const;
    void cursor_pos(double& x, double& y) const;
    // The wheel's movement since the last call, in notches, positive away from the user,
    // and clears it. One notch is one line of a list: a widget layer that had to guess a
    // pixel rate from a notch would scroll differently on every mouse.
    [[nodiscard]] double take_wheel();

    // Mouse look. A captured cursor is hidden, is not clamped to the window's edge, and
    // reports its motion as it arrives (raw motion where the backend offers it). The first
    // movement after a capture is thrown away: the cursor jumps to where the screen's own
    // position says it is, and that jump is not the player's hand.
    void set_cursor_captured(bool captured);
    [[nodiscard]] bool cursor_captured() const { return captured_; }
    // The movement accumulated since the last call, in pixels, and clears it. A rightward
    // move is a positive `dx`, a downward one a positive `dy` -- the screen's axes.
    struct LookDelta {
        double dx = 0.0;
        double dy = 0.0;
    };
    [[nodiscard]] LookDelta take_look_delta();

    void set_focus_callback(FocusCallback fn, void* user);
    // Whether the window has the keyboard's attention. A lost cursor is released on the way
    // out, and this is what keeps the frame loop from capturing it again while the window is
    // still in the background.
    [[nodiscard]] bool focused() const { return focused_; }
    // Whether the pointer is over the window. A backend keeps reporting the last position it
    // saw after the pointer leaves, so a hover read from `cursor_pos` alone would stay lit.
    [[nodiscard]] bool mouse_inside() const { return mouse_inside_ || virtual_cursor_; }

    // The backend's own entry points: its callbacks land here, and nothing else
    // in src/client calls them.
    void dispatch_resize(uint32_t width, uint32_t height);
    void dispatch_text(uint32_t codepoint);
    void dispatch_focus(bool focused);
    void dispatch_cursor(double x, double y);
    // A backend whose captured mode reports relative motion (SDL3's relative mode) hands
    // the movement here; the GLFW backend gets it from the cursor positions instead.
    void dispatch_relative_motion(double dx, double dy);
    void dispatch_cursor_enter(bool inside);
    void dispatch_wheel(double notches);

private:
    // The backend's window object. Void here so that no library's type appears
    // in this header.
    void* native_ = nullptr;
    ResizeCallback resize_fn_ = nullptr;
    void* resize_user_ = nullptr;
    TextCallback text_fn_ = nullptr;
    void* text_user_ = nullptr;
    FocusCallback focus_fn_ = nullptr;
    void* focus_user_ = nullptr;

    // The capture state and the movement it has collected. `discard_next_` is set by a
    // capture and cleared by the first movement after it, which is the jump.
    bool captured_ = false;
    bool focused_ = true;
    bool mouse_inside_ = true;
    bool discard_next_ = false;
    double last_x_ = 0.0;
    double last_y_ = 0.0;
    double pending_dx_ = 0.0;
    double pending_dy_ = 0.0;
    std::array<bool, static_cast<size_t>(Key::kKeyCount)> virtual_keys_{};
    std::array<bool, 3> virtual_mouse_{};
    // `any_press_edge`'s memory of the last frame's held set.
    std::array<bool, static_cast<size_t>(Key::kKeyCount)> press_keys_{};
    std::array<bool, 3> press_mouse_{};
    bool virtual_cursor_ = false;
    double virtual_x_ = 0.0;
    double virtual_y_ = 0.0;
    // The wheel's notches since the frame last asked.
    double wheel_pending_ = 0.0;
    // A close request the backend's event loop set: SDL has no close flag to query.
    // Only the SDL backend reads it; GLFW asks glfwWindowShouldClose instead.
    [[maybe_unused]] bool close_requested_ = false;
};

inline bool Window::any_press_edge() {
    bool pressed = false;
    for (int32_t i = 1; i < static_cast<int32_t>(Key::kKeyCount); ++i) {
        const auto key = static_cast<Key>(i);
        const bool down = key_down(key);
        const auto index = static_cast<size_t>(key);
        if (down && !press_keys_[index]) pressed = true;
        press_keys_[index] = down;
    }
    for (int32_t i = 0; i < 3; ++i) {
        const auto button = static_cast<MouseButton>(i);
        const bool down = mouse_down(button);
        if (down && !press_mouse_[static_cast<size_t>(button)]) pressed = true;
        press_mouse_[static_cast<size_t>(button)] = down;
    }
    return pressed;
}

} // namespace vk1

#endif // FARLANDS_VK_WINDOW_HPP
