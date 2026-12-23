// The title screen's layout: everything that depends on the window, resolved
// once per resize so `_draw` reads numbers instead of asking the font.
//
// The screen's layout is in units (`UIScale`): at GUI scale 2 a 240-unit card is
// 480 px, and the whole screen grows with the rest of the interface. The right
// column is placed top to bottom — each panel's top depends on where the one
// above it ended — so the order of the three calls below IS the layout.

#include "godot_bindings/title_screen.hpp"

#include "godot_bindings/title_screen_internal.hpp"
#include "godot_bindings/ui_sheen.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/style_box.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr double kFallbackScale = 2.0;

double global_scale(const Node* owner) {
    Node* const ui_scale = owner->get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

}  // namespace

// The font size, in units, at which the wordmark is exactly as wide as the
// column. Measured rather than tabled, because a font's advance widths are not
// linear enough in the size to trust one multiplication: it scales from the
// reference size and corrects once against what that produced.
double TitleScreen::wordmark_size(double s) {
    const double target = title_ui::kColumn * s;
    double px = title_ui::kWordmarkRef * s;
    // The font the label actually draws with, not the house constant: measuring
    // one face and drawing another is how a candidate font ends up overflowing
    // the column it was fitted to.
    const Ref<Font> face = wordmark_->get_theme_font("font");
    if (face.is_null()) {
        return px / std::max(s, 1.0);
    }
    for (int32_t pass = 0; pass < 2; ++pass) {
        const double width =
            // NOLINTNEXTLINE(bugprone-swapped-arguments) - the order is Font::get_string_size's own: text, alignment, width, font_size
            face->get_string_size(wordmark_->get_text(), HORIZONTAL_ALIGNMENT_LEFT, -1,
                                  static_cast<int32_t>(std::round(px)))
                .x;
        if (width <= 0.0) {
            break;
        }
        px *= target / width;
    }
    return px / s;
}

void TitleScreen::layout() {
    const double s = std::max(global_scale(this), 1.0);
    const double height_units = get_size().y / s;
    // The screen's own height decides the margin and the first row, so the same
    // design survives a 720p window: a fixed row of units designed for 1080p
    // would run the Quit row into the footer on anything shorter.
    margin_ = std::min(title_ui::kMargin, height_units * 0.08);
    wordmark_y_ = std::min(54.0, height_units * 0.10);
    // The title is the column's width, and the list follows its rule down: the
    // air between the rule and the first row is the one relationship the two
    // keep, so a bigger wordmark lengthens the block instead of landing on
    // CONTINUE.
    const double mark = wordmark_size(s);
    const int32_t mark_px = static_cast<int32_t>(std::round(mark * s));
    const Vector2 at(margin_ * s, wordmark_y_ * s);
    wordmark_->set_position(at);
    wordmark_->add_theme_font_size_override("font_size", mark_px);

    // The border: one copy per direction, one border out from the word, at the
    // word's own size and face — the face read back off the LABEL, so a
    // candidate font borders itself.
    const double border = title_ui::kWordmarkBorder * s;
    const Vector2 directions[8] = {Vector2(-1.0, 0.0),  Vector2(1.0, 0.0),
                                   Vector2(0.0, -1.0),  Vector2(0.0, 1.0),
                                   Vector2(-0.70710678, -0.70710678),
                                   Vector2(0.70710678, -0.70710678),
                                   Vector2(-0.70710678, 0.70710678),
                                   Vector2(0.70710678, 0.70710678)};
    for (int32_t i = 0; i < wordmark_border_.size(); ++i) {
        Label* const copy = title_ui::variant_cast<Label>(wordmark_border_[i]);
        copy->add_theme_font_override("font", wordmark_->get_theme_font("font"));
        copy->add_theme_font_size_override("font_size", mark_px);
        copy->set_position(at + Vector2(std::round(directions[i].x * border),
                                        std::round(directions[i].y * border)));
    }

    // Under the BASELINE, which is where the letters actually end: a multiple of
    // the font size puts the rule wherever the face's own proportions land.
    const Ref<Font> face = wordmark_->get_theme_font("font");
    const double ascent = face.is_valid() ? face->get_ascent(mark_px) : 0.0;
    mark_rule_y_ = wordmark_y_ + ascent / s + title_ui::kWordmarkRuleAir;
    rows_y_ = std::ceil(std::max(std::min(title_ui::kFirstRow, height_units * 0.34),
                                 mark_rule_y_ + title_ui::kWordmarkAir));
    rows_->set_position(Vector2(margin_ * s, rows_y_ * s));
    rows_->add_theme_constant_override("separation",
                                       static_cast<int32_t>(title_ui::kRowGap * s));
    for (int32_t i = 0; i < buttons_.size(); ++i) {
        Button* const button = title_ui::variant_cast<Button>(buttons_[i]);
        button->set_custom_minimum_size(
            Vector2(title_ui::kColumn, title_ui::kRowH) * s);
        button->add_theme_font_size_override(
            "font_size", static_cast<int32_t>(title_ui::kLabelUnits * s));
        // Only the text inset is rewritten here, so the per-state tints survive a
        // re-layout. Focus is not in this list: it is an empty box, so it has no
        // texture to inset.
        const char* const states[] = {"normal", "hover", "pressed", "disabled"};
        for (const char* state : states) {
            const Ref<StyleBox> box = button->get_theme_stylebox(state);
            if (box.is_null()) {
                continue;
            }
            const Ref<Resource> copy = box->duplicate();
            StyleBoxTexture* const texture = Object::cast_to<StyleBoxTexture>(copy.ptr());
            if (texture == nullptr) {
                continue;
            }
            texture->set_content_margin(SIDE_LEFT, 6.0 * s);
            texture->set_content_margin(SIDE_RIGHT, 6.0 * s);
            button->add_theme_stylebox_override(state, texture);
        }
    }
    footer_->set_position(Vector2(margin_ * s,
                                  (height_units - margin_ - title_ui::kFooterUnits * 1.7) * s));
    footer_->add_theme_font_size_override(
        "font_size", static_cast<int32_t>(title_ui::kFooterUnits * s));

    build_grid();
    position_profile();
    position_friends();
    position_log();
    place_card_sheen();
    queue_redraw();
}

