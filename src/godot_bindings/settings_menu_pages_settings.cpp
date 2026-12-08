// The shaders page (one row per shader, one page per shader's uniforms) and the
// general settings sections. The shader rows write through to `ShaderOverlay` as
// they are dragged, and the `syncs` array collects one callable per row that
// re-reads that row: an imported code sets the stack out of band, and the rows
// have to be pulled back in step with it.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/shader_overlay.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>

using namespace godot;

namespace {

ShaderOverlay* as_overlay(Node* node) { return Object::cast_to<ShaderOverlay>(node); }

Control* as_control(const Variant& value) {
    Object* object = value;
    return Object::cast_to<Control>(object);
}

// A slider box's own HSlider, which `make_slider` stamps into the box's meta.
HSlider* slider_of(Control* box) {
    if (box == nullptr) {
        return nullptr;
    }
    Object* object = box->get_meta("slider");
    return Object::cast_to<HSlider>(object);
}

void set_slider_value(Control* box, double value) {
    HSlider* slider = slider_of(box);
    if (slider != nullptr) {
        slider->set_value(value);
    }
}

String on_off(bool value) { return value ? String("On") : String("Off"); }

}  // namespace

// Shaders is its own page, entered from the pause menu: a screen shader is not a
// property of the world. Its rows come from data/shaders.json, so a new shader is
// a new entry there and nothing here: one row per shader, and that row is the
// switch plus the button that opens the page the shader's own uniforms live on.
//
// The rows are grouped by the *kind* of effect, one category per kind, in the
// order the registry lists the kinds and under the name it gives each one - and a
// kind with nothing in it is not shown at all.
Control* SettingsMenu::build_shaders_page(const Array& syncs) {
    const double u = ui_scale();
    // The import/export icons and their status line belong to the whole stack
    // rather than to one category of it: the code carries every shader, so the
    // icons ride on the first category that has any rows and the status line
    // stays at the bottom of the page, below all of them.
    Label* hint = make_hint_label(u);
    bool codec_moved = false;
    Array sections;
    const Array kinds = shader_kinds();
    for (int64_t i = 0; i < kinds.size(); ++i) {
        const Dictionary kind = kinds[i];
        const String kind_id = kind.get("kind", String());
        Array writer = syncs;
        const Array rows = build_shader_rows(writer, kind_id);
        if (rows.is_empty()) {
            continue;
        }
        const Dictionary codec = codec_moved ? Dictionary() : shader_codec(syncs, hint);
        codec_moved = true;
        Array inner;
        inner.append(String(""));
        inner.append(rows);
        inner.append(codec);
        Array grouped;
        grouped.append(inner);
        sections.append_array(category(shader_kind_name(kind), grouped));
    }
    if (!codec_moved) {
        // No shader at all in the registry: the page still has to exist, and its
        // code is the empty stack's.
        Array inner;
        Array rows;
        inner.append(String(""));
        inner.append(rows);
        inner.append(shader_codec(syncs, hint));
        Array grouped;
        grouped.append(inner);
        sections.append_array(category("Shader Effects", grouped));
    }
    Array hint_section;
    hint_section.append(String(""));
    Array hint_rows;
    hint_rows.append(span_row(as_variant(hint)));
    hint_section.append(hint_rows);
    sections.append(hint_section);

    Array actions;
    actions.append(action_row("Back", callable_mp(this, &SettingsMenu::show_page_pause)));
    actions.append(action_row("Done", callable_mp(this, &SettingsMenu::close)));
    return build_scrolling_page("Shaders", sections, actions, kUnitOptionW, 2, Color(0, 0, 0, 0));
}

// The kinds the page groups by, in the registry's own order. A registry that
// forgot to declare them still gets a page: the fallback is the definitions
// themselves, grouped by their own `kind` in the order they appear, with the kind
// itself as the heading.
Array SettingsMenu::shader_kinds() {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    Array kinds = overlay != nullptr ? overlay->get_kinds() : Array();
    if (!kinds.is_empty()) {
        return kinds;
    }
    Array seen;
    const Array definitions = shader_definitions();
    for (int64_t i = 0; i < definitions.size(); ++i) {
        const Dictionary definition = definitions[i];
        const String id = definition.get("kind", String("screen"));
        if (!seen.has(id)) {
            Dictionary entry;
            entry["kind"] = id;
            entry["name"] = id;
            seen.append(entry);
        }
    }
    return seen;
}

// What a kind's category is called: the registry's name for it, or the kind
// itself if it has none.
String SettingsMenu::shader_kind_name(const Dictionary& kind) {
    const String id = kind.get("kind", String(""));
    return kind.has("name") ? String(kind.get("name", id)) : id;
}

