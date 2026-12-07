#include "godot_bindings/inventory.hpp"

#include "godot_bindings/ui_shatter.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace inv = VoxelEngine::inventory;

Inventory::Inventory() {
    seen_ids_.fill(-1);
    seen_counts_.fill(-1);
    preview_mouse_ = Vector2(INFINITY, INFINITY);
    // The pixels of a spent icon live as long as the screen does: a burst made just before
    // the screen shuts is cleared by `_process`, not leaked.
    shards_.instantiate();
}

void Inventory::_ready() {
    player_controller_ = get_node_or_null(inv::kPlayerPath);
    ui_scale_node_ = get_node_or_null(inv::kScalePath);
    inventory_texture_ = ResourceLoader::get_singleton()->load(inv::kInventoryTexturePath);
    font_ = ResourceLoader::get_singleton()->load(inv::kFontPath);
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    hover_texture_ = build_hover_texture(static_cast<int32_t>(inv::kGridLeft),
                                         static_cast<int32_t>(inv::kMainGridTop),
                                         static_cast<int32_t>(inv::kSlotSizePx),
                                         static_cast<int32_t>(inv::kSlotSizePx), inv::fill_base());
    craft_hover_texture_ = build_hover_texture(
        inv::craft_grid_tx(0).x, inv::craft_grid_tx(0).y, static_cast<int32_t>(inv::kSlotSizePx),
        static_cast<int32_t>(inv::kSlotSizePx), inv::craft_fill_base());
    out_hover_texture_ = build_hover_texture(inv::kCraftOutX, inv::kCraftOutY, inv::kCraftOutSize,
                                             inv::kCraftOutSize, inv::out_fill_base());
    // The native body rewrites its rest pose (which includes the head) every frame while
    // skip_head_look is on, so this node has to process AFTER it to put the cursor look back
    // on top. Priority, not tree order: a parent processes first.
    set_process_priority(10);
    hide();
    // Deferred: this node's `_ready` runs while the HUD is still setting up its children, and
    // adding a sibling then is refused with "Parent node is busy".
    call_deferred("build_overlays");
    call_deferred("build_preview");
    // The blur follows the screen rather than the toggle calls: the title menu and the chat
    // tools hide this node directly, and a blur must not outlive the screen it was opened
    // for. Connected after `hide()`, so the screen starting shut does not touch the overlay.
    connect("visibility_changed", Callable(this, "on_visibility_changed"));
}

void Inventory::_input(const Ref<InputEvent>& event) {
    // While the chat is open, E should type "e" into the chat box, not toggle the inventory.
    // Same for the crafting table menu (E closes that container instead). Checked first so
    // the guard also covers ui_cancel.
    if (player_controller_ != nullptr &&
        (static_cast<bool>(player_controller_->call("is_chat_open")) ||
         static_cast<bool>(player_controller_->call("is_settings_open")) ||
         static_cast<bool>(player_controller_->call("is_table_menu_open")))) {
        return;
    }
    if (event.is_valid() && event->is_action_pressed("toggle_inventory")) {
        toggle_inventory();
    } else if (event.is_valid() && event->is_action_pressed("ui_cancel") && is_open_) {
        close_inventory();
        if (get_viewport() != nullptr) {
            get_viewport()->set_input_as_handled();
        }
    }
}

void Inventory::toggle_inventory() {
    if (is_open_) {
        close_inventory();
        return;
    }
    is_open_ = true;
    hovered_slot_ = -1;
    hovered_craft_ = -1;
    refresh_craft_result();
    show();
    // The visibility signal does this when the screen actually became visible; a screen that
    // was already visible (a HUD restore) has to be started here.
    set_overlays(true);
    update_shadow(panel_rect());
    blur_begin();
    preview_mouse_ = Vector2(INFINITY, INFINITY);
    if (preview_model_ != nullptr) {
        preview_model_->set_rotation(Vector3(0.0, 0.0, 0.0));
    }
    if (preview_head_ != nullptr) {
        preview_head_->set_rotation(preview_head_base_);
    }
    if (player_controller_ != nullptr) {
        player_controller_->call("set_inventory_open", true);
    }
    queue_redraw();
}

// Visibility is not the screen being open: the title menu hands the HUD back by showing nodes
// one by one, and a plain show of this one must not blur the world. Only an open screen starts
// the blur; any hide ends it, because the screen it was opened for is gone whether the toggle
// ran or not.
void Inventory::on_visibility_changed() {
    if (is_visible() && is_open_) {
        set_overlays(true);
        update_shadow(panel_rect());
        blur_begin();
    } else if (!is_visible()) {
        set_overlays(false);
        blur_end();
    }
}

