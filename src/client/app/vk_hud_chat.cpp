// The HUD's chat box: the log and the input line, and the demo a shot opens the box with.
// The line logic is ui/chat_line.hpp and the text in and out is vk_chat.cpp; what is here
// is where the lines land and which colour each one is drawn in.

#include "src/client/app/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"

#include <algorithm>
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

// `chat_internal.hpp`: the margin, the input box's height and the two font sizes, in pixels.
constexpr float kMargin = 8.0f;
constexpr float kInputHeight = 40.0f;
constexpr float kLogFontPx = 20.0f;
constexpr float kInputFontPx = 22.0f;

// A line broken at its spaces to fit `width` font-atlas pixels. A word wider than that keeps a
// row of its own.
std::vector<std::string> wrap_words(const FontAtlas& font, const std::string& text, float width) {
    std::vector<std::string> rows;
    std::string row;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find(' ', at);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(at, end - at);
        std::string joined = row;
        if (!joined.empty()) joined += ' ';
        joined += word;
        if (!row.empty() && static_cast<float>(text_width(font, joined.c_str())) > width) {
            rows.push_back(row);
            row = word;
        } else {
            row = joined;
        }
        at = end + 1;
    }
    rows.push_back(row);
    return rows;
}

} // namespace

void HudChatPanel::chat_demo() {
    hud_->chat_.open();
    hud_->chat_.say("Grass and stone are in the bar; the pack has one stack.",
              ChatMessage::Kind::kSystem);
    hud_->chat_.say("Gave 8 oak_planks", ChatMessage::Kind::kSuccess);
    hud_->chat_.say("No such block: cobblesotne", ChatMessage::Kind::kError);
    const char* typed = "/give stone 16";
    for (const char* c = typed; *c != '\0'; ++c) {
        hud_->chat_.on_char(static_cast<uint32_t>(*c));
    }
}

void HudChatPanel::chat_pointer(float px, float py, bool left_down) {
    // The press edge is this class's now: `chat_links_.left_down` remembers the button.
    const bool press = left_down && !chat_links_.left_down;
    chat_links_.left_down = left_down;
    if (!press) {
        return;
    }
    const auto inside = [](const hud_detail::HudChatLinkRect& link, float x, float y) {
        return x >= link.x && x < link.x + link.w && y >= link.y && y < link.y + link.h;
    };
    // `chat_draw.cpp::_gui_input`: the copy list is tried first, then the spots, each in
    // the order the draw recorded them (newest at the bottom first).
    for (const hud_detail::HudChatLinkRect& link : chat_links_.rects) {
        if (!link.link.copy.empty() && inside(link, px, py)) {
            hud_->chat_.click_copy(link.link.copy);
            return;
        }
    }
    for (const hud_detail::HudChatLinkRect& link : chat_links_.rects) {
        if (link.link.has_spot && inside(link, px, py)) {
            hud_->chat_.click_spot(link.link.spot_x, link.link.spot_y, link.link.spot_z);
            return;
        }
    }
}

