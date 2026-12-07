#ifndef FARLANDS_UI_BLOCK_ICON_ART_HPP
#define FARLANDS_UI_BLOCK_ICON_ART_HPP

namespace VoxelEngine {

// The grid a block icon's art is sampled on: one art texel per drawn unit at GUI
// scale 1, so a shard of a spent stack is a whole block of the icon rather than a
// piece of a 300-unit render.
inline constexpr int kIconArtSize = 16;

// Where a slot's icon sits, given the slot's own rect: the art's box centred in it,
// which is the one layout every surface draws icons at (the hotbar's slots, the
// inventory's, the crafting table's). Plain doubles so the arithmetic is testable
// without a viewport.
struct IconBox {
    double x = 0.0;
    double y = 0.0;
    double size = 0.0;
};

[[nodiscard]] inline IconBox icon_box(double slot_x, double slot_y, double slot_w, double slot_h,
                                      double ui_scale) {
    const double size = static_cast<double>(kIconArtSize) * ui_scale;
    return IconBox{slot_x + (slot_w - size) * 0.5, slot_y + (slot_h - size) * 0.5, size};
}

} // namespace VoxelEngine

#endif // FARLANDS_UI_BLOCK_ICON_ART_HPP
