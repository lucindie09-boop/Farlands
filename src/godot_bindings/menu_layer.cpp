// The title screen and the transition, native.
//
// The state the layer owns is the save that decides CONTINUE from PLAY, the
// transition and the player gate; the screen only reports what was pressed.
// Everything the title needs is read from files, so it can go up over the boot
// scene before the world exists, and the world arriving is the single fact this
// layer watches.

#include "godot_bindings/menu_layer.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/title_screen.hpp"
#include "godot_bindings/ui_block_curtain.hpp"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cstdint>

using namespace godot;

namespace {

// The gameplay HUD belongs to the player, not to the title screen. Hidden while
// the title is up and restored to whatever it was before, one by one, so a node
// that was already hidden stays hidden.
constexpr const char* kHideAtTitle[] = {
    "FPSCounter", "DebugScreen", "Hotbar",       "Healthbar",   "Airbar",
    "Inventory",  "CraftingTableMenu", "Chat",   "Wand",        "Crosshair",
    "Compass",    "HurtOverlay",       "DeathScreen",
};

constexpr int32_t kHideAtTitleCount = 13;

}  // namespace

void MenuLayer::_bind_methods() {
    ADD_SIGNAL(MethodInfo("world_bound"));

    ClassDB::bind_method(D_METHOD("_try_boot"), &MenuLayer::try_boot);
    ClassDB::bind_method(D_METHOD("_on_start"), &MenuLayer::on_start);
    ClassDB::bind_method(D_METHOD("_on_settings"), &MenuLayer::on_settings);
    ClassDB::bind_method(D_METHOD("_on_quit"), &MenuLayer::on_quit);
    ClassDB::bind_method(D_METHOD("_current_seed"), &MenuLayer::current_seed);
    ClassDB::bind_method(D_METHOD("_worlds"), &MenuLayer::worlds);
    ClassDB::bind_method(D_METHOD("is_open"), &MenuLayer::is_open);
    ClassDB::bind_method(D_METHOD("is_busy"), &MenuLayer::is_busy);

    ClassDB::bind_method(D_METHOD("get_title"), &MenuLayer::get_title);
    ClassDB::bind_method(D_METHOD("get_curtain"), &MenuLayer::get_curtain);
    ClassDB::bind_method(D_METHOD("get_settings_menu"), &MenuLayer::get_settings_menu);
    // The probe reads these by the script's own names.
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_title"), "", "get_title");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_curtain"), "", "get_curtain");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_settings_menu"), "", "get_settings_menu");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_busy"), "", "is_busy");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_open"), "", "is_open");
}

void MenuLayer::_ready() {
    set_layer(128);
    had_world_ = FileAccess::file_exists(kMetaPath);
    // A CanvasLayer's children draw in insertion order: the curtain is added last
    // so it covers the title as well as the world.
    title_ = memnew(TitleScreen);
    add_child(title_);
    title_->set_visible(false);
    title_->connect("start_pressed", callable_mp(this, &MenuLayer::on_start));
    // A picked world is the same action as the primary row: the world behind the
    // title is already running, so there is nothing to load and the same cover
    // hides the change.
    title_->connect("world_chosen", callable_mp(this, &MenuLayer::on_start));
    title_->connect("settings_pressed", callable_mp(this, &MenuLayer::on_settings));
    title_->connect("quit_pressed", callable_mp(this, &MenuLayer::on_quit));
}

void MenuLayer::_process(double delta) {
    if (!booted_) {
        try_boot();
        return;
    }
    if (player_ == nullptr || !open_ || busy_) {
        return;
    }
    // The settings menu owns the flag while it is up; it clears it on close, and
    // this is what puts it back without a frame of captured mouse between them.
    if (settings_menu_ != nullptr && static_cast<bool>(settings_menu_->get("is_open"))) {
        return;
    }
    if (!title_->is_visible()) {
        show_title();
    }
    PlayerController* const player = Object::cast_to<PlayerController>(player_);
    if (player != nullptr && player->is_settings_open()) {
        return;
    }
    if (player != nullptr) {
        player->set_settings_open(true);
    }
    // A slow drift, not a cut: a still frame behind a menu reads as a screenshot.
    // It is applied to the body because the camera's transform is recomputed from
    // the body's rotation every frame in C++.
    player_->call("rotate_y", kDriftRadPerSec * delta);
}

