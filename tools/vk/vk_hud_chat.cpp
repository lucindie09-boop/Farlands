// The HUD's chat box: the log and the input line, and the demo a shot opens the box with.
// The line logic is ui/chat_line.hpp and the text in and out is vk_chat.cpp; what is here
// is where the lines land and which colour each one is drawn in.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include <GLFW/glfw3.h>

#include <cmath>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

UiColour chat_colour(ChatMessage::Kind kind) {
    switch (kind) {
        case ChatMessage::Kind::kPlayer: return hud_detail::kChatPlayerColour;
        case ChatMessage::Kind::kError: return hud_detail::kChatErrorColour;
        case ChatMessage::Kind::kSuccess: return hud_detail::kChatSuccessColour;
        case ChatMessage::Kind::kSystem: break;
    }
    return hud_detail::kChatSystemColour;
}

} // namespace

void Hud::chat_demo() {
    chat_.open();
    chat_.say("Grass and stone are in the bar; the pack has one stack.",
              ChatMessage::Kind::kSystem);
    chat_.say("Gave 8 oak_planks", ChatMessage::Kind::kSuccess);
    chat_.say("No such block: cobblesotne", ChatMessage::Kind::kError);
    const char* typed = "/give stone 16";
    for (const char* c = typed; *c != '\0'; ++c) {
        chat_.on_char(static_cast<uint32_t>(*c));
    }
}

void Hud::draw_chat(VkExtent2D extent) {
    // The menu covers the bottom of the frame with its own footer line, and the log is
    // the one thing that would be read through it.
    if (menu_.is_open()) {
        return;
    }
    const std::vector<ChatMessage>& lines = chat_.messages();
    if (lines.empty()) {
        return;
    }
    // A closed log stays up for a few seconds after its last line, then goes: the same
    // behaviour as the node's fading log, on GLFW's clock.
    constexpr double kLogHoldSeconds = 8.0;
    const bool open = chat_.is_open();
    if (!open && glfwGetTime() - chat_.last_say_time() > kLogHoldSeconds) {
        return;
    }

    const float text_scale = scale_ * 0.5f;
    const float line_height = 11.0f * scale_;
    const float input_height = 14.0f * scale_;
    const float left = 6.0f * scale_;
    // Above the hotbar, not over it: the bar is where the player reads the slot they picked
    // while they type, and the game puts the input line on top of nothing.
    const float bottom = static_cast<float>(extent.height) - 34.0f * scale_;
    // The input line sits at the bottom while the box is open, and the log above it.
    float log_bottom = bottom;
    if (open) {
        const float box_top = bottom - input_height;
        ui_.add_rect(left, box_top, static_cast<float>(extent.width) - 2.0f * left,
                     input_height, hud_detail::kChatBoxColour);
        const float text_y = box_top + 4.0f * scale_;
        const float width = static_cast<float>(text_width(ui_.font(), chat_.input().c_str())) *
                            text_scale;
        ui_.add_text(left + 4.0f * scale_, text_y, chat_.input(), hud_detail::kChatInputColour,
                     text_scale);
        // The caret blinks on the clock rather than on a frame count, so its rate does not
        // follow the frame rate.
        if (std::fmod(glfwGetTime(), 1.0) < 0.5) {
            ui_.add_rect(left + 4.0f * scale_ + width + scale_ * 0.5f, text_y - scale_ * 0.5f,
                         scale_ * 0.6f, 9.0f * scale_, hud_detail::kChatInputColour);
        }
        log_bottom = box_top - line_height * 0.5f;
    }

    // Bottom-up, newest last, so the newest line is the one nearest the input box.
    const std::size_t visible = open ? 10u : 6u;
    std::size_t first = lines.size() > visible ? lines.size() - visible : 0;
    for (std::size_t i = first; i < lines.size(); ++i) {
        const float y = log_bottom - static_cast<float>(lines.size() - i) * line_height;
        // A shadow under every line: the log sits on grass, stone and sky, and the node's
        // own chat draws its text the same way.
        ui_.add_text(left + 2.0f * scale_ + text_scale, y + text_scale, lines[i].text,
                     hud_detail::kShadowColour, text_scale);
        ui_.add_text(left + 2.0f * scale_, y, lines[i].text, chat_colour(lines[i].kind),
                     text_scale);
    }
}

} // namespace detail
} // namespace vk1
