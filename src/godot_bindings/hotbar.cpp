// The native hotbar's bindings, frame body, redraw gate and input. The drawing
// lives in hotbar_draw.cpp; the two effects are the same GDScript helpers the
// script called, handed the same arguments through Object::call.

#include "godot_bindings/hotbar.hpp"

#include "godot_bindings/player_controller.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_with_modifiers.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

// Fill-key colours: pixels near FILL_BASE (including dithered variants) become
// FILL_HIGHLIGHT; everything else is copied untouched.
constexpr double kFillTolerance = 0.012;

Ref<Script> load_script(const char* path) {
    return Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
}

}  // namespace

Hotbar::Hotbar() {
    last_ids_.fill(-1);
    last_counts_.fill(-1);
    slot_pop_.resize(HotbarDetail::kHotbarSize);
    item_names_script_ = load_script("res://scripts/item_names.gd");
    ui_shatter_script_ = load_script("res://scripts/ui_shatter.gd");
    ui_icon_throw_script_ = load_script("res://scripts/ui_icon_throw.gd");
    block_icon_script_ = load_script("res://scripts/block_icon_art.gd");
    font_ = ResourceLoader::get_singleton()->load("res://assets/fonts/munro.ttf");
    if (ui_shatter_script_.is_valid()) {
        shards_ = Ref<RefCounted>(
            Object::cast_to<RefCounted>(ui_shatter_script_->call("new")));
    }
    if (ui_icon_throw_script_.is_valid()) {
        thrown_ = Ref<RefCounted>(
            Object::cast_to<RefCounted>(ui_icon_throw_script_->call("new")));
    }
}

void Hotbar::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_player_controller"), &Hotbar::get_player_controller);
    ClassDB::bind_method(D_METHOD("set_player_controller", "player"), &Hotbar::set_player_controller);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player_controller"), "set_player_controller",
                 "get_player_controller");

    ClassDB::bind_method(D_METHOD("get_hotbar_texture"), &Hotbar::get_hotbar_texture);
    ClassDB::bind_method(D_METHOD("set_hotbar_texture", "texture"), &Hotbar::set_hotbar_texture);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "hotbar_texture", PROPERTY_HINT_RESOURCE_TYPE,
                              "Texture2D"),
                 "set_hotbar_texture", "get_hotbar_texture");

    ClassDB::bind_method(D_METHOD("get_shards"), &Hotbar::get_shards);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_shards"), "", "get_shards");
    ClassDB::bind_method(D_METHOD("get_thrown"), &Hotbar::get_thrown);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_thrown"), "", "get_thrown");

    ClassDB::bind_method(D_METHOD("get_name_text"), &Hotbar::get_name_text);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_name_text"), "", "get_name_text");
    ClassDB::bind_method(D_METHOD("get_name_time"), &Hotbar::get_name_time);
    ClassDB::bind_method(D_METHOD("set_name_time", "time"), &Hotbar::set_name_time);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_name_time"), "set_name_time", "get_name_time");
    ClassDB::bind_method(D_METHOD("get_last_selected"), &Hotbar::get_last_selected);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_last_selected"), "", "get_last_selected");
    ClassDB::bind_method(D_METHOD("get_last_ids"), &Hotbar::get_last_ids);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_last_ids"), "", "get_last_ids");
    ClassDB::bind_method(D_METHOD("get_last_counts"), &Hotbar::get_last_counts);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_last_counts"), "", "get_last_counts");
    ClassDB::bind_method(D_METHOD("get_slot_pop"), &Hotbar::get_slot_pop);
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "_slot_pop"), "", "get_slot_pop");
    ClassDB::bind_method(D_METHOD("get_name_font_units"), &Hotbar::get_name_font_units);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "NAME_FONT_UNITS"), "", "get_name_font_units");

    ClassDB::bind_method(D_METHOD("step", "delta"), &Hotbar::step);
    ClassDB::bind_method(D_METHOD("handle_input", "event"), &Hotbar::handle_input);
    ClassDB::bind_method(D_METHOD("_drop_selected", "all"), &Hotbar::drop_selected);
    ClassDB::bind_method(D_METHOD("_slot_icon_rect", "slot", "ui_scale"),
                         &Hotbar::slot_icon_rect);
    ClassDB::bind_method(D_METHOD("_panel_rect", "ui_scale"), &Hotbar::panel_rect);
    ClassDB::bind_method(D_METHOD("_announce_selection", "slot"), &Hotbar::announce_selection);
    ClassDB::bind_method(D_METHOD("_name_alpha"), &Hotbar::name_alpha);
    ClassDB::bind_method(D_METHOD("_needs_redraw"), &Hotbar::needs_redraw);
    ClassDB::bind_method(D_METHOD("_on_item_swapped", "slot"), &Hotbar::on_item_swapped);
}