// One shader's own page: one row per uniform in registry order, and nothing else.
// In particular no switch of its own - that would be the same switch twice, one
// page apart.
Control* SettingsMenu::build_shader_page(const Dictionary& definition, const Array& syncs) {
    Array writer = syncs;
    const Array rows = build_shader_param_rows(definition, writer);
    const String id = definition.get("id", String(""));
    Array inner;
    inner.append(String(""));
    inner.append(rows);
    Array sections;
    sections.append(inner);

    Array actions;
    actions.append(action_row("Back", callable_mp(this, &SettingsMenu::show_page_shaders)));
    actions.append(action_row("Done", callable_mp(this, &SettingsMenu::close)));
    Control* page = build_scrolling_page(String(definition.get("name", id)), sections, actions,
                                         kUnitOptionW, 2, Color(0, 0, 0, 0));
    // Kept by page name so the pulse can reach it: this page's rows write to a
    // shader that may be switched off, and the title is what says so.
    Label* title = page_title(page);
    if (title != nullptr) {
        shader_page_titles_[String("shader_") + id] = title;
    }
    return page;
}

Array SettingsMenu::shader_definitions() {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    return overlay != nullptr ? overlay->get_definitions() : Array();
}

// One shader's switch, as the option of a row: the row gives it its label, so it
// reads "CRT Screen: Off". Returns it with the callable that puts it back to the
// state the registry starts it in, which is what that row's undo icon runs.
Array SettingsMenu::shader_switch(const Dictionary& definition, const Array& syncs, double width) {
    const String id = definition.get("id", String());
    const bool start = definition.get("enabled", false);
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    Button* button = memnew(Button);
    row_value(button, on_off(overlay != nullptr && overlay->is_enabled(id)));
    style_button(button, width);
    button->connect("pressed", callable_mp(this, &SettingsMenu::on_shader_toggle).bind(id, as_variant(button)));
    Array writer = syncs;
    writer.append(callable_mp(this, &SettingsMenu::sync_shader_switch).bind(id, as_variant(button)));
    Array result;
    result.append(as_variant(button));
    result.append(callable_mp(this, &SettingsMenu::reset_shader_enabled).bind(id, start, as_variant(button)));
    return result;
}

// The one switch a screen borrows for its own backdrop: a press on it while the
// menu is open is the player's, and closing the menu must not turn the pass back
// on over it (see the blur chain's note_player_switch).
void SettingsMenu::note_panel_blur_switch(const String& id, bool on) {
    if (id != String(kPanelBlurId) || !blur_active_) {
        return;
    }
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    Node* chain = overlay->get_node_or_null("BlurChain");
    if (chain != nullptr) {
        chain->call("note_player_switch", on);
    }
}

void SettingsMenu::apply_shader_enabled(const String& id, bool on, Button* button) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    overlay->set_enabled(id, on);
    row_value(button, on_off(on));
    note_panel_blur_switch(id, on);
}

void SettingsMenu::on_shader_toggle(const String& id, Button* button) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    apply_shader_enabled(id, !overlay->is_enabled(id), button);
    schedule_save();
}

void SettingsMenu::sync_shader_switch(const String& id, Button* button) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    row_value(button, on_off(overlay->is_enabled(id)));
}

void SettingsMenu::reset_shader_enabled(const String& id, bool start, Button* button) {
    apply_shader_enabled(id, start, button);
    schedule_save();
}

void SettingsMenu::on_shader_page_pressed(const String& id) {
    show_page(String("shader_") + id);
}

// One category's rows: one per shader of that kind, its label the shader's own
// name and its option the switch with the button that opens that shader's own
// page beside it, so a whole category can be flipped on and off without scrolling
// through fourteen uniform rows to find the one that turns it off.
Array SettingsMenu::build_shader_rows(const Array& syncs, const String& kind) {
    const double u = ui_scale();
    Array rows;
    Array writer = syncs;
    const Array definitions = shader_definitions();
    for (int64_t i = 0; i < definitions.size(); ++i) {
        const Dictionary definition = definitions[i];
        if (String(definition.get("kind", String("screen"))) != kind) {
            continue;
        }
        const String id = definition.get("id", String());
        // `label` and not `name`: `name` is a property of every Node.
        const String label = definition.get("name", id);
        // The switch and the settings icon share the option column, so the switch
        // gives the icon its square and the gap beside it up.
        const Array option = shader_switch(definition, writer, kUnitOptionW - kUnitRowGap - kUnitUndoW);
        Button* settings_btn = make_icon_button(settings_menu_detail::settings_texture());
        settings_btn->set_tooltip_text(label + String(" settings"));
        settings_btn->connect("pressed",
                              callable_mp(this, &SettingsMenu::on_shader_page_pressed).bind(id));
        HBoxContainer* pair = memnew(HBoxContainer);
        pair->add_theme_constant_override("separation", static_cast<int32_t>(kUnitRowGap * u));
        pair->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
        pair->add_child(as_control(option[0]));
        pair->add_child(settings_btn);
        Array row;
        row.append(label);
        row.append(as_variant(pair));
        row.append(option[1]);
        row.append(String("pair"));
        rows.append(row);
    }
    return rows;
}

