// The brief-40 overlays: the compass letter, the tooltip, the shattered hearts and the reticle
// card on the Gui settings page. See `src/ui/compass_math.hpp`, `tooltip_box.hpp`,
// `shatter_motion.hpp` and `render/crosshair_preview.hpp` for the rules; this file only turns
// their numbers into quads and prints what a run has to see.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_block_gallery.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_widgets.hpp"

#include "render/crosshair_preview.hpp"
#include "ui/compass_math.hpp"
#include "ui/item_names.hpp"
#include "ui/tooltip_box.hpp"
#include "ui/vitals_bar.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

using namespace hud_detail;

// The bar's slot count: a hovered slot below it is the bar's, the rest the pack's.
constexpr int32_t kSlots = VoxelEngine::Inventory::HOTBAR_SIZE;

UiColour to_ui(const farlands::ui::shatter::Shard& shard, float alpha) {
    const float a = alpha < 0.0f ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
    const float share = a * static_cast<float>(shard.a) / 255.0f;
    return UiColour{shard.r, shard.g, shard.b,
                    static_cast<uint8_t>(share * 255.0f + 0.5f)};
}

} // namespace

void Hud::update_compass(double dt) {
    if (!farlands::ui::compass::poll_due(compass_since_, dt) && compass_letter_ != nullptr &&
        compass_on_screen_) {
        return;
    }
    constexpr double kRadiansToDegrees = 57.29577951308232;
    const char* letter =
        farlands::ui::compass::letter_for_bearing(static_cast<double>(compass_yaw_) *
                                                  kRadiansToDegrees);
    // One line per letter, and one for the first letter even when it is north: a run that never
    // turned would otherwise print nothing about the readout at all.
    if (!compass_printed_ || compass_letter_ == nullptr ||
        std::string(letter) != compass_letter_) {
        compass_printed_ = true;
        std::printf("[v1] compass: %s at %.1f degrees\n", letter,
                    static_cast<double>(compass_yaw_) * kRadiansToDegrees);
        std::fflush(stdout);
    }
    compass_letter_ = letter;
    compass_on_screen_ = true;
}

namespace {

// The game's `Inventory::stat_number`: a whole number without a decimal point, anything else as
// it reads. The tooltip's numbers are the item table's, so they print the way the game prints
// them.
std::string stat_number(float value) {
    char buffer[32] = {};
    if (value == std::floor(value)) {
        std::snprintf(buffer, sizeof buffer, "%.0f", static_cast<double>(value));
    } else {
        std::snprintf(buffer, sizeof buffer, "%.2f", static_cast<double>(value));
    }
    return std::string(buffer);
}

} // namespace

// An item under the pointer, as the game's tooltip prints it: its own name, then -- when the
// item states one -- the attack damage it adds in the main hand (`Inventory::tooltip_for`,
// `src/godot_bindings/inventory_input.cpp`). An item id is not a block index, so the name comes
// from the item registry first; only a real block is looked up in the block table.
std::string Hud::tooltip_text_of(const VoxelEngine::Inventory& inventory) const {
    if (!open_ || hover_slot_ < 0) return {};
    VoxelEngine::InventorySlot item;
    if (hover_slot_ < kSlots) {
        item = inventory.get_hotbar_slot(hover_slot_);
    } else {
        item = inventory.get_inventory_slot(hover_slot_ - kSlots);
    }
    if (item.is_empty()) return {};
    const auto id = static_cast<VoxelEngine::BlockID>(item.block_id);
    const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    std::string name;
    if (items.is_item(id)) {
        const char* raw = items.get_item_name(id);
        name = VoxelEngine::name_for(item.block_id, raw != nullptr ? raw : "", {});
    } else {
        const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
        const VoxelEngine::BlockType& type = registry.get_block(id);
        name = VoxelEngine::name_for(item.block_id, type.name != nullptr ? type.name : "", {});
    }
    if (name.empty()) name = "Item";
    const float damage = items.get_item_attack_damage(id);
    if (damage > 0.0f) {
        // The game's three lines: the header names the slot the numbers apply from, and the
        // value keeps its leading space, which is where vanilla's indent comes from.
        name += "\nWhen in main hand:\n ";
        name += stat_number(damage);
        name += " Attack Damage";
    }
    return name;
}

