#ifndef FARLANDS_VK_OVERLAY_SETTINGS_HPP
#define FARLANDS_VK_OVERLAY_SETTINGS_HPP

// The overlay's settings rows, in one place: the crosshair's and the block outline's,
// exactly the `gui/*` keys the options carry. It lives below `vk_overlay.hpp` because
// the reticle's marks are built on the UI side (`vk_overlay_marks.cpp`'s free functions)
// while the overlay that owns them is a render pass.

#include "core/base_types.hpp"

#include <cstdint>

namespace vk1 {

struct OverlaySettings {
    // Crosshair rows (`gui/cross_*`, `gui/dot_*`, `gui/top_line_enabled`).
    bool cross_enabled = true;
    farlands::Color cross_color{0.95f, 0.95f, 0.95f, 1.0f};
    int32_t cross_length = 9;
    int32_t cross_thickness = 2;
    float cross_opacity = 1.0f;
    int32_t cross_spacing = 0;
    double cross_rotation = 0.0;
    bool top_line_enabled = true;
    bool cross_contrast = true;
    bool dot_enabled = false;
    farlands::Color dot_color{0.95f, 0.95f, 0.95f, 1.0f};
    int32_t dot_size = 3;
    float dot_opacity = 1.0f;
    double dot_rotation = 0.0;
    bool cross_dot_collision = true;
    bool dot_contrast = false;

    // Block outline rows (`gui/outline_*`, `gui/fill_*`).
    bool outline_enabled = true;
    farlands::Color outline_color{0.05f, 0.05f, 0.05f, 1.0f};
    float outline_thickness = 0.1f;
    float outline_opacity = 1.0f;
    bool outline_pulse_enabled = false;
    float outline_pulse_speed = 2.0f;
    float outline_pulse_min_opacity = 0.3f;
    float outline_pulse_max_opacity = 1.0f;
    bool fill_enabled = false;
    farlands::Color fill_color{0.0f, 0.0f, 0.0f, 1.0f};
    float fill_opacity = 0.3f;
    bool fill_pulse_enabled = false;
    float fill_pulse_speed = 2.0f;
    float fill_pulse_min_opacity = 0.1f;
    float fill_pulse_max_opacity = 0.5f;
};

} // namespace vk1

#endif // FARLANDS_VK_OVERLAY_SETTINGS_HPP
