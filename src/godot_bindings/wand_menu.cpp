// The wand's menu: the panel, its two pages, and the buttons both are built from.
//
// Split from wand.cpp because the menu is one subject (the load menu's look, one
// panel, two pages of cards) and the frame body is another (the ghost, the aim, the
// hint line). Both files read their numbers from wand_internal.hpp, so a card and
// the panel it sits in cannot disagree about a size.

#include "godot_bindings/wand_internal.hpp"
#include "godot_bindings/wand.hpp"

#include <godot_cpp/classes/center_container.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace WandDetail;

namespace {

constexpr const char* kSchematicFilesList = "list";
constexpr const char* kSchematicFilesDisplayName = "display_name";

}  // namespace

void Wand::build_menu() {
    Control* const root = memnew(Control);
    root->set_name("WandMenu");
    // NEAREST, exactly as the settings menu and the crafting table set on their own
    // root: the interface textures are pixel art and the canvas default is LINEAR,
    // which smears the button art as soon as it is scaled. Every Control under this one
    // inherits it, so this single line keeps the whole menu crisp.
    root->set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    root->set_anchors_preset(Control::PRESET_FULL_RECT);
    root->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    root->set_visible(false);
    add_child(root);

    ColorRect* const shade = memnew(ColorRect);
    shade->set_anchors_preset(Control::PRESET_FULL_RECT);
    shade->set_color(backdrop());
    shade->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    root->add_child(shade);

    // The panel is held by a full-rect container rather than anchored itself: anchored
    // on the middle it would put its top-left corner ON the middle of the screen and
    // grow down-right from there, which is why the dialog sat off centre. A container
    // centres it and keeps it centred as pages change size.
    CenterContainer* const centre = memnew(CenterContainer);
    centre->set_anchors_preset(Control::PRESET_FULL_RECT);
    centre->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    root->add_child(centre);

    panel_ = memnew(PanelContainer);
    centre->add_child(panel_);
    fit_menu();

    const double m = menu_m_;
    // The load menu's panel: dark, rounded, a two-pixel border, and its padding split
    // the same way (the stylebox's own margins plus a MarginContainer).
    Ref<StyleBoxFlat> style;
    style.instantiate();
    style->set_bg_color(panel_bg());
    style->set_border_color(panel_border());
    style->set_border_width_all(static_cast<int32_t>(2.0 * m));
    style->set_corner_radius_all(static_cast<int32_t>(6.0 * m));
    style->set_content_margin(SIDE_LEFT, static_cast<float>(static_cast<int32_t>(14.0 * m)));
    style->set_content_margin(SIDE_RIGHT, static_cast<float>(static_cast<int32_t>(14.0 * m)));
    style->set_content_margin(SIDE_TOP, static_cast<float>(static_cast<int32_t>(10.0 * m)));
    style->set_content_margin(SIDE_BOTTOM, static_cast<float>(static_cast<int32_t>(14.0 * m)));
    panel_->add_theme_stylebox_override("panel", style);

    MarginContainer* const margins = memnew(MarginContainer);
    margins->add_theme_constant_override("margin_left", static_cast<int32_t>(8.0 * m));
    margins->add_theme_constant_override("margin_right", static_cast<int32_t>(8.0 * m));
    margins->add_theme_constant_override("margin_top", static_cast<int32_t>(6.0 * m));
    margins->add_theme_constant_override("margin_bottom", static_cast<int32_t>(4.0 * m));
    panel_->add_child(margins);

    // Left empty: the tab row and the page are built by refresh_menu, which runs on
    // every switch and so keeps the tabs' contents honest about which is on.
    menu_column_ = memnew(VBoxContainer);
    menu_column_->add_theme_constant_override("separation",
                                              static_cast<int32_t>(kMenuGap * m));
    margins->add_child(menu_column_);

    menu_ = root;
}

