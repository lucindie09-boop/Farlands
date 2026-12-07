#include "godot_bindings/ui_block_curtain.hpp"

#include "godot_bindings/ui_block_curtain_internal.hpp"

#include <godot_cpp/variant/rect2.hpp>

using namespace godot;
namespace curtain = VoxelEngine::curtain;

void UIBlockCurtain::_draw() {
    if (phase_ == kPhaseIdle && backing_ <= 0.0) {
        return;
    }
    // The opaque frame behind the blocks, for the swap. It fades in under a black wall, so
    // it is never seen as a fade — it is the one provably opaque frame the world is handed
    // over on.
    if (backing_ > 0.0) {
        draw_rect(Rect2(Vector2(0.0, 0.0), get_size()),
                  Color(0.0F, 0.0F, 0.0F, static_cast<float>(backing_)));
    }
    if (reduce_motion_) {
        return;
    }
    if (grid_up_) {
        draw_cells();
        return;
    }
    for (const RigidBody2D* body : bodies_) {
        if (body == nullptr) {
            continue;
        }
        const double drawn = side_ * draw_scale_;
        draw_set_transform(body->get_position(), body->get_rotation(), Vector2(1.0, 1.0));
        draw_rect(Rect2(Vector2(-drawn, -drawn) * 0.5, Vector2(drawn, drawn)),
                  curtain::cell_color());
    }
    draw_set_transform(Vector2(0.0, 0.0), 0.0, Vector2(1.0, 1.0));
}

// The lattice: twelve square cells across, however many rows the screen needs. Each cell is
// drawn a pixel larger than its cell while it is still in place, so the tiling has no seams
// to show the world through; once it starts falling, that same pixel is what puts a gap
// between it and its neighbours.
void UIBlockCurtain::draw_cells() {
    for (const Cell& cell : cells_) {
        const double size_px = cell.size;
        const Vector2 centre(cell.x + size_px * 0.5, cell.y + size_px * 0.5);
        draw_set_transform(centre + cell.offset, cell.angle, Vector2(1.0, 1.0));
        draw_rect(Rect2(Vector2(-size_px, -size_px) * 0.5, Vector2(size_px + 1.0, size_px + 1.0)),
                  curtain::cell_color());
    }
    draw_set_transform(Vector2(0.0, 0.0), 0.0, Vector2(1.0, 1.0));
}
