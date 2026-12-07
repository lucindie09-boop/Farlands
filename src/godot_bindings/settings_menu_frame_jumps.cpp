// The scrolling page's moving parts: the section-jump column, the search field that
// filters the pane, and the soft plate behind each section. All three follow the same
// three signals (a scroll, a re-sort, a resize) and coalesce them into one deferred
// pass, because a sort emits once per row and a page is built row by row.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/button_group.hpp>
#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/panel.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/v_scroll_bar.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

namespace art = settings_menu_detail;

}  // namespace

void SettingsMenu::on_section_jump_shadow_resized(ColorRect* shadow) {
    if (shadow == nullptr || !object_valid(shadow)) {
        return;
    }
    Ref<ShaderMaterial> material = shadow->get_material();
    if (material.is_valid()) {
        material->set_shader_parameter("rect_size", shadow->get_size());
    }
}

// The lit button follows the pane, on the same signals the plates follow a section (a
// scroll, a re-sort, a resize), coalesced into one deferred pass for the same reason: a
// sort emits once per row.
void SettingsMenu::on_jump_refresh(Control* column) {
    if (column == nullptr || !object_valid(column)) {
        return;
    }
    if (!column->has_meta("jump_pending")) {
        Array fresh;
        fresh.append(false);
        column->set_meta("jump_pending", fresh);
    }
    Array pending = column->get_meta("jump_pending");
    if (bool(pending[0])) {
        return;
    }
    pending.set(0, true);
    const double u = column->get_meta("jump_u", 2.0);
    callable_mp(this, &SettingsMenu::mark_active_section).bind(as_variant(column), u, pending).call_deferred();
}

void SettingsMenu::on_jump_scrolled(double value, Control* column) {
    (void)value;
    on_jump_refresh(column);
}