void Wand::fit_menu() {
    const double s = ui_scale();
    double panel_w = kMenuUnitsWide * s * kMenuScale;
    double panel_h = kMenuUnitsTall * s * kMenuScale;
    // The window bounds the PANEL: kMenuScale times the load menu is wider and taller
    // than a 1080p screen, so it is the smaller of the two per axis. A window with no
    // size at all - the dummy driver behind --headless - bounds nothing and gets the
    // size the panel asks for.
    Viewport* const viewport = get_viewport();
    if (viewport != nullptr) {
        const Vector2 room = viewport->get_visible_rect().size;
        if (room.x >= 1.0 && room.y >= 1.0) {
            panel_w = std::min(panel_w, static_cast<double>(room.x) * kMenuMaxFraction);
            panel_h = std::min(panel_h, static_cast<double>(room.y) * kMenuMaxFraction);
        }
    }
    // The content is drawn at its own scale, which the window does not touch.
    menu_m_ = s * kMenuContentScale;
    // Whole pixels: a fractional size centres with a floor, and the two gaps come out
    // differing by a pixel or two instead of matching.
    panel_w = std::floor(panel_w);
    panel_h = std::floor(panel_h);
    menu_content_px_ = std::max(panel_w - 2.0 * kMenuPanelPadH * menu_m_, 1.0);
    if (panel_ != nullptr) {
        // A box of a size rather than a panel that grows to its content: the panel is
        // what stays on screen, and a page with more cards than fit scrolls inside it
        // instead of pushing its own border off the window.
        panel_->set_custom_minimum_size(
            Vector2(static_cast<float>(panel_w), static_cast<float>(panel_h)));
    }
}

int32_t Wand::tile_columns(double tile, double gap) const {
    const double columns = std::floor((menu_content_px_ + gap) / (tile + gap));
    return static_cast<int32_t>(std::max(columns, 1.0));
}

void Wand::refresh_menu() {
    if (menu_column_ == nullptr) {
        return;
    }
    const TypedArray<Node> children = menu_column_->get_children();
    for (int64_t i = 0; i < children.size(); ++i) {
        Control* const child = Object::cast_to<Control>(children[i]);
        if (child == nullptr) {
            continue;
        }
        // Hidden now, freed at the end of the frame: this runs from inside a button's
        // own `pressed` signal, and Godot refuses to free a node while it is emitting.
        // Hiding first is what keeps one frame from showing the old page and the new
        // one at once.
        child->set_visible(false);
        child->queue_free();
    }
    build_tabs();
    menu_body_ = memnew(VBoxContainer);
    menu_body_->add_theme_constant_override("separation",
                                            static_cast<int32_t>(kUnitGap * menu_m_));
    // The body fills the panel, so a page puts its state line on the bottom edge and
    // its one growing row (the cards) in the middle of it.
    menu_body_->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    menu_column_->add_child(menu_body_);
    if (menu_page_ == "schematics") {
        build_schematic_page();
    } else {
        build_tool_page();
    }
}

void Wand::build_tabs() {
    const double m = menu_m_;
    HBoxContainer* const header = memnew(HBoxContainer);
    header->add_theme_constant_override("separation", static_cast<int32_t>(kMenuGap * m));
    for (const WandTab& tab : kTabs) {
        Button* const btn = make_button(tab.name, kMenuTabW);
        btn->set_modulate(menu_page_ == tab.id ? tab_current() : tab_idle());
        btn->connect("pressed", callable_mp(this, &Wand::on_tab_pressed).bind(String(tab.id)));
        header->add_child(btn);
    }
    Control* const room = memnew(Control);
    room->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    header->add_child(room);
    // The icon, not the word: a square the height of the row, named so a caller (or a
    // probe) can find it without matching on text it does not have.
    Button* const close = make_icon_button(close_tex_, kUnitButtonH);
    close->set_name("MenuClose");
    close->set_tooltip_text("Close");
    close->connect("pressed", Callable(this, "close_menu"));
    header->add_child(close);
    menu_column_->add_child(header);
}

void Wand::build_build_line() {
    Label* const label = memnew(Label);
    label->add_theme_font_override("font", font_);
    label->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * menu_m_));
    label->add_theme_color_override("font_color", build_line());
    if (file_name_.is_empty()) {
        label->set_text("build: (none chosen)");
    } else {
        label->set_text(String("build: ") + file_name_ + String::utf8(" \u00b7 ") +
                        String::num_int64(static_cast<int64_t>(file_info_.get("planned", 0))) +
                        String(" cells"));
    }
    menu_body_->add_child(label);
}

