#ifndef FARLANDS_UI_WIDGETS_HPP
#define FARLANDS_UI_WIDGETS_HPP

// -----------------------------------------------------------------------------
// One widget layer for every V1 screen that takes a pointer.
//
// Engine-free by construction: the input is one plain struct per frame, and nothing
// here knows what a window, a GLFW callback or a touchscreen is. A test fills the
// struct, a script fills it (`--ui-demo`), and the frame loop fills it from the window
// -- all three drive the same code, which is the point: the launcher, the world select
// and the creation tools should not each invent hover, drag and wheel again.
//
// The widgets are STATE plus HIT TESTING. They draw nothing; `src/client/ui/vk_widgets.*`
// paints them through V1's UI renderer so they look like the settings screens.
//
//   Button      a rect, and a click that starts and ends inside it
//   Toggle      a Button that flips a flag
//   Slider      min/max/step, a drag along the track and the wheel/nudge keys
//   TextField   a caret, insert, backspace and a maximum length (no selection yet)
//   ScrollList  a wheel-scrolled window over a list of equal-height rows
//
// The layout rule beside them is rows and columns of fixed or flexible sizes with gaps,
// in UI pixels -- the pixels `UiRenderer` already draws in.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace farlands {
namespace ui {

// A rectangle in UI pixels, y down from the top left, the units `vk_ui` draws in.
struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    [[nodiscard]] float right() const { return x + w; }
    [[nodiscard]] float bottom() const { return y + h; }
};

// One frame of input, from whatever produced it. `pressed`/`released` are EDGES: the
// caller computes them from the previous frame's `down`, so a widget never has to keep
// a second copy of the button state (and never sees a held button as a new click).
struct Input {
    float x = 0.0f;          // pointer, UI pixels
    float y = 0.0f;
    bool down = false;       // the button is held this frame
    bool pressed = false;    // it went down on this frame
    bool released = false;   // it came up on this frame
    float wheel = 0.0f;      // notches this frame, positive is up / away from the user
    bool focus_next = false; // keyboard: move focus to the next widget
    bool activate = false;   // keyboard: Enter
    bool nudge_left = false;
    bool nudge_right = false;

    [[nodiscard]] bool pointer_inside(const Rect& rect) const { return rect.contains(x, y); }
};

// ---- Button ----------------------------------------------------------------

// A press that starts inside and ends inside is a click. Dragging off cancels it, which
// is what every desktop toolkit does and what stops a mis-drag from pressing Quit.
struct Button {
    Rect rect{};
    bool hovered = false;
    bool armed = false;   // pressed inside, not yet released
    bool held = false;    // the pointer is inside while the button is down
    int32_t clicks = 0;   // how many clicks have completed, for a probe to print

    // True on the frame the click completes.
    bool update(const Input& input) {
        hovered = input.pointer_inside(rect);
        held = hovered && input.down;
        if (input.pressed && hovered) armed = true;
        bool clicked = false;
        if (input.released) {
            if (armed && hovered) {
                clicked = true;
                ++clicks;
            }
            armed = false;
        }
        // A release that never arrives (focus loss) must not leave a button armed.
        if (!input.down && !input.released) armed = false;
        return clicked;
    }

    // The keyboard's way in: Enter while this widget has focus.
    bool activate_pressed(bool focused, const Input& input) {
        if (!focused || !input.activate) return false;
        ++clicks;
        return true;
    }

    void reset() {
        hovered = false;
        armed = false;
        held = false;
        clicks = 0;
    }
};

// ---- Toggle ----------------------------------------------------------------

// A row with a switch on the right: click anywhere on the row to flip it.
struct Toggle {
    Rect rect{};
    bool on = false;
    Button hit{};

    // True on the frame it flips.
    bool update(const Input& input) {
        hit.rect = rect;
        if (hit.update(input)) {
            on = !on;
            return true;
        }
        return false;
    }

    bool activate_pressed(bool focused, const Input& input) {
        if (!focused || !input.activate) return false;
        on = !on;
        return true;
    }

    [[nodiscard]] bool hovered() const { return hit.hovered; }
};

// ---- Slider ----------------------------------------------------------------

// A track with a handle. The drag continues while the pointer is down, wherever it goes
// (that is what makes a slider usable), the wheel moves one step, and the nudge keys do
// the same from the keyboard. The value is snapped to `step` above `min` and clamped.
struct Slider {
    Rect rect{};
    double min = 0.0;
    double max = 1.0;
    double step = 0.0;   // 0 is continuous
    double value = 0.0;
    bool dragging = false;
    bool hovered = false;