void Hud::draw_compass(VkExtent2D extent) {
    if (!ui_.font_ready() || compass_letter_ == nullptr) return;
    // The four menus that hide it, asked every frame: the same four the crosshair reads.
    const bool blocked = farlands::ui::compass::menus_block(
        chat_.is_open(), open_, menu_.is_open(), table_open_);
    if (blocked || dead_ || launcher_.active()) return;
    const float text_scale = scale_ * hud_detail::font_scale(hud_detail::kCompassFontUnits);
    const std::string text(compass_letter_);
    const float width = static_cast<float>(text_width(ui_.font(), text.c_str())) * text_scale;
    const float x = (static_cast<float>(extent.width) - width) * 0.5f;
    // The game's `pos` is the BASELINE (`draw_string` takes one), 7 units below the frame's top
    // edge; this batch's `add_text` takes the line's top, so the ascent comes off it.
    const float y = static_cast<float>(farlands::ui::compass::kTopUnits) * scale_ -
                    static_cast<float>(ui_.font().ascent) * text_scale;
    // A dark shadow in place of the game's outline: one batch has no outlined text.
    ui_.add_text(x + text_scale * 0.25f, y + text_scale * 0.25f, text, kShadowColour,
                 text_scale);
    ui_.add_text(x, y, text, UiColour{255, 255, 255, 217}, text_scale);
}

void Hud::draw_tooltip(VkExtent2D extent) {
    namespace tooltip = farlands::ui::tooltip;
    if (tooltip_.empty() || !ui_.font_ready() || !pointer_known_) return;
    const int32_t lines = tooltip::line_count(tooltip_.c_str(),
                                              static_cast<int32_t>(tooltip_.size()));
    if (lines <= 0) return;
    // `Tooltips`: 7 units of Munro in `tooltip.png`'s frame with 4 units of padding, the whole
    // box at 90%.
    const float text_scale = std::round(tooltip::kFontUnits * scale_) / hud_detail::kFontEmPixels;
    const float line_height = static_cast<float>(ui_.font().line_height) * text_scale;
    const float pad = 4.0f * scale_;

    std::vector<std::string> rows(1);
    for (const char c : tooltip_) {
        if (c == '\n') {
            rows.emplace_back();
            continue;
        }
        rows.back().push_back(c);
    }
    float widest = 0.0f;
    for (const std::string& row : rows) {
        widest = std::max(widest, static_cast<float>(text_width(ui_.font(), row.c_str())) *
                                      text_scale);
    }
    tooltip::Box box;
    box.w = std::ceil(widest + static_cast<float>(tooltip::kTextSlack) + 2.0f * pad);
    box.h = std::ceil(line_height * static_cast<float>(lines) + 2.0f * pad);
    // The offset beside the pointer is in pixels, not units, so the rule is asked at scale 1.
    box = tooltip::place(box, pointer_x_, pointer_y_, static_cast<double>(extent.width),
                         static_cast<double>(extent.height), 1.0);
    const float x = std::floor(static_cast<float>(box.x));
    const float y = std::floor(static_cast<float>(box.y));
    const auto alpha = static_cast<uint8_t>(tooltip::kAlpha * 255.0);
    draw_nine_slice(ui_,
                    farlands::ui::Rect{x, y, static_cast<float>(box.w),
                                       static_cast<float>(box.h)},
                    ui_.art_tooltip(), 2.0f * scale_, UiColour{255, 255, 255, alpha});
    float row_y = y + pad;
    for (const std::string& row : rows) {
        // One line is centred in the box, several are a left-aligned block.
        const float row_x =
            lines == 1 ? x + (static_cast<float>(box.w) - widest) * 0.5f : x + pad;
        ui_.add_text(row_x + 1.0f, row_y + 1.0f, row, UiColour{0, 0, 0, 172}, text_scale);
        ui_.add_text(row_x, row_y, row, UiColour{255, 255, 255, alpha}, text_scale);
        row_y += line_height;
    }
}

