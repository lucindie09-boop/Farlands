// The title screen's rows: the action column for either page, and the flat rows
// the two right-hand panels use. Real Buttons rather than painted rows, because
// buttons bring hover, keyboard focus, gamepad focus and `pressed` with them.

#include "godot_bindings/title_screen.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/title_screen_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/style_box.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/variant.hpp>

using namespace godot;

namespace {

constexpr const char* kRowPrimary = "PLAY";
constexpr const char* kRowResume = "CONTINUE";

constexpr const char* kProfileRowLabels[3] = {"Change Skin", "Cape", "Account Settings"};

// A stylebox duplicated into a flat one, for the rows that are restyled per
// frame: the font's metrics change with the window, the colours do not.
Ref<StyleBoxFlat> duplicate_flat(const Ref<StyleBox>& box) {
    if (box.is_null()) {
        return Ref<StyleBoxFlat>();
    }
    const Ref<Resource> copy = box->duplicate();
    return Ref<StyleBoxFlat>(Object::cast_to<StyleBoxFlat>(copy.ptr()));
}

void transparent(Ref<StyleBoxFlat>& box) {
    box.instantiate();
    box->set_bg_color(Color(0, 0, 0, 0));
}

}  // namespace

// Rebuild the column for `page`. The rows are freed and made again rather than
// hidden, because a hidden row still takes part in focus order and in `buttons_`
// — and the one thing this screen cannot get wrong is which rows the player can
// reach.
void TitleScreen::build_page() {
    while (rows_->get_child_count() > 0) {
        Node* child = rows_->get_child(0);
        rows_->remove_child(child);
        child->queue_free();
    }
    buttons_.clear();
    focus_index_ = 0;
    if (page_ == kPageWorlds) {
        if (worlds_.is_empty()) {
            // Nothing to pick. The row says so instead of the list being
            // silently blank.
            add_row("NO WORLDS YET", callable_mp(this, &TitleScreen::on_back),
                    title_ui::tint_multi());
        }
        for (int32_t i = 0; i < worlds_.size(); ++i) {
            const Dictionary world = worlds_[i];
            add_row(world.get("name", ""),
                    callable_mp(this, &TitleScreen::on_world).bind(i), title_ui::tint_play());
        }
        add_row("BACK", callable_mp(this, &TitleScreen::on_back), title_ui::tint_settings());
        quit_index_ = -1;
    } else {
        add_row(world_exists_ ? kRowResume : kRowPrimary,
                callable_mp(this, &TitleScreen::on_start), title_ui::tint_play());
        add_row("SINGLEPLAYER", callable_mp(this, &TitleScreen::on_singleplayer),
                title_ui::tint_single());
        add_row("MULTIPLAYER", callable_mp(this, &TitleScreen::on_multiplayer),
                title_ui::tint_multi());
        add_row("SETTINGS", callable_mp(this, &TitleScreen::on_settings),
                title_ui::tint_settings());
        quit_index_ = buttons_.size();
        add_row("QUIT", callable_mp(this, &TitleScreen::on_quit), title_ui::tint_quit());
    }
}

