// The chat's bindings, lifecycle, frame body and input routing. The log and its clickable
// lines are in chat_draw.cpp, the parser in chat_commands*.cpp, the completion and history
// in chat_complete.cpp, and /locatebiome's walk in chat_biome.cpp.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;
namespace detail = chat_detail;

namespace {

Ref<Script> load_script(const char* path) {
    return Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
}

}  // namespace

Chat::Chat() {
    font_ = ResourceLoader::get_singleton()->load("res://assets/fonts/munro.ttf");
    schematic_files_ = load_script("res://scripts/schematic_files.gd");
}

Chat::~Chat() {
    // A search still running is cancelled and joined before the node goes: every probe
    // checks the flag, so this waits a fraction of one probe rather than the whole walk.
    stop_biome_search();
}

void Chat::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_messages"), &Chat::get_messages);
    ClassDB::bind_method(D_METHOD("set_messages", "messages"), &Chat::set_messages);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "messages"), "set_messages", "get_messages");
    ClassDB::bind_method(D_METHOD("get_is_open"), &Chat::get_is_open);
    ClassDB::bind_method(D_METHOD("set_is_open", "open"), &Chat::set_is_open);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_open"), "set_is_open", "get_is_open");
    ClassDB::bind_method(D_METHOD("get_player_controller"), &Chat::get_player_controller);
    ClassDB::bind_method(D_METHOD("set_player_controller", "player"), &Chat::set_player_controller);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player_controller"), "set_player_controller",
                 "get_player_controller");
    ClassDB::bind_method(D_METHOD("get_search_radius"), &Chat::get_search_radius);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_search_radius"), "", "get_search_radius");
    ClassDB::bind_method(D_METHOD("get_click_spots"), &Chat::get_click_spots);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_click_spots"), "", "get_click_spots");
    ClassDB::bind_method(D_METHOD("get_copy_spots"), &Chat::get_copy_spots);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_copy_spots"), "", "get_copy_spots");

    ClassDB::bind_method(D_METHOD("_run_command", "raw"), &Chat::run_command);
    ClassDB::bind_method(D_METHOD("_copy_line", "text"), &Chat::copy_line);
    ClassDB::bind_method(D_METHOD("_add_message", "text", "color", "spot", "copy"),
                         &Chat::add_message, DEFVAL(detail::no_spot()), DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("_open_chat", "initial_text"), &Chat::open_chat,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("_close_chat"), &Chat::close_chat);
    ClassDB::bind_method(D_METHOD("_scroll_chat", "direction"), &Chat::scroll_chat);
    ClassDB::bind_method(D_METHOD("_on_text_changed", "new_text"), &Chat::on_text_changed);
    ClassDB::bind_method(D_METHOD("_on_text_submitted", "text"), &Chat::on_text_submitted);
    ClassDB::bind_method(D_METHOD("_apply_input_layout"), &Chat::apply_input_layout);
    ClassDB::bind_method(D_METHOD("_update_ghost_text"), &Chat::update_ghost_text);
    ClassDB::bind_method(D_METHOD("_reset_completion"), &Chat::reset_completion);
    ClassDB::bind_method(D_METHOD("_perform_tab_cycle", "forward"), &Chat::perform_tab_cycle);
    ClassDB::bind_method(D_METHOD("_tab_candidates", "prefix", "word"), &Chat::tab_candidates);
    ClassDB::bind_method(D_METHOD("_get_command_param_hint", "cmd", "parts"),
                         &Chat::get_command_param_hint);
    ClassDB::bind_method(D_METHOD("_history_back"), &Chat::history_back);
    ClassDB::bind_method(D_METHOD("_history_forward"), &Chat::history_forward);
    ClassDB::bind_method(D_METHOD("_chat_scale"), &Chat::chat_scale);
    ClassDB::bind_method(D_METHOD("_chat_total_height"), &Chat::chat_total_height);
    ClassDB::bind_method(D_METHOD("_chat_max_scroll"), &Chat::chat_max_scroll);
    ClassDB::bind_method(D_METHOD("_fmt_count", "n"), &Chat::fmt_count);
    ClassDB::bind_method(D_METHOD("_pct", "part", "whole"), &Chat::pct);
    ClassDB::bind_method(D_METHOD("_fmt_speed", "value"), &Chat::fmt_speed);
    ClassDB::bind_method(D_METHOD("_clock_minutes", "text"), &Chat::clock_minutes);
    ClassDB::bind_method(D_METHOD("_time_forms"), &Chat::time_forms);
    ClassDB::bind_method(D_METHOD("_resolve_paste_path", "file_name"), &Chat::resolve_paste_path);
    ClassDB::bind_method(D_METHOD("_list_schematic_files"), &Chat::list_schematic_files);
    ClassDB::bind_method(D_METHOD("_refresh_icon_ui"), &Chat::refresh_icon_ui);
    ClassDB::bind_method(D_METHOD("_poll_pending_paste"), &Chat::poll_pending_paste);
    ClassDB::bind_method(D_METHOD("_poll_biome_search"), &Chat::poll_biome_search);
}

