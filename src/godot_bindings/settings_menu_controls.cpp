// The CONTROLS page: one row per rebindable action. Clicking a binding row arms
// capture; the next key or button press replaces the action's events (Escape
// cancels), and every row resets to its pristine project.godot binding.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"

#include "godot_cpp/classes/global_constants.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <utility>
#include <vector>

using namespace godot;

namespace {

// The actions exposed on the page, in order. The engine keeps the pristine
// project defaults as the per-row reset target; runtime rebinding swaps
// InputMap events. Function-local, because a namespace-scope godot-cpp static
// would be built before the extension interface exists.
const std::vector<std::pair<const char*, const char*>>& control_bindings() {
    static const std::vector<std::pair<const char*, const char*>> bindings = {
        {"move_forward", "Walk Forward"},
        {"move_back", "Walk Back"},
        {"move_left", "Strafe Left"},
        {"move_right", "Strafe Right"},
        {"jump", "Jump"},
        {"sprint", "Sprint"},
        {"sneak", "Sneak"},
        {"mouse_click_left", "Break / Attack"},
        {"mouse_click_right", "Place / Use"},
        {"fly_toggle", "Toggle Flight"},
        {"toggle_inventory", "Inventory"},
        {"drop_item", "Drop Item (Ctrl: whole stack)"},
        {"toggle_chat", "Chat"},
        {"toggle_third_person", "Third Person"},
    };
    return bindings;
}

Array action_row_cell(const String& label, Control* control, const Callable& reset) {
    Array row;
    row.push_back(label);
    row.push_back(as_variant(control));
    row.push_back(reset);
    return row;
}

}  // namespace

// --- The page ---------------------------------------------------------------

Array SettingsMenu::build_controls_sections() {
    Array rows;
    for (const auto& binding : control_bindings()) {
        const String action = String(binding.first);
        Button* button = make_widget_button(String(""), kUnitOptionW + 20.0);
        control_buttons_[action] = button;
        set_binding_label(button, action);
        button->connect("pressed", callable_mp(this, &SettingsMenu::on_bind_pressed).bind(action));
        rows.push_back(action_row_cell(String(binding.second), button,
                                       callable_mp(this, &SettingsMenu::on_reset_action).bind(action)));
    }

    // Conflict/status line, the last row of the list and empty until a capture is
    // rejected. It is a label rather than a widget, so it takes no label of its own.
    Label* hint = make_hint_label(ui_scale());
    controls_hint_ = hint;

    // Reset All used to be a footer button; on the merged page the footer belongs
    // to the whole screen, so it is the last row of the bindings it resets.
    Button* reset_all = make_widget_button(String("Reset All"));
    reset_all->connect("pressed", callable_mp(this, &SettingsMenu::reset_all_controls));
    rows.push_back(action_row_cell(String(""), reset_all, Callable()));

    Array bind_section;
    bind_section.push_back(String("Key Binds"));
    bind_section.push_back(rows);

    Array span;
    span.push_back(String(""));
    span.push_back(as_variant(hint));
    span.push_back(Variant());
    span.push_back(String("span"));
    Array span_rows;
    span_rows.push_back(span);
    Array hint_section;
    hint_section.push_back(String(""));
    hint_section.push_back(span_rows);

    Array sections;
    sections.push_back(bind_section);
    sections.push_back(hint_section);
    return sections;
}

void SettingsMenu::on_bind_pressed(const String& action) {
    capturing_action_ = action;
    row_value(Object::cast_to<Button>(control_buttons_.get(action, Variant())), "<Press>");
    set_controls_hint(String(""));
}

void SettingsMenu::on_reset_action(const String& action) {
    reset_control(action);
}

void SettingsMenu::set_controls_hint(const String& text) {
    if (controls_hint_ != nullptr) {
        set_hint_text(controls_hint_, text);
    }
}

// Restore every rebindable action to its pristine project.godot binding.
void SettingsMenu::reset_all_controls() {
    capturing_action_ = String("");
    InputMap* input_map = InputMap::get_singleton();
    for (const auto& binding : control_bindings()) {
        const String action = String(binding.first);
        input_map->action_erase_events(action);
        Array defaults = controls_defaults_.get(action, Variant());
        for (int32_t i = 0; i < defaults.size(); ++i) {
            input_map->action_add_event(action, defaults[i]);
        }
        set_binding_label(Object::cast_to<Button>(control_buttons_.get(action, Variant())), action);
    }
    schedule_save();
}