// The column of section buttons right of a page's pane: one button per section, in the
// page's own order, each scrolling the pane to the section it names. A page this long
// hides most of itself below the fold, so the column is a press where the alternative is
// a drag and a guess.
//
// The column is a child of the page rather than of the content box, like the title: the
// box clips, and this is chrome standing outside it. The plate is put in front of the
// page's box instead - behind it - so a halo reaching past the box's edge cannot wash
// the rows, which are drawn with the box.
Control* SettingsMenu::build_section_jumps(Control* page, Panel* box, ScrollContainer* scroll,
                                           VBoxContainer* body, const Array& targets, double left,
                                           double top, double width, double height, double u) {
    const double blur = kUnitSectionShadowBlur * u;
    const double drop = kUnitSectionShadowOffset * u;
    ColorRect* shadow = memnew(ColorRect);
    shadow->set_name("SectionJumpShadow");
    shadow->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    shadow->set_anchor(SIDE_LEFT, 0.5);
    shadow->set_anchor(SIDE_RIGHT, 0.5);
    shadow->set_offset(SIDE_LEFT, left - blur);
    shadow->set_offset(SIDE_RIGHT, left + width + blur);
    shadow->set_offset(SIDE_TOP, top - blur);
    shadow->set_offset(SIDE_BOTTOM, top + height + blur + drop);
    Ref<ShaderMaterial> shadow_material;
    shadow_material.instantiate();
    shadow_material->set_shader(art::section_shadow_shader());
    shadow_material->set_shader_parameter("shadow_alpha", kSectionShadowAlpha);
    shadow_material->set_shader_parameter("blur_px", blur);
    shadow_material->set_shader_parameter("offset_px", drop);
    shadow_material->set_shader_parameter("corner_px", kUnitSectionShadowCorner * u);
    shadow_material->set_shader_parameter("panel_rect", Vector4(blur, blur, width, height));
    // The node's own size is what the shader measures in. It is known here rather than
    // left to the layout: the node enters the tree already at this size, so `resized`
    // may never fire, and the shader's 1920x1080 default would draw the plate as a hard
    // bar in the node's corner instead of a halo around the column.
    shadow_material->set_shader_parameter(
        "rect_size", Vector2(width + blur * 2.0, height + blur * 2.0 + drop));
    shadow->set_material(shadow_material);
    shadow->set_meta("section_jump_shadow", true);
    shadow->connect("resized",
                    callable_mp(this, &SettingsMenu::on_section_jump_shadow_resized).bind(as_variant(shadow)));
    // The offsets above are the same size, so the node and its uniform agree from the
    // first frame and the connection above only has to keep them in step.
    page->add_child(shadow);
    page->move_child(shadow, box->get_index());

    VBoxContainer* column = memnew(VBoxContainer);
    column->set_name("SectionJumps");
    column->set_anchor(SIDE_LEFT, 0.5);
    column->set_anchor(SIDE_RIGHT, 0.5);
    column->set_offset(SIDE_LEFT, left);
    column->set_offset(SIDE_RIGHT, left + width);
    column->set_offset(SIDE_TOP, top);
    column->set_offset(SIDE_BOTTOM, top + height);
    column->add_theme_constant_override("separation", static_cast<int32_t>(kUnitGap * u));
    column->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    column->set_meta("section_jumps", true);
    // The buttons are one toggle group, so exactly one of them can be lit: the column
    // answers where you are as well as where a press takes you.
    const Ref<ButtonGroup> group = memnew(ButtonGroup);
    Array buttons;
    Array anchors;
    for (int64_t i = 0; i < targets.size(); ++i) {
        const Dictionary target = targets[i];
        const String label = String(target["title"]);
        // Every button is the column's width, handed over in units because a button is
        // styled in units: the longest name plus the bevel's caps and the same air.
        Button* button = make_widget_button(label, width / u);
        button->set_meta("jump_to", label);
        button->set_toggle_mode(true);
        button->set_button_group(group);
        // The lit one wears the bevel's pressed state in the sections' own heading
        // colour, so the row and the heading of the section it names agree. Both held
        // states are overridden: without hover_pressed the engine would fall back to its
        // own grey box under the pointer.
        button->add_theme_stylebox_override("hover_pressed",
                                            button->get_theme_stylebox("pressed"));
        button->add_theme_color_override("font_pressed_color", art::heading_color());
        button->add_theme_color_override("font_hover_pressed_color", art::heading_color());
        button->connect("pressed", callable_mp(this, &SettingsMenu::jump_to_section)
                                       .bind(as_variant(scroll), target["anchor"], u));
        column->add_child(button);
        buttons.append(as_variant(button));
        anchors.append(target["anchor"]);
    }
    column->set_meta("jump_buttons", buttons);
    column->set_meta("jump_anchors", anchors);
    column->set_meta("jump_scroll", as_variant(scroll));
    column->set_meta("jump_u", u);
    page->add_child(column);

    scroll->get_v_scroll_bar()->connect(
        "value_changed", callable_mp(this, &SettingsMenu::on_jump_scrolled).bind(as_variant(column)));
    scroll->connect("resized", callable_mp(this, &SettingsMenu::on_jump_refresh).bind(as_variant(column)));
    body->connect("sort_children", callable_mp(this, &SettingsMenu::on_jump_refresh).bind(as_variant(column)));
    column->set_meta("jump_refresh",
                     callable_mp(this, &SettingsMenu::on_jump_refresh).bind(as_variant(column)));
    on_jump_refresh(column);
    return column;
}