void Wand::build_tool_page() {
    const double m = menu_m_;
    const double gap = kMenuTileGap * m;
    const double tile = kMenuTileUnits * m;
    // The functions ARE the menu: one card each, the shape the galleries use, so the
    // next function is another card here rather than another kind of row.
    ScrollContainer* const scroll = memnew(ScrollContainer);
    scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
    scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    menu_body_->add_child(scroll);

    GridContainer* const grid = memnew(GridContainer);
    grid->set_columns(tile_columns(tile, gap));
    grid->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
    grid->add_theme_constant_override("h_separation", static_cast<int32_t>(gap));
    grid->add_theme_constant_override("v_separation", static_cast<int32_t>(gap));
    for (const WandFunction& entry : kFunctions) {
        Button* const card = make_tile(entry.name, tile, entry.hint);
        // The chosen function reads as chosen: it is the one the clicks use.
        if (function_id_ == entry.id) {
            card->set_modulate(chosen_tint());
        }
        card->connect("pressed",
                      callable_mp(this, &Wand::on_tool_card_pressed)
                          .bind(String(entry.id), entry.needs_file));
        grid->add_child(card);
    }
    scroll->add_child(grid);
    build_build_line();
}

void Wand::build_schematic_page() {
    const double m = menu_m_;
    const double gap = kMenuTileGap * m;
    const double tile = kMenuTileUnits * m;
    if (schematic_files_.is_null()) {
        return;
    }
    const Array names = schematic_files_->call(kSchematicFilesList);
    if (names.is_empty()) {
        Label* const none = memnew(Label);
        none->add_theme_font_override("font", font_);
        none->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * m));
        none->add_theme_color_override("font_color", missing_line());
        none->set_text("No build files. Put them in schematics/.");
        menu_body_->add_child(none);
    } else {
        // The same cards again, one per build. It scrolls, because a folder of builds is
        // longer than any panel and a menu that grew with the folder would run off the
        // window.
        ScrollContainer* const scroll = memnew(ScrollContainer);
        scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
        scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
        menu_body_->add_child(scroll);

        GridContainer* const grid = memnew(GridContainer);
        grid->set_columns(tile_columns(tile, gap));
        grid->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
        grid->add_theme_constant_override("h_separation", static_cast<int32_t>(gap));
        grid->add_theme_constant_override("v_separation", static_cast<int32_t>(gap));
        for (int64_t i = 0; i < names.size(); ++i) {
            // No per-file size on the card on purpose: reading one is a decode, and the
            // big ones are hundreds of milliseconds. The size appears in the state line
            // once a file is chosen, where it is read once.
            const String entry_name = names[i];
            const String label = schematic_files_->call(kSchematicFilesDisplayName, entry_name);
            Button* const card = make_tile(label, tile, entry_name);
            if (entry_name == file_name_) {
                card->set_modulate(chosen_tint());
            }
            card->connect("pressed",
                          callable_mp(this, &Wand::on_schematic_card_pressed).bind(entry_name));
            grid->add_child(card);
        }
        scroll->add_child(grid);
    }
    build_build_line();
}

void Wand::on_tab_pressed(const String& id) {
    menu_page_ = id;
    refresh_menu();
}

void Wand::on_tool_card_pressed(const String& id, bool needs_file) {
    set_function(id);
    // A tool that works on a build is no use until one is chosen, so picking it turns to
    // the tab where that happens.
    if (needs_file) {
        menu_page_ = "schematics";
        refresh_menu();
    }
}

void Wand::on_schematic_card_pressed(const String& file_name) {
    if (!choose_file(file_name)) {
        hint_flash("Could not read " + file_name);
        return;
    }
    menu_page_ = "tools";
    refresh_menu();
}

// ---------------------------------------------------------------------------
// The buttons
// ---------------------------------------------------------------------------

Button* Wand::make_button(const String& text, double width_units) {
    return make_button_px(
        text, Vector2(static_cast<float>(width_units), static_cast<float>(kUnitButtonH)) *
                  static_cast<float>(menu_m_));
}