    // The handle's own width, in pixels: the track is inset by half of it at each end so
    // the handle's centre can reach both ends of the value range.
    static constexpr float kHandleW = 8.0f;

    [[nodiscard]] double fraction() const {
        if (max <= min) return 0.0;
        return std::clamp((value - min) / (max - min), 0.0, 1.0);
    }

    [[nodiscard]] double snapped(double raw) const {
        double out = std::clamp(raw, min, max);
        if (step > 0.0) {
            out = min + std::round((out - min) / step) * step;
            out = std::clamp(out, min, max);
        }
        return out;
    }

    // True on the frame the value changes.
    bool update(const Input& input) {
        hovered = input.pointer_inside(rect) || (dragging && input.down);
        if (input.pressed && input.pointer_inside(rect)) dragging = true;
        if (!input.down) dragging = false;

        double wanted = value;
        if (dragging && input.down) {
            const float travel = rect.w - kHandleW;
            const float at = std::clamp(input.x - rect.x - kHandleW * 0.5f, 0.0f, travel);
            const double t = travel > 0.0f ? at / travel : 0.0;
            wanted = snapped(min + t * (max - min));
        } else if (input.wheel != 0.0f) {
            wanted = stepped(input.wheel > 0.0f ? 1 : -1);
        } else if (input.nudge_left) {
            wanted = stepped(-1);
        } else if (input.nudge_right) {
            wanted = stepped(1);
        }
        if (wanted == value) return false;
        value = wanted;
        return true;
    }

    // One step from here, for the wheel and the arrows. A slider with no step moves by a
    // twentieth of its range, which is what "no quantum" looks like on a track.
    [[nodiscard]] double stepped(int32_t direction) const {
        const double quantum = step > 0.0 ? step : (max - min) / 20.0;
        return snapped(value + quantum * static_cast<double>(direction));
    }

    void set_value(double raw) { value = snapped(raw); }
};

// ---- TextField -------------------------------------------------------------

// A single line with a caret at the end of what it holds. No selection yet: the brief
// for this layer leaves it out, and a caret that only ever appends is what the chat's
// command line and a world name need today.
struct TextField {
    static constexpr int32_t kDefaultMaxLength = 64;
    Rect rect{};
    std::string text;
    int32_t max_length = kDefaultMaxLength;
    bool focused = false;

    [[nodiscard]] bool full() const {
        return max_length > 0 && static_cast<int32_t>(text.size()) >= max_length;
    }

    // Appends one character if there is room and it is printable ASCII. Returns true
    // when the text changed.
    bool insert(char32_t codepoint) {
        if (full()) return false;
        if (codepoint < 0x20 || codepoint > 0x7E) return false;
        text.push_back(static_cast<char>(codepoint));
        return true;
    }

    // Appends a whole string, stopping at the limit, as a paste would.
    bool insert(const std::string& more) {
        bool changed = false;
        for (const char raw : more) {
            if (!insert(static_cast<char32_t>(static_cast<unsigned char>(raw)))) break;
            changed = true;
        }
        return changed;
    }

    // Removes the character before the caret. False when there is nothing to remove.
    bool backspace() {
        if (text.empty()) return false;
        text.pop_back();
        return true;
    }

    void clear() { text.clear(); }

    // A click inside the field focuses it; a click outside unfocuses it. It has no
    // caret movement yet, so that is the whole pointer rule.
    void update(const Input& input) {
        if (input.pressed) focused = input.pointer_inside(rect);
    }

    [[nodiscard]] bool hovered_by(const Input& input) const { return input.pointer_inside(rect); }
};

// ---- ScrollList ------------------------------------------------------------

// A window over a column of equal-height rows. The wheel moves it by whole rows, the
// nudge keys move the selection and the window follows it, and the visible range is
// what a page draws. It owns no rows: the caller holds what they are.
struct ScrollList {
    Rect rect{};
    float row_height = 17.0f;
    int32_t count = 0;
    float offset = 0.0f;      // pixels scrolled from the top, never past the end
    int32_t selected = 0;

    [[nodiscard]] int32_t visible_rows() const {
        if (row_height <= 0.0f) return 0;
        return static_cast<int32_t>(std::floor(rect.h / row_height));
    }

    [[nodiscard]] float max_offset() const {
        const float total = static_cast<float>(count) * row_height;
        return std::max(0.0f, total - rect.h);
    }

    [[nodiscard]] int32_t first_visible() const {
        if (row_height <= 0.0f) return 0;
        const int32_t first = static_cast<int32_t>(std::floor(offset / row_height));
        return std::clamp(first, 0, std::max(0, count - 1));
    }

    [[nodiscard]] int32_t last_visible() const {
        return std::min(count, first_visible() + visible_rows());
    }