// Light the section the pane is standing in. "In" is the section under the pane's top
// edge: the last section whose first node has passed it, which is also where a jump
// stops, so a press and a scroll leave the row saying the same thing.
//
// A button is only written when its state changes, because a scroll delivers a value per
// pixel and a redraw per pixel is not free.
void SettingsMenu::mark_active_section(Control* row, double u, const Array& pending) {
    Array guard = pending;
    guard.set(0, false);
    if (row == nullptr || !object_valid(row)) {
        return;
    }
    ScrollContainer* scroll = Object::cast_to<ScrollContainer>(
        row->get_meta("jump_scroll", Variant()).operator Object*());
    const Array buttons = row->get_meta("jump_buttons", Array());
    const Array anchors = row->get_meta("jump_anchors", Array());
    if (scroll == nullptr || !object_valid(scroll) || buttons.is_empty()) {
        return;
    }
    // Measured against the pane's own top edge rather than the scroll value: the rows sit
    // a margin inside the scroll, so their local y and the scroll offset differ by it.
    const double edge = scroll->get_global_rect().position.y + kUnitSectionShadowBlur * u + 0.5;
    int32_t active = 0;
    for (int64_t i = 0; i < std::min<int64_t>(anchors.size(), buttons.size()); ++i) {
        Control* anchor = Object::cast_to<Control>(anchors[i].operator Object*());
        if (anchor != nullptr && object_valid(anchor) && anchor->get_global_position().y <= edge) {
            active = static_cast<int32_t>(i);
        }
    }
    for (int64_t i = 0; i < buttons.size(); ++i) {
        Button* button = Object::cast_to<Button>(buttons[i].operator Object*());
        if (button == nullptr || !object_valid(button)) {
            continue;
        }
        const bool lit = static_cast<int32_t>(i) == active;
        if (button->is_pressed() != lit) {
            button->set_pressed_no_signal(lit);
        }
    }
}

// Put a section at the top of the pane. The anchor is a child of the scrolled column, so
// where it stands on screen is the pane's top plus its offset in the content: the scroll
// value it wants is that offset taken off the current scroll. A section's first node is
// its heading (or a card page's card), and the plate's halo reaches
// kUnitSectionShadowBlur above it, so the pane stops that much short to keep the plate
// whole. Clamped at the top here, and at the bottom by the pane itself.
void SettingsMenu::jump_to_section(ScrollContainer* scroll, Control* anchor, double u) {
    if (scroll == nullptr || !object_valid(scroll) || anchor == nullptr ||
        !object_valid(anchor)) {
        return;
    }
    const double offset = anchor->get_global_position().y - scroll->get_global_position().y;
    double top = static_cast<double>(scroll->get_v_scroll()) + offset -
                 kUnitSectionShadowBlur * u;
    // A jump that would move less than the plate's own halo is the top of the page: the
    // first section already stands inside the rows' top margin.
    if (top < kUnitSectionShadowBlur * u) {
        top = 0.0;
    }
    scroll->set_v_scroll(static_cast<int32_t>(std::lround(std::max(top, 0.0))));
}

// A soft plate behind each section: the inventory screen's drop shadow moved from behind
// an opaque panel to behind a block of rows. One ColorRect per section rather than one
// pass over the screen, because the shader measures the section in its own pixels: the
// node is placed at the section's rect grown by the halo, and the section inside it
// arrives as a `panel_rect` uniform.
void SettingsMenu::build_section_shadows(Control* parent, Panel* box, ScrollContainer* scroll,
                                         VBoxContainer* body, const Array& spans, double u) {
    Array entries;
    for (int64_t i = 0; i < spans.size(); ++i) {
        const Array span = spans[i];
        ColorRect* shadow = memnew(ColorRect);
        shadow->set_name("SectionShadow");
        shadow->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
        shadow->set_visible(false);
        Ref<ShaderMaterial> material;
        material.instantiate();
        material->set_shader(art::section_shadow_shader());
        material->set_shader_parameter("shadow_alpha", kSectionShadowAlpha);
        material->set_shader_parameter("blur_px", kUnitSectionShadowBlur * u);
        material->set_shader_parameter("offset_px", kUnitSectionShadowOffset * u);
        material->set_shader_parameter("corner_px", kUnitSectionShadowCorner * u);
        shadow->set_material(material);
        shadow->set_meta("section_shadow", true);
        parent->add_child(shadow);
        // The scroll is already in the mask, so a shadow appended now would paint over
        // the rows it is meant to sit behind; moving it in front of the scroll keeps the
        // page's own order too, one plate per section, top to bottom.
        parent->move_child(shadow, static_cast<int32_t>(i));
        Dictionary entry;
        entry["shadow"] = as_variant(shadow);
        entry["nodes"] = span;
        entries.append(entry);
    }
    box->set_meta("shadow_entries", entries);
    box->set_meta("shadow_u", u);
    Array pending;
    pending.append(false);
    box->set_meta("shadow_pending", pending);
    body->connect("sort_children",
                  callable_mp(this, &SettingsMenu::on_section_shadows_changed).bind(as_variant(box)));
    box->connect("resized",
                 callable_mp(this, &SettingsMenu::on_section_shadows_changed).bind(as_variant(box)));
    scroll->get_v_scroll_bar()->connect(
        "value_changed",
        callable_mp(this, &SettingsMenu::on_section_shadows_scrolled).bind(as_variant(box)));
    // A filter changes what each section covers, so the box hands its own refresh to
    // whatever built the page: the search field is built after the plates and calls this
    // rather than duplicating the placement maths.
    box->set_meta("shadow_refresh",
                  callable_mp(this, &SettingsMenu::on_section_shadows_changed).bind(as_variant(box)));
    on_section_shadows_changed(box);
}

