#ifndef FARLANDS_VK_WINDOW_HPP
#define FARLANDS_VK_WINDOW_HPP

// -----------------------------------------------------------------------------
// The window and the input, as V1 needs them. One opaque handle, one poll, one
// question per thing the frame loop asks. Nothing above this header names the
// library that owns the window: one backend file implements this header and is
// the only file in tools/vk that includes that library's header, and a second
// backend would be a second file of the same shape.
//
// This is not vk_platform.hpp: that one answers `user://` and `res://` and has
// nothing to do with the window.
//
// The keys are V1's own list, not the library's -- only what the client reads
// today (walk, jump, sneak, look, the hotbar digits, inventory, chat, the menu).
// The backend's mapping has no default branch on purpose, so a key added here
// does not compile until the backend answers it.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {

enum class Key : int32_t {
    kUnknown = 0,
    kSpace,
    kEscape,
    kEnter,
    kKeypadEnter,
    kTab,
    kBackspace,
    kSlash,
    kLeftBracket,
    kRightBracket,
    kUp,
    kDown,
    kLeft,
    kRight,
    kLeftShift,
    kLeftControl,
    kA,
    kD,
    kE,
    kF,
    kS,
    kT,
    kW,
    // Contiguous on purpose: the hotbar reads `Key::k1 + slot`, and `key_digit`
    // is the one place that arithmetic is written.
    k1,
    k2,
    k3,
    k4,
    k5,
    k6,
    k7,
    k8,
    k9,
};

// The key for hotbar slot `index` (0..8), or kUnknown outside that range.
[[nodiscard]] constexpr Key key_digit(int32_t index) {
    if (index < 0 || index > 8) {
        return Key::kUnknown;
    }
    return static_cast<Key>(static_cast<int32_t>(Key::k1) + index);
}

enum class MouseButton : int32_t { kLeft = 0, kRight = 1 };

// A resize callback is told the new framebuffer size. The text callback gets one
// Unicode codepoint at a time, which is what the chat line takes.
using ResizeCallback = void (*)(void* user, uint32_t width, uint32_t height);
using TextCallback = void (*)(void* user, uint32_t codepoint);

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
    bool create(uint32_t width, uint32_t height, const char* title);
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

    void set_resize_callback(ResizeCallback fn, void* user);
    void set_text_callback(TextCallback fn, void* user);

    // Seconds since the platform started, monotonic.
    [[nodiscard]] double now() const;

    [[nodiscard]] bool key_down(Key key) const;
    [[nodiscard]] bool mouse_down(MouseButton button) const;
    void cursor_pos(double& x, double& y) const;

    // The backend's own entry points: its callbacks land here, and nothing else
    // in tools/vk calls them.
    void dispatch_resize(uint32_t width, uint32_t height);
    void dispatch_text(uint32_t codepoint);

private:
    // The backend's window object. Void here so that no library's type appears
    // in this header.
    void* native_ = nullptr;
    ResizeCallback resize_fn_ = nullptr;
    void* resize_user_ = nullptr;
    TextCallback text_fn_ = nullptr;
    void* text_user_ = nullptr;
};

} // namespace vk1

#endif // FARLANDS_VK_WINDOW_HPP