void MenuLayer::try_boot() {
    SceneTree* const tree = get_tree();
    if (tree == nullptr) {
        return;
    }
    Node* const scene = tree->get_current_scene();
    if (scene == nullptr) {
        return;
    }
    Node* const player = scene->get_node_or_null("Player");
    Node* const chunks = scene->get_node_or_null("ChunkManager");
    Node* const hud = scene->get_node_or_null("HUD");
    if (player == nullptr || chunks == nullptr || hud == nullptr) {
        if (!scene->is_in_group("boot_scene")) {
            // A scene of ours, but not the world. Nothing to show a title over.
            booted_ = true;
            set_process(false);
            return;
        }
        // The boot scene: the title goes up now, on that empty stage, and the
        // world is swapped in behind the menu when it finishes loading.
        if (!title_up_) {
            open_title();
        }
        return;
    }
    player_ = player;
    chunk_manager_ = chunks;
    hud_ = hud;
    settings_menu_ = hud->get_node_or_null("SettingsMenu");
    booted_ = true;
    open_ = true;
    bind_world();
    if (!title_up_) {
        open_title();
    }
    // A press that came while the world was still loading runs its transition
    // now, in the frame the world became bindable.
    if (start_pending_) {
        start_pending_ = false;
        callable_mp(this, &MenuLayer::on_start).call_deferred();
    }
}

// The gate and the HUD: what the title needs changed in the live scene, whether
// the title was opened over the boot scene a moment ago or is opened right here.
void MenuLayer::bind_world() {
    hide_hud();
    emit_signal("world_bound");
    // The title screen has no Escape of its own: with this off, Escape on the
    // title does nothing rather than opening settings behind a screen that is
    // about to be hidden.
    if (settings_menu_ != nullptr) {
        settings_menu_->call("set_process_input", false);
    }
    PlayerController* const player = Object::cast_to<PlayerController>(player_);
    if (player != nullptr) {
        player->set_settings_open(true);
    }
}

void MenuLayer::open_title() {
    title_up_ = true;
    Color warmth(1.0F, 0.76F, 0.42F);
    if (chunk_manager_ != nullptr && chunk_manager_->has_method("get_body_sky_warmth")) {
        warmth = chunk_manager_->call("get_body_sky_warmth");
    }
    // The fifth argument is the screen's still-plate form, which the removed
    // Reduce Motion setting used to set. The switch is gone, so the title always
    // runs its motion.
    const String version = ProjectSettings::get_singleton()->get_setting(
        "application/config/version", "dev");
    title_->open(had_world_, current_seed(), version, warmth, true, worlds());
}

void MenuLayer::on_start() {
    if (busy_) {
        return;
    }
    if (player_ == nullptr) {
        // Pressed while the world was still loading behind the title: hold the
        // press and run the transition the frame the world can be handed over.
        start_pending_ = true;
        return;
    }
    busy_ = true;
    title_->set_visible(false);
    ensure_curtain();
    // The blocks start over the world, not over the title: hide first, then cover.
    if (!curtain_->is_connected("covered", callable_mp(this, &MenuLayer::on_covered))) {
        curtain_->connect("covered", callable_mp(this, &MenuLayer::on_covered),
                          Object::CONNECT_ONE_SHOT);
    }
    curtain_->play_cover();
}

void MenuLayer::on_covered() {
    release();
    if (!curtain_->is_connected("revealed", callable_mp(this, &MenuLayer::on_revealed))) {
        curtain_->connect("revealed", callable_mp(this, &MenuLayer::on_revealed),
                          Object::CONNECT_ONE_SHOT);
    }
    curtain_->play_reveal();
}