void Hotbar::_ready() {
    hotbar_texture_ = ResourceLoader::get_singleton()->load("res://assets/textures/gui/hotbar.png");
    slot_pop_.resize(HotbarDetail::kHotbarSize);
    player_controller_ = get_node_or_null("/root/Main/Player");
    player_native_ = Object::cast_to<PlayerController>(player_controller_);
    items_ = find_dropped_items();
    ui_scale_node_ = get_node_or_null("/root/UIScale");
    if (player_controller_ != nullptr && player_controller_->has_signal("item_swapped")) {
        player_controller_->connect("item_swapped",
                                    Callable(this, "_on_item_swapped"));
    }
    set_texture_filter(Control::TEXTURE_FILTER_NEAREST);
    // The script's _input is registered by the engine because the method exists;
    // native _input is enabled explicitly so the dispatch cannot depend on that.
    set_process_input(true);
    build_fill_highlight_texture();
}

void Hotbar::set_player_controller(Node* player) {
    player_controller_ = player;
    player_native_ = Object::cast_to<PlayerController>(player);
}

void Hotbar::set_hotbar_texture(const Ref<Texture2D>& texture) {
    hotbar_texture_ = texture;
    build_fill_highlight_texture();
}

void Hotbar::build_fill_highlight_texture() {
    // Recolour the selected slot from a pixel copy of the real art: only pixels
    // matching the #262505 fill (including dithered near-variants) become
    // #3a3907, so bevel corners and other non-fill texels stay exactly as-is.
    if (hotbar_texture_.is_null()) {
        highlight_texture_ = Ref<Texture2D>();
        return;
    }
    const Ref<Image> image = hotbar_texture_->get_image();
    if (image.is_null()) {
        highlight_texture_ = Ref<Texture2D>();
        return;
    }
    const Ref<Image> out = Image::create(HotbarDetail::kSlotFillSize,
                                         HotbarDetail::kSlotFillSize, false,
                                         Image::FORMAT_RGBA8);
    const Color base(0.149, 0.145, 0.0196);
    const Color highlight(0.227, 0.224, 0.027);
    for (int y = 0; y < HotbarDetail::kSlotFillSize; ++y) {
        for (int x = 0; x < HotbarDetail::kSlotFillSize; ++x) {
            const Color pixel = image->get_pixel(HotbarDetail::kSlotFillX + x,
                                                 HotbarDetail::kSlotFillY + y);
            out->set_pixel(x, y,
                           is_fill_pixel(pixel, base, kFillTolerance) ? highlight : pixel);
        }
    }
    highlight_texture_ = ImageTexture::create_from_image(out);
}

bool Hotbar::is_fill_pixel(const Color& pixel, const Color& base, double tolerance) {
    return std::abs(pixel.r - base.r) <= tolerance && std::abs(pixel.g - base.g) <= tolerance &&
           std::abs(pixel.b - base.b) <= tolerance;
}

