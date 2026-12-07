// The native crafting table's bindings, lifecycle, input gates, frame body and the
// pixels its slots throw when they empty. The drawing is in
// crafting_table_menu_draw.cpp and the container's own interactions (clicks, drags,
// transfers, the 3x3 grid) in crafting_table_menu_slots.cpp.

#include "godot_bindings/crafting_table_menu.hpp"

#include "godot_bindings/block_icon_art.hpp"
#include "godot_bindings/player_controller.hpp"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

// Fill-key colours: a pixel within the tolerance of its slot's fill base is the slot's
// background and is lightened on hover; everything else is the frame or the bevel and is
// copied untouched.
Color fill_base() {
    return Color(0.494, 0.490, 0.490); // #7e7d7d
}

Color craft_fill_base() {
    return Color(0.501961, 0.325490, 0.168627); // #80532b
}

Color out_fill_base() {
    return Color(0.501961, 0.325490, 0.172549); // #80532c
}

Ref<Script> load_script(const char* path) {
    return Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
}

} // namespace

CraftingTableMenu::CraftingTableMenu() {
    ui_shatter_script_ = load_script("res://scripts/ui_shatter.gd");
    font_ = ResourceLoader::get_singleton()->load("res://assets/fonts/munro.ttf");
    if (ui_shatter_script_.is_valid()) {
        shards_ = Ref<RefCounted>(Object::cast_to<RefCounted>(ui_shatter_script_->call("new")));
    }
}

void CraftingTableMenu::_bind_methods() {
    ClassDB::bind_method(D_METHOD("open_menu"), &CraftingTableMenu::open_menu);
    ClassDB::bind_method(D_METHOD("close_menu"), &CraftingTableMenu::close_menu);
    ClassDB::bind_method(D_METHOD("_on_died"), &CraftingTableMenu::on_died);

    ClassDB::bind_method(D_METHOD("get_selected_slot"), &CraftingTableMenu::get_selected_slot);
    ClassDB::bind_method(D_METHOD("set_selected_slot", "value"),
                         &CraftingTableMenu::set_selected_slot);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "selected_slot"), "set_selected_slot",
                 "get_selected_slot");

    ClassDB::bind_method(D_METHOD("get_is_open"), &CraftingTableMenu::get_is_open);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_open"), "", "get_is_open");

    ClassDB::bind_method(D_METHOD("get_hovered_slot"), &CraftingTableMenu::get_hovered_slot);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "hovered_slot"), "", "get_hovered_slot");

    ClassDB::bind_method(D_METHOD("get_held_block_id"), &CraftingTableMenu::get_held_block_id);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "held_block_id"), "", "get_held_block_id");
    ClassDB::bind_method(D_METHOD("get_held_count"), &CraftingTableMenu::get_held_count);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "held_count"), "", "get_held_count");

    ClassDB::bind_method(D_METHOD("get_craft_ids"), &CraftingTableMenu::get_craft_ids);
    ClassDB::bind_method(D_METHOD("set_craft_ids", "value"), &CraftingTableMenu::set_craft_ids);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "craft_ids"), "set_craft_ids", "get_craft_ids");
    ClassDB::bind_method(D_METHOD("get_craft_counts"), &CraftingTableMenu::get_craft_counts);
    ClassDB::bind_method(D_METHOD("set_craft_counts", "value"),
                         &CraftingTableMenu::set_craft_counts);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "craft_counts"), "set_craft_counts",
                 "get_craft_counts");

    ClassDB::bind_method(D_METHOD("get_craft_result_id"), &CraftingTableMenu::get_craft_result_id);
    ClassDB::bind_method(D_METHOD("set_craft_result_id", "value"),
                         &CraftingTableMenu::set_craft_result_id);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "craft_result_id"), "set_craft_result_id",
                 "get_craft_result_id");
    ClassDB::bind_method(D_METHOD("get_craft_result_count"),
                         &CraftingTableMenu::get_craft_result_count);
    ClassDB::bind_method(D_METHOD("set_craft_result_count", "value"),
                         &CraftingTableMenu::set_craft_result_count);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "craft_result_count"), "set_craft_result_count",
                 "get_craft_result_count");

    ClassDB::bind_method(D_METHOD("get_hovered_craft"), &CraftingTableMenu::get_hovered_craft);
    ClassDB::bind_method(D_METHOD("set_hovered_craft", "value"),
                         &CraftingTableMenu::set_hovered_craft);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_hovered_craft"), "set_hovered_craft",
                 "get_hovered_craft");

    ClassDB::bind_method(D_METHOD("get_drag_button"), &CraftingTableMenu::get_drag_button);
    ClassDB::bind_method(D_METHOD("set_drag_button", "value"),
                         &CraftingTableMenu::set_drag_button);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_drag_button"), "set_drag_button",
                 "get_drag_button");
    ClassDB::bind_method(D_METHOD("get_drag_shift"), &CraftingTableMenu::get_drag_shift);
    ClassDB::bind_method(D_METHOD("set_drag_shift", "value"), &CraftingTableMenu::set_drag_shift);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_drag_shift"), "set_drag_shift", "get_drag_shift");

    ClassDB::bind_method(D_METHOD("get_seen_ids"), &CraftingTableMenu::get_seen_ids);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_seen_ids"), "", "get_seen_ids");
    ClassDB::bind_method(D_METHOD("get_seen_counts"), &CraftingTableMenu::get_seen_counts);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_seen_counts"), "", "get_seen_counts");

    ClassDB::bind_method(D_METHOD("get_menu_texture"), &CraftingTableMenu::get_menu_texture);
    ClassDB::bind_method(D_METHOD("set_menu_texture", "texture"),
                         &CraftingTableMenu::set_menu_texture);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "menu_texture", PROPERTY_HINT_RESOURCE_TYPE,
                              "Texture2D"),
                 "set_menu_texture", "get_menu_texture");
    ClassDB::bind_method(D_METHOD("get_shards"), &CraftingTableMenu::get_shards);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_shards"), "", "get_shards");

    ClassDB::bind_method(D_METHOD("step", "delta"), &CraftingTableMenu::step);
    ClassDB::bind_method(D_METHOD("handle_input", "event"), &CraftingTableMenu::handle_input);
    ClassDB::bind_method(D_METHOD("handle_gui_input", "event"),
                         &CraftingTableMenu::handle_gui_input);

    ClassDB::bind_method(D_METHOD("_refresh_craft_result"), &CraftingTableMenu::refresh_craft_result);
    ClassDB::bind_method(D_METHOD("_is_holding"), &CraftingTableMenu::is_holding);
    ClassDB::bind_method(D_METHOD("_slot_at_position", "position"),
                         &CraftingTableMenu::slot_at_position);
    ClassDB::bind_method(D_METHOD("_craft_slot_at_position", "position"),
                         &CraftingTableMenu::craft_slot_at_position);
    ClassDB::bind_method(D_METHOD("_slot_screen_rect", "slot", "texture_x", "texture_y"),
                         &CraftingTableMenu::slot_screen_rect);
    ClassDB::bind_method(D_METHOD("_craft_slot_rect", "cell", "origin"),
                         &CraftingTableMenu::craft_slot_rect);
}