// The profile card's rect and its rows for this window: the artwork at one art
// pixel per unit, right-aligned to the margin, its top on the wordmark's line.
// It is NOT snapped to the scrim's cells — it is an image, and rounding its edges
// to the grid would resample its frame.
void TitleScreen::position_profile() {
    profile_rect_ = Rect2();
    const double s = std::max(global_scale(this), 1.0);
    const double room = get_size().x / s - (margin_ + title_ui::kColumn) - 24.0 - margin_;
    if (room < title_ui::kProfileCardW) {
        for (int32_t i = 0; i < profile_rows_.size(); ++i) {
            title_ui::variant_cast<Button>(profile_rows_[i])->set_visible(false);
        }
        return;
    }
    const double w = title_ui::kProfileCardW * s;
    const double h = title_ui::kProfileCardH * s;
    const double right = std::round(get_size().x - margin_ * s);
    const double left = right - w;
    const double top = std::round(wordmark_y_ * s);
    profile_rect_ = Rect2(Vector2(left, top), Vector2(w, h));
    // The rows are the only controls on the card. Each is a band centred on its
    // icon in the art, and its label starts where the guide's red bar does.
    for (int32_t i = 0; i < profile_rows_.size(); ++i) {
        Button* const button = title_ui::variant_cast<Button>(profile_rows_[i]);
        button->set_visible(true);
        button->set_position(Vector2(left + title_ui::kProfileRowInset * s,
                                     top + title_ui::kProfileRowTops[i] * s));
        button->set_size(Vector2(w - (title_ui::kProfileRowInset + 6.0) * s,
                                 title_ui::kProfileRowH * s));
        style_flat(button, s, 6.0, title_ui::kProfileSmallUnits);
    }
}

// The friends card is the MIDDLE card of the right-hand rail: under the profile
// card, above the update log, right-aligned with the profile card's own 240
// units — it is its artwork's size too. It does not stretch: the list area is the
// art's, so the log is placed under the card's bottom edge instead. The controls
// are the art's own boxes, so a resize moves them with the card.
void TitleScreen::position_friends() {
    friends_rect_ = Rect2();
    const double s = std::max(global_scale(this), 1.0);
    const double room = get_size().x / s - (margin_ + title_ui::kColumn) - 24.0 - margin_;
    if (room < title_ui::kFriendsCardW || profile_rect_.get_size().x <= 0.0) {
        hide_friends();
        return;
    }
    const double right = std::round(get_size().x - margin_ * s);
    const double top = std::round(profile_rect_.get_end().y + cell_);
    friends_rect_ = Rect2(Vector2(right - title_ui::kFriendsCardW * s, top),
                          Vector2(title_ui::kFriendsCardW, title_ui::kFriendsCardH) * s);

    const Rect2 search_box(10.0, 26.0, 220.0, 14.0);
    Rect2 field = friends_box(search_box);
    // One unit taller than the art's box: a LineEdit centres its text on a whole
    // font line, and the art's 14 units land the baseline half a unit above the
    // guide's y 36; 15 lands it on 36.
    field.set_size(Vector2(field.get_size().x, field.get_size().y + s));
    friends_search_->set_visible(true);
    friends_search_->set_position(field.get_position());
    friends_search_->set_size(field.get_size());
    friends_search_->add_theme_font_size_override(
        "font_size", static_cast<int32_t>(title_ui::kFriendsSmallUnits * s));
    // The inset is in units, so it is applied here rather than in build_friends.
    const char* const field_states[] = {"normal", "focus"};
    for (const char* state : field_states) {
        const Ref<StyleBox> box = friends_search_->get_theme_stylebox(state);
        if (box.is_null()) {
            continue;
        }
        const Ref<Resource> copy = box->duplicate();
        StyleBoxFlat* const flat = Object::cast_to<StyleBoxFlat>(copy.ptr());
        if (flat == nullptr) {
            continue;
        }
        flat->set_content_margin(SIDE_LEFT, 14.0 * s);
        flat->set_content_margin(SIDE_RIGHT, 4.0 * s);
        friends_search_->add_theme_stylebox_override(state, flat);
    }
    const Rect2 tab_box(10.0, 44.0, 72.0, 16.0);
    for (int32_t i = 0; i < friends_tabs_.size(); ++i) {
        Button* const tab = title_ui::variant_cast<Button>(friends_tabs_[i]);
        // The art's segment less its bottom border: the label's baseline needs an
        // odd height, and that last row is where the active tab's accent
        // underline goes.
        const Rect2 segment(
            tab_box.get_position() + Vector2(title_ui::kFriendsTabStep * static_cast<double>(i), 0.0),
            Vector2(tab_box.get_size().x, tab_box.get_size().y - 1.0));
        const Rect2 box = friends_box(segment);
        tab->set_visible(true);
        tab->set_position(box.get_position());
        tab->set_size(box.get_size());
        tab->add_theme_constant_override("h_separation", 0);
        // Centred, because the three tabs are segments of one box of equal width:
        // a label pinned to the left of an even box reads as text that fell into
        // it, not as a tab.
        tab->set_text_alignment(HORIZONTAL_ALIGNMENT_CENTER);
        style_flat(tab, s, 2.0, title_ui::kFriendsSmallUnits);
        // The active tab is the bright label; the others are dim, so the tab you
        // are on is legible without a second marker beside the underline.
        const bool on = i == friends_tab_;
        const Color colour = on ? title_ui::profile_text() : title_ui::profile_dim();
        tab->add_theme_color_override("font_color", colour);
        tab->add_theme_color_override("font_hover_color", colour);
        tab->add_theme_color_override("font_focus_color", colour);
        tab->add_theme_color_override("font_pressed_color", colour);
    }
    friends_add_->set_visible(true);
    const Rect2 add_box(84.0, 157.0, 72.0, 15.0);
    const Rect2 add = friends_box(add_box);
    friends_add_->set_position(add.get_position());
    friends_add_->set_size(add.get_size());
    style_flat(friends_add_, s, title_ui::kFriendsAddLabelX, title_ui::kFriendsSmallUnits);
}