void Chat::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    player_controller_ = get_node_or_null("/root/Main/Player");

    input_edit_ = memnew(LineEdit);
    input_edit_->set_max_length(256);
    // Named through `set` rather than the generated setter: the property is the engine's,
    // and this header's spelling is older than the engine's.
    input_edit_->set("placeholder_text", String("Type a message or command..."));
    if (font_.is_valid()) {
        input_edit_->add_theme_font_override("font", font_);
    }
    input_edit_->add_theme_color_override("font_color", Color(1, 1, 1));
    input_edit_->add_theme_color_override("font_placeholder_color", Color(1, 1, 1, 0.45));
    input_edit_->add_theme_color_override("caret_color", Color(1, 1, 1));
    input_edit_->set("caret_blink", true);
    input_edit_->set_caret_blink_interval(0.5F);
    Ref<StyleBoxFlat> box;
    box.instantiate();
    box->set_bg_color(Color(0, 0, 0, 0.55));
    box->set_corner_radius_all(4);
    box->set_content_margin(SIDE_LEFT, 12.0);
    box->set_content_margin(SIDE_RIGHT, 12.0);
    box->set_content_margin(SIDE_TOP, 6.0);
    box->set_content_margin(SIDE_BOTTOM, 6.0);
    input_edit_->add_theme_stylebox_override("normal", box);
    input_edit_->add_theme_stylebox_override("focus", box);
    input_edit_->connect("text_submitted", Callable(this, "_on_text_submitted"));
    input_edit_->connect("text_changed", Callable(this, "_on_text_changed"));
    add_child(input_edit_);
    input_edit_->set_anchors_preset(Control::PRESET_BOTTOM_LEFT);
    input_edit_->set_anchor(SIDE_RIGHT, detail::kInputWidthRatio);
    input_edit_->hide();

    // The ghost label is the inline completion: it sits where the caret is and is never
    // wider than the suggestion.
    ghost_label_ = memnew(Label);
    if (font_.is_valid()) {
        ghost_label_->add_theme_font_override("font", font_);
    }
    ghost_label_->add_theme_color_override("font_color", Color(1, 1, 1, 0.3));
    ghost_label_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    ghost_label_->set_anchors_preset(Control::PRESET_TOP_LEFT);
    add_child(ghost_label_);
    ghost_label_->hide();

    apply_input_layout();
    add_message("Welcome! Type /help for a list of commands.", detail::color_system(),
                detail::no_spot(), String());
}

void Chat::apply_input_layout() {
    const double scale = chat_scale();
    if (input_edit_ == nullptr) {
        return;
    }
    input_edit_->set_offset(SIDE_LEFT, detail::kHMargin * scale);
    input_edit_->set_offset(SIDE_RIGHT, -(detail::kHMargin * scale));
    input_edit_->set_offset(SIDE_BOTTOM, -(detail::kHMargin * scale));
    input_edit_->set_offset(SIDE_TOP,
                            -(detail::kInputHeight * scale) - (detail::kHMargin * scale));
    input_edit_->add_theme_font_size_override(
        "font_size", static_cast<int32_t>(detail::kInputFontSize * scale));
    if (ghost_label_ != nullptr) {
        ghost_label_->add_theme_font_size_override(
            "font_size", static_cast<int32_t>(detail::kInputFontSize * scale));
    }
}

void Chat::_process(double delta) {
    poll_pending_paste();
    poll_biome_search();
    if (is_open_ && !ghost_text_.is_empty()) {
        pulse_time_ += delta;
        const double pulse_alpha = 0.25 + 0.15 * std::sin(pulse_time_ * 3.0);
        if (ghost_label_ != nullptr) {
            ghost_label_->add_theme_color_override("font_color",
                                                   Color(1, 1, 1, pulse_alpha));
        }
    }
    // A held Tab (or Up, once it has completions) cycles by itself, one completion per
    // delay, so a held key walks the list instead of stopping on the first match.
    if (tab_held_ && !completion_matches_.is_empty()) {
        tab_hold_time_ += delta;
        if (tab_hold_time_ >= detail::kTabCycleDelay) {
            perform_tab_cycle(true);
            tab_hold_time_ = 0.0;
        }
    }
    if (up_held_ && !completion_matches_.is_empty()) {
        up_hold_time_ += delta;
        if (up_hold_time_ >= detail::kTabCycleDelay) {
            perform_tab_cycle(true);
            up_hold_time_ = 0.0;
        }
    }
}

void Chat::_exit_tree() {
    stop_biome_search();
}

