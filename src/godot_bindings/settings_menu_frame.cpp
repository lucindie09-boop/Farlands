// The scrolling page frame: the one builder every settings page is made of, plus
// the pane's edge mask. A page is a title, a centred content box between it and the
// footer, a scroll inside that box, and a list of sections in it; the sizing, the
// section plates, the jump column and the search field all hang off this file.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/panel.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/v_scroll_bar.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

namespace art = settings_menu_detail;

// UIArt.BUTTON_CAP: the button art's bevel, in texels. A jump button is its label
// plus this on each side of each end, measured the way the row measured the button.
constexpr double kButtonCapTexels = 4.0;

double smoothstep_range(double edge0, double edge1, double value) {
    if (edge1 <= edge0) {
        return value < edge0 ? 0.0 : 1.0;
    }
    const double t = std::clamp((value - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

}  // namespace

void SettingsMenu::on_pane_fade_resized(Control* node, double u) {
    TextureRect* fade = Object::cast_to<TextureRect>(node);
    if (fade == nullptr || !object_valid(fade)) {
        return;
    }
    const Vector2i pane(static_cast<int32_t>(std::lround(fade->get_size().x)),
                        static_cast<int32_t>(std::lround(fade->get_size().y)));
    if (pane == fade->get_meta("fade_size", Vector2i())) {
        return;
    }
    fade->set_meta("fade_size", pane);
    // The bar's column starts where the pane's right padding and the bar's own
    // width leave off; everything right of that stays opaque, because the
    // scrollbar runs the pane's whole height and must not dissolve at the ends.
    const int32_t bar_from = pane.x - static_cast<int32_t>(std::lround(
                                              (kUnitBoxPad * 2.0 + kUnitScrollbarW + kUnitGap) * u));
    fade->set_texture(pane_fade_texture(pane, kUnitPaneFade * u, bar_from));
}

Control* SettingsMenu::build_scrolling_page(const String& title_text, const Array& sections,
                                            const Array& actions, double option_w, int32_t columns,
                                            const Color& content_bg, bool cards, bool jumps) {
    const double u = ui_scale();
    Control* page = memnew(Control);
    page->set_anchors_preset(Control::PRESET_FULL_RECT);
    page->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    // The section buttons stand in one column to the right of the pane rather than in
    // a row under the title: what they move is the pane, and beside its scrollbar they
    // read as the pane's own index instead of one more line of settings. A page with
    // fewer than two named sections asks for none - one name is not an index.
    Array jump_names;
    if (jumps) {
        for (int64_t i = 0; i < sections.size(); ++i) {
            const Array section = sections[i];
            if (String(section[0]).is_empty() || Array(section[1]).is_empty()) {
                continue;
            }
            jump_names.append(String(section[0]));
        }
    }
    if (jump_names.size() < 2) {
        jump_names.clear();
    }
    // One width for the whole column: the longest name plus the bevel's caps and 4
    // units of air a side, so no label clips and the buttons make one edge.
    double jump_w = 0.0;
    for (int64_t i = 0; i < jump_names.size(); ++i) {
        const double name_w =
            // NOLINTNEXTLINE(bugprone-swapped-arguments) - arg order matches get_string_size(text, alignment, width, font_size): width is -1 (no wrap), font_size is the scaled unit font
            art::munro_font()
                ->get_string_size(String(jump_names[i]), HORIZONTAL_ALIGNMENT_LEFT, -1,
                                  static_cast<int32_t>(kUnitFont * u))
                .x /
            u;
        jump_w = std::max(jump_w, name_w + kButtonCapTexels * 4.0);
    }
    double jump_h = 0.0;
    if (!jump_names.is_empty()) {
        jump_h = kUnitButtonH * static_cast<double>(jump_names.size()) +
                 kUnitGap * static_cast<double>(jump_names.size() - 1);
    }
    // A page with a section column is a page long enough to be searched: the filter
    // box takes the band between the title and the pane.
    const double search_h = !jump_names.is_empty() ? kUnitButtonH : 0.0;
    // And it stands off the pane below it, or a field that ends where the box begins
    // reads as a lid on it.
    const double search_gap = search_h > 0.0 ? kUnitGap : 0.0;

    // Only a page that actually has per-row resets pays for their column.
    bool resettable = false;
    for (int64_t i = 0; i < sections.size() && !resettable; ++i) {
        const Array rows = Array(sections[i])[1];
        for (int64_t r = 0; r < rows.size(); ++r) {
            const Array row = rows[r];
            if (row.size() > 2 && row[2].get_type() != Variant::NIL) {
                resettable = true;
                break;
            }
        }
    }
    const double reset_w = resettable ? kUnitUndoW : 0.0;
    const double row_gap = resettable ? kUnitRowGap : 0.0;
    double cell_w = option_w + row_gap + reset_w;
    double grid_w = cell_w * static_cast<double>(columns) +
                    kUnitColGap * static_cast<double>(columns - 1);
    if (cards) {
        // A card is one column: the name, its control and that control's reset across
        // the card's width, in that order.
        columns = 1;
        cell_w = kUnitCardLabelW + kUnitColGap + option_w + row_gap + reset_w;
        grid_w = cell_w;
    }
    double box_w = grid_w + kUnitBoxPad * 2.0 + kUnitScrollbarW + kUnitBoxPad;
    if (cards) {
        // Each card's own outline and padding sit inside the scroll as well, or a card
        // is wider than the column it is drawn in.
        box_w += (kUnitBoxPad + kUnitCardBorder) * 2.0;
    }
    // Every section's halo reaches past that section's own edge, and a halo cut off at
    // the box's edge stops being soft: the box is that much wider than its rows on
    // each side, and the scroll inside it is inset by the same amount.
    box_w += kUnitSectionShadowBlur * 2.0 + kUnitBoxPad + kUnitScrollbarW;
    const double bar_h = kUnitBarH * u;
    const double footer_h = (kUnitButtonH + kUnitMargin * 2.0) * u;

    // No title bar or action-bar strip: the title and the footer actions stand
    // directly on the dimmed world. The bar heights still reserve their space so the
    // content box and rows keep their positions.
    Label* title = memnew(Label);
    title->set_text(title_text);
    title->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    title->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    title->add_theme_font_override("font", art::munro_font());
    title->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * u));
    title->add_theme_color_override("font_color", Color(1, 1, 1));
    title->set_anchors_preset(Control::PRESET_TOP_WIDE);
    title->set_offset(SIDE_BOTTOM, bar_h);
    title->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    // Marked so a page can find the one line of chrome it is given: a shader's page
    // pulses its title while that shader is off.
    title->set_meta("page_title", true);
    page->add_child(title);

    HBoxContainer* action_row = memnew(HBoxContainer);
    action_row->set_anchors_preset(Control::PRESET_BOTTOM_WIDE);
    action_row->set_offset(SIDE_TOP, -footer_h + kUnitMargin * u);
    action_row->set_offset(SIDE_BOTTOM, -kUnitMargin * u);
    action_row->set_alignment(BoxContainer::ALIGNMENT_CENTER);
    action_row->add_theme_constant_override("separation", static_cast<int32_t>(kUnitColGap * u));
    action_row->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    for (int64_t i = 0; i < actions.size(); ++i) {
        const Array action = actions[i];
        Button* button = make_widget_button(String(action[0]), kUnitButtonW);
        button->connect("pressed", Callable(action[1]));
        action_row->add_child(button);
    }
    page->add_child(action_row);

    // --- the content box: a fixed column, centred, between the two bars
    Panel* box = memnew(Panel);
    Ref<StyleBoxFlat> box_style;
    box_style.instantiate();
    box_style->set_bg_color(content_bg);
    // A box with a visible background gets its outline; a transparent one (the
    // settings/controls/tools pages, which sit over the world) must not draw the grey
    // pixel frame.
    if (content_bg.a > 0.0F) {
        box_style->set_border_color(art::box_border_color());
        box_style->set_border_width_all(std::max(1, static_cast<int32_t>(std::round(u))));
    }
    box->add_theme_stylebox_override("panel", box_style);
    box->set_anchor(SIDE_LEFT, 0.5);
    box->set_anchor(SIDE_RIGHT, 0.5);
    box->set_anchor(SIDE_TOP, 0.0);
    box->set_anchor(SIDE_BOTTOM, 1.0);
    box->set_offset(SIDE_LEFT, -box_w * u * 0.5);
    box->set_offset(SIDE_RIGHT, box_w * u * 0.5);
    box->set_offset(SIDE_TOP, bar_h + (search_h + search_gap) * u +
                                  (kUnitMargin - kUnitPaneGrow) * u);
    box->set_offset(SIDE_BOTTOM, -(footer_h + (kUnitMargin - kUnitPaneGrow) * u));
    box->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    // The section plates are children of this box, and a section scrolled or faded out
    // at the page's edge must not paint over the title above it.
    box->set_clip_contents(true);
    page->add_child(box);

    // The pane's edge treatment: a mask node between the box and everything that
    // scrolls. It carries a vertical alpha gradient and clips its children by it, so
    // the rows and their plates fade to nothing over the last kUnitPaneFade of the pane
    // rather than stopping at its rectangle. It has to be a texture and not a shader:
    // the clip mask is built from the node's own pixels before its material runs.
    TextureRect* fade = memnew(TextureRect);
    fade->set_name("PaneFade");
    fade->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    fade->set_anchors_preset(Control::PRESET_FULL_RECT);
    fade->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
    fade->set_stretch_mode(TextureRect::STRETCH_SCALE);
    fade->set_clip_children_mode(CanvasItem::CLIP_CHILDREN_ONLY);
    fade->set_meta("pane_fade", true);
    // Rebuilt only when the pane's size really changes: assigning the texture from its
    // own resize signal must not feed itself another resize.
    fade->set_meta("fade_size", Vector2i());
    fade->connect("resized", callable_mp(this, &SettingsMenu::on_pane_fade_resized).bind(as_variant(fade), u));
    box->add_child(fade);

    const double shadow_pad = (kUnitBoxPad + kUnitSectionShadowBlur) * u;
    ScrollContainer* scroll = memnew(ScrollContainer);
    scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
    scroll->set_anchors_preset(Control::PRESET_FULL_RECT);
    // The scroll reaches the pane's top and bottom edge, because its own clip is what
    // cuts a row off and that has to happen where the mask has already faded it to
    // nothing. Sideways the bar is drawn inside the scroll's right edge and the
    // container keeps more room for it than the bar is wide, so the row column, not
    // the scroll's rectangle, is centred in the pane.
    scroll->set_offset(SIDE_LEFT,
                       (kUnitBoxPad + kUnitSectionShadowBlur + kUnitScrollbarW + kUnitGap) * u);
    scroll->set_offset(SIDE_RIGHT, -(kUnitBoxPad + kUnitScrollbarW) * u);
    fade->add_child(scroll);

    VScrollBar* bar = scroll->get_v_scroll_bar();
    bar->set_custom_minimum_size(Vector2(kUnitScrollbarW * u, 0.0));
    // The track and the grabber are pills: half the bar's width is a semicircle at
    // each end, which is what keeps a 6-unit bar from reading as a grey line drawn
    // down beside the rounded plates.
    const double pill = kUnitScrollbarW * u * 0.5;
    bar->add_theme_stylebox_override("scroll", flat_style(art::scroll_track_color(), pill));
    const Ref<StyleBoxFlat> grabber = flat_style(art::scroll_grabber_color(), pill);
    bar->add_theme_stylebox_override("grabber", grabber);
    bar->add_theme_stylebox_override("grabber_highlight", grabber);
    bar->add_theme_stylebox_override("grabber_pressed", grabber);

    // The rows' own air at the pane's edges, inside the scroll rather than by insetting
    // it: the plates' halo and the first heading keep their clearance at rest, and the
    // scroll's clip stays on the pane's edge where the fade has already finished.
    MarginContainer* pad = memnew(MarginContainer);
    pad->add_theme_constant_override("margin_top", static_cast<int32_t>(shadow_pad));
    pad->add_theme_constant_override("margin_bottom", static_cast<int32_t>(shadow_pad));
    scroll->add_child(pad);

    VBoxContainer* body = memnew(VBoxContainer);
    body->add_theme_constant_override("separation", static_cast<int32_t>(kUnitGap * u));
    pad->add_child(body);

    // The pane's answer to a search that matches nothing. Built with the page and
    // hidden, because a line added on a keystroke would be laid out a frame late: the
    // search field only has to toggle it. It stands OVER the pane rather than in the
    // scrolled column, because it is not a section.
    Label* empty = memnew(Label);
    empty->set_name("SettingsSearchEmpty");
    empty->set_text("No settings match");
    empty->set_visible(false);
    empty->set_anchors_preset(Control::PRESET_FULL_RECT);
    empty->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    empty->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    empty->add_theme_font_override("font", art::munro_font());
    empty->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * u));
    empty->add_theme_color_override("font_color", art::card_desc_color());
    empty->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    empty->set_meta("search_empty", true);
    box->add_child(empty);
    box->set_meta("search_empty_label", as_variant(empty));

    // A card is one area's home on the card page: its heading, the line under it and
    // its rows, inside a border. A section that states no heading of its own (a hint
    // row, a codec) belongs to the card before it. With no cards the page is the one
    // flat list it has always been.
    VBoxContainer* card_inner = nullptr;
    // One entry per section: the nodes that section put at the page's top level, which
    // is the rectangle its plate follows.
    Array shadow_spans;
    // Where each jump button scrolls to: the section's first node in the pane.
    Array jump_targets;
    const auto build_grid = [&]() {
        GridContainer* grid = memnew(GridContainer);
        grid->set_columns(columns);
        grid->add_theme_constant_override("h_separation", static_cast<int32_t>(kUnitColGap * u));
        grid->add_theme_constant_override("v_separation", static_cast<int32_t>(kUnitGap * u));
        grid->set_custom_minimum_size(Vector2(grid_w * u, 0.0));
        grid->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
        return grid;
    };

    for (int64_t i = 0; i < sections.size(); ++i) {
        const Array section = sections[i];
        const Array rows = section[1];
        // The air above every section but the first: one plate's halo reaches down into
        // it and the next one's reaches up, and the gap keeps the two from meeting.
        if (!shadow_spans.is_empty() && !rows.is_empty()) {
            body->add_child(make_section_gap(u));
        }
        const int32_t body_start = body->get_child_count();
        // A section may mark itself a category: the merged settings page uses one per
        // settings area, so the areas break the list apart instead of reading as one
        // more group heading.
        const bool is_category = section.size() > 2 && String(section[2]) == "category";
        // An area carries its export/import codec as the section's fourth element.
        const Dictionary codec = section.size() > 3 ? Dictionary(section[3]) : Dictionary();
        VBoxContainer* host = body;
        if (cards) {
            if (!String(section[0]).is_empty()) {
                card_inner = make_area_card(body, section, is_category, codec, grid_w, u);
                host = card_inner;
            } else if (card_inner != nullptr) {
                host = card_inner;
            } else if (rows.is_empty()) {
                continue;
            }
        } else if (!String(section[0]).is_empty()) {
            host->add_child(make_heading_row(section, is_category, codec, grid_w, u));
        }

        GridContainer* grid = build_grid();
        int32_t cells = 0;
        for (int64_t r = 0; r < rows.size(); ++r) {
            const Array row = rows[r];
            if (row.size() > 3 && String(row[3]) == "span") {
                // A spanning row is its own child, so the grid it interrupts has to be
                // emitted first or the row would land after the options under it.
                if (cards) {
                    Control* card_span = make_span_row(row, grid_w, u);
                    tag_search_text(card_span, row);
                    host->add_child(card_span);
                    continue;
                }
                if (cells > 0) {
                    host->add_child(grid);
                    grid = build_grid();
                    cells = 0;
                }
                Control* span_row = make_span_row(row, grid_w, u);
                tag_search_text(span_row, row);
                host->add_child(span_row);
                continue;
            }
            if (cards) {
                // One row per line, its name and its control at the two ends.
                HBoxContainer* card_row = make_card_row(row, option_w, reset_w, row_gap, u);
                tag_search_text(card_row, row);
                host->add_child(card_row);
            } else {
                Control* cell = make_row_cell(row, cell_w, reset_w, row_gap, option_w, u);
                tag_search_text(cell, row);
                grid->add_child(cell);
                ++cells;
            }
        }
        if (!cards && cells > 0) {
            host->add_child(grid);
        }

        // What this section left at the page's top level is its own rectangle: a
        // heading row and the grids under it, or the one card a card page built for it.
        Array span;
        for (int32_t c = body_start; c < body->get_child_count(); ++c) {
            span.append(as_variant(body->get_child(c)));
        }
        if (!span.is_empty()) {
            shadow_spans.append(span);
        }
        if (jump_h > 0.0 && !String(section[0]).is_empty() && !rows.is_empty() &&
            !span.is_empty()) {
            Dictionary target;
            target["title"] = String(section[0]);
            target["anchor"] = span[0];
            jump_targets.append(target);
        }
    }

    if (!shadow_spans.is_empty()) {
        build_section_shadows(fade, box, scroll, body, shadow_spans, u);
    }

    Control* jump_col = nullptr;
    if (!jump_targets.is_empty()) {
        // The column starts at the pane's own top edge and is as tall as its buttons: a
        // rail stretched to the pane's height would be a plate around empty air below
        // the last name. It stands in the margin to the page centre's right, so the
        // settings themselves stay where the page centres them.
        const double top = box->get_offset(SIDE_TOP);
        const double left = box_w * u * 0.5 + kUnitGap * u;
        jump_col = build_section_jumps(page, box, scroll, body, jump_targets, left, top,
                                       jump_w * u, jump_h * u, u);
    }
    if (search_h > 0.0) {
        build_search_bar(page, box, body, jump_col, bar_h, u);
    }

    return page;
}