void Inventory::close_inventory() {
    is_open_ = false;
    set_tooltip_text(String());
    // Clear the drag state so a stuck drag cannot survive close/reopen.
    drag_button_ = -1;
    drag_shift_ = false;
    drag_last_slot_ = -1;
    drag_last_craft_ = -1;
    hovered_craft_ = -1;
    hide();
    set_overlays(false);
    blur_end();
    if (player_controller_ != nullptr) {
        player_controller_->call("set_inventory_open", false);
    }
    queue_redraw();
}

// Both overlays are siblings just before this node, so they are drawn after everything the
// HUD put up before the inventory (the hotbar, the bars) and before the panel itself. A child
// would draw over the screen it is meant to sit behind.
void Inventory::build_overlays() {
    if (dim_ != nullptr) {
        return;
    }
    Node* const hud = get_parent();
    if (hud == nullptr) {
        return;
    }
    dim_ = memnew(ColorRect);
    dim_->set_name("InventoryDim");
    dim_->set_color(Color(0.0, 0.0, 0.0, inv::kDimAlpha));
    dim_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    dim_->set_anchors_preset(Control::PRESET_FULL_RECT);
    dim_->set_visible(false);
    vignette_ = memnew(ColorRect);
    vignette_->set_name("InventoryVignette");
    vignette_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    vignette_->set_anchors_preset(Control::PRESET_FULL_RECT);
    vignette_->set_visible(false);
    Ref<ShaderMaterial> vignette_material;
    vignette_material.instantiate();
    vignette_material->set_shader(
        ResourceLoader::get_singleton()->load(inv::kVignetteShaderPath));
    vignette_material->set_shader_parameter("vignette_start", inv::kVignetteStart);
    vignette_material->set_shader_parameter("vignette_alpha", inv::kVignetteAlpha);
    vignette_->set_material(vignette_material);
    shadow_ = memnew(ColorRect);
    shadow_->set_name("InventoryShadow");
    shadow_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    shadow_->set_anchors_preset(Control::PRESET_FULL_RECT);
    shadow_->set_visible(false);
    Ref<ShaderMaterial> shadow_material;
    shadow_material.instantiate();
    shadow_material->set_shader(ResourceLoader::get_singleton()->load(inv::kShadowShaderPath));
    shadow_material->set_shader_parameter("shadow_alpha", inv::kShadowAlpha);
    shadow_->set_material(shadow_material);
    hud->add_child(dim_);
    hud->add_child(vignette_);
    hud->add_child(shadow_);
    const int32_t at = get_index();
    hud->move_child(dim_, at);
    hud->move_child(vignette_, at + 1);
    hud->move_child(shadow_, at + 2);
    update_shadow(panel_rect());
    set_overlays(is_open_ && is_visible());
}

void Inventory::set_overlays(bool on) {
    if (dim_ != nullptr) {
        dim_->set_visible(on);
    }
    if (vignette_ != nullptr) {
        vignette_->set_visible(on);
    }
    if (shadow_ != nullptr) {
        shadow_->set_visible(on);
    }
    if (preview_ != nullptr) {
        preview_->set_update_mode(on ? SubViewport::UPDATE_ALWAYS : SubViewport::UPDATE_DISABLED);
    }
}

Rect2 Inventory::panel_rect() const {
    if (inventory_texture_.is_null()) {
        return Rect2();
    }
    const Vector2 viewport = get_size();
    const double scale = ui_scale();
    return Rect2(centered_origin(viewport.x, inventory_texture_->get_width()),
                 centered_origin(viewport.y, inventory_texture_->get_height()),
                 inventory_texture_->get_width() * scale,
                 inventory_texture_->get_height() * scale);
}

// The shadow is drawn on the whole screen, so it only needs the panel's rect and the softness
// its shader should use; no second node follows the panel around.
void Inventory::update_shadow(const Rect2& panel) {
    if (shadow_ == nullptr) {
        return;
    }
    Ref<ShaderMaterial> material = shadow_->get_material();
    if (material.is_null()) {
        return;
    }
    const double scale = ui_scale();
    material->set_shader_parameter("viewport_size", get_size());
    material->set_shader_parameter(
        "panel_rect", Vector4(panel.position.x, panel.position.y, panel.size.x, panel.size.y));
    material->set_shader_parameter("blur_px", inv::kShadowBlurUnits * scale);
    material->set_shader_parameter("offset_px", inv::kShadowOffsetUnits * scale);
}