void Chat::_input(const Ref<InputEvent>& event) {
    if (!is_open_) {
        // A menu owns the press while it is up: T in a settings page is a letter, not a
        // chat box over it.
        if (player_controller_ != nullptr) {
            if (static_cast<bool>(player_controller_->call("is_inventory_open")) ||
                static_cast<bool>(player_controller_->call("is_settings_open"))) {
                return;
            }
        }
        if (event->is_action_pressed("toggle_chat")) {
            open_chat(String());
            get_viewport()->set_input_as_handled();
            return;
        }
        const InputEventKey* key = Object::cast_to<InputEventKey>(event.ptr());
        if (key != nullptr && key->is_pressed() && !key->is_echo() &&
            key->get_keycode() == KEY_SLASH) {
            open_chat(String("/"));
            get_viewport()->set_input_as_handled();
        }
        return;
    }
    // Open: only Esc closes it. T and / keep typing their characters.
    if (event->is_action_pressed("ui_cancel")) {
        close_chat();
        get_viewport()->set_input_as_handled();
        return;
    }
    const InputEventMouseButton* click = Object::cast_to<InputEventMouseButton>(event.ptr());
    if (click != nullptr && click->is_pressed()) {
        if (click->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
            scroll_chat(1);
            get_viewport()->set_input_as_handled();
        } else if (click->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
            scroll_chat(-1);
            get_viewport()->set_input_as_handled();
        }
        return;
    }
    const InputEventKey* key = Object::cast_to<InputEventKey>(event.ptr());
    if (key == nullptr) {
        return;
    }
    if (key->is_pressed() && !key->is_echo()) {
        switch (key->get_keycode()) {
            case KEY_TAB:
                tab_held_ = true;
                tab_hold_time_ = 0.0;
                perform_tab_cycle(true);
                get_viewport()->set_input_as_handled();
                break;
            case KEY_UP:
                // With completions up, Up is the cycle key; without them it is history.
                if (!completion_matches_.is_empty()) {
                    up_held_ = true;
                    up_hold_time_ = 0.0;
                    perform_tab_cycle(true);
                } else {
                    history_back();
                }
                get_viewport()->set_input_as_handled();
                break;
            case KEY_DOWN:
                if (!completion_matches_.is_empty()) {
                    perform_tab_cycle(false);
                } else {
                    history_forward();
                }
                get_viewport()->set_input_as_handled();
                break;
            default:
                break;
        }
    } else if (!key->is_pressed()) {
        switch (key->get_keycode()) {
            case KEY_TAB:
                tab_held_ = false;
                tab_hold_time_ = 0.0;
                break;
            case KEY_UP:
                up_held_ = false;
                up_hold_time_ = 0.0;
                break;
            default:
                break;
        }
    }
}

void Chat::open_chat(const String& initial_text) {
    is_open_ = true;
    set_mouse_filter(Control::MOUSE_FILTER_STOP);
    apply_input_layout();
    reset_completion();
    scroll_offset_ = 0.0;
    if (input_edit_ != nullptr) {
        input_edit_->show();
        input_edit_->set_text(initial_text);
        input_edit_->set_caret_column(initial_text.length());
        input_edit_->grab_focus();
    }
    if (ghost_label_ != nullptr) {
        ghost_label_->show();
    }
    pulse_time_ = 0.0;
    if (player_controller_ != nullptr) {
        player_controller_->call("set_chat_open", true);
    }
    queue_redraw();
    update_ghost_text();
}

void Chat::close_chat() {
    is_open_ = false;
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    scroll_offset_ = 0.0;
    if (input_edit_ != nullptr) {
        input_edit_->hide();
        input_edit_->release_focus();
    }
    if (ghost_label_ != nullptr) {
        ghost_label_->hide();
    }
    ghost_text_ = String();
    if (player_controller_ != nullptr) {
        player_controller_->call("set_chat_open", false);
    }
    history_index_ = -1;
    queue_redraw();
}

Node* Chat::chunk_manager() const {
    return get_node_or_null("/root/Main/ChunkManager");
}

Node* Chat::tool_loader() const {
    return get_node_or_null("/root/ToolLoader");
}

void Chat::refresh_icon_ui() {
    const char* paths[] = {"/root/Main/HUD/Hotbar", "/root/Main/HUD/Inventory"};
    for (const char* path : paths) {
        Node* node = get_node_or_null(path);
        Control* control = Object::cast_to<Control>(node);
        if (control != nullptr) {
            control->queue_redraw();
        }
    }
}

// A paste that had to wait for chunks reports when it is done. The report is consumed by
// whoever asks for it, so this announces each finished paste once however many frames it
// took.
void Chat::poll_pending_paste() {
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        return;
    }
    Dictionary finished = manager->call("take_paste_completion");
    if (finished.is_empty()) {
        return;
    }
    const int64_t cells = finished.get("cells", 0);
    const double seconds = static_cast<double>(finished.get("waiting_ms", 0.0)) / 1000.0;
    if (static_cast<bool>(finished.get("abandoned", false))) {
        const int64_t left = finished.get("leftover_cells", 0);
        add_message(String("Paste gave up waiting after ") + String::num(seconds, 1) + "s: " +
                        String::num_int64(cells) + " cells written, " + String::num_int64(left) +
                        " not placed",
                    detail::color_error(), detail::no_spot(), String());
    } else {
        add_message(String("Paste finished: ") + String::num_int64(cells) + " cells in " +
                        String::num_int64(static_cast<int64_t>(finished.get("chunks", 0))) +
                        " chunks (waited " + String::num(seconds, 1) +
                        "s for chunks to generate)",
                    detail::color_success(), detail::no_spot(), String());
    }
}