// The pane's edge mask: opaque through the middle, transparent at both ends, with
// `fade` pixels of ramp between. A texture rather than a shader, because CanvasItem's
// clip mask reads the node's own pixels and is built before any material on it runs.
// The ramp is made one pixel wide and then widened, which is a per-row copy instead of
// a per-pixel loop, and `bar_from` onward is filled opaque again so the scrollbar keeps
// its alpha.
Ref<ImageTexture> SettingsMenu::pane_fade_texture(Vector2i pane_px, double fade, int32_t bar_from) {
    Ref<Image> image = Image::create(1, std::max(pane_px.y, 1), false, Image::FORMAT_RGBA8);
    const double last = static_cast<double>(image->get_height() - 1);
    for (int32_t y = 0; y < image->get_height(); ++y) {
        const double alpha = std::min(smoothstep_range(0.0, fade, static_cast<double>(y)),
                                      smoothstep_range(0.0, fade, last - static_cast<double>(y)));
        image->set_pixel(0, y, Color(1.0F, 1.0F, 1.0F, static_cast<float>(alpha)));
    }
    if (pane_px.x > 1) {
        image->resize(std::max(pane_px.x, 1), std::max(pane_px.y, 1), Image::INTERPOLATE_NEAREST);
    }
    const int32_t from = std::clamp(bar_from, 0, image->get_width());
    if (from < image->get_width()) {
        image->fill_rect(Rect2i(from, 0, image->get_width() - from, image->get_height()),
                         Color(1, 1, 1, 1));
    }
    return ImageTexture::create_from_image(image);
}

// The space between two sections' plates, added to the page before the section it
// belongs to and to no section's span: the VBox already puts kUnitGap between its
// children, so this node carries the rest of the gap.
Control* SettingsMenu::make_section_gap(double u) {
    Control* gap = memnew(Control);
    gap->set_name("SectionGap");
    gap->set_custom_minimum_size(Vector2(0.0, (kUnitSectionGap - kUnitGap) * u));
    gap->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    gap->set_meta("section_gap", true);
    return gap;
}
