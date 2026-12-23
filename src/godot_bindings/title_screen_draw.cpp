// Everything the title screen paints itself. The rows are real Buttons and one
// sheen node sits over each card's frame, so this file is the plate, the
// wordmark's steel rule, the accent bar and the three left-hand cards' words.

#include "godot_bindings/title_screen.hpp"

#include "godot_bindings/title_screen_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>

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

void TitleScreen::_draw() {
    const double s = std::max(global_scale(this), 1.0);
    draw_scrim();

    // The wordmark's rule: the full column, in steel. The four bands are
    // stacked, not smoothed: a pixel rule that fades is a soft line, and every
    // other edge on this screen is hard.
    //
    // On the device grid: neither the margin nor the rule's drop is a whole pixel
    // once the GUI scale has been through them, and a beam drawn from a
    // fractional origin rasterises its two diagonals differently — the lower one
    // covers a column the upper one misses, so one end of the point reads longer
    // than the other.
    const double rule_x = std::round(margin_ * s);
    const double rule_y = std::round(mark_rule_y_ * s);
    const double rule_w = title_ui::kColumn * s;
    const double band = title_ui::kRuleBand * s;
    const double half = band * 2.0;
    const double tip = title_ui::kRuleTip * s;
    const double tall = half * 2.0;
    const Color tones[4] = {title_ui::rule_hi(), title_ui::rule_face(), title_ui::rule_low(),
                            title_ui::rule_shade()};

    // The rim: the same beam OFFSET perpendicular by half a unit, one polygon.
    // Offsetting rather than insetting is the whole of it — a rim drawn a pixel
    // in from each row's edge is one dot per row, while a rim one pixel away
    // ACROSS the edge runs four or five pixels in every row and reads as a line.
    const double edge = std::round(title_ui::kRuleEdge * s);
    if (edge > 0.0) {
        const double diagonal = std::sqrt(tip * tip + half * half);
        const double out_x = edge * half / diagonal;
        const double out_y = edge * tip / diagonal;
        PackedVector2Array rim;
        rim.append(Vector2(rule_x - edge, rule_y + half));
        rim.append(Vector2(rule_x + tip - out_x, rule_y - out_y));
        rim.append(Vector2(rule_x + rule_w - tip + out_x, rule_y - out_y));
        rim.append(Vector2(rule_x + rule_w + edge, rule_y + half));
        rim.append(Vector2(rule_x + rule_w - tip + out_x, rule_y + tall + out_y));
        rim.append(Vector2(rule_x + tip - out_x, rule_y + tall + out_y));
        draw_colored_polygon(rim, title_ui::rule_edge_color());
    }
    // The beam itself: four bands, each a trapezoid, so the taper is one straight
    // edge across the whole bar. The insets are deliberately NOT rounded — a
    // row's own inset rounded to the pixel is what turned the end into a
    // staircase in an earlier build.
    for (int32_t i = 0; i < 4; ++i) {
        const double top = static_cast<double>(i) * band;
        const double low = top + band;
        const double it = tip * std::abs(top - half) / half;
        const double ib = tip * std::abs(low - half) / half;
        PackedVector2Array face;
        face.append(Vector2(rule_x + it, rule_y + top));
        face.append(Vector2(rule_x + rule_w - it, rule_y + top));
        face.append(Vector2(rule_x + rule_w - ib, rule_y + low));
        face.append(Vector2(rule_x + ib, rule_y + low));
        draw_colored_polygon(face, tones[i]);
    }

    // The accent: one bar on the focused row.
    if (focus_index_ >= 0 && focus_index_ < buttons_.size()) {
        const double row_y =
            rows_y_ + static_cast<double>(focus_index_) * (title_ui::kRowH + title_ui::kRowGap);
        draw_rect(Rect2((margin_ - title_ui::kFocusBarInset) * s,
                        row_y * s + title_ui::kRowH * 0.10 * s, title_ui::kFocusBarW * s,
                        title_ui::kRowH * 0.80 * s),
                  accent_);
    }
    draw_profile();
    draw_log();
    draw_friends();
}