void Inventory::blur_begin() {
    Node* const overlay = get_node_or_null(inv::kOverlayPath);
    if (overlay == nullptr || blur_active_) {
        return;
    }
    blur_active_ = true;
    blur_before_enabled_ = static_cast<bool>(overlay->call("is_enabled", inv::kBlurId));
    blur_before_amount_ = static_cast<double>(overlay->call("get_value", inv::kBlurId,
                                                           "blur_amount"));
    blur_before_radius_ = static_cast<double>(overlay->call("get_value", inv::kBlurId,
                                                           "blur_radius"));
    // Values first, then the switch: the first frame the screen is up is already the screen's
    // own blur rather than one frame of the world's. The chain drops under the HUD before the
    // switch so the inventory and the rest of the HUD are never painted by it, and it records
    // the player's own numbers before the screen's replace them.
    Node* const chain = overlay->get_node_or_null("BlurChain");
    if (chain != nullptr) {
        chain->call("begin_panel_blur", inv::kBlurStrength, inv::kBlurOffset);
    }
    overlay->call("set_value", inv::kBlurId, "blur_amount", inv::kBlurStrength);
    overlay->call("set_value", inv::kBlurId, "blur_radius", inv::kBlurOffset);
    if (chain != nullptr) {
        chain->call("set_under_hud", true);
    }
    overlay->call("set_enabled", inv::kBlurId, true);
}

void Inventory::blur_end() {
    if (!blur_active_) {
        return;
    }
    blur_active_ = false;
    Node* const overlay = get_node_or_null(inv::kOverlayPath);
    if (overlay == nullptr) {
        return;
    }
    // Hand back the player's own state, which is the one taken before the screen ran unless
    // they replaced it while the screen was up (see blur_chain.player_blur_state).
    Node* const chain = overlay->get_node_or_null("BlurChain");
    Dictionary state;
    if (chain != nullptr) {
        state = chain->call("player_blur_state");
    }
    if (state.is_empty()) {
        overlay->call("set_value", inv::kBlurId, "blur_amount", blur_before_amount_);
        overlay->call("set_value", inv::kBlurId, "blur_radius", blur_before_radius_);
        overlay->call("set_enabled", inv::kBlurId, blur_before_enabled_);
    } else {
        overlay->call("set_value", inv::kBlurId, "blur_amount",
                      static_cast<double>(state.get("blur_amount", 0.2)));
        overlay->call("set_value", inv::kBlurId, "blur_radius",
                      static_cast<double>(state.get("blur_radius", 1.8)));
        overlay->call("set_enabled", inv::kBlurId,
                      static_cast<bool>(state.get("enabled", false)));
    }
    if (chain != nullptr) {
        chain->call("end_panel_blur");
        chain->call("set_under_hud", false);
    }
}

double Inventory::ui_scale() const {
    if (ui_scale_node_ == nullptr) {
        return 2.0;
    }
    return static_cast<double>(ui_scale_node_->get("value"));
}

double Inventory::centered_origin(double viewport_px, double panel_units) const {
    if (ui_scale_node_ != nullptr) {
        return static_cast<double>(ui_scale_node_->call("centered_origin", viewport_px,
                                                        panel_units));
    }
    // The autoload's own rounding and snapping, for a probe that has no HUD: whole units,
    // centred, so the panel and every slot inside it stay on one grid.
    const double scale = 2.0;
    return std::floor((std::floor(viewport_px / scale) - panel_units) * 0.5) * scale;
}

void Inventory::_process(double delta) {
    // Redraw while holding so the held stack follows the mouse; hover highlights are driven
    // by InputEventMouseMotion in _gui_input.
    if (is_open_ && is_holding()) {
        queue_redraw();
    }
    if (!is_open_) {
        // Nothing here is drawn while the screen is shut, so a stack spent in the meantime is
        // only remembered, not thrown.
        if (shards_.is_valid()) {
            shards_->clear();
        }
        track_slots(false);
        return;
    }
    apply_head_look();
    if (track_slots(true)) {
        queue_redraw();
    }
    // The pixels are moving for as long as they exist, so their fall alone keeps the redraw
    // gate open.
    if (shards_.is_valid() && shards_->advance(delta)) {
        queue_redraw();
    }
}

