#ifndef FARLANDS_VK_LAUNCHER_SHEEN_HPP
#define FARLANDS_VK_LAUNCHER_SHEEN_HPP

// -----------------------------------------------------------------------------
// The title's card sheen: `ui_sheen.gdshader`'s travelling band, across each of the three
// cards on the right-hand rail.
//
// The rule is `ui/sheen_math.hpp`'s, the same one `Overlay::add_sheen` draws into the overlay's
// batch. The title's cards are drawn by the UI batch instead, so this pushes the same slices
// through `UiRenderer`: one quad a slice, each with the weight the band has at that slice's
// middle, its own tone and the band's strength as the alpha.
//
// It lives here rather than in `vk_launcher.cpp` only because that file is at the line cap.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_ui.hpp"

#include "ui/launcher_cards.hpp"
#include "ui/sheen_math.hpp"

#include <cstdint>

namespace vk1 {
namespace detail {

// One band across each visible card. `seconds` is the run's clock and `unit` the interface scale
// in pixels, which is what the band travels at and what `add_sheen` takes.
inline void draw_title_sheen(UiRenderer& ui, const farlands::ui::launcher::CardLayout& cards,
                             float seconds, float unit) {
    if (!cards.visible) return;
    constexpr int32_t kSlices = 16;
    const farlands::ui::Rect faces[3] = {cards.profile, cards.friends, cards.log};
    const auto byte = [](float value) {
        const float clamped = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
        return static_cast<uint8_t>(clamped * 255.0f + 0.5f);
    };
    for (const farlands::ui::Rect& card : faces) {
        if (card.w <= 0.0f || card.h <= 0.0f) continue;
        const float slice = card.w / static_cast<float>(kSlices);
        for (int32_t i = 0; i < kSlices; ++i) {
            const float left = static_cast<float>(i) * slice;
            const float weight = farlands::ui::sheen::band_at(
                left + slice * 0.5f, card.h * 0.5f, card.w, seconds, unit,
                farlands::ui::sheen::kWarp * unit);
            if (weight <= 0.001f) continue;
            float rgb[3] = {};
            farlands::ui::sheen::band_tone(weight, rgb);
            const float alpha = weight * farlands::ui::sheen::kStrength;
            ui.add_rect(card.x + left, card.y, slice, card.h,
                        UiColour{byte(rgb[0]), byte(rgb[1]), byte(rgb[2]), byte(alpha)});
        }
    }
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LAUNCHER_SHEEN_HPP