void CraftingTableMenu::_ready() {
    menu_texture_ = ResourceLoader::get_singleton()->load("res://assets/textures/gui/crafting_table.png");
    set_texture_filter(Control::TEXTURE_FILTER_NEAREST);
    hover_texture_ = build_hover_texture(kGridLeft, kMainGridTop, kSlotSizePx, kSlotSizePx,
                                         fill_base());
    craft_hover_texture_ = build_hover_texture(kCraftGridTx[0][0], kCraftGridTx[0][1],
                                               kSlotSizePx, kSlotSizePx, craft_fill_base());
    out_hover_texture_ = build_hover_texture(kOutTxX, kOutTxY, kOutSize, kOutSize,
                                             out_fill_base());

    player_ = get_node_or_null("/root/Main/Player");
    player_native_ = player_ == nullptr ? nullptr
                                        : Object::cast_to<PlayerController>(player_);
    ui_scale_node_ = get_node_or_null("/root/UIScale");
    if (player_ != nullptr) {
        if (player_->has_signal("crafting_table_used")) {
            player_->connect("crafting_table_used", Callable(this, "open_menu"));
        }
        if (player_->has_signal("died")) {
            player_->connect("died", Callable(this, "_on_died"));
        }
    }
    // A native `_input` is dispatched only while input processing is on; the script got
    // that from defining the method.
    set_process_input(true);
    hide();
}