void Hotbar::_process(double delta) {
    if (needs_redraw_body()) {
        queue_redraw();
    }
    // The name is a clock of its own: it keeps the redraw gate open until it is
    // gone, or the bar would freeze with the last name still on it.
    if (name_time_ > 0.0) {
        name_time_ = std::max(0.0, name_time_ - delta);
        queue_redraw();
    }
    // Both advance every frame: no short-circuit, or one effect would freeze
    // behind the other's answer.
    bool falling = advance_shards(delta);
    falling = advance_thrown(delta) || falling;
    for (int i = 0; i < HotbarDetail::kHotbarSize; ++i) {
        if (slot_pop_[i] > 0.0f) {
            slot_pop_[i] = static_cast<float>(
                std::max(0.0, static_cast<double>(slot_pop_[i]) - delta / HotbarDetail::kPopTime));
            falling = true;
        }
    }
    if (falling) {
        queue_redraw();
    }
}

bool Hotbar::advance_shards(double delta) {
    if (shards_.is_null()) {
        return false;
    }
    return static_cast<bool>(shards_->call("advance", delta));
}

bool Hotbar::advance_thrown(double delta) {
    if (thrown_.is_null()) {
        return false;
    }
    return static_cast<bool>(thrown_->call("advance", delta));
}

bool Hotbar::needs_redraw() {
    return needs_redraw_body();
}

bool Hotbar::needs_redraw_body() {
    if (player_controller_ == nullptr) {
        return false;
    }
    // One check's worth of state change: the id is already written when the
    // signal fires, so the next check is the one that sees it. Read once and
    // cleared, so a swap that changes nothing cannot silence a later change.
    const int32_t swap_slot = state_swap_slot_;
    state_swap_slot_ = -1;
    const double scale = ui_scale();
    if (get_size() != last_size_ || !Math::is_equal_approx(scale, last_ui_scale_)) {
        last_size_ = get_size();
        last_ui_scale_ = scale;
        return true;
    }
    const int32_t selected = selected_slot();
    if (selected != last_selected_) {
        // The first look at the bar is not a selection -- it is the bar being
        // found -- so the slot the game starts on does not introduce itself.
        if (last_selected_ >= 0) {
            announce_selection(selected);
        }
        last_selected_ = selected;
        return true;
    }
    for (int i = 0; i < HotbarDetail::kHotbarSize; ++i) {
        const int32_t id = slot_block_id(i);
        const int32_t count = slot_count(i);
        // A slot refilled before its emptied frame came round is not a throw any
        // more: forget it, so the next real spend still comes apart.
        if (count > 0) {
            thrown_out_.erase(i);
        }
        if (id != last_ids_[i] || count != last_counts_[i]) {
            if (i == swap_slot) {
                // The same item in its other state: nothing arrived, nothing
                // was spent, so no pop and no name -- take the new id quietly.
                last_ids_[i] = id;
                last_counts_[i] = count;
                return true;
            }
            // More of it than there was: something ARRIVED in this slot, so its
            // icon plays the arrival pop. `last_counts_` starts at -1, which is
            // what makes the first look at a slot (a loaded inventory) not one.
            if (count > last_counts_[i] && last_counts_[i] >= 0) {
                slot_pop_[i] = 1.0f;
            }
            // The last of a stack going is the item being spent: the icon it
            // was drawn as comes apart instead of just blinking out.
            if (last_counts_[i] > 0 && count == 0 && last_ids_[i] > 0) {
                if (thrown_out_.has(i)) {
                    // ...unless it left by being THROWN: the whole icon is
                    // already out falling, and a shatter on top of it would say
                    // the dropped item was destroyed.
                    thrown_out_.erase(i);
                } else {
                    spend_icon(i, last_ids_[i]);
                }
            }
            // The selected stack leaving -- dropped, or spent to nothing -- takes
            // the name with it: a label that outlives its item is describing an
            // empty slot.
            if (count == 0 && i == selected) {
                name_text_ = String();
                name_time_ = 0.0;
            }
            // ...and the other way round: something ARRIVING in the selected
            // slot (a pickup, a craft, or a different stack swapped in) says its
            // name. `last_counts_` >= 0 keeps the first look at a loaded
            // inventory from introducing itself.
            if (i == selected && last_counts_[i] >= 0 && count > 0 &&
                (id != last_ids_[i] || last_counts_[i] <= 0)) {
                announce_selection(selected);
            }
            last_ids_[i] = id;
            last_counts_[i] = count;
            return true;
        }
    }
    return false;
}