// A bound key is the row's value like every other option: the action's name
// stays in front and only the part after the colon changes. Also used while the
// row is armed, where the awaited input takes the value's place.
void SettingsMenu::set_binding_label(Button* button, const String& action_name) {
    if (button == nullptr) {
        return;
    }
    row_value(button, binding_text(action_name));
}

// Human-readable label for an action's first binding (key name or mouse side).
String SettingsMenu::binding_text(const String& action_name) {
    TypedArray<Ref<InputEvent>> events =
        InputMap::get_singleton()->action_get_events(action_name);
    if (events.is_empty()) {
        return String("Unbound");
    }
    return event_label(events[0]);
}

String SettingsMenu::event_label(const Ref<InputEvent>& event) {
    if (InputEventKey* key = Object::cast_to<InputEventKey>(event.ptr()); key != nullptr) {
        int64_t code = static_cast<int64_t>(key->get_keycode());
        if (code == 0) {
            code = static_cast<int64_t>(key->get_physical_keycode());
        }
        return OS::get_singleton()->get_keycode_string(static_cast<Key>(code));
    }
    if (InputEventMouseButton* mouse = Object::cast_to<InputEventMouseButton>(event.ptr());
        mouse != nullptr) {
        switch (mouse->get_button_index()) {
            case MOUSE_BUTTON_LEFT:
                return String("Left Click");
            case MOUSE_BUTTON_RIGHT:
                return String("Right Click");
            case MOUSE_BUTTON_MIDDLE:
                return String("Middle Click");
            default:
                break;
        }
        return String("Button ") + String::num_int64(static_cast<int64_t>(mouse->get_button_index()));
    }
    return String("Unbound");
}

void SettingsMenu::reset_control(const String& action_name) {
    if (capturing_action_ == action_name) {
        capturing_action_ = String("");
    }
    InputMap* input_map = InputMap::get_singleton();
    input_map->action_erase_events(action_name);
    Array defaults = controls_defaults_.get(action_name, Variant());
    for (int32_t i = 0; i < defaults.size(); ++i) {
        input_map->action_add_event(action_name, defaults[i]);
    }
    set_binding_label(Object::cast_to<Button>(control_buttons_.get(action_name, Variant())),
                      action_name);
    schedule_save();
}

// Apply a captured event (or null to cancel) to the armed action, then refresh
// its button. Rebinding wipes the action's previous events. A conflict (the
// key/button is already bound to another action) is rejected with a hint.
void SettingsMenu::finish_capture(const Ref<InputEvent>& new_event) {
    const String action = capturing_action_;
    capturing_action_ = String("");
    if (new_event.is_valid() && !action.is_empty()) {
        const String other = conflicting_action(action, new_event);
        if (!other.is_empty()) {
            set_controls_hint(event_label(new_event) + String(" is already bound to ") +
                              friendly_action(other));
        } else {
            InputMap* input_map = InputMap::get_singleton();
            input_map->action_erase_events(action);
            input_map->action_add_event(action, new_event);
            schedule_save();
        }
    }
    set_binding_label(Object::cast_to<Button>(control_buttons_.get(action, Variant())), action);
}

// Human-readable name of a conflicting action.
String SettingsMenu::friendly_action(const String& action_name) {
    for (const auto& binding : control_bindings()) {
        if (action_name == String(binding.first)) {
            return String(binding.second);
        }
    }
    return action_name;
}

// Return the name of another action whose first binding matches `new_event`'s
// key/button (physical-key aware), or "" if the binding is free.
String SettingsMenu::conflicting_action(const String& current_action,
                                        const Ref<InputEvent>& new_event) {
    const String want_label = binding_label(new_event);
    InputMap* input_map = InputMap::get_singleton();
    for (const auto& binding : control_bindings()) {
        const String action = String(binding.first);
        if (action == current_action) {
            continue;
        }
        TypedArray<Ref<InputEvent>> events = input_map->action_get_events(action);
        if (events.is_empty()) {
            continue;
        }
        for (int32_t i = 0; i < events.size(); ++i) {
            if (!want_label.is_empty() && want_label == binding_label(events[i])) {
                return action;
            }
        }
    }
    return String("");
}

