// The scrolling page's filter: the field between the title and the pane, the walk that
// hides the rows it does not match, and the pass that takes a heading away once nothing
// under it is left. Rows carry their own names as meta, so filtering is one walk of the
// pane and there is no second copy of the page's contents to drift from them.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/panel.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

using namespace godot;

namespace {

namespace art = settings_menu_detail;

CanvasItem* as_canvas_item(const Variant& value) {
    return Object::cast_to<CanvasItem>(value.operator Object*());
}

}  // namespace

// The filter box between the title and the pane: the skin maker's naming field (a
// LineEdit on the slider's groove, the house font, a placeholder where a name would be),
// the pane's own width so it reads as the pane's control rather than the page's. Typing
// hides every row whose name does not hold the text; clearing it puts them back, and the
// plates and the lit section button refit from the signals they already follow.
void SettingsMenu::build_search_bar(Control* page, Panel* box, VBoxContainer* body,
                                    Control* jump_col, double top, double u) {
    LineEdit* search = memnew(LineEdit);
    search->set_name("SettingsSearch");
    search->set_placeholder("Search settings");
    search->set_max_length(48);
    search->add_theme_font_override("font", art::munro_font());
    // The page's own 8-unit label: the field is one row of it, and the box around it,
    // not a bigger line of text, is what marks it as the thing to type in.
    search->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * u));
    search->add_theme_color_override("placeholder_font_color", art::card_desc_color());
    // Centred, so the field reads as a control with one thing in it rather than a
    // left-aligned entry in a form - there is no label column beside it to start after.
    search->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    UIArt::style_line_edit(search, u, Color(1, 1, 1), true);
    search->set_anchor(SIDE_LEFT, 0.5);
    search->set_anchor(SIDE_RIGHT, 0.5);
    // A slider's row plus a sixth, so it reads as one of the page's own controls rather
    // than a lid over the pane: 172.5 units, 345 px at GUI scale 2.
    const double width = kUnitOptionW * 1.15;
    const double half = width * u * 0.5;
    search->set_offset(SIDE_LEFT, -half);
    search->set_offset(SIDE_RIGHT, half);
    search->set_offset(SIDE_TOP, top);
    search->set_offset(SIDE_BOTTOM, top + kUnitButtonH * u);
    // One walk of the pane per keystroke, then the two refreshes the page already has:
    // the plates have to refit what the rows now cover, and the lit button has to be
    // read again because every section above it got shorter.
    search->connect("text_changed",
                    callable_mp(this, &SettingsMenu::on_search_changed)
                        .bind(as_variant(box), as_variant(body), as_variant(jump_col)));
    page->add_child(search);
}

void SettingsMenu::on_search_changed(const String& text, Panel* box, VBoxContainer* body,
                                     Control* jump_col) {
    apply_search(box, body, text.strip_edges().to_lower());
    if (box != nullptr && object_valid(box) && box->has_meta("shadow_refresh")) {
        Callable(box->get_meta("shadow_refresh")).call();
    }
    if (jump_col != nullptr && object_valid(jump_col) && jump_col->has_meta("jump_refresh")) {
        Callable(jump_col->get_meta("jump_refresh")).call();
    }
}