// The profile card: the artwork at one art pixel per UI unit, and the four things
// it cannot know drawn into its own boxes — the player's face in the HEAD box,
// the name, the state's word beside the art's dot, and the three row labels over
// the art's icons. The labels are the row Buttons' own text.
void TitleScreen::draw_profile() {
    if (profile_rect_.get_size().x <= 0.0) {
        return;
    }
    const double s = std::max(global_scale(this), 1.0);
    const Vector2 at = profile_rect_.get_position();
    draw_texture_rect(title_ui::profile_card_texture(), profile_rect_, false);
    const Vector2 head_at(at.x + 12.0 * s, at.y + 10.0 * s);
    const Rect2 head(head_at, Vector2(26.0, 26.0) * s);
    draw_texture_rect_region(title_ui::skin_texture(), head, Rect2(8.0, 8.0, 8.0, 8.0));
    // NOLINTNEXTLINE(bugprone-swapped-arguments) - the order is CanvasItem::draw_string's own: font, pos, text, alignment, width, font_size
    draw_string(font_, at + Vector2(44.0, 20.0) * s, "VoxelSteve", HORIZONTAL_ALIGNMENT_LEFT, -1,
                static_cast<int32_t>(title_ui::kProfileNameUnits * s),
                title_ui::profile_text());
    // NOLINTNEXTLINE(bugprone-swapped-arguments) - the order is CanvasItem::draw_string's own: font, pos, text, alignment, width, font_size
    draw_string(font_, at + Vector2(55.0, 34.0) * s, "Online", HORIZONTAL_ALIGNMENT_LEFT, -1,
                static_cast<int32_t>(title_ui::kProfileSmallUnits * s),
                title_ui::profile_dim());
}

// The friends card: the artwork, and only the things it cannot know — FRIENDS on
// the guide's mark, the state right-aligned in the header, the accent on the
// search box while it has focus, and the empty list. Nothing here draws a friend
// row, because there are no friends to draw.
void TitleScreen::draw_friends() {
    if (friends_rect_.get_size().x <= 0.0) {
        return;
    }
    const double s = std::max(global_scale(this), 1.0);
    const double px = std::max(1.0, std::round(s));
    draw_texture_rect(title_ui::friends_card_texture(), friends_rect_, false);
    const Vector2 at = friends_rect_.get_position();
    // NOLINTNEXTLINE(bugprone-swapped-arguments) - the order is CanvasItem::draw_string's own: font, pos, text, alignment, width, font_size
    draw_string(font_, at + Vector2(28.0, 20.0) * s, "FRIENDS", HORIZONTAL_ALIGNMENT_LEFT, -1,
                static_cast<int32_t>(title_ui::kFriendsLabelUnits * s),
                title_ui::profile_text());
    // The state, right-aligned: there is no service to count, so it says what is
    // true.
    const int32_t small = static_cast<int32_t>(title_ui::kFriendsSmallUnits * s);
    const double state_width =
        font_->get_string_size(title_ui::kFriendsStatus, HORIZONTAL_ALIGNMENT_LEFT, -1, small).x;
    draw_string(font_,
                Vector2(at.x + title_ui::kFriendsStatusRight * s - state_width,
                        at.y + 20.0 * s),
                title_ui::kFriendsStatus, HORIZONTAL_ALIGNMENT_LEFT, -1, small,
                title_ui::profile_dim());
    // The accent is drawn on the art's own 1-unit frame, not by the field's
    // stylebox: the field's rect is one unit taller than the frame.
    if (friends_search_ != nullptr && friends_search_->has_focus()) {
        draw_rect(friends_box(Rect2(10.0, 26.0, 220.0, 14.0)), accent_, false, px);
    }
    // The tabs are a SEGMENTED CONTROL, and the art draws the box and the
    // dividers: all that is left is the accent along the bottom edge of the one
    // that is on.
    const bool on_tab = friends_tab_ >= 0 && friends_tab_ < friends_tabs_.size();
    if (on_tab && title_ui::variant_cast<Button>(friends_tabs_[friends_tab_])->is_visible()) {
        Button* const on = title_ui::variant_cast<Button>(friends_tabs_[friends_tab_]);
        const Rect2 segment = friends_box(Rect2(10.0, 44.0, 72.0, 16.0));
        draw_rect(Rect2(Vector2(on->get_position().x + px, segment.get_end().y - px),
                        Vector2(on->get_size().x - px * 2.0, px)),
                  accent_);
    }

    // The list. Its first two lines are the same on every tab where nothing can
    // be here.
    Array lines;
    const String query =
        friends_search_ != nullptr ? friends_search_->get_text().strip_edges() : String();
    if (friends_tab_ == 0) {
        if (!query.is_empty()) {
            lines.append(String(title_ui::kFriendsNoMatch));
        } else {
            lines.append(String(title_ui::kFriendsEmpty));
            lines.append(String(title_ui::kFriendsReason));
        }
    } else if (friends_tab_ >= 1 && friends_tab_ <= 2) {
        lines.append(String(title_ui::kFriendsEmptyTab[friends_tab_ - 1]));
    }
    const double top = at.y + title_ui::kFriendsListTop * s;
    const double block = (title_ui::kFriendsListBottom - title_ui::kFriendsListTop) * s;
    const double step = title_ui::kLogLineH * s;
    const double first = top + (block - static_cast<double>(lines.size()) * step) * 0.5;
    for (int32_t i = 0; i < lines.size(); ++i) {
        const String text = lines[i];
        const double width =
            font_->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, small).x;
        // Rounded, because a pixel face on a half pixel is a soft face.
        const double baseline =
            std::round(first + static_cast<double>(i) * step + font_->get_ascent(small));
        draw_string(font_, Vector2(friends_rect_.get_center().x - width * 0.5, baseline), text,
                    HORIZONTAL_ALIGNMENT_LEFT, -1, small,
                    i == 0 ? title_ui::profile_text() : title_ui::profile_dim());
    }
}