void Hotbar::_input(const Ref<InputEvent>& event) {
    if (player_controller_ == nullptr ||
        inventory_open() || chat_open() || settings_open()) {
        return;
    }
    if (event->is_action_pressed("drop_item")) {
        // is_action_pressed() is true for key repeats too; holding Q is one drop.
        if (!event->is_echo()) {
            const InputEventWithModifiers* modified =
                Object::cast_to<InputEventWithModifiers>(event.ptr());
            drop_selected(modified != nullptr && modified->is_ctrl_pressed());
        }
        return;
    }
    const InputEventMouseButton* mouse = Object::cast_to<InputEventMouseButton>(event.ptr());
    if (mouse != nullptr && mouse->is_pressed()) {
        const int32_t current = selected_slot();
        if (mouse->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
            select_slot((current - 1 + HotbarDetail::kHotbarSize) %
                        HotbarDetail::kHotbarSize);
        } else if (mouse->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
            select_slot((current + 1) % HotbarDetail::kHotbarSize);
        }
    }
}

void Hotbar::drop_selected(bool all) {
    const int32_t slot = selected_slot();
    const int32_t block_id = slot_block_id(slot);
    const int32_t count = slot_count(slot);
    if (block_id <= 0 || count <= 0) {
        return;
    }
    const int32_t dropped = all ? count : 1;
    // The item is thrown from the hand: where the aim enters the viewmodel, and
    // along the aim, so a throw from a still camera goes where the crosshair is.
    Camera3D* camera = get_viewport()->get_camera_3d();
    if (camera == nullptr) {
        return;
    }
    const Vector3 direction = -camera->get_global_transform().basis.get_column(2);
    if (items_ == nullptr) {
        return;
    }
    items_->call("spawn", block_id, dropped, camera->get_global_position(), direction);
    write_slot(slot, block_id, count - dropped);
    // The throw PUNCHES: the same full-strength swing the hand makes when it
    // hits something, not the weaker place stroke.
    Node* viewmodel = player_controller_->get_node_or_null("Camera3D/Viewmodel");
    if (viewmodel != nullptr && viewmodel->has_method("punch")) {
        viewmodel->call("punch");
    }
    throw_icon(slot, block_id);
    if (count - dropped <= 0) {
        // The slot emptying is NOT the spent-stack shatter: the icon that went
        // was this one (_needs_redraw), not one destroyed in place.
        thrown_out_[slot] = true;
    }
}

void Hotbar::throw_icon(int32_t slot, int32_t block_id) {
    const Ref<Texture2D> art = block_icon_texture(block_id);
    if (art.is_null() || thrown_.is_null()) {
        return;
    }
    thrown_->call("launch", art, slot_icon_rect(slot, ui_scale()),
                  UtilityFunctions::randf_range(-1.0, 1.0), get_size().y, ui_scale());
}