void Hud::burst_hearts() {
    namespace vitals = farlands::ui::vitals;
    float strip_x = 0.0f;
    float strip_y = 0.0f;
    hotbar_origin(strip_x, strip_y);
    const float size = static_cast<float>(vitals::kSpriteTexels) * scale_;
    const float pitch = static_cast<float>(vitals::kSpritePitchTexels) * scale_;
    const float row_y = strip_y - static_cast<float>(vitals::kGapAboveHotbar +
                                                     vitals::kSpriteTexels) * scale_;
    const float texel = size / static_cast<float>(vitals::kSpriteTexels);
    uint8_t mask[vitals::kSpriteTexels * vitals::kSpriteTexels]{};
    farlands::ui::shatter::fill_mask(mask, static_cast<int32_t>(sizeof mask));
    // The row breaks onto the bar: a shard lands on its top edge and settles there, which is
    // where the hearts stood and what the game's own shatter leaves.
    shatter_.floor_y = strip_y;
    // ONE strength for the whole death, from the blow that took the last heart: the game rolls
    // once per hit, so the ten hearts do not each throw their own way. A bigger blow throws
    // the shards further as well as keeping them longer.
    const int32_t damage = last_hit_damage_;
    const float reach =
        1.0f + 0.10f * static_cast<float>(std::min(std::max(damage, 1), 20) - 1);
    const float strength = farlands::ui::shatter::roll_strength(shatter_, reach);
    // The hearts are one colour each in V1's batch, so a shard takes the heart's own red or
    // the empty heart's grey; the game reads the art's pixels, which V1's batch cannot.
    for (int32_t index = 0; index < vitals::kHeartCount; ++index) {
        const bool full = vitals::heart_state(health_for_hurt_, index) == vitals::Heart::kFull;
        const uint8_t ink[4] = {full ? static_cast<uint8_t>(255) : static_cast<uint8_t>(110),
                                full ? static_cast<uint8_t>(72) : static_cast<uint8_t>(110),
                                full ? static_cast<uint8_t>(72) : static_cast<uint8_t>(110),
                                255};
        farlands::ui::shatter::burst_mask(shatter_, mask, vitals::kSpriteTexels,
                                          vitals::kSpriteTexels, strip_x + pitch * index,
                                          row_y, texel, ink, nullptr, strength, 1.0f);
    }
}

void Hud::draw_shatter() {
    for (int32_t i = 0; i < shatter_.count; ++i) {
        const farlands::ui::shatter::Shard& shard = shatter_.shards[i];
        ui_.add_rect(shard.x, shard.y, shard.size, shard.size,
                     to_ui(shard, farlands::ui::shatter::fade_of(shard)));
    }
}