// The patch card: the artwork, and only the words it cannot know — WHAT'S NEW on
// the guide's mark, the version right-aligned on the other, and the changelog's
// entries in the body under the art's rule. The last entry that would run into
// the frame stops, because the card's height is the art's now.
void TitleScreen::draw_log() {
    if (log_rect_.get_size().x <= 0.0) {
        return;
    }
    const double s = std::max(global_scale(this), 1.0);
    draw_texture_rect(title_ui::log_card_texture(), log_rect_, false);
    const Vector2 at = log_rect_.get_position();
    const int32_t head_size = static_cast<int32_t>(title_ui::kLogHeadingUnits * s);
    const int32_t body_size = static_cast<int32_t>(title_ui::kLogBodyUnits * s);
    draw_string(font_, at + Vector2(28.0, 18.0) * s, title_ui::kLogTitle,
                HORIZONTAL_ALIGNMENT_LEFT, -1, head_size, title_ui::log_text());
    const String version =
        log_version_.is_empty() ? String() : String("v") + log_version_;
    const double version_width =
        font_->get_string_size(version, HORIZONTAL_ALIGNMENT_LEFT, -1, body_size).x;
    draw_string(font_,
                Vector2(at.x + title_ui::kLogVersionRight * s - version_width,
                        at.y + 18.0 * s),
                version, HORIZONTAL_ALIGNMENT_LEFT, -1, body_size, title_ui::log_dim());
    const double bullet = 2.0 * s;
    const double room_w = log_rect_.get_size().x - (title_ui::kLogTextX + 8.0) * s;
    for (int32_t i = 0; i < log_entries_.size(); ++i) {
        const double baseline_y =
            at.y + (title_ui::kLogFirstBaseline + static_cast<double>(i) * title_ui::kLogLineH) * s;
        if (baseline_y > log_rect_.get_end().y - 8.0 * s) {
            break;
        }
        const String text = log_entries_[i];
        // A two-unit square instead of a hyphen: the smallest thing on the card
        // is still a square, which is the whole screen's unit.
        draw_rect(Rect2(Vector2(at.x + title_ui::kLogBulletX * s, baseline_y - 4.0 * s),
                        Vector2(bullet, bullet)),
                  title_ui::log_dim());
        draw_string(font_, Vector2(at.x + title_ui::kLogTextX * s, baseline_y), text,
                    HORIZONTAL_ALIGNMENT_LEFT, static_cast<int32_t>(room_w), body_size,
                    title_ui::log_text());
    }
}

void TitleScreen::draw_scrim() {
    const double cell = cell_;
    const Vector2 square(cell, cell);
    for (int32_t row = 0; row < grid_h_; ++row) {
        for (int32_t col = 0; col < grid_w_; ++col) {
            const int32_t index = row * grid_w_ + col;
            double alpha = cell_alpha(col, row);
            if (alpha <= 0.0 || lifted_.has(index)) {
                continue;
            }
            if (healing_.has(index)) {
                // It fades back in where it left: a hole that snapped shut would
                // read as a flicker, which is the one thing a still screen must
                // not do.
                alpha *= std::clamp(static_cast<double>(healing_.get(index, 0.0)) /
                                        title_ui::kHealTime,
                                    0.0, 1.0);
            }
            if (alpha <= 0.0) {
                continue;
            }
            Color tint = title_ui::scrim_tint();
            tint.a = static_cast<float>(alpha);
            draw_rect(Rect2(Vector2(static_cast<double>(col) * cell,
                                    static_cast<double>(row) * cell),
                            square),
                      tint);
        }
    }
    // What has lifted off: the same flat square, carried right on the wind and
    // fading out.
    const Array indices = lifted_.keys();
    for (int32_t i = 0; i < indices.size(); ++i) {
        const Dictionary lift = lifted_.get(indices[i], Dictionary());
        const double age = static_cast<double>(lift.get("age", 0.0));
        const double fade = std::clamp(
            (title_ui::kLiftLife - age) / (title_ui::kLiftLife * title_ui::kLiftFade), 0.0, 1.0);
        if (fade <= 0.0) {
            continue;
        }
        Color tint = title_ui::scrim_tint();
        tint.a = static_cast<float>(static_cast<double>(lift.get("alpha", 0.0)) * fade);
        const Vector2 origin = lift.get("origin", Vector2());
        const Vector2 velocity = lift.get("velocity", Vector2());
        draw_rect(Rect2(origin + velocity * age, square), tint);
    }
}