void MenuLayer::on_revealed() {
    busy_ = false;
}

void MenuLayer::ensure_curtain() {
    if (curtain_ != nullptr) {
        return;
    }
    curtain_ = memnew(UIBlockCurtain);
    add_child(curtain_);
    curtain_->set_visible(false);
}

// Settings hands the screen over: the menu owns the gate while it is up, and the
// title steps back rather than being covered.
void MenuLayer::on_settings() {
    if (player_ == nullptr) {
        return;
    }
    title_->set_visible(false);
    if (settings_menu_ == nullptr) {
        show_title();
        return;
    }
    settings_menu_->call("set_process_input", true);
    settings_menu_->call("_open");
}

void MenuLayer::on_quit() {
    SceneTree* const tree = get_tree();
    if (tree != nullptr) {
        tree->quit();
    }
}

// Hand the screen back to the player: the HUD returns, the settings menu gets its
// input back, and the gate opens. Called at the covered frame, so the mouse is
// captured only while nothing can be seen anyway.
void MenuLayer::release() {
    open_ = false;
    restore_hud();
    if (settings_menu_ != nullptr) {
        settings_menu_->call("set_process_input", true);
    }
    PlayerController* const player = Object::cast_to<PlayerController>(player_);
    if (player != nullptr) {
        player->set_settings_open(false);
    }
}

void MenuLayer::show_title() {
    hide_hud();
    if (settings_menu_ != nullptr) {
        settings_menu_->call("set_process_input", false);
    }
    open_title();
    title_->refocus();
}

void MenuLayer::hide_hud() {
    if (hud_ == nullptr || !hidden_.is_empty()) {
        return;
    }
    for (int32_t i = 0; i < kHideAtTitleCount; ++i) {
        Node* const node = hud_->get_node_or_null(kHideAtTitle[i]);
        if (node == nullptr) {
            continue;
        }
        CanvasItem* const item = Object::cast_to<CanvasItem>(node);
        if (item == nullptr) {
            continue;
        }
        hidden_[node] = item->is_visible();
        item->set_visible(false);
    }
}

void MenuLayer::restore_hud() {
    const Array nodes = hidden_.keys();
    for (int32_t i = 0; i < nodes.size(); ++i) {
        Object* const object = nodes[i];
        Node* const node = Object::cast_to<Node>(object);
        if (node == nullptr) {
            continue;
        }
        CanvasItem* const item = Object::cast_to<CanvasItem>(node);
        if (item != nullptr) {
            item->set_visible(static_cast<bool>(hidden_.get(node, false)));
        }
    }
    hidden_.clear();
}

// There is one save: the engine keeps a single world at a fixed path, so the list
// is this screen's shape rather than its content. When the engine can hold more
// than one world, this is the function that grows.
Array MenuLayer::worlds() {
    Array list;
    if (!FileAccess::file_exists(kMetaPath)) {
        return list;
    }
    Dictionary world;
    world["name"] = "MY WORLD";
    world["seed"] = current_seed();
    world["when"] = static_cast<int64_t>(FileAccess::get_modified_time(kMetaPath));
    list.append(world);
    return list;
}

// The format is world.meta's first three u32s: magic, version, seed.
Variant MenuLayer::current_seed() {
    if (!FileAccess::file_exists(kMetaPath)) {
        return Variant();
    }
    Ref<FileAccess> file = FileAccess::open(kMetaPath, FileAccess::READ);
    if (file.is_null()) {
        return Variant();
    }
    const uint32_t magic = file->get_32();
    const uint32_t version = file->get_32();
    if (magic != kWorldMagic || version > 3) {
        return Variant();
    }
    const uint32_t raw = file->get_32();
    file->close();
    // Back to the signed int the generator carries.
    if (raw > 0x7FFFFFFFU) {
        return static_cast<int64_t>(raw) - 0x100000000LL;
    }
    return static_cast<int64_t>(raw);
}