void Inventory::_bind_methods() {
    ClassDB::bind_method(D_METHOD("_toggle_inventory"), &Inventory::toggle_inventory);
    ClassDB::bind_method(D_METHOD("toggle_inventory"), &Inventory::toggle_inventory);
    ClassDB::bind_method(D_METHOD("_close_inventory"), &Inventory::close_inventory);
    ClassDB::bind_method(D_METHOD("close_inventory"), &Inventory::close_inventory);
    ClassDB::bind_method(D_METHOD("step", "delta"), &Inventory::step);
    ClassDB::bind_method(D_METHOD("handle_input", "event"), &Inventory::handle_input);
    ClassDB::bind_method(D_METHOD("handle_gui_input", "event"), &Inventory::handle_gui_input);
    ClassDB::bind_method(D_METHOD("build_overlays"), &Inventory::build_overlays);
    ClassDB::bind_method(D_METHOD("build_preview"), &Inventory::build_preview);
    ClassDB::bind_method(D_METHOD("on_visibility_changed"), &Inventory::on_visibility_changed);
    ClassDB::bind_method(D_METHOD("_preview_screen_rect", "texture_x", "texture_y"),
                         &Inventory::preview_screen_rect);
    ClassDB::bind_method(D_METHOD("preview_screen_rect", "texture_x", "texture_y"),
                         &Inventory::preview_screen_rect);
    ClassDB::bind_method(D_METHOD("_turn_preview", "mouse"), &Inventory::turn_preview);
    ClassDB::bind_method(D_METHOD("turn_preview", "mouse"), &Inventory::turn_preview);
    ClassDB::bind_method(D_METHOD("_slot_screen_rect", "slot", "texture_x", "texture_y"),
                         &Inventory::slot_screen_rect);
    ClassDB::bind_method(D_METHOD("slot_screen_rect", "slot", "texture_x", "texture_y"),
                         &Inventory::slot_screen_rect);
    ClassDB::bind_method(D_METHOD("is_holding"), &Inventory::is_holding);
    ClassDB::bind_method(D_METHOD("clear_held"), &Inventory::clear_held);
    ClassDB::bind_method(D_METHOD("get_player_controller"), &Inventory::get_player_controller);
    ClassDB::bind_method(D_METHOD("set_player_controller", "player"),
                         &Inventory::set_player_controller);
    ClassDB::bind_method(D_METHOD("get_inventory_texture"), &Inventory::get_inventory_texture);
    ClassDB::bind_method(D_METHOD("set_inventory_texture", "value"),
                         &Inventory::set_inventory_texture);
    ClassDB::bind_method(D_METHOD("get_is_open"), &Inventory::get_is_open);
    ClassDB::bind_method(D_METHOD("set_is_open", "value"), &Inventory::set_is_open);
    ClassDB::bind_method(D_METHOD("get_selected_slot"), &Inventory::get_selected_slot);
    ClassDB::bind_method(D_METHOD("set_selected_slot", "value"), &Inventory::set_selected_slot);
    ClassDB::bind_method(D_METHOD("get_hovered_slot"), &Inventory::get_hovered_slot);
    ClassDB::bind_method(D_METHOD("set_hovered_slot", "value"), &Inventory::set_hovered_slot);
    ClassDB::bind_method(D_METHOD("get_hovered_craft"), &Inventory::get_hovered_craft);
    ClassDB::bind_method(D_METHOD("set_hovered_craft", "value"), &Inventory::set_hovered_craft);
    ClassDB::bind_method(D_METHOD("get_held_block_id"), &Inventory::get_held_block_id);
    ClassDB::bind_method(D_METHOD("get_held_count"), &Inventory::get_held_count);
    ClassDB::bind_method(D_METHOD("get_craft_ids"), &Inventory::get_craft_ids);
    ClassDB::bind_method(D_METHOD("set_craft_ids", "value"), &Inventory::set_craft_ids);
    ClassDB::bind_method(D_METHOD("get_craft_counts"), &Inventory::get_craft_counts);
    ClassDB::bind_method(D_METHOD("set_craft_counts", "value"), &Inventory::set_craft_counts);
    ClassDB::bind_method(D_METHOD("get_craft_result_id"), &Inventory::get_craft_result_id);
    ClassDB::bind_method(D_METHOD("get_craft_result_count"), &Inventory::get_craft_result_count);
    ClassDB::bind_method(D_METHOD("get_blur_active"), &Inventory::get_blur_active);
    ClassDB::bind_method(D_METHOD("get_drag_button"), &Inventory::get_drag_button);
    ClassDB::bind_method(D_METHOD("get_shards"), &Inventory::get_shards);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player_controller"),
                 "set_player_controller", "get_player_controller");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "inventory_texture",
                              PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"),
                 "set_inventory_texture", "get_inventory_texture");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_open"), "set_is_open", "get_is_open");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "selected_slot"), "set_selected_slot",
                 "get_selected_slot");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "hovered_slot"), "set_hovered_slot",
                 "get_hovered_slot");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "held_block_id"), "", "get_held_block_id");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "held_count"), "", "get_held_count");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "craft_ids"), "set_craft_ids", "get_craft_ids");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "craft_counts"), "set_craft_counts",
                 "get_craft_counts");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "craft_result_id"), "", "get_craft_result_id");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "craft_result_count"), "",
                 "get_craft_result_count");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_blur_active"), "", "get_blur_active");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_drag_button"), "", "get_drag_button");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_shards"), "", "get_shards");
}