void Hud::draw_reticle_card(VkExtent2D extent) {
    if (!menu_.is_open() || std::string(menu_.page_title()) != "Gui") return;
    const auto number = [this](const char* key, double fallback) {
        const double value = menu_.value_of(key);
        return value == value ? value : fallback;
    };
    VoxelEngine::crosshair_preview::Settings settings;
    settings.cross_on = number("cross_enabled", 1.0) != 0.0;
    settings.thickness = static_cast<int32_t>(number("cross_thickness", 2.0));
    settings.segment = static_cast<int32_t>(number("cross_length", 9.0));
    settings.gap = static_cast<int32_t>(number("cross_spacing", 0.0));
    settings.top_line = number("top_line_enabled", 1.0) != 0.0;
    settings.dot_on = number("dot_enabled", 0.0) != 0.0;
    settings.dot_size = static_cast<int32_t>(number("dot_size", 3.0));
    settings.cross_degrees = number("cross_rotation", 0.0);
    settings.dot_degrees = number("dot_rotation", 0.0);
    settings.dot_reference = number("cross_dot_collision", 1.0) != 0.0;

    const int32_t side = static_cast<int32_t>(
        static_cast<float>(VoxelEngine::crosshair_preview::kCardUnits) * scale_);
    if (side <= 0 || extent.width < static_cast<uint32_t>(side + 16)) return;
    const int32_t x = static_cast<int32_t>(extent.width) - side - static_cast<int32_t>(8 * scale_);
    const int32_t y = static_cast<int32_t>(8 * scale_);

    const int64_t signature = VoxelEngine::crosshair_preview::signature(settings, side);
    if (signature != reticle_signature_) {
        reticle_signature_ = signature;
        const VoxelEngine::CrosshairShape shape =
            VoxelEngine::crosshair_preview::shape_in(x, y, side, settings);
        std::printf("[v1] crosshair preview: signature %lld, %d spans, %d px arms, dot %s\n",
                    static_cast<long long>(signature), shape.span_count, shape.thickness,
                    shape.has_dot ? "on" : "off");
        std::fflush(stdout);
    }

    ui_.add_rect(static_cast<float>(x), static_cast<float>(y), static_cast<float>(side),
                 static_cast<float>(side), UiColour{10, 12, 16, 210});
    const float edge = scale_;
    ui_.add_rect(static_cast<float>(x), static_cast<float>(y), static_cast<float>(side), edge,
                 UiColour{70, 74, 86, 230});
    ui_.add_rect(static_cast<float>(x), static_cast<float>(y + side) - edge,
                 static_cast<float>(side), edge, UiColour{70, 74, 86, 230});
    ui_.add_rect(static_cast<float>(x), static_cast<float>(y), edge, static_cast<float>(side),
                 UiColour{70, 74, 86, 230});
    ui_.add_rect(static_cast<float>(x + side) - edge, static_cast<float>(y), edge,
                 static_cast<float>(side), UiColour{70, 74, 86, 230});

    const VoxelEngine::CrosshairShape shape =
        VoxelEngine::crosshair_preview::shape_in(x, y, side, settings);
    const uint8_t alpha = 235;
    for (int32_t i = 0; i < shape.span_count && i < 4; ++i) {
        const VoxelEngine::CrosshairSpan& span = shape.spans[i];
        const float thickness = static_cast<float>(shape.thickness);
        // A turned span is drawn where its own two ends are, unrotated: V1's batch has no
        // rotated quad, and the row says so.
        float left = static_cast<float>(span.x0 < span.x1 ? span.x0 : span.x1);
        float top = static_cast<float>(span.y0 < span.y1 ? span.y0 : span.y1);
        float w = static_cast<float>(std::abs(span.x1 - span.x0));
        float h = static_cast<float>(std::abs(span.y1 - span.y0));
        if (w < thickness) {
            left -= (thickness - w) * 0.5f;
            w = thickness;
        }
        if (h < thickness) {
            top -= (thickness - h) * 0.5f;
            h = thickness;
        }
        ui_.add_rect(left, top, w, h, UiColour{235, 235, 235, alpha});
    }
    if (shape.has_dot) {
        ui_.add_rect(static_cast<float>(shape.dot_x) -
                         static_cast<float>(shape.dot_size - shape.thickness) * 0.5f,
                     static_cast<float>(shape.dot_y) -
                         static_cast<float>(shape.dot_size - shape.thickness) * 0.5f,
                     static_cast<float>(shape.dot_size), static_cast<float>(shape.dot_size),
                     UiColour{235, 235, 235, alpha});
    }
}