void TitleScreen::add_row(const String& text, const Callable& handler, const Color& tint) {
    Button* button = memnew(Button);
    button->set_text(text);
    button->set_clip_text(true);
    button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    button->add_theme_font_override("font", font_);
    button->add_theme_color_override("font_color", Color(1, 1, 1, 1));
    button->add_theme_color_override("font_focus_color", Color(1, 1, 1, 1));
    button->add_theme_color_override("font_hover_color", Color(1, 1, 1, 1));
    button->add_theme_color_override("font_pressed_color", Color(1, 1, 1, 1));

    // The house fill at the texture's own grey, and then the row's own colour
    // while it is the current one. The focus stylebox is EMPTY on purpose: Godot
    // draws it over the state's own box, so a filled one hides the press and the
    // row would look identical down and held. Selection is the accent bar in
    // _draw instead, which also leaves the tint free to be the state's.
    const Ref<Texture2D> texture = title_ui::button_texture();
    StyleBoxTexture* normal = memnew(StyleBoxTexture);
    normal->set_texture(texture);

    const Color tinted = tint_of(tint);
    StyleBoxTexture* hover = memnew(StyleBoxTexture);
    hover->set_texture(texture);
    hover->set_modulate(tinted);

    StyleBoxEmpty* focused = memnew(StyleBoxEmpty);

    StyleBoxTexture* pressed = memnew(StyleBoxTexture);
    pressed->set_texture(texture);
    pressed->set_modulate(Color(tinted.r * title_ui::kPressedDarken,
                                tinted.g * title_ui::kPressedDarken,
                                tinted.b * title_ui::kPressedDarken));

    button->add_theme_stylebox_override("normal", normal);
    button->add_theme_stylebox_override("hover", hover);
    button->add_theme_stylebox_override("pressed", pressed);
    button->add_theme_stylebox_override("focus", focused);
    button->add_theme_stylebox_override("disabled", normal);
    button->connect("pressed", handler);

    const int32_t index = buttons_.size();
    // The footer describes the row under the focus on the world list, so it is
    // re-read here and not only when the page changes.
    button->connect("focus_entered",
                    callable_mp(this, &TitleScreen::on_row_focus).bind(index));
    // Hover moves the focus rather than sitting beside it: two highlighted rows
    // at once is the state a menu must never be in, and a mouse player who then
    // reaches for Enter should continue from the row they were pointing at.
    button->connect("mouse_entered",
                    callable_mp(this, &TitleScreen::on_row_hover).bind(as_variant(button)));
    rows_->add_child(button);
    buttons_.append(as_variant(button));
}

// The modulate that makes the grey texture read as `target`: the fill it
// multiplies is button_fill(), so the tint is that target over the grey.
Color TitleScreen::tint_of(const Color& target) {
    const Color fill = title_ui::button_fill();
    return Color(target.r / fill.r, target.g / fill.g, target.b / fill.b);
}

void TitleScreen::set_row_text(int32_t index, const String& text) {
    if (index >= 0 && index < buttons_.size()) {
        title_ui::variant_cast<Button>(buttons_[index])->set_text(text);
    }
}

void TitleScreen::on_row_focus(int32_t index) {
    focus_index_ = index;
    refresh_footer();
    queue_redraw();
}

void TitleScreen::on_row_hover(Button* button) {
    if (button != nullptr && !button->has_focus()) {
        button->grab_focus();
    }
}

// The profile card's three rows. They are FLAT — a transient tint of their own
// rather than button.png — because they sit inside a panel and a grey button on
// a dark card reads as a second, louder interface. They are NOT in `buttons_`:
// that array is the action column, and its index drives the accent bar's position.
void TitleScreen::build_profile_rows() {
    for (int32_t i = 0; i < 3; ++i) {
        Button* button = flat_button(kProfileRowLabels[i]);
        button->connect("pressed", callable_mp(this, &TitleScreen::on_profile_row).bind(i));
        add_child(button);
        profile_rows_.append(as_variant(button));
    }
}

