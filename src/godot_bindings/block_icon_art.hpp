#ifndef FARLANDS_GODOT_BINDINGS_BLOCK_ICON_ART_HPP
#define FARLANDS_GODOT_BINDINGS_BLOCK_ICON_ART_HPP

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/rect2.hpp>

#include <cstdint>

// The art a block icon is drawn from, handed to the shatter as pixels: which texels
// of it are ink and what colour each of them is. Replaces
// scripts/block_icon_art.gd.
//
// The hotbar, the inventory and the crafting table all come apart through this, so an
// icon shatters the same way whichever of them it was spent in, and the native Hotbar
// no longer loads a GDScript by path to ask for it. The layout is pure
// (ui/block_icon_art.hpp); only the texture lookup and the 16x16 sampling are here.
class BlockIconArt : public godot::Object {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates one
    GDCLASS(BlockIconArt, godot::Object)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // `block_id`'s icon as pixels: `mask` is 1 per texel that draws anything and
    // `colours` is what that texel draws, both on the 16x16 grid (`art`) the shatter
    // takes, row-major.
    static godot::Dictionary pixels(int32_t block_id);
    // Where a slot's icon sits: the art's box centred in the slot, which is the one
    // layout every surface draws icons at.
    static godot::Rect2 icon_rect(const godot::Rect2& slot, double ui_scale);
    // The icon a slot draws for `block_id` — the isometric render where the renderer
    // has one, the block's own texture otherwise — or an invalid Ref where the
    // fallback has no art of its own to come apart.
    static godot::Ref<godot::Texture2D> texture(int32_t block_id);

    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_BLOCK_ICON_ART_HPP