void Hotbar::spend_icon(int32_t slot, int32_t block_id) {
    if (hotbar_texture_.is_null() || block_icon_script_.is_null() || shards_.is_null()) {
        return;
    }
    const Dictionary pixels = block_icon_script_->call("pixels", block_id);
    const PackedByteArray mask = pixels.get("mask", PackedByteArray());
    if (mask.is_empty()) {
        return;
    }
    const double scale = ui_scale();
    // The script wrote `UIShatter.Surface.box(...)`. The inner class is a
    // constant on the same script, so get it as an object and call its static
    // box() -- the helper sees exactly the surface type it saw before.
    Variant surface_type = ui_shatter_script_->get("Surface");
    const Variant surface = surface_type.call("box", slot_rect(slot, scale));
    shards_->call("burst", mask, pixels.get("art", Vector2i()),
                  slot_icon_rect(slot, scale).position, scale, Color(1, 1, 1, 1), 0.0,
                  pixels.get("colours", PackedColorArray()), 1.0, surface);
}

Node* Hotbar::find_dropped_items() {
    return get_node_or_null("/root/Main/DroppedItems");
}

void Hotbar::announce_selection(int32_t slot) {
    const int32_t count = slot_count(slot);
    if (count <= 0) {
        name_text_ = String();
    } else {
        const int32_t block_id = slot_block_id(slot);
        name_text_ = item_names_script_.is_valid()
                         ? String(item_names_script_->call("display_name", this, block_id))
                         : String();
    }
    name_time_ = name_text_.is_empty() ? 0.0 : HotbarDetail::kNameHold;
}

int32_t Hotbar::selected_slot() const {
    if (player_native_ != nullptr) {
        return player_native_->get_selected_hotbar_slot();
    }
    return player_controller_->call("get_selected_hotbar_slot");
}

int32_t Hotbar::slot_block_id(int32_t slot) const {
    if (player_native_ != nullptr) {
        return player_native_->get_hotbar_slot_block_id(slot);
    }
    return player_controller_->call("get_hotbar_slot_block_id", slot);
}

int32_t Hotbar::slot_count(int32_t slot) const {
    if (player_native_ != nullptr) {
        return player_native_->get_hotbar_slot_count(slot);
    }
    return player_controller_->call("get_hotbar_slot_count", slot);
}

bool Hotbar::inventory_open() const {
    if (player_native_ != nullptr) {
        return player_native_->is_inventory_open();
    }
    return static_cast<bool>(player_controller_->call("is_inventory_open"));
}

bool Hotbar::chat_open() const {
    if (player_native_ != nullptr) {
        return player_native_->is_chat_open();
    }
    return static_cast<bool>(player_controller_->call("is_chat_open"));
}

bool Hotbar::settings_open() const {
    if (player_native_ != nullptr) {
        return player_native_->is_settings_open();
    }
    return static_cast<bool>(player_controller_->call("is_settings_open"));
}

void Hotbar::select_slot(int32_t slot) {
    if (player_native_ != nullptr) {
        player_native_->select_hotbar_slot(slot);
    } else {
        player_controller_->call("select_hotbar_slot", slot);
    }
}

void Hotbar::write_slot(int32_t slot, int32_t block_id, int32_t count) {
    if (player_native_ != nullptr) {
        player_native_->set_hotbar_slot(slot, block_id, count);
    } else {
        player_controller_->call("set_hotbar_slot", slot, block_id, count);
    }
}

double Hotbar::name_alpha() const {
    return std::clamp(name_time_ / HotbarDetail::kNameFade, 0.0, 1.0);
}

void Hotbar::on_item_swapped(int32_t slot) {
    state_swap_slot_ = slot;
}

double Hotbar::ui_scale() const {
    if (ui_scale_node_ == nullptr) {
        return 2.0;
    }
    return ui_scale_node_->get("value");
}

Array Hotbar::get_last_ids() const {
    Array ids;
    for (int i = 0; i < HotbarDetail::kHotbarSize; ++i) {
        ids.push_back(last_ids_[i]);
    }
    return ids;
}

Array Hotbar::get_last_counts() const {
    Array counts;
    for (int i = 0; i < HotbarDetail::kHotbarSize; ++i) {
        counts.push_back(last_counts_[i]);
    }
    return counts;
}