// One of the card's boxes, from the art's own pixels to this window's.
Rect2 TitleScreen::friends_box(const Rect2& local) const {
    const double s = std::max(global_scale(this), 1.0);
    return Rect2(friends_rect_.get_position() + local.get_position() * s,
                 local.get_size() * s);
}

void TitleScreen::hide_friends() {
    if (friends_search_ != nullptr) {
        friends_search_->set_visible(false);
    }
    for (int32_t i = 0; i < friends_tabs_.size(); ++i) {
        title_ui::variant_cast<Button>(friends_tabs_[i])->set_visible(false);
    }
    if (friends_add_ != nullptr) {
        friends_add_->set_visible(false);
    }
}

// The patch card is the last card of the right-hand rail: one cell under the
// friends card, right-aligned with it, at its art's height rather than its
// entries'. It is dropped rather than clipped when there is no room, and its
// floor is the window's own margin — the footer is on the far left.
void TitleScreen::position_log() {
    log_rect_ = Rect2();
    if (log_entries_.is_empty()) {
        return;
    }
    const double s = std::max(global_scale(this), 1.0);
    const double room = get_size().x / s - (margin_ + title_ui::kColumn) - 24.0 - margin_;
    if (room < title_ui::kLogCardW) {
        return;
    }
    const Rect2 anchor = friends_rect_.get_size().x > 0.0 ? friends_rect_ : profile_rect_;
    if (anchor.get_size().x <= 0.0) {
        return;
    }
    const double top = std::round(anchor.get_end().y + cell_);
    const double floor_y = get_size().y - 2.0 * s;
    if (top + title_ui::kLogCardH * s > floor_y) {
        return;
    }
    const double right = std::round(get_size().x - margin_ * s);
    log_rect_ = Rect2(Vector2(right - title_ui::kLogCardW * s, top),
                      Vector2(title_ui::kLogCardW, title_ui::kLogCardH) * s);
}

// The same light on the three cards, confined to their frames. A card's inside
// is a surface with text on it, and additive light over text is a smudge — but
// its edge is where a reflection would catch, so that is what is lit.
void TitleScreen::place_card_sheen() {
    const double s = std::max(global_scale(this), 1.0);
    const double ring = 2.0 * std::max(1.0, std::round(s));
    const Rect2 rects[3] = {profile_rect_, friends_rect_, log_rect_};
    for (int32_t i = 0; i < card_sheen_.size(); ++i) {
        UISheen* const sheen = title_ui::variant_cast<UISheen>(card_sheen_[i]);
        const Rect2 rect = rects[i];
        if (rect.get_size().x <= 0.0 || rect.get_size().y <= 0.0) {
            sheen->set_moving(false);
            continue;
        }
        sheen->set_position(rect.get_position());
        sheen->set_size(rect.get_size());
        sheen->configure(title_ui::kSheenCardStrength, title_ui::kSheenPhase[i], ring, 0.0, s);
        sheen->set_moving(motion_);
    }
}
