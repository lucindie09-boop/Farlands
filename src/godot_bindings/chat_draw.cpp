// The chat's log: one line per message, newest at the bottom, with the spans a click can
// aim at recorded as they are drawn. The script's own numbers are kept — 20-unit text,
// 8-unit margins, the input box's height taken off the bottom.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/variant/rect2.hpp>

#include <algorithm>

using namespace godot;
namespace detail = chat_detail;

void Chat::add_message(const String& text, const Color& color, const Vector3& spot,
                       const String& copy) {
    Dictionary entry;
    entry["text"] = text;
    entry["color"] = color;
    entry["spot"] = spot;
    entry["copy"] = copy;
    messages_.push_back(entry);
    while (messages_.size() > detail::kMaxMessages) {
        messages_.remove_at(0);
    }
    scroll_offset_ = 0.0;
    queue_redraw();
}

// A line with a place in it is a link: clicking it teleports there and closes the chat, so
// the click ends in gameplay rather than in the text box. Only the open chat takes the
// mouse, which is also the only time a line can be aimed at.
void Chat::_gui_input(const Ref<InputEvent>& event) {
    if (!is_open_) {
        return;
    }
    const InputEventMouseButton* click = Object::cast_to<InputEventMouseButton>(event.ptr());
    if (click == nullptr || !click->is_pressed() ||
        click->get_button_index() != MOUSE_BUTTON_LEFT) {
        return;
    }
    for (int i = 0; i < copy_spots_.size(); ++i) {
        const Dictionary entry = copy_spots_[i];
        const Rect2 rect = static_cast<Rect2>(entry["rect"]);
        if (rect.has_point(click->get_position())) {
            accept_event();
            copy_line(static_cast<String>(entry["text"]));
            return;
        }
    }
    for (int i = 0; i < click_spots_.size(); ++i) {
        const Dictionary entry = click_spots_[i];
        const Rect2 rect = static_cast<Rect2>(entry["rect"]);
        if (rect.has_point(click->get_position())) {
            accept_event();
            if (player_controller_ != nullptr) {
                player_controller_->call("teleport_to", entry["spot"]);
            }
            close_chat();
            return;
        }
    }
}

void Chat::copy_line(const String& text) {
    DisplayServer::get_singleton()->clipboard_set(text);
    add_message(String("Copied: ") + text, detail::color_success(), detail::no_spot(), String());
}

double Chat::chat_scale() const {
    // Chat is not affected by the global GUI scale.
    return 1.0;
}

double Chat::chat_total_height() const {
    const double wrap_width = std::max(get_size().x - (detail::kHMargin * chat_scale()) * 2.0, 1.0);
    const int32_t font_size = static_cast<int32_t>(detail::kLogFontSize * chat_scale());
    double total = 0.0;
    for (int i = 0; i < messages_.size(); ++i) {
        const Dictionary message = messages_[i];
        total += font_
                     ->get_multiline_string_size(static_cast<String>(message["text"]),
                                                 HORIZONTAL_ALIGNMENT_LEFT, wrap_width, font_size)
                     .y;
    }
    return total;
}

double Chat::chat_max_scroll() const {
    const double view_height = get_size().y - (detail::kInputHeight * chat_scale()) -
                               (detail::kHMargin * chat_scale()) - 10.0;
    return std::max(chat_total_height() - view_height, 0.0);
}

void Chat::scroll_chat(int32_t direction) {
    // +1 is wheel up (older history), -1 wheel down.
    const double line_height =
        font_->get_height(static_cast<int32_t>(detail::kLogFontSize * chat_scale()));
    scroll_offset_ = std::clamp(scroll_offset_ + static_cast<double>(direction) * line_height,
                                0.0, chat_max_scroll());
    queue_redraw();
}