void HudChatPanel::draw_chat(VkExtent2D extent) {
    // A held Tab or Up cycles the completions while the box is open; the tick needs the frame
    // clock, which the input pass stores, and runs before any early return so a held key is
    // still measured on a frame that draws nothing.
    hud_->chat_.tick(hud_->now_);
    chat_links_.rects.clear();
    // The menu covers the bottom of the frame with its own footer line, and the log is
    // the one thing that would be read through it.
    if (hud_->menu_.is_open()) {
        return;
    }
    const std::vector<ChatMessage>& lines = hud_->chat_.messages();
    const bool open = hud_->chat_.is_open();
    if (lines.empty() && !open) {
        return;
    }
    // Chat ignores the GUI scale (`Chat::chat_scale`): its numbers are pixels. The
    // box is the lower-left third of the screen (`Main.tscn`), and the log stays up.
    const float node_w = std::floor(static_cast<float>(extent.width) / 3.0f);
    const float node_top = std::floor(static_cast<float>(extent.height) * (2.0f / 3.0f));
    const float bottom_y = static_cast<float>(extent.height) - kInputHeight - kMargin - 10.0f;
    const float log_scale = kLogFontPx / hud_detail::kFontEmPixels;
    const float line_height = static_cast<float>(hud_->ui_.font().line_height) * log_scale;
    const float ascent = static_cast<float>(hud_->ui_.font().ascent) * log_scale;
    const float wrap_width = std::max(node_w - 2.0f * kMargin, 1.0f);

    if (open) {
        const float box_x = kMargin;
        const float box_y = static_cast<float>(extent.height) - kMargin - kInputHeight;
        const float box_w = wrap_width;
        // A dark field with a 4-pixel rounded corner, drawn as rows so no pixel is covered
        // twice.
        static constexpr float kInset[4] = {3.0f, 1.0f, 1.0f, 0.0f};
        for (int32_t row = 0; row < 4; ++row) {
            const float inset = kInset[row];
            const float at = static_cast<float>(row);
            hud_->ui_.add_rect(box_x + inset, box_y + at, box_w - 2.0f * inset, 1.0f,
                         hud_detail::kChatBoxColour);
            hud_->ui_.add_rect(box_x + inset, box_y + kInputHeight - 1.0f - at, box_w - 2.0f * inset,
                         1.0f, hud_detail::kChatBoxColour);
        }
        hud_->ui_.add_rect(box_x, box_y + 4.0f, box_w, kInputHeight - 8.0f, hud_detail::kChatBoxColour);

        const float input_scale = kInputFontPx / hud_detail::kFontEmPixels;
        const float text_h = static_cast<float>(hud_->ui_.font().line_height) * input_scale;
        const float text_x = box_x + 12.0f;
        const float text_y = std::floor(box_y + (kInputHeight - text_h) * 0.5f);
        const std::string& line = hud_->chat_.input();
        const float width =
            static_cast<float>(text_width(hud_->ui_.font(), line.c_str())) * input_scale;
        // The selection is always the line's tail, so its highlight runs from the
        // prefix's width to the caret. Drawn before the text so the glyphs stay on top.
        const std::size_t sel = hud_->chat_.selection_begin();
        if (sel != std::string::npos && sel < line.size()) {
            const float before = static_cast<float>(
                text_width(hud_->ui_.font(), line.substr(0, sel).c_str())) * input_scale;
            hud_->ui_.add_rect(text_x + before, text_y, width - before, text_h,
                         hud_detail::kChatSelectionColour);
        }
        hud_->ui_.add_text(text_x, text_y, line, UiColour{255, 255, 255, 255}, input_scale);
        // The ghost sits right after the caret at the input's own size, measured by the same
        // font, in the 30%-white pulse (`chat.cpp`: `_process`'s `pulse_alpha`).
        // It is only a ghost until Tab: the caret stays where the typed word ends.
        if (!hud_->chat_.ghost().empty()) {
            const float alpha = static_cast<float>(
                (0.25 + 0.15 * std::sin(hud_->now_ * 3.0)) * 255.0);
            hud_->ui_.add_text(text_x + width, text_y, hud_->chat_.ghost(),
                         UiColour{255, 255, 255, static_cast<uint8_t>(alpha)}, input_scale);
        }
        // The caret blinks on the clock rather than on a frame count, half a second each way.
        if (std::fmod(hud_->now_, 1.0) < 0.5) {
            hud_->ui_.add_rect(text_x + width, text_y, 1.0f, text_h, UiColour{255, 255, 255, 255});
        }
    }

    // Newest at the bottom, each message wrapped at its words, up to the box's top. A line
    // carrying a link records its block's rect as it is drawn, the click_spots_ and
    // copy_spots_ combined in one list (`chat_draw.cpp::_draw`).
    float baseline = bottom_y;
    for (std::size_t i = lines.size(); i > 0 && baseline >= node_top; --i) {
        const ChatMessage& message = lines[i - 1];
        const std::vector<std::string> rows =
            wrap_words(hud_->ui_.font(), message.text, wrap_width / log_scale);
        // The first row drawn sits lowest on screen; the block's top is the last row's.
        const float message_baseline = baseline;
        for (std::size_t row = rows.size(); row > 0 && baseline >= node_top; --row) {
            const float y = baseline - ascent;
            hud_->ui_.add_text(kMargin + 1.0f, y + 1.0f, rows[row - 1], hud_detail::kDropShadowColour,
                         log_scale);
            hud_->ui_.add_text(kMargin, y, rows[row - 1], chat_colour(message.kind), log_scale);
            baseline -= line_height;
        }
        const float drawn_h = message_baseline - baseline;
        if ((!message.link.copy.empty() || message.link.has_spot) && drawn_h > 0.0f) {
            hud_detail::HudChatLinkRect link;
            link.x = kMargin;
            link.y = baseline + (line_height - ascent);
            link.w = wrap_width;
            link.h = drawn_h;
            link.link = message.link;
            chat_links_.rects.push_back(link);
        }
    }
}

} // namespace detail
} // namespace vk1