// The whole of a keystroke: hide the rows that do not hold `needle`, then take the
// chrome that has nothing left under it, and say so when the pane is empty. A heading is
// a function of the rows below it - without that a search that matches nothing leaves
// six headings standing over an empty pane, each on its own plate.
void SettingsMenu::apply_search(Panel* box, VBoxContainer* body, const String& needle) {
    filter_page_rows(body, needle);
    // The body is one list of nodes in reading order, so a heading owns what follows it
    // until the next one, and the gap between two sections belongs to the section after
    // it. A section that states no heading of its own puts its rows under the heading
    // before it, and its gap goes with them.
    Array groups;
    Array pending;
    const TypedArray<Node> children = body->get_children();
    for (int64_t i = 0; i < children.size(); ++i) {
        Node* child = Object::cast_to<Node>(children[i]);
        if (child == nullptr) {
            continue;
        }
        if (child->has_meta("search_empty")) {
            continue;
        }
        if (child->has_meta("heading") || child->has_meta("area_card")) {
            Dictionary fresh;
            fresh["nodes"] = pending.duplicate();
            fresh["rows"] = visible_search_rows(child);
            pending.clear();
            Array fresh_nodes = fresh["nodes"];
            fresh_nodes.append(as_variant(child));
            fresh["nodes"] = fresh_nodes;
            groups.append(fresh);
            continue;
        }
        if (child->has_meta("section_gap")) {
            pending.append(as_variant(child));
            continue;
        }
        if (groups.is_empty()) {
            Array none;
            Dictionary fresh;
            fresh["nodes"] = none;
            fresh["rows"] = 0;
            groups.append(fresh);
        }
        Dictionary group = groups[groups.size() - 1];
        if (!pending.is_empty()) {
            Array nodes = group["nodes"];
            nodes.append_array(pending);
            group["nodes"] = nodes;
            pending.clear();
        }
        group["rows"] = int32_t(group["rows"]) + visible_search_rows(child);
        groups[groups.size() - 1] = group;
    }
    if (!pending.is_empty() && !groups.is_empty()) {
        Dictionary group = groups[groups.size() - 1];
        Array nodes = group["nodes"];
        nodes.append_array(pending);
        group["nodes"] = nodes;
        groups[groups.size() - 1] = group;
    }
    for (int64_t i = 0; i < groups.size(); ++i) {
        const Dictionary group = groups[i];
        const bool keep = int32_t(group["rows"]) > 0;
        const Array nodes = group["nodes"];
        for (int64_t n = 0; n < nodes.size(); ++n) {
            CanvasItem* item = as_canvas_item(nodes[n]);
            if (item != nullptr) {
                item->set_visible(keep);
            }
        }
    }
    Control* empty = Object::cast_to<Control>(
        box->get_meta("search_empty_label", Variant()).operator Object*());
    if (empty != nullptr && object_valid(empty)) {
        empty->set_visible(visible_search_rows(body) == 0);
    }
}

// How many rows at or under `node` the filter is showing. A row is a node carrying its
// own name, so a heading, a card and a whole section all answer the same question with
// one walk, and nothing counts twice.
int32_t SettingsMenu::visible_search_rows(Node* node) {
    if (node == nullptr) {
        return 0;
    }
    int32_t shown = 0;
    CanvasItem* item = Object::cast_to<CanvasItem>(node);
    if (node->has_meta("search_text") && item != nullptr && item->is_visible()) {
        shown += 1;
    }
    const TypedArray<Node> children = node->get_children();
    for (int64_t i = 0; i < children.size(); ++i) {
        shown += visible_search_rows(Object::cast_to<Node>(children[i]));
    }
    return shown;
}

// Hide every row whose own name does not hold `needle`. A container re-sorts itself
// around what it can see, and an empty needle is the page exactly as it was built.
void SettingsMenu::filter_page_rows(Node* node, const String& needle) {
    if (node == nullptr) {
        return;
    }
    if (node->has_meta("search_text")) {
        const String text = node->get_meta("search_text");
        const bool hit = needle.is_empty() || text.contains(needle);
        Control* control = Object::cast_to<Control>(node);
        if (control != nullptr) {
            control->set_visible(hit);
        }
    }
    const TypedArray<Node> children = node->get_children();
    for (int64_t i = 0; i < children.size(); ++i) {
        filter_page_rows(Object::cast_to<Node>(children[i]), needle);
    }
}

// A row's own name, lowercased, as the one thing the filter matches against: the label
// column rather than its value, because a value is what you are looking at once you have
// found the row.
void SettingsMenu::tag_search_text(Control* node, const Array& row) {
    if (node == nullptr || row.is_empty()) {
        return;
    }
    node->set_meta("search_text", String(row[0]).to_lower());
}