// The whole stack's export/import code, as a category's codec: the icons the
// heading draws from it act on every shader there is, not on the category they
// happen to sit on, and `refresh` is what pulls every row of every page back in
// step after an imported code sets the state out of band.
Dictionary SettingsMenu::shader_codec(const Array& syncs, Label* hint) {
    Dictionary codec;
    codec["export"] = callable_mp(this, &SettingsMenu::export_shaders_code);
    codec["import"] = callable_mp(this, &SettingsMenu::import_shaders_code);
    codec["refresh"] = callable_mp(this, &SettingsMenu::refresh_shader_syncs).bind(syncs);
    codec["hint"] = as_variant(hint);
    return codec;
}

void SettingsMenu::refresh_shader_syncs(Array syncs) {
    for (int64_t i = 0; i < syncs.size(); ++i) {
        const Callable sync = syncs[i];
        sync.call();
    }
}

// One shader's uniforms, in the order the registry lists them.
Array SettingsMenu::build_shader_param_rows(const Dictionary& definition, const Array& syncs) {
    const String id = definition.get("id", String());
    Array rows;
    Array writer = syncs;
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    const Array params = definition.get("params", Array());
    for (int64_t i = 0; i < params.size(); ++i) {
        const Dictionary param = params[i];
        const String key = param.get("key", String(""));
        if (key.is_empty() || overlay == nullptr) {
            continue;
        }
        const String label = param.get("label", key);
        const Variant fallback = param.get("default", 0.0);

        if (String(param.get("type", String("float"))) == String("bool")) {
            Button* button = memnew(Button);
            row_value(button, on_off(static_cast<bool>(overlay->get_value(id, key))));
            style_button(button, 180.0);
            // `key` is the row's own setting ("phosphor_bright_hold" and the like)
            // and has to be bound with the button: Callable::bind checks nothing, so
            // leaving it out compiled and then failed on every click with "Method
            // expected 3 argument(s), but called with 2".
            button->connect(
                "pressed",
                callable_mp(this, &SettingsMenu::on_shader_bool).bind(id, key, as_variant(button)));
            Array row;
            row.append(label);
            row.append(as_variant(button));
            row.append(callable_mp(this, &SettingsMenu::reset_shader_bool)
                           .bind(id, key, static_cast<bool>(fallback), as_variant(button)));
            rows.append(row);
            writer.append(
                callable_mp(this, &SettingsMenu::sync_shader_bool).bind(id, key, as_variant(button)));
            continue;
        }

        Control* control = make_slider(
            static_cast<double>(overlay->get_value(id, key)),
            static_cast<double>(param.get("min", 0.0)),
            static_cast<double>(param.get("max", 1.0)),
            static_cast<double>(param.get("step", 0.01)),
            callable_mp(this, &SettingsMenu::on_shader_float).bind(id, key),
            static_cast<String>(param.get("suffix", String(""))));
        Array row;
        row.append(label);
        row.append(as_variant(control));
        row.append(callable_mp(this, &SettingsMenu::reset_shader_float)
                       .bind(id, key, static_cast<double>(fallback), as_variant(control)));
        rows.append(row);
        writer.append(
            callable_mp(this, &SettingsMenu::sync_shader_float).bind(id, key, as_variant(control)));
    }
    return rows;
}

void SettingsMenu::apply_shader_bool(const String& id, const String& key, bool value,
                                     Button* button) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    overlay->set_value(id, key, value);
    row_value(button, on_off(value));
}

void SettingsMenu::on_shader_bool(const String& id, const String& key, Button* button) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    apply_shader_bool(id, key, !static_cast<bool>(overlay->get_value(id, key)), button);
    schedule_save();
}

void SettingsMenu::sync_shader_bool(const String& id, const String& key, Button* button) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    row_value(button, on_off(static_cast<bool>(overlay->get_value(id, key))));
}

void SettingsMenu::reset_shader_bool(const String& id, const String& key, bool fallback,
                                     Button* button) {
    apply_shader_bool(id, key, fallback, button);
    schedule_save();
}

void SettingsMenu::on_shader_float(const String& id, const String& key, double value) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    overlay->set_value(id, key, value);
    schedule_save();
}

void SettingsMenu::apply_shader_float(const String& id, const String& key, double value,
                                      Control* control) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    set_slider_value(control, value);
    overlay->set_value(id, key, value);
}

void SettingsMenu::sync_shader_float(const String& id, const String& key, Control* control) {
    ShaderOverlay* overlay = as_overlay(shader_overlay_node());
    if (overlay == nullptr) {
        return;
    }
    set_slider_value(control, static_cast<double>(overlay->get_value(id, key)));
}

void SettingsMenu::reset_shader_float(const String& id, const String& key, double fallback,
                                      Control* control) {
    apply_shader_float(id, key, fallback, control);
    schedule_save();
}

