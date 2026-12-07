#include "godot_bindings/wand.hpp"

#include "godot_bindings/wand_internal.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

#include <cmath>

using namespace godot;
using namespace WandDetail;

namespace {

constexpr const char* kFontPath = "res://assets/fonts/munro.ttf";
constexpr const char* kButtonTexturePath = "res://assets/textures/gui/button.png";
constexpr const char* kCloseTexturePath = "res://assets/textures/gui/close_button.png";
// The 50x50 square button art, not the close button's 20x20: a card is 144 px across,
// so the larger source is stretched less and its bevel draws in ~4 px blocks.
constexpr const char* kCardTexturePath = "res://assets/textures/gui/button_square_large.png";
constexpr const char* kUiArtPath = "res://scripts/ui_art.gd";
constexpr const char* kSchematicFilesPath = "res://scripts/schematic_files.gd";
constexpr const char* kPlayerPath = "/root/Main/Player";
constexpr const char* kChunkManagerPath = "/root/Main/ChunkManager";
// The same 8 blocks the block outline casts.
// Moved to wand_internal.hpp: the ghost's file needs it too.

}  // namespace

double Wand::ui_scale() {
    Node* const scale_node = get_node_or_null("/root/UIScale");
    if (scale_node != nullptr) {
        return static_cast<double>(scale_node->get("value"));
    }
    return 2.0;
}

void Wand::_ready() {
    font_ = ResourceLoader::get_singleton()->load(kFontPath);
    button_tex_ = ResourceLoader::get_singleton()->load(kButtonTexturePath);
    close_tex_ = ResourceLoader::get_singleton()->load(kCloseTexturePath);
    card_tex_ = ResourceLoader::get_singleton()->load(kCardTexturePath);
    ui_art_ = ResourceLoader::get_singleton()->load(kUiArtPath);
    schematic_files_ = ResourceLoader::get_singleton()->load(kSchematicFilesPath);

    player_ = get_node_or_null(kPlayerPath);
    chunk_manager_ = get_node_or_null(kChunkManagerPath);
    if (player_ == nullptr || chunk_manager_ == nullptr) {
        WARN_PRINT("wand: no player or chunk manager; the wand will do nothing");
        return;
    }
    player_->connect("wand_menu", Callable(this, "on_menu_pressed"));
    player_->connect("wand_use", Callable(this, "on_use_pressed"));
    player_->connect("wand_confirm", Callable(this, "on_confirm_pressed"));
    set_process_unhandled_input(true);
    // Deferred: `_ready` runs while the scene is still building its children, and the
    // ghost has to hang off the 3D scene root rather than this HUD node (a Node3D under
    // a CanvasLayer has no world to render in).
    callable_mp(this, &Wand::build_ghost).call_deferred();
    build_hint();
    // Start on the first function so the very first right click does something rather
    // than printing a hint about a menu the player has not seen yet.
    function_id_ = kFunctions[0].id;
}

void Wand::_process(double delta) {
    (void)delta;
    if (player_ != nullptr) {
        // Putting the wand away puts its ghost away too: the ghost is the tool's, not
        // the world's, and leaving it behind would look like a planned paste.
        if ((preview_active_ || menu_open_) &&
            !static_cast<bool>(player_->call("is_wand_held"))) {
            cancel_preview();
            close_menu();
        }
    }
    update_hint();
}

void Wand::_unhandled_input(const Ref<InputEvent>& event) {
    if (!event.is_valid() || !event->is_action_pressed("ui_cancel") || event->is_echo()) {
        return;
    }
    // Escape backs out one step at a time: the menu first (it is the modal one), then
    // the ghost.
    if (menu_open_) {
        close_menu();
        get_viewport()->set_input_as_handled();
        return;
    }
    if (preview_active_) {
        cancel_preview();
        get_viewport()->set_input_as_handled();
    }
}

void Wand::on_menu_pressed() {
    if (menu_open_) {
        close_menu();
    } else {
        open_menu();
    }
}

void Wand::on_use_pressed() {
    if (menu_open_) {
        return;
    }
    anchor_preview_from_aim();
}

void Wand::on_confirm_pressed() {
    if (menu_open_) {
        return;
    }
    confirm_paste();
}