void Chat::_draw() {
    if (messages_.is_empty()) {
        return;
    }
    click_spots_.clear();
    copy_spots_.clear();
    const double scale = chat_scale();
    const int32_t font_size = static_cast<int32_t>(detail::kLogFontSize * scale);
    const double wrap_width = std::max(get_size().x - (detail::kHMargin * scale) * 2.0, 1.0);
    const double line_height = font_->get_height(font_size);
    const double bottom_y =
        get_size().y - (detail::kInputHeight * scale) - (detail::kHMargin * scale) - 10.0;

    std::vector<double> heights(static_cast<size_t>(messages_.size()), 0.0);
    double total_height = 0.0;
    for (int i = 0; i < messages_.size(); ++i) {
        const Dictionary message = messages_[i];
        const double height =
            font_
                ->get_multiline_string_size(static_cast<String>(message["text"]),
                                            HORIZONTAL_ALIGNMENT_LEFT, wrap_width, font_size)
                .y;
        heights[static_cast<size_t>(i)] = height;
        total_height += height;
    }
    // Scrolling shifts the whole stack down to reveal older messages above.
    scroll_offset_ = std::clamp(scroll_offset_, 0.0, std::max(total_height - bottom_y, 0.0));
    double cursor = bottom_y + scroll_offset_;
    for (int i = messages_.size() - 1; i >= 0; --i) {
        const double height = heights[static_cast<size_t>(i)];
        const Dictionary message = messages_[i];
        const double first_baseline = cursor - height + line_height;
        // Cull messages outside the visible chat area.
        const double block_top = first_baseline - font_->get_ascent(font_size);
        const double block_bottom = cursor + font_->get_descent(font_size);
        if (block_top <= bottom_y && block_bottom >= 0.0) {
            const String text = static_cast<String>(message["text"]);
            draw_multiline_string(font_, Vector2((detail::kHMargin * scale) + 1, first_baseline + 1),
                                  text, HORIZONTAL_ALIGNMENT_LEFT, wrap_width, font_size, -1,
                                  detail::color_shadow());
            draw_multiline_string(font_, Vector2(detail::kHMargin * scale, first_baseline), text,
                                  HORIZONTAL_ALIGNMENT_LEFT, wrap_width, font_size, -1,
                                  static_cast<Color>(message["color"]));
            const Vector3 spot = static_cast<Vector3>(message["spot"]);
            const String copy = static_cast<String>(message.get("copy", String()));
            if (spot != detail::no_spot()) {
                Dictionary entry;
                entry["rect"] =
                    Rect2(detail::kHMargin * scale, block_top, wrap_width, block_bottom - block_top);
                entry["spot"] = spot;
                click_spots_.push_back(entry);
            } else if (!copy.is_empty()) {
                Dictionary entry;
                entry["rect"] =
                    Rect2(detail::kHMargin * scale, block_top, wrap_width, block_bottom - block_top);
                entry["text"] = copy;
                copy_spots_.push_back(entry);
            }
        }
        cursor -= height;
    }
}

// Thousands separators: the generation counts run to eight digits, and an unformatted run
// of digits is how a wrong one goes unnoticed.
String Chat::fmt_count(int64_t n) const {
    const bool negative = n < 0;
    const String digits = String::num_int64(negative ? -n : n);
    String out;
    int32_t placed = 0;
    for (int32_t i = digits.length() - 1; i >= 0; --i) {
        out = digits.substr(i, 1) + out;
        ++placed;
        if (placed % 3 == 0 && i > 0) {
            out = String(",") + out;
        }
    }
    return negative ? String("-") + out : out;
}

// A share of a few million: one decimal is enough for the big ones, and the small ones
// keep a second so 0.3% and 0.03% do not both print as "0.0%".
String Chat::pct(int64_t part, int64_t whole) const {
    if (whole <= 0) {
        return String("0%");
    }
    const double ratio = 100.0 * static_cast<double>(part) / static_cast<double>(whole);
    if (ratio >= 1.0) {
        return String::num(ratio, 1) + String("%");
    }
    return String::num(ratio, 2) + String("%");
}

// A speed multiplier: 2x, 0.5x, 12000x.
String Chat::fmt_speed(double value) const {
    return String::num(value, 3).trim_suffix(String(".0"));
}

// The minutes into a day for a clock time (the same HH:MM the F3 screen prints), or -1 when
// the text is not one. 1,440 to a day because a day is 24 hours however long it takes.
int32_t Chat::clock_minutes(const String& text) const {
    const PackedStringArray bits = text.split(":");
    if (bits.size() != 2 || !bits[0].is_valid_int() || !bits[1].is_valid_int()) {
        return -1;
    }
    const int32_t hours = bits[0].to_int();
    const int32_t minutes = bits[1].to_int();
    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59) {
        return -1;
    }
    return hours * 60 + minutes;
}