int run_ui_rules_demo() {
    // The compass: every letter at its own bearing, which is the one number the readout turns.
    for (int32_t i = 0; i < farlands::ui::compass::kDirectionCount; ++i) {
        const double bearing = static_cast<double>(i) * 45.0;
        std::printf("[v1] compass: %-2s at %5.1f degrees\n",
                    farlands::ui::compass::letter_for_bearing(bearing), bearing);
    }
    std::printf("[v1] compass: poll every %.2f s, hidden by chat %d, pack %d, settings %d, table %d\n",
                farlands::ui::compass::kPollInterval,
                farlands::ui::compass::menus_block(true, false, false, false),
                farlands::ui::compass::menus_block(false, true, false, false),
                farlands::ui::compass::menus_block(false, false, true, false),
                farlands::ui::compass::menus_block(false, false, false, true));

    // The tooltip: one line and two, beside a pointer and in the corner.
    {
        const farlands::ui::tooltip::Box one = farlands::ui::tooltip::size_of(1, 40.0, 2.0);
        const farlands::ui::tooltip::Box placed =
            farlands::ui::tooltip::place(one, 100.0, 200.0, 800.0, 600.0, 2.0);
        const farlands::ui::tooltip::Box corner =
            farlands::ui::tooltip::place(one, 790.0, 5.0, 800.0, 600.0, 2.0);
        std::printf("[v1] tooltip: one line %.0fx%.0f at %.0f,%.0f; at the corner %.0f,%.0f; "
                    "two lines %.0f tall, alpha %.2f\n",
                    one.w, one.h, placed.x, placed.y, corner.x, corner.y,
                    farlands::ui::tooltip::size_of(2, 40.0, 2.0).h,
                    farlands::ui::tooltip::kAlpha);
    }

    // The curtain: the lattice for the default window, and how long the top row waits.
    {
        double jitter[12 * 96]{};
        farlands::ui::curtain::Cell cells[12 * 96]{};
        const int32_t count =
            farlands::ui::curtain::build_lattice(cells, 12 * 96, 1152.0f, 648.0f, jitter);
        std::printf("[v1] curtain: %d x %d lattice, %d squares of %.0f px, top row waits %.3f s, "
                    "bottom row %.3f s\n",
                    farlands::ui::curtain::kColumns,
                    farlands::ui::curtain::row_count(1152.0f, 648.0f), count,
                    farlands::ui::curtain::cell_side(1152.0f),
                    static_cast<double>(cells[0].delay),
                    static_cast<double>(cells[count - 1].delay));
    }

    // A burst: one square per texel of an 8x8 icon, thrown and dropped for a second.
    {
        uint8_t mask[8 * 8]{};
        farlands::ui::shatter::fill_mask(mask, 64);
        const uint8_t ink[4] = {200, 40, 40, 255};
        farlands::ui::shatter::Burst burst;
        burst.seed = 0x5EED1234u;
        farlands::ui::shatter::burst_mask(burst, mask, 8, 8, 100.0f, 100.0f, 2.0f, ink,
                                          nullptr, 0.0f, 1.0f);
        const float first_y = burst.shards[0].vy;
        int32_t frames = 0;
        while (farlands::ui::shatter::advance(burst, 1.0 / 60.0) && frames < 600) ++frames;
        std::printf("[v1] shatter: 64 texels -> 64 shards, first lift %.1f, in the air for %d "
                    "frames of 1/60 s\n",
                    static_cast<double>(first_y), frames);
    }

    // The reticle card: its spans and its signature, at the HUD's own scale.
    {
        VoxelEngine::crosshair_preview::Settings settings;
        const int32_t side = 64 * 3;
        const VoxelEngine::CrosshairShape shape =
            VoxelEngine::crosshair_preview::shape_in(0, 0, side, settings);
        std::printf("[v1] reticle: %d spans, %d px arms, %d px gap, signature %lld\n",
                    shape.span_count, shape.thickness, settings.gap,
                    static_cast<long long>(
                        VoxelEngine::crosshair_preview::signature(settings, side)));
    }

    // The plate: its grid, its first lift, carried right for a tenth of a second.
    {
        farlands::ui::title_wind::Wind wind;
        farlands::ui::title_wind::build(wind, 1152.0f, 648.0f);
        wind.scale = 3.0f;
        farlands::ui::title_wind::advance(wind, 0.1);
        const farlands::ui::title_wind::Lift lift =
            wind.lift_count > 0 ? wind.lifts[0] : farlands::ui::title_wind::Lift{};
        std::printf("[v1] title: scrim %d x %d squares at %.0f px, %d lift, from %.0f,%.0f at "
                    "%.0f px/s\n",
                    wind.grid_w, wind.grid_h, static_cast<double>(wind.cell), wind.lift_count,
                    static_cast<double>(lift.x), static_cast<double>(lift.y),
                    static_cast<double>(lift.vx));
    }
    std::fflush(stdout);
    return 0;
}

void Hud::draw_overlays(VkExtent2D extent) {
    // The Tools page and its three makers, while one is open: the game's rows, cards and panels
    // over the world, each a screen of its own.
    draw_tools_screen(ui_, extent, scale_);
    draw_block_gallery(ui_, extent, scale_);
    draw_skin_maker(ui_, extent, scale_);
    draw_liquid_lab(ui_, extent, scale_);
    draw_shatter();
    // The F12 pose adjuster's line, while it is up: the game's own panel, one line of it.
    draw_pose_tune(extent);
    draw_tooltip(extent);
    draw_reticle_card(extent);
    draw_compass(extent);
}

} // namespace detail
} // namespace vk1
