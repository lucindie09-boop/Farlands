#include "godot_bindings/block_icon_art.hpp"

#include "godot_bindings/block_textures.hpp"
#include "ui/block_icon_art.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <algorithm>
#include <cstddef>

using namespace godot;

namespace {

constexpr const char* kIconRendererPath = "/root/BlockIconRenderer";
constexpr const char* kIconRendererMethod = "get_block_icon";
constexpr int32_t kArt = VoxelEngine::kIconArtSize;
// Row-major texel count, in the size the packed arrays resize to.
constexpr std::size_t kCells = static_cast<std::size_t>(kArt) * static_cast<std::size_t>(kArt);

} // namespace

Ref<Texture2D> BlockIconArt::texture(int32_t block_id) {
    SceneTree* tree = Object::cast_to<SceneTree>(Engine::get_singleton()->get_main_loop());
    if (tree != nullptr) {
        Node* renderer = tree->get_root()->get_node_or_null(kIconRendererPath);
        if (renderer != nullptr && renderer->has_method(kIconRendererMethod)) {
            const Variant icon = renderer->call(kIconRendererMethod, block_id);
            if (icon.get_type() == Variant::OBJECT) {
                const Ref<Texture2D> art = icon;
                if (art.is_valid()) {
                    return art;
                }
            }
        }
    }
    return BlockTextures::get_texture(block_id);
}

Dictionary BlockIconArt::pixels(int32_t block_id) {
    PackedByteArray mask;
    PackedColorArray colours;
    const Ref<Texture2D> art = texture(block_id);
    if (art.is_valid()) {
        const Ref<Image> image = art->get_image();
        if (image.is_valid() && image->get_width() > 0 && image->get_height() > 0) {
            mask.resize(kCells);
            colours.resize(kCells);
            const int32_t width = image->get_width();
            const int32_t height = image->get_height();
            for (int32_t y = 0; y < kArt; ++y) {
                for (int32_t x = 0; x < kArt; ++x) {
                    // Row-major cell offset, widened here rather than at the index.
                    const std::size_t cell = static_cast<std::size_t>(y) * kArt +
                                             static_cast<std::size_t>(x);
                    // Ink at the art's own grid: the empty corners around a block's
                    // silhouette are what the icon does not then come apart into.
                    const Color texel = image->get_pixel(std::min(x, width - 1),
                                                         std::min(y, height - 1));
                    mask[cell] = texel.a > 0.5F ? 1 : 0;
                    // The colour is the texel's own cell, so a downscaled icon keeps
                    // its own colours rather than its silhouette's.
                    colours[cell] = image->get_pixel(x * width / kArt, y * height / kArt);
                }
            }
        }
    }
    Dictionary out;
    out["art"] = Vector2i(kArt, kArt);
    out["mask"] = mask;
    out["colours"] = colours;
    return out;
}

Rect2 BlockIconArt::icon_rect(const Rect2& slot, double ui_scale) {
    const VoxelEngine::IconBox box = VoxelEngine::icon_box(slot.position.x, slot.position.y,
                                                          slot.size.x, slot.size.y, ui_scale);
    return Rect2(static_cast<float>(box.x), static_cast<float>(box.y),
                 static_cast<float>(box.size), static_cast<float>(box.size));
}

void BlockIconArt::_bind_methods() {
    ClassDB::bind_static_method("BlockIconArt", D_METHOD("pixels", "block_id"),
                                &BlockIconArt::pixels);
    ClassDB::bind_static_method("BlockIconArt", D_METHOD("icon_rect", "slot", "ui_scale"),
                                &BlockIconArt::icon_rect);
    ClassDB::bind_static_method("BlockIconArt", D_METHOD("texture", "block_id"),
                                &BlockIconArt::texture);
}