// ---------------------------------------------------------------------------
// The menu's state
// ---------------------------------------------------------------------------

void Wand::open_menu() {
    if (menu_ == nullptr) {
        build_menu();
    }
    if (menu_ == nullptr) {
        return;
    }
    menu_page_ = "tools";
    refresh_menu();
    menu_->set_visible(true);
    menu_open_ = true;
    // A modal like the inventory: no walking, no mining, and the cursor comes back so
    // the buttons can be clicked.
    if (player_ != nullptr) {
        player_->call("set_wand_menu_open", true);
    }
}

void Wand::close_menu() {
    if (menu_ != nullptr) {
        menu_->set_visible(false);
    }
    if (menu_open_ && player_ != nullptr) {
        player_->call("set_wand_menu_open", false);
    }
    menu_open_ = false;
}

bool Wand::set_function(const String& id) {
    for (const WandFunction& entry : kFunctions) {
        if (id == entry.id) {
            function_id_ = id;
            if (menu_open_) {
                refresh_menu();
            }
            return true;
        }
    }
    return false;
}

bool Wand::choose_file(const String& file_name) {
    if (schematic_files_.is_null()) {
        return false;
    }
    const String path = schematic_files_->call("resolve", file_name);
    if (path.is_empty()) {
        return false;
    }
    const PackedByteArray bytes = FileAccess::get_file_as_bytes(path);
    if (bytes.is_empty()) {
        return false;
    }
    if (chunk_manager_ == nullptr) {
        return false;
    }
    const Dictionary info = chunk_manager_->call("inspect_schematic", bytes, options());
    if (!static_cast<bool>(info.get("ok", false))) {
        return false;
    }
    file_name_ = path.get_file();
    file_path_ = path;
    file_bytes_ = bytes;
    file_info_ = info;
    // The file changed, so what is on screen is stale.
    cancel_preview();
    if (menu_open_) {
        refresh_menu();
    }
    return true;
}

Dictionary Wand::options() const {
    Dictionary options;
    if (preview_cells() > 0) {
        options["preview_cells"] = preview_cells();
    }
    return options;
}

int32_t Wand::preview_cells() const {
    return kPreviewCells;
}

void Wand::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &Wand::step);
    ClassDB::bind_method(D_METHOD("on_menu_pressed"), &Wand::on_menu_pressed);
    ClassDB::bind_method(D_METHOD("on_use_pressed"), &Wand::on_use_pressed);
    ClassDB::bind_method(D_METHOD("on_confirm_pressed"), &Wand::on_confirm_pressed);
    ClassDB::bind_method(D_METHOD("is_menu_open"), &Wand::is_menu_open);
    ClassDB::bind_method(D_METHOD("open_menu"), &Wand::open_menu);
    ClassDB::bind_method(D_METHOD("close_menu"), &Wand::close_menu);
    ClassDB::bind_method(D_METHOD("get_function"), &Wand::get_function);
    ClassDB::bind_method(D_METHOD("set_function", "id"), &Wand::set_function);
    ClassDB::bind_method(D_METHOD("get_file"), &Wand::get_file);
    ClassDB::bind_method(D_METHOD("choose_file", "file_name"), &Wand::choose_file);
    ClassDB::bind_method(D_METHOD("has_preview"), &Wand::has_preview);
    ClassDB::bind_method(D_METHOD("preview_info"), &Wand::preview_info);
    ClassDB::bind_method(D_METHOD("preview_origin"), &Wand::preview_origin);
    ClassDB::bind_method(D_METHOD("anchor_preview_from_aim"), &Wand::anchor_preview_from_aim);
    ClassDB::bind_method(D_METHOD("anchor_preview_at", "origin"), &Wand::anchor_preview_at);
    ClassDB::bind_method(D_METHOD("cancel_preview"), &Wand::cancel_preview);
    ClassDB::bind_method(D_METHOD("confirm_paste"), &Wand::confirm_paste);
    ClassDB::bind_method(D_METHOD("preview_summary"), &Wand::preview_summary);
    ClassDB::bind_method(D_METHOD("options"), &Wand::options);
    ClassDB::bind_method(D_METHOD("paste_options"), &Wand::paste_options);
    ClassDB::bind_method(D_METHOD("preview_cells"), &Wand::preview_cells);
}
