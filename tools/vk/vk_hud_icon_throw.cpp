// The thrown icons: the piece a dropped stack leaves behind, drawn from the HUD's own batch.
//
// The rule is `ui/icon_throw.hpp`'s -- the game's arc, drag, spin and fade with no engine type
// in it. This file is the drawing: a block icon at the piece's middle, turned by the piece's
// angle. The UI batch has no rotated quad, so the turn is what the rule says about WHERE the
// piece is and how bright it is; the icon itself stays upright. The row in
// `docs/migration-checklist.md` says so.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_ui.hpp"

namespace vk1 {
namespace detail {

void Hud::throw_icon(int32_t layer, float cx, float cy, float size, double side) {
    // The three rolls are the slot's own, not a generator's: a run that drops from the same
    // slot twice throws the same piece twice, and two runs of it agree.
    const double roll = static_cast<double>((layer * 37) % 100) / 100.0;
    // The rule's constants are written for a 16-pixel icon, so the caller's scale is the icon's
    // own size over 16: the arc is as strong as the art is big.
    const double icon_scale = static_cast<double>(size) / 16.0;
    icon_throw_.launch(static_cast<double>(cx), static_cast<double>(cy),
                       static_cast<double>(size), side,
                       static_cast<double>(extent_.height), icon_scale, roll, 1.0 - roll, roll,
                       layer);
}

void Hud::draw_icon_throw() {
    for (const farlands::ui::icon_throw::Piece& piece : icon_throw_.pieces()) {
        const double alpha = farlands::ui::icon_throw::Thrower::alpha(piece);
        const auto fade = static_cast<uint8_t>(alpha * 255.0);
        ui_.add_block_icon(static_cast<float>(piece.cx - piece.size * 0.5),
                           static_cast<float>(piece.cy - piece.size * 0.5),
                           static_cast<float>(piece.size), static_cast<uint8_t>(piece.tag),
                           UiColour{255, 255, 255, fade});
    }
}

} // namespace detail
} // namespace vk1