// The friends card's controls: a search field, three tabs and Add Friend. All
// flat, all the same treatment as the profile rows — they live inside a panel.
void TitleScreen::build_friends() {
    friends_search_ = memnew(LineEdit);
    friends_search_->set_placeholder("Search friends...");
    friends_search_->set_max_length(32);
    friends_search_->add_theme_font_override("font", font_);
    friends_search_->add_theme_color_override("font_color", title_ui::profile_text());
    friends_search_->add_theme_color_override("font_placeholder_color", title_ui::profile_dim());
    friends_search_->add_theme_color_override("caret_color", accent_);
    // The art supplies the box and the magnifier, so the field itself is
    // invisible: no fill, no border, and 14 units of left inset put the text on
    // the guide's x 24 (the box starts at 10).
    Ref<StyleBoxFlat> field;
    transparent(field);
    field->set_content_margin(SIDE_LEFT, 14.0);
    field->set_content_margin(SIDE_RIGHT, 4.0);
    field->set_content_margin(SIDE_TOP, 0.0);
    field->set_content_margin(SIDE_BOTTOM, 0.0);
    friends_search_->add_theme_stylebox_override("normal", field);
    Ref<StyleBoxFlat> focus_field = duplicate_flat(field);
    friends_search_->add_theme_stylebox_override("focus", focus_field);
    // The accent frame is this screen's drawing, so a focus change has to ask
    // for a repaint.
    friends_search_->connect("focus_entered", callable_mp(this, &TitleScreen::redraw));
    friends_search_->connect("focus_exited", callable_mp(this, &TitleScreen::redraw));
    // The field filters the list. With no friends the result is the same either
    // way, but the field is wired rather than decorative.
    friends_search_->connect("text_changed",
                             callable_mp(this, &TitleScreen::on_friends_search_changed));
    add_child(friends_search_);

    for (int32_t i = 0; i < 3; ++i) {
        Button* tab = flat_button(title_ui::kFriendsTabs[i]);
        tab->connect("pressed", callable_mp(this, &TitleScreen::on_friends_tab).bind(i));
        add_child(tab);
        friends_tabs_.append(as_variant(tab));
    }

    friends_add_ = flat_button("Add Friend");
    friends_add_->connect("pressed", callable_mp(this, &TitleScreen::on_friends_add));
    add_child(friends_add_);
}

// One flat row button, the shape both panels use: no texture, a transient tint,
// the engine's own hover/focus/press and an accent bar on the focused one.
Button* TitleScreen::flat_button(const String& text) {
    Button* button = memnew(Button);
    button->set_text(text);
    button->set_clip_text(true);
    button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    button->add_theme_font_override("font", font_);
    // The row shows where you are with its TEXT, not with a box: a filled
    // highlight rectangle inside a panel is the panel drawing a second, lighter
    // panel around the pointer. Rest is recessed, the row you are on is white,
    // and it presses to the accent.
    button->add_theme_color_override("font_color", title_ui::profile_dim());
    button->add_theme_color_override("font_hover_color", title_ui::profile_text());
    button->add_theme_color_override("font_focus_color", title_ui::profile_text());
    button->add_theme_color_override("font_pressed_color", title_ui::profile_text());
    Ref<StyleBoxFlat> normal;
    transparent(normal);
    Ref<StyleBoxFlat> hover;
    transparent(hover);
    Ref<StyleBoxFlat> pressed;
    transparent(pressed);
    Ref<StyleBoxFlat> focus;
    transparent(focus);
    // The accent bar on the left edge, the same marker the column uses for the
    // row you are on.
    focus->set_border_width(SIDE_LEFT, 2);
    button->add_theme_stylebox_override("normal", normal);
    button->add_theme_stylebox_override("hover", hover);
    button->add_theme_stylebox_override("pressed", pressed);
    button->add_theme_stylebox_override("focus", focus);
    return button;
}

// Every flat row's metrics take the window's scale, and its focus bar takes the
// accent — which is mixed with the world's sky warmth in open(), so it cannot be
// known when the rows are built.
void TitleScreen::style_flat(Button* button, double s, double left_inset, double font_units) {
    button->add_theme_font_size_override("font_size",
                                         static_cast<int32_t>(font_units * s));
    const char* const states[] = {"normal", "hover", "pressed", "focus"};
    for (const char* state : states) {
        Ref<StyleBoxFlat> box = duplicate_flat(button->get_theme_stylebox(state));
        if (box.is_null()) {
            continue;
        }
        box->set_content_margin(SIDE_LEFT, left_inset * s);
        box->set_content_margin(SIDE_RIGHT, 2.0 * s);
        if (String(state) == "focus") {
            // The bar alone marks the row you are on; there is no fill behind it.
            box->set_border_color(accent_);
        }
        button->add_theme_stylebox_override(state, box);
    }
    // Pressed is the accent for the moment the finger is down: feedback without
    // a shape change, and it cannot be known at build time because the accent is
    // mixed with the sky's warmth.
    button->add_theme_color_override("font_pressed_color", accent_);
}

void TitleScreen::on_friends_tab(int32_t index) {
    if (index == friends_tab_) {
        return;
    }
    friends_tab_ = index;
    queue_redraw();
}
