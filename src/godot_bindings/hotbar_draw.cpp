// The hotbar's drawing, moved one-for-one from hotbar.gd: the panel and slot
// geometry, selection fill, icons and counts, the held-item name, and the
// fallback no-texture bar. The two animation helpers still draw themselves on
// this CanvasItem, so their pixels stay the helpers' own.

#include "godot_bindings/hotbar.hpp"

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/texture2d.hpp>

#include <cmath>

using namespace godot;

namespace {

double centered_origin(Node* scale_node, double viewport_px, double panel_units) {
    if (scale_node != nullptr) {
        return scale_node->call("centered_origin", viewport_px, panel_units);
    }
    constexpr double fallback_scale = 2.0;
    return std::floor((std::floor(viewport_px / fallback_scale) - panel_units) * 0.5) *
           fallback_scale;
}

double edge_origin(Node* scale_node, double viewport_px, double panel_units) {
    if (scale_node != nullptr) {
        return scale_node->call("edge_origin", viewport_px, panel_units, 0.0);
    }
    constexpr double fallback_scale = 2.0;
    return (std::floor(viewport_px / fallback_scale) - panel_units) * fallback_scale;
}

}  // namespace

void Hotbar::_draw() {
    if (player_controller_ == nullptr) {
        return;
    }

    int texture_width = 0;
    int texture_height = 0;
    if (hotbar_texture_.is_valid()) {
        texture_width = hotbar_texture_->get_width();
        texture_height = hotbar_texture_->get_height();
    }

    // If no texture, fall back to custom drawing.
    if (texture_width == 0 || texture_height == 0) {
        draw_custom_hotbar();
        return;
    }

    // Draw the texture centred at the bottom, snapped to the scale grid.
    const double scale = ui_scale();
    const double scaled_width = texture_width * scale;
    const double scaled_height = texture_height * scale;
    const double texture_x = centered_origin(ui_scale_node_, get_size().x, texture_width);
    const double texture_y = edge_origin(ui_scale_node_, get_size().y, texture_height);
    draw_texture_rect(hotbar_texture_,
                      Rect2(texture_x, texture_y, scaled_width, scaled_height), false);

    // Draw each hotbar slot's content inside the exact 16x16 fill box, not the
    // derived texture_width / HOTBAR_SIZE pitch, so icons never drift.
    const double fill_size = HotbarDetail::kSlotFillSize * scale;
    for (int i = 0; i < HotbarDetail::kHotbarSize; ++i) {
        const double fill_x =
            texture_x + (HotbarDetail::kSlotFillX + i * HotbarDetail::kSlotPitch) * scale;
        const double fill_y = texture_y + HotbarDetail::kSlotFillY * scale;

        const int32_t block_id = slot_block_id(i);
        const int32_t count = slot_count(i);

        // Draw selection highlight: pixel-copy of the slot's fill region with
        // only #262505-family fill pixels recoloured to #3a3907. Non-fill
        // texels like the 4 shadow bevel corners stay untouched.
        const bool is_selected =
            (i == selected_slot());
        if (is_selected && highlight_texture_.is_valid()) {
            draw_texture_rect(highlight_texture_, Rect2(fill_x, fill_y, fill_size, fill_size),
                              false);
        }

        if (block_id > 0 && count > 0) {
            Rect2 icon_rect = slot_icon_rect(i, scale);
            // A slot that has just received something swells about its centre
            // and settles back onto it (squared, so the pop eases out).
            const double pop = slot_pop_[i];
            if (pop > 0.0) {
                const double grow = 1.0 + HotbarDetail::kPopGrow * pop * pop;
                icon_rect = Rect2(icon_rect.get_center() - icon_rect.size * grow * 0.5,
                                  icon_rect.size * grow);
            }
            const Ref<Texture2D> art = block_icon_texture(block_id);
            if (art.is_valid()) {
                draw_texture_rect(art, icon_rect, false);
            } else {
                // No art at all: a coloured rectangle stands in, and there is
                // nothing in it for a throw to clone.
                draw_rect(icon_rect, get_block_color(block_id));
            }

            if (count > 1) {
                draw_item_count(String::num_int64(count), fill_x + fill_size,
                                fill_y + fill_size, fill_size);
            }
        }
    }
    // Spent items' pixels, then whole icons on their way out, drawn last so a
    // throw is never hidden by debris.
    draw_shards();
    draw_thrown();
    // What the selection just became, over the bar.
    draw_held_name(scale);
}

Ref<Texture2D> Hotbar::block_icon_texture(int32_t block_id) {
    if (block_icon_script_.is_valid()) {
        const Ref<Texture2D> art = block_icon_script_->call("texture", block_id);
        if (art.is_valid()) {
            return art;
        }
    }
    return Ref<Texture2D>();
}

Rect2 Hotbar::block_icon_rect(const Rect2& slot, double scale) {
    if (block_icon_script_.is_valid()) {
        return block_icon_script_->call("icon_rect", slot, scale);
    }
    const double size = HotbarDetail::kIconSizeUnits * scale;
    return Rect2(slot.position + (slot.size - Vector2(size, size)) * 0.5, Vector2(size, size));
}

Rect2 Hotbar::slot_icon_rect(int32_t slot, double scale) {
    return block_icon_rect(slot_rect(slot, scale), scale);
}

Rect2 Hotbar::slot_rect(int32_t slot, double scale) {
    const Rect2 panel = panel_rect(scale);
    return Rect2(panel.position.x + (HotbarDetail::kSlotFillX + slot * HotbarDetail::kSlotPitch) *
                                      scale,
                 panel.position.y + HotbarDetail::kSlotFillY * scale,
                 HotbarDetail::kSlotFillSize * scale, HotbarDetail::kSlotFillSize * scale);
}