    // The rectangle of one visible row, or an empty one when it is out of the window.
    [[nodiscard]] Rect row_rect(int32_t index) const {
        if (index < first_visible() || index >= last_visible()) return Rect{};
        return Rect{rect.x, rect.y + static_cast<float>(index) * row_height - offset, rect.w,
                    row_height};
    }

    // The row under a point, or -1.
    [[nodiscard]] int32_t row_at(float px, float py) const {
        if (!rect.contains(px, py) || row_height <= 0.0f) return -1;
        const int32_t index = first_visible() +
                              static_cast<int32_t>(std::floor((py - rect.y) / row_height));
        if (index < first_visible() || index >= last_visible()) return -1;
        return index;
    }

    // Scrolls by whole rows from the wheel (one notch is one row) and clamps. Returns
    // true when the offset moved.
    bool scroll(float notches) {
        if (notches == 0.0f || row_height <= 0.0f) return false;
        const float before = offset;
        offset = std::clamp(offset - notches * row_height, 0.0f, max_offset());
        return offset != before;
    }

    // Keeps the selection inside the window: the rule the pause menu already has.
    void ensure_visible() {
        if (row_height <= 0.0f) return;
        const float top = static_cast<float>(selected) * row_height;
        const float bottom = top + row_height;
        if (top < offset) offset = top;
        if (bottom > offset + rect.h) offset = bottom - rect.h;
        offset = std::clamp(offset, 0.0f, max_offset());
    }

    // True when the wheel or the pointer moved the offset or the selection.
    bool update(const Input& input) {
        bool changed = false;
        if (input.pointer_inside(rect) && input.wheel != 0.0f) changed = scroll(input.wheel);
        const int32_t hit = (input.pressed && input.pointer_inside(rect))
                                ? row_at(input.x, input.y)
                                : -1;
        if (hit >= 0 && hit != selected) {
            selected = hit;
            changed = true;
        }
        return changed;
    }
};

// ---- Layout ----------------------------------------------------------------

// A row or column entry: a fixed size in UI pixels, or flexible and sharing what is left.
struct Size {
    float value = 0.0f;
    bool flexible = false;

    static Size fixed(float pixels) { return Size{pixels, false}; }
    static Size flex() { return Size{0.0f, true}; }
};

// Lays `count` entries across `area` with `gap` pixels between them, and gives back one
// rectangle each. Flexible entries share the leftover equally; a row with no flexible
// entry leaves its space unused on the right (nothing is stretched that did not ask to
// be). Sizes that do not fit shrink to nothing rather than going negative.
inline std::vector<Rect> layout_row(const Rect& area, const Size* sizes, int32_t count,
                                    float gap) {
    std::vector<Rect> out;
    if (count <= 0) return out;
    out.resize(static_cast<size_t>(count));
    float fixed_total = 0.0f;
    int32_t flexible = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (sizes[i].flexible) {
            ++flexible;
        } else {
            fixed_total += std::max(0.0f, sizes[i].value);
        }
    }
    const float total_gap = gap * static_cast<float>(count - 1);
    const float spare = std::max(0.0f, area.w - fixed_total - total_gap);
    const float each = flexible > 0 ? spare / static_cast<float>(flexible) : 0.0f;
    float x = area.x;
    for (int32_t i = 0; i < count; ++i) {
        const float w = sizes[i].flexible ? each : std::max(0.0f, sizes[i].value);
        out[static_cast<size_t>(i)] = Rect{x, area.y, w, area.h};
        x += w + gap;
    }
    return out;
}

// The same, top to bottom. The height of a flexible entry is shared the same way.
inline std::vector<Rect> layout_column(const Rect& area, const Size* sizes, int32_t count,
                                       float gap) {
    std::vector<Rect> out;
    if (count <= 0) return out;
    out.resize(static_cast<size_t>(count));
    float fixed_total = 0.0f;
    int32_t flexible = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (sizes[i].flexible) {
            ++flexible;
        } else {
            fixed_total += std::max(0.0f, sizes[i].value);
        }
    }
    const float total_gap = gap * static_cast<float>(count - 1);
    const float spare = std::max(0.0f, area.h - fixed_total - total_gap);
    const float each = flexible > 0 ? spare / static_cast<float>(flexible) : 0.0f;
    float y = area.y;
    for (int32_t i = 0; i < count; ++i) {
        const float h = sizes[i].flexible ? each : std::max(0.0f, sizes[i].value);
        out[static_cast<size_t>(i)] = Rect{area.x, y, area.w, h};
        y += h + gap;
    }
    return out;
}

} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_WIDGETS_HPP