// One card: a SQUARE button wearing the interface's own square button art as its
// background, brightened under the pointer and darkened while held. The image is
// stretched to the whole card and there is NO 9-slice - the menu root's NEAREST filter
// makes that stretch read as pixel art, each source pixel a solid block, so the bevel
// scales with the card instead of smearing. The wand's cards carry a name where the
// galleries carry a rendered model.
Button* Wand::make_tile(const String& text, double side_px, const String& hint) {
    const double m = menu_m_;
    Button* const btn = memnew(Button);
    btn->set_text(text);
    btn->set_clip_text(true);
    btn->set_tooltip_text(hint);
    btn->add_theme_font_override("font", font_);
    btn->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * m));
    btn->add_theme_color_override("font_color", Color(1, 1, 1));
    btn->add_theme_color_override("font_hover_color", Color(1, 1, 1));
    btn->add_theme_color_override("font_pressed_color", Color(1, 1, 1));
    btn->add_theme_stylebox_override("normal", square_style(card_tex_, Color(1, 1, 1)));
    btn->add_theme_stylebox_override("hover", square_style(card_tex_, button_hover_tint()));
    btn->add_theme_stylebox_override("pressed", square_style(card_tex_, button_press_tint()));
    btn->add_theme_stylebox_override("focus", square_style(card_tex_, Color(1, 1, 1)));
    btn->set_custom_minimum_size(Vector2(static_cast<float>(side_px), static_cast<float>(side_px)));
    return btn;
}

Ref<StyleBoxTexture> Wand::square_style(const Ref<Texture2D>& tex, const Color& tint) const {
    Ref<StyleBoxTexture> box;
    box.instantiate();
    box->set_texture(tex);
    box->set_modulate(tint);
    return box;
}

// A SQUARE icon button: the texture stretched onto a `side` (in units) square, so the
// icon stays 1:1 at every scale - the same shape the settings menu uses for its reset
// and heading icons.
Button* Wand::make_icon_button(const Ref<Texture2D>& tex, double side_units) {
    Button* const btn = memnew(Button);
    btn->set_text("");
    btn->add_theme_stylebox_override("normal", square_style(tex, Color(1, 1, 1)));
    btn->add_theme_stylebox_override("hover", square_style(tex, button_hover_tint()));
    btn->add_theme_stylebox_override("pressed", square_style(tex, button_press_tint()));
    btn->add_theme_stylebox_override("focus", square_style(tex, Color(1, 1, 1)));
    btn->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
    btn->set_custom_minimum_size(Vector2(static_cast<float>(side_units),
                                         static_cast<float>(side_units)) *
                                 static_cast<float>(menu_m_));
    return btn;
}

// A text button of an exact pixel size. Every other button in the menu lands here - the
// tabs and the cards - so their style and their text cannot differ.
Button* Wand::make_button_px(const String& text, const Vector2& size_px) {
    Button* const btn = memnew(Button);
    btn->set_text(text);
    btn->set_clip_text(true);
    btn->add_theme_font_override("font", font_);
    btn->add_theme_font_size_override("font_size", static_cast<int32_t>(kUnitFont * menu_m_));
    btn->add_theme_color_override("font_color", Color(1, 1, 1));
    btn->add_theme_color_override("font_hover_color", Color(1, 1, 1));
    btn->add_theme_color_override("font_pressed_color", Color(1, 1, 1));
    // The tabs are narrower than the art's own 200 units (kMenuTabW is 130), so the box
    // is 9-sliced: the bevel keeps its 4 units and the flat middle takes the loss,
    // instead of the whole frame squeezing to two thirds of its size.
    Ref<StyleBoxTexture> normal;
    Ref<StyleBoxTexture> hover;
    Ref<StyleBoxTexture> pressed;
    if (ui_art_.is_valid()) {
        normal = ui_art_->call("nine_slice", button_tex_, kButtonCap, menu_m_);
        hover = ui_art_->call("nine_slice", button_tex_, kButtonCap, menu_m_,
                              button_hover_tint());
        pressed = ui_art_->call("nine_slice", button_tex_, kButtonCap, menu_m_,
                                tab_press_tint());
    }
    btn->add_theme_stylebox_override("normal", normal);
    btn->add_theme_stylebox_override("hover", hover);
    btn->add_theme_stylebox_override("pressed", pressed);
    btn->add_theme_stylebox_override("focus", normal);
    btn->set_custom_minimum_size(size_px);
    return btn;
}