Rect2 Hotbar::panel_rect(double scale) {
    if (hotbar_texture_.is_null()) {
        return Rect2();
    }
    const double width = hotbar_texture_->get_width();
    const double height = hotbar_texture_->get_height();
    const Vector2 at(centered_origin(ui_scale_node_, get_size().x, width),
                     edge_origin(ui_scale_node_, get_size().y, height));
    return Rect2(at, Vector2(width, height) * scale);
}

void Hotbar::draw_shards() {
    if (shards_.is_valid()) {
        shards_->call("draw", this);
    }
}

void Hotbar::draw_thrown() {
    if (thrown_.is_valid()) {
        thrown_->call("draw", this);
    }
}

void Hotbar::draw_held_name(double scale) {
    if (name_text_.is_empty() || hotbar_texture_.is_null() || font_.is_null()) {
        return;
    }
    const double alpha = name_alpha();
    if (alpha <= 0.0) {
        return;
    }
    const int32_t font_size = static_cast<int32_t>(std::round(HotbarDetail::kNameFontUnits * scale));
    const double text_width =
        font_->get_string_size(name_text_, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
    const Rect2 panel = panel_rect(scale);
    // draw_string takes the BASELINE, not the box's corner, so the ascent pins
    // the glyph tops on the line the label starts at.
    const Vector2 pos(
        std::floor(panel.position.x + (panel.size.x - text_width) * 0.5),
        std::floor(panel.position.y - HotbarDetail::kNameAboveUnits * scale +
                   font_->get_ascent(font_size)));
    const Vector2 shadow(std::max(1.0, scale), std::max(1.0, scale));
    draw_string(font_, pos + shadow, name_text_, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size,
                Color(0.09, 0.09, 0.09, alpha));
    draw_string(font_, pos, name_text_, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size,
                Color(1.0, 1.0, 1.0, alpha));
}

void Hotbar::draw_custom_hotbar() {
    constexpr double slot_width = HotbarDetail::kSlotSize;
    constexpr double slot_height = HotbarDetail::kSlotSize;
    constexpr double slot_spacing = 4.0;

    const double total_width =
        HotbarDetail::kHotbarSize * slot_width + (HotbarDetail::kHotbarSize - 1) * slot_spacing;
    const double start_x = (get_size().x - total_width) / 2.0;
    const double start_y = get_size().y - slot_height;

    for (int i = 0; i < HotbarDetail::kHotbarSize; ++i) {
        const double slot_x = start_x + i * (slot_width + slot_spacing);
        const double slot_y = start_y;

        const int32_t block_id = slot_block_id(i);
        const int32_t count = slot_count(i);

        const bool is_selected =
            (i == selected_slot());
        const Color slot_color = is_selected ? Color(0.1, 0.1, 0.1, 0.9)
                                             : Color(0.0, 0.0, 0.0, 0.7);
        draw_rect(Rect2(slot_x, slot_y, slot_width, slot_height), slot_color);

        const Color border_color = is_selected ? Color(1.0, 1.0, 1.0, 0.9)
                                               : Color(0.6, 0.6, 0.6, 0.6);
        const int32_t border_width = is_selected ? 3 : 2;
        draw_rect(Rect2(slot_x, slot_y, slot_width, slot_height), border_color, false,
                  border_width);

        if (block_id > 0 && count > 0) {
            constexpr double icon_margin = 6.0;
            draw_rect(Rect2(slot_x + icon_margin, slot_y + icon_margin,
                            slot_width - icon_margin * 2, slot_height - icon_margin * 2),
                      get_block_color(block_id));
            if (count > 1) {
                draw_item_count(String::num_int64(count), slot_x + slot_width,
                                slot_y + slot_height, slot_width);
            }
        }

        const int32_t num_font_size = 20;
        // pos is the baseline, so push down by the ascent to pin the glyph tops
        // at slot_y + 2.
        const Vector2 num_pos(slot_x + 2, slot_y + 2 + font_->get_ascent(num_font_size));
        draw_string(font_, num_pos, String::num_int64(i + 1), HORIZONTAL_ALIGNMENT_LEFT, -1,
                    num_font_size);
    }
}

void Hotbar::draw_item_count(const String& count_text, double right_x, double bottom_y,
                             double slot_size) {
    // draw_string positions the BASELINE at pos (not the text box corner), and
    // horizontal alignment is ignored when width is -1, so back the position
    // off by the measured width and descent to pin the glyphs inside the slot.
    const int32_t font_size = static_cast<int32_t>(std::round(slot_size * 0.5));
    const double margin = std::max(1.0, ui_scale());
    const double text_width =
        font_->get_string_size(count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
    const double descent = font_->get_descent(font_size);
    const Vector2 pos(right_x - margin - text_width, bottom_y - margin - descent);
    const Vector2 shadow(margin, margin);
    draw_string(font_, pos + shadow, count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size,
                Color(0.09, 0.09, 0.09));
    draw_string(font_, pos, count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size,
                Color(1, 1, 1));
}

Color Hotbar::get_block_color(int32_t block_id) {
    switch (block_id) {
        case 1:
            return Color(0.5, 0.5, 0.5);  // Stone
        case 2:
            return Color(0.6, 0.4, 0.2);  // Dirt
        case 3:
            return Color(0.2, 0.6, 0.2);  // Grass
        case 4:
            return Color(0.8, 0.8, 0.7);  // Sand
        case 5:
            return Color(0.4, 0.4, 0.5);  // Water
        case 6:
            return Color(0.3, 0.3, 0.2);  // Wood
        case 7:
            return Color(0.2, 0.5, 0.2);  // Leaves
        case 8:
            return Color(0.4, 0.4, 0.4);  // Gravel
        default:
            return Color(0.5, 0.5, 0.5);  // Default gray
    }
}
