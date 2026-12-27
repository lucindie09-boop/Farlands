// The Gui page's apply hooks. See vk_apply.hpp.
//
// The two families are the crosshair's and the block outline's. Both are drawn by
// `vk_overlay.cpp`, so a row is one write into `OverlaySettings` and the next frame reads it.
// The two contrast rows are the shader's own rule, applied to the frame's pixel behind the
// mark: the overlay draws `abs(background - the row's colour)` and no edge, as the game does.

#include "src/client/platform/vk_apply.hpp"

#include "src/client/render/vk_overlay.hpp"

#include <cstddef>
#include <cstdio>
#include <string_view>

namespace vk1 {
namespace detail {
namespace {

bool apply_cross_row(const farlands::ui::Value& value, const MenuKnobs& knobs,
                     const char* key) {
    if (knobs.overlay == nullptr) return false;
    OverlaySettings& s = knobs.overlay->settings();
    const std::string_view name(key);
    if (name == "cross_enabled") s.cross_enabled = value.flag;
    else if (name == "cross_color") s.cross_color = value.colour;
    else if (name == "cross_length") s.cross_length = static_cast<int32_t>(value.number);
    else if (name == "cross_thickness") s.cross_thickness = static_cast<int32_t>(value.number);
    else if (name == "cross_opacity") s.cross_opacity = static_cast<float>(value.number);
    else if (name == "cross_spacing") s.cross_spacing = static_cast<int32_t>(value.number);
    else if (name == "cross_rotation") s.cross_rotation = value.number;
    else if (name == "top_line_enabled") s.top_line_enabled = value.flag;
    else if (name == "cross_contrast") s.cross_contrast = value.flag;
    else if (name == "dot_enabled") s.dot_enabled = value.flag;
    else if (name == "dot_color") s.dot_color = value.colour;
    else if (name == "dot_size") s.dot_size = static_cast<int32_t>(value.number);
    else if (name == "dot_opacity") s.dot_opacity = static_cast<float>(value.number);
    else if (name == "dot_rotation") s.dot_rotation = value.number;
    else if (name == "cross_dot_collision") s.cross_dot_collision = value.flag;
    else if (name == "dot_contrast") s.dot_contrast = value.flag;
    std::printf("[v1] settings: %s\n", key);
    std::fflush(stdout);
    return true;
}

bool apply_outline_row(const farlands::ui::Value& value, const MenuKnobs& knobs,
                       const char* key) {
    if (knobs.overlay == nullptr) return false;
    OverlaySettings& s = knobs.overlay->settings();
    const std::string_view name(key);
    if (name == "outline_enabled") s.outline_enabled = value.flag;
    else if (name == "outline_color") s.outline_color = value.colour;
    else if (name == "outline_thickness") knobs.overlay->set_outline_thickness(
        static_cast<float>(value.number));
    else if (name == "outline_opacity") s.outline_opacity = static_cast<float>(value.number);
    else if (name == "outline_pulse_enabled") s.outline_pulse_enabled = value.flag;
    else if (name == "outline_pulse_speed") s.outline_pulse_speed = static_cast<float>(value.number);
    else if (name == "outline_pulse_min_opacity")
        s.outline_pulse_min_opacity = static_cast<float>(value.number);
    else if (name == "outline_pulse_max_opacity")
        s.outline_pulse_max_opacity = static_cast<float>(value.number);
    else if (name == "fill_enabled") s.fill_enabled = value.flag;
    else if (name == "fill_color") s.fill_color = value.colour;
    else if (name == "fill_opacity") s.fill_opacity = static_cast<float>(value.number);
    else if (name == "fill_pulse_enabled") s.fill_pulse_enabled = value.flag;
    else if (name == "fill_pulse_speed") s.fill_pulse_speed = static_cast<float>(value.number);
    else if (name == "fill_pulse_min_opacity")
        s.fill_pulse_min_opacity = static_cast<float>(value.number);
    else if (name == "fill_pulse_max_opacity")
        s.fill_pulse_max_opacity = static_cast<float>(value.number);
    std::printf("[v1] settings: %s\n", key);
    std::fflush(stdout);
    return true;
}

bool cross_enabled(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_enabled");
}
bool cross_color(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_color");
}
bool cross_length(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_length");
}
bool cross_thickness(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_thickness");
}
bool cross_opacity(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_opacity");
}
bool cross_spacing(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_spacing");
}
bool cross_rotation(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_rotation");
}
bool top_line(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "top_line_enabled");
}
bool cross_contrast(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_contrast");
}
bool dot_enabled(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "dot_enabled");
}
bool dot_color(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "dot_color");
}
bool dot_size(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "dot_size");
}
bool dot_opacity(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "dot_opacity");
}
bool dot_rotation(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "dot_rotation");
}
bool dot_collision(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "cross_dot_collision");
}
bool dot_contrast(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cross_row(v, k, "dot_contrast");
}

bool outline_enabled(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_enabled");
}
bool outline_color(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_color");
}
bool outline_thickness(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_thickness");
}
bool outline_opacity(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_opacity");
}
bool outline_pulse(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_pulse_enabled");
}
bool outline_pulse_speed(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_pulse_speed");
}
bool outline_pulse_min(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_pulse_min_opacity");
}
bool outline_pulse_max(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "outline_pulse_max_opacity");
}
bool fill_enabled(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_enabled");
}
bool fill_color(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_color");
}
bool fill_opacity(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_opacity");
}
bool fill_pulse(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_pulse_enabled");
}
bool fill_pulse_speed(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_pulse_speed");
}
bool fill_pulse_min(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_pulse_min_opacity");
}
bool fill_pulse_max(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_outline_row(v, k, "fill_pulse_max_opacity");
}

const ApplyHook kHooks[] = {
    {"cross_enabled", cross_enabled},          {"cross_color", cross_color},
    {"cross_length", cross_length},            {"cross_thickness", cross_thickness},
    {"cross_opacity", cross_opacity},          {"cross_spacing", cross_spacing},
    {"cross_rotation", cross_rotation},        {"top_line_enabled", top_line},
    {"cross_contrast", cross_contrast},        {"dot_enabled", dot_enabled},
    {"dot_color", dot_color},                  {"dot_size", dot_size},
    {"dot_opacity", dot_opacity},              {"dot_rotation", dot_rotation},
    {"cross_dot_collision", dot_collision},    {"dot_contrast", dot_contrast},
    {"outline_enabled", outline_enabled},      {"outline_color", outline_color},
    {"outline_thickness", outline_thickness},  {"outline_opacity", outline_opacity},
    {"outline_pulse_enabled", outline_pulse},  {"outline_pulse_speed", outline_pulse_speed},
    {"outline_pulse_min_opacity", outline_pulse_min},
    {"outline_pulse_max_opacity", outline_pulse_max},
    {"fill_enabled", fill_enabled},            {"fill_color", fill_color},
    {"fill_opacity", fill_opacity},            {"fill_pulse_enabled", fill_pulse},
    {"fill_pulse_speed", fill_pulse_speed},    {"fill_pulse_min_opacity", fill_pulse_min},
    {"fill_pulse_max_opacity", fill_pulse_max},
};

} // namespace

const ApplyHook* gui_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