Ref<Texture2D> CraftingTableMenu::build_hover_texture(int32_t tx_x, int32_t tx_y, int32_t w,
                                                      int32_t h, const Color& base) const {
    // A pixel copy of the real slot, recoloured: only the fill is lightened, so the frame
    // and the bevel ring outside it stay exactly as the atlas drew them. Grey stays grey
    // and the crafting brown stays brown, because the pixel's own colour is lightened.
    if (menu_texture_.is_null()) {
        return Ref<Texture2D>();
    }
    const Ref<Image> image = menu_texture_->get_image();
    if (image.is_null()) {
        return Ref<Texture2D>();
    }
    const Ref<Image> out = Image::create(w, h, false, Image::FORMAT_RGBA8);
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            const Color pixel = image->get_pixel(tx_x + x, tx_y + y);
            out->set_pixel(x, y,
                           is_fill_pixel(pixel, base, kFillTolerance) ? pixel.lightened(kHoverLighten)
                                                                     : pixel);
        }
    }
    return ImageTexture::create_from_image(out);
}

bool CraftingTableMenu::is_fill_pixel(const Color& pixel, const Color& base, double tolerance) {
    return std::abs(pixel.r - base.r) <= tolerance && std::abs(pixel.g - base.g) <= tolerance &&
           std::abs(pixel.b - base.b) <= tolerance;
}

void CraftingTableMenu::_input(const Ref<InputEvent>& event) {
    // While chat or settings is open, keys belong to those overlays.
    if (player_native_ != nullptr &&
        (player_native_->is_chat_open() || player_native_->is_settings_open())) {
        return;
    }
    if (!is_open_ || event.is_null()) {
        return;
    }
    // Vanilla container behaviour: E and Escape both close the table menu.
    if (event->is_action_pressed("toggle_inventory") || event->is_action_pressed("ui_cancel")) {
        close_menu();
        get_viewport()->set_input_as_handled();
    }
}

void CraftingTableMenu::open_menu() {
    if (is_open_) {
        return;
    }
    is_open_ = true;
    hovered_slot_ = -1;
    hovered_craft_ = -1;
    refresh_craft_result();
    show();
    if (player_ != nullptr) {
        player_->call("set_table_menu_open", true);
    }
    queue_redraw();
}

void CraftingTableMenu::close_menu() {
    if (!is_open_) {
        return;
    }
    is_open_ = false;
    // A drag must not survive a close and reopen: its armed button would fire again on
    // the first slot the pointer crossed.
    drag_button_ = -1;
    drag_shift_ = false;
    drag_last_slot_ = -1;
    drag_last_craft_ = -1;
    hovered_craft_ = -1;
    hide();
    if (player_ != nullptr) {
        player_->call("set_table_menu_open", false);
    }
    queue_redraw();
}

void CraftingTableMenu::on_died() {
    // Death closes the container like vanilla; the cursor and grid stacks stay parked
    // GUI-side, because the inventory is kept on death here.
    if (is_open_) {
        close_menu();
    }
}

void CraftingTableMenu::_process(double delta) {
    // The held stack follows the mouse, so the frame stays dirty while one is held.
    if (is_open_ && is_holding()) {
        queue_redraw();
    }
    if (!is_open_) {
        // Nothing is drawn while the menu is shut, so a stack spent in the meantime is
        // only remembered, not thrown.
        if (shards_.is_valid()) {
            shards_->call("clear");
        }
        track_slots(false);
        return;
    }
    if (track_slots(true)) {
        queue_redraw();
    }
    // The shards are moving for as long as they exist, so their fall alone keeps the
    // redraw gate open.
    if (shards_.is_valid() && static_cast<bool>(shards_->call("advance", delta))) {
        queue_redraw();
    }
}

bool CraftingTableMenu::track_slots(bool spend) {
    if (static_cast<int32_t>(seen_counts_.size()) != kTotalSlots) {
        seen_counts_.assign(kTotalSlots, -1);
        seen_ids_.assign(kTotalSlots, -1);
    }
    bool changed = false;
    for (int32_t i = 0; i < kTotalSlots; ++i) {
        const int32_t block_id = slot_block_id(i);
        const int32_t count = slot_count(i);
        if (block_id != seen_ids_[i] || count != seen_counts_[i]) {
            if (spend && seen_counts_[i] > 0 && count == 0 && seen_ids_[i] > 0) {
                spend_slot(i, seen_ids_[i]);
            }
            seen_ids_[i] = block_id;
            seen_counts_[i] = count;
            changed = true;
        }
    }
    return changed;
}