// Compare two events by the same identity used in binding_text so a new key
// matches an existing binding even if the keycode/physical split differs.
String SettingsMenu::binding_label(const Ref<InputEvent>& event) {
    if (InputEventKey* key = Object::cast_to<InputEventKey>(event.ptr()); key != nullptr) {
        int64_t code = static_cast<int64_t>(key->get_keycode());
        if (code == 0) {
            code = static_cast<int64_t>(key->get_physical_keycode());
        }
        return String("k:") + String::num_int64(code);
    }
    if (InputEventMouseButton* mouse = Object::cast_to<InputEventMouseButton>(event.ptr());
        mouse != nullptr) {
        return String("m:") + String::num_int64(static_cast<int64_t>(mouse->get_button_index()));
    }
    return String("");
}

// Consume the next key/button press while a binding is being captured, or the
// Escape key to cancel. Returns true when the event was used as a capture.
bool SettingsMenu::capture_binding(const Ref<InputEvent>& event) {
    if (InputEventKey* key = Object::cast_to<InputEventKey>(event.ptr()); key != nullptr) {
        if (!key->is_pressed() || key->get("echo").booleanize()) {
            return false;
        }
        if (key->get_keycode() == KEY_ESCAPE || key->get_physical_keycode() == KEY_ESCAPE) {
            finish_capture(Ref<InputEvent>());
            return true;
        }
        Ref<InputEventKey> captured;
        captured.instantiate();
        captured->set_keycode(key->get_keycode());
        captured->set_physical_keycode(key->get_physical_keycode());
        if (captured->get_keycode() == KEY_NONE && captured->get_physical_keycode() == KEY_NONE) {
            return true;
        }
        finish_capture(captured);
        return true;
    }
    if (InputEventMouseButton* mouse = Object::cast_to<InputEventMouseButton>(event.ptr());
        mouse != nullptr) {
        if (!mouse->is_pressed()) {
            return false;
        }
        Ref<InputEventMouseButton> captured;
        captured.instantiate();
        captured->set_button_index(mouse->get_button_index());
        finish_capture(captured);
        return true;
    }
    return false;
}

// Flatten an action's bindings to config strings ("k:<keycode>:<physical>",
// "m:<button_index>") so ConfigFile round-trips them across sessions.
Array SettingsMenu::serialize_action_events(const String& action_name) {
    Array out;
    TypedArray<Ref<InputEvent>> events = InputMap::get_singleton()->action_get_events(action_name);
    for (int32_t i = 0; i < events.size(); ++i) {
        Ref<InputEvent> event = events[i];
        if (InputEventKey* key = Object::cast_to<InputEventKey>(event.ptr()); key != nullptr) {
            out.push_back(String("k:") + String::num_int64(static_cast<int64_t>(key->get_keycode())) +
                          String(":") +
                          String::num_int64(static_cast<int64_t>(key->get_physical_keycode())));
        } else if (InputEventMouseButton* mouse =
                       Object::cast_to<InputEventMouseButton>(event.ptr());
                   mouse != nullptr) {
            out.push_back(String("m:") +
                          String::num_int64(static_cast<int64_t>(mouse->get_button_index())));
        }
    }
    return out;
}

void SettingsMenu::apply_action_events(const String& action_name, const Array& data) {
    InputMap* input_map = InputMap::get_singleton();
    input_map->action_erase_events(action_name);
    for (int32_t i = 0; i < data.size(); ++i) {
        const PackedStringArray segments = String(data[i]).split(String(":"));
        if (segments.size() >= 3 && segments[0] == String("k")) {
            Ref<InputEventKey> event;
            event.instantiate();
            event->set_keycode(static_cast<Key>(segments[1].to_int()));
            event->set_physical_keycode(static_cast<Key>(segments[2].to_int()));
            input_map->action_add_event(action_name, event);
        } else if (segments.size() >= 2 && segments[0] == String("m")) {
            Ref<InputEventMouseButton> event;
            event.instantiate();
            event->set_button_index(static_cast<MouseButton>(segments[1].to_int()));
            input_map->action_add_event(action_name, event);
        }
    }
}
