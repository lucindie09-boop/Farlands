// The native tooltip layer: one box above every other surface, reading the hovered
// control's own `tooltip_text`. The box's art is still `scripts/ui_art.gd`'s nine
// slice, called through the script because every other screen's panel is the same
// one and there is exactly one copy of that style math.

#include "godot_bindings/tooltips.hpp"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/style_box.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/text_server.hpp>
#include <godot_cpp/classes/theme.hpp>
#include <godot_cpp/classes/theme_db.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
// The ui scale is a whole number or a half of one; anything closer than a
// hundredth is the same scale, and comparing doubles for equality is not.
bool approx_equal(double a, double b) { return std::abs(a - b) < 0.01; }


constexpr double kFallbackScale = 2.0;

Ref<Script> load_script(const char* path) {
    return Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
}

// Blank the engine's own tooltip: it is fed by the same `tooltip_text` this layer
// reads, so leaving it alone would draw a second, default box over this one wherever
// it manages to show. The default theme is the only theme a popup reads.
void blank_engine_tooltip() {
    Ref<Theme> theme = ThemeDB::get_singleton()->get_default_theme();
    if (theme.is_null()) {
        return;
    }
    Ref<StyleBoxEmpty> empty;
    empty.instantiate();
    theme->set_stylebox("panel", "TooltipPanel", empty);
    theme->set_color("font_color", "TooltipLabel", Color(0.0, 0.0, 0.0, 0.0));
    theme->set_color("font_shadow_color", "TooltipLabel", Color(0.0, 0.0, 0.0, 0.0));
}

}  // namespace

Tooltips::Tooltips() {
    ui_art_script_ = load_script("res://scripts/ui_art.gd");
    font_ = ResourceLoader::get_singleton()->load("res://assets/fonts/munro.ttf");
}

void Tooltips::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &Tooltips::step);
    // The measurement is pure -- text in, box out -- so it is a static, and a static
    // cannot go through `bind_method`.
    ClassDB::bind_static_method("Tooltips", D_METHOD("_laid_out", "text"),
                                &Tooltips::laid_out);
    ClassDB::bind_method(D_METHOD("_hovered_text"), &Tooltips::hovered_text);
    ClassDB::bind_method(D_METHOD("_style"), &Tooltips::style);
    ClassDB::bind_method(D_METHOD("_follow"), &Tooltips::follow);
    ClassDB::bind_method(D_METHOD("get_text"), &Tooltips::get_text);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_text"), "", "get_text");
    ClassDB::bind_method(D_METHOD("get_panel"), &Tooltips::get_panel);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_panel"), "", "get_panel");
    ClassDB::bind_method(D_METHOD("get_label"), &Tooltips::get_label);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_label"), "", "get_label");
}

double Tooltips::ui_scale_now() const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

void Tooltips::_ready() {
    // The pause menu and the inventory stop the tree while they are open, and those
    // are exactly where tooltips are used.
    set_process_mode(Node::PROCESS_MODE_ALWAYS);
    blank_engine_tooltip();

    CanvasLayer* layer = memnew(CanvasLayer);
    layer->set_layer(kLayer);
    add_child(layer);

    Control* surface = memnew(Control);
    surface->set_anchors_preset(Control::PRESET_FULL_RECT);
    surface->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    layer->add_child(surface);

    panel_ = memnew(PanelContainer);
    panel_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    panel_->set_modulate(Color(1.0, 1.0, 1.0, kAlpha));
    panel_->set_visible(false);
    surface->add_child(panel_);

    // A RichTextLabel, because the tooltip is not one colour: the item's name is its
    // rarity's white, an attribute's value is #447FFF and a "When in main hand:"
    // header is grey. A Label carries one colour for all of its text.
    label_ = memnew(RichTextLabel);
    label_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    label_->set_use_bbcode(true);
    label_->set_fit_content(true);
    label_->set_scroll_active(false);
    label_->set_autowrap_mode(TextServer::AUTOWRAP_OFF);
    label_->add_theme_font_override("normal_font", font_);
    label_->add_theme_color_override("default_color", Color(1, 1, 1));
    // The vanilla tooltip's text carries a shadow, which is what keeps the pale lines
    // readable against a pale item name.
    label_->add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.75));
    label_->add_theme_constant_override("shadow_offset_x", 1);
    label_->add_theme_constant_override("shadow_offset_y", 1);
    panel_->add_child(label_);
    style();
}

void Tooltips::style() {
    const double scale = ui_scale_now();
    if (approx_equal(scale, built_scale_)) {
        return;
    }
    built_scale_ = scale;
    if (ui_art_script_.is_valid()) {
        Object* box = ui_art_script_->call("tooltip_panel", scale);
        Ref<StyleBox> panel_style = Object::cast_to<StyleBox>(box);
        panel_->add_theme_stylebox_override("panel", panel_style);
        const Dictionary constants = ui_art_script_->get_script_constant_map();
        const double units = constants.get("TOOLTIP_FONT_UNITS", 7.0);
        label_->add_theme_font_size_override("normal_font_size",
                                             static_cast<int32_t>(std::round(units * scale)));
    }
}

void Tooltips::_process(double delta) {
    (void)delta;
    style();
    const String text = hovered_text();
    if (text != text_) {
        text_ = text;
        label_->set_text(laid_out(text));
        panel_->set_visible(!text.is_empty());
    }
    if (panel_->is_visible()) {
        // `fit_content` follows the text in HEIGHT only, and the label shapes its
        // lines a frame AFTER the text is handed to it, so the WIDTH is asked for here
        // and both settle on the frame after a change.
        Vector2 minimum = label_->get_custom_minimum_size();
        minimum.x = label_->get_content_width() + kTextSlack;
        label_->set_custom_minimum_size(minimum);
        panel_->reset_size();
        follow();
    }
}

String Tooltips::laid_out(const String& text) {
    return text.contains("\n") ? text : String("[center]") + text + String("[/center]");
}

String Tooltips::hovered_text() const {
    if (Input::get_singleton()->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED) {
        return String();
    }
    // A control with nothing to say -- the panel itself is ignored for the pointer,
    // but the game's own overlays are not.
    Viewport* viewport = get_viewport();
    if (viewport == nullptr) {
        return String();
    }
    Node* node = Object::cast_to<Node>(viewport->gui_get_hovered_control());
    while (node != nullptr) {
        Control* control = Object::cast_to<Control>(node);
        if (control == nullptr) {
            break;
        }
        const String tip = control->get_tooltip();
        if (!tip.is_empty()) {
            return tip;
        }
        node = control->get_parent();
    }
    return String();
}

void Tooltips::follow() {
    Viewport* viewport = get_viewport();
    if (viewport == nullptr) {
        return;
    }
    const Vector2 screen = viewport->get_visible_rect().size;
    Vector2 at = viewport->get_mouse_position();
    at += Vector2(kOffsetX, kOffsetY - panel_->get_size().y);
    at.x = std::min(at.x, screen.x - panel_->get_size().x);
    at.y = std::min(at.y, screen.y - panel_->get_size().y);
    panel_->set_position(at.max(Vector2()));
}