void CraftingTableMenu::spend_slot(int32_t slot, int32_t block_id) {
    if (menu_texture_.is_null() || shards_.is_null()) {
        return;
    }
    const Dictionary pixels = BlockIconArt::pixels(block_id);
    const PackedByteArray mask = pixels.get("mask", PackedByteArray());
    if (mask.is_empty()) {
        return;
    }
    const double scale = ui_scale();
    const Vector2 origin = panel_origin();
    const Rect2 rect = slot_screen_rect(slot, origin.x, origin.y);
    // This is the same moment as the inventory's own quiet throw -- the grid here is an
    // inventory grid -- so it throws at the shatter's own strength.
    burst_from(pixels, BlockIconArt::icon_rect(rect, scale), scale, kSpendIntensity,
               box_surface(rect));
}

void CraftingTableMenu::spend_craft_cell(int32_t cell, int32_t block_id) {
    if (menu_texture_.is_null() || shards_.is_null()) {
        return;
    }
    const Dictionary pixels = BlockIconArt::pixels(block_id);
    const PackedByteArray mask = pixels.get("mask", PackedByteArray());
    if (mask.is_empty()) {
        return;
    }
    const double scale = ui_scale();
    const Vector2 origin = panel_origin();
    const Rect2 rect = craft_slot_rect(cell, origin);
    // An input cell's debris lands on the grid it is drawn in; the output preview is
    // outside that grid, so its own cell is its floor.
    const Rect2 landing = cell == kCraftCells ? rect : craft_grid_bounds(origin);
    burst_from(pixels, BlockIconArt::icon_rect(rect, scale), scale, 1.0, box_surface(landing));
}

void CraftingTableMenu::burst_from(const Dictionary& pixels, const Rect2& icon, double scale,
                                   double intensity, const Variant& surface) {
    if (shards_.is_null()) {
        return;
    }
    shards_->call("burst", pixels.get("mask", PackedByteArray()),
                  pixels.get("art", Vector2i()), icon.position, scale, Color(1, 1, 1, 1), 0.0,
                  pixels.get("colours", PackedColorArray()), intensity, surface);
}

// The script wrote `UIShatter.Surface.box(...)`. The inner class is a constant on the
// same script, so it is fetched as an object and its static box() called: the helper
// sees exactly the surface type it saw before.
Variant CraftingTableMenu::box_surface(const Rect2& rect) {
    if (ui_shatter_script_.is_null()) {
        return Variant();
    }
    Variant surface_type = ui_shatter_script_->get("Surface");
    return surface_type.call("box", rect);
}

Array CraftingTableMenu::get_craft_ids() const {
    Array out;
    for (int32_t i = 0; i < kCraftCells; ++i) {
        out.push_back(craft_ids_[static_cast<size_t>(i)]);
    }
    return out;
}

void CraftingTableMenu::set_craft_ids(const Array& value) {
    for (int32_t i = 0; i < kCraftCells; ++i) {
        craft_ids_[static_cast<size_t>(i)] =
            i < value.size() ? static_cast<int32_t>(value[i]) : 0;
    }
}

Array CraftingTableMenu::get_craft_counts() const {
    Array out;
    for (int32_t i = 0; i < kCraftCells; ++i) {
        out.push_back(craft_counts_[static_cast<size_t>(i)]);
    }
    return out;
}

void CraftingTableMenu::set_craft_counts(const Array& value) {
    for (int32_t i = 0; i < kCraftCells; ++i) {
        craft_counts_[static_cast<size_t>(i)] =
            i < value.size() ? static_cast<int32_t>(value[i]) : 0;
    }
}

Array CraftingTableMenu::get_seen_ids() const {
    Array out;
    for (const int32_t id : seen_ids_) {
        out.push_back(id);
    }
    return out;
}

Array CraftingTableMenu::get_seen_counts() const {
    Array out;
    for (const int32_t count : seen_counts_) {
        out.push_back(count);
    }
    return out;
}

PackedInt32Array CraftingTableMenu::craft_id_grid() const {
    PackedInt32Array grid;
    grid.resize(kCraftCells);
    for (int32_t i = 0; i < kCraftCells; ++i) {
        grid[i] = craft_ids_[static_cast<size_t>(i)];
    }
    return grid;
}

PackedInt32Array CraftingTableMenu::craft_count_grid() const {
    PackedInt32Array grid;
    grid.resize(kCraftCells);
    for (int32_t i = 0; i < kCraftCells; ++i) {
        grid[i] = craft_counts_[static_cast<size_t>(i)];
    }
    return grid;
}