void SettingsMenu::on_section_shadows_scrolled(double value, Panel* box) {
    (void)value;
    on_section_shadows_changed(box);
}

void SettingsMenu::on_section_shadows_changed(Panel* box) {
    if (box == nullptr || !object_valid(box) || !box->has_meta("shadow_pending")) {
        return;
    }
    Array pending = box->get_meta("shadow_pending");
    if (bool(pending[0])) {
        return;
    }
    pending.set(0, true);
    const Array entries = box->get_meta("shadow_entries", Array());
    const double u = box->get_meta("shadow_u", 2.0);
    callable_mp(this, &SettingsMenu::place_section_shadows)
        .bind(entries, as_variant(box), pending, u)
        .call_deferred();
}

// Put every section's plate where that section is now, in the content box's own pixels.
// A section is the union of the nodes its span holds: a heading and its grids, or a card
// page's one card. The plate reaches `blur` past the section on the left, right and top,
// and `blur + offset` below, so the drop shadow's own offset is not what cuts it.
void SettingsMenu::place_section_shadows(const Array& entries, Panel* box, const Array& pending,
                                         double u) {
    Array guard = pending;
    guard.set(0, false);
    if (box == nullptr || !object_valid(box)) {
        return;
    }
    const Vector2 origin = box->get_global_rect().position;
    const double blur = kUnitSectionShadowBlur * u;
    const double offset = kUnitSectionShadowOffset * u;
    for (int64_t i = 0; i < entries.size(); ++i) {
        const Dictionary entry = entries[i];
        Rect2 rect;
        bool first = true;
        const Array nodes = entry["nodes"];
        for (int64_t n = 0; n < nodes.size(); ++n) {
            Control* control = Object::cast_to<Control>(nodes[n].operator Object*());
            if (control == nullptr || !object_valid(control) || !control->is_visible()) {
                continue;
            }
            const Rect2 node_rect = control->get_global_rect();
            if (node_rect.size.x <= 0.0F || node_rect.size.y <= 0.0F) {
                continue;
            }
            rect = first ? node_rect : rect.merge(node_rect);
            first = false;
        }
        ColorRect* shadow =
            Object::cast_to<ColorRect>(entry["shadow"].operator Object*());
        if (shadow == nullptr || !object_valid(shadow)) {
            continue;
        }
        if (first) {
            shadow->set_visible(false);
            continue;
        }
        shadow->set_position(rect.position - origin - Vector2(blur, blur));
        shadow->set_size(Vector2(rect.size.x + blur * 2.0, rect.size.y + blur * 2.0 + offset));
        Ref<ShaderMaterial> material = shadow->get_material();
        if (material.is_valid()) {
            material->set_shader_parameter("rect_size", shadow->get_size());
            material->set_shader_parameter("panel_rect",
                                           Vector4(blur, blur, rect.size.x, rect.size.y));
        }
        shadow->set_visible(true);
    }
}
