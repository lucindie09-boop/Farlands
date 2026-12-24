// The title cards' input: the pointer over the right-hand rail's controls, the friends
// card's search field, and the notes the card buttons answer with. Split from
// `vk_launcher.cpp` for the line cap -- that file owns the screen's frame, this one owns
// what a click on a card does. The rectangles are `ui/launcher_cards.hpp`'s, in the same
// units the rows take, and the press rule is the left column's own: armed on the down
// edge, fired on the release inside the same control.

#include "src/client/ui/vk_launcher.hpp"

#include "src/client/platform/vk_keys.hpp"
#include "src/client/platform/vk_window.hpp"

#include "ui/launcher_cards.hpp"
#include "ui/title_wind.hpp"

namespace vk1 {
namespace detail {

void Launcher::drive_cards(Window& window, const farlands::ui::Input& input) {
    // The settings screen owns the input while it is up, so the cards stand down with
    // the rows; everywhere else they take the pointer in the layout's own units.
    if (state_.screen() == farlands::ui::launcher::Screen::kSettings) {
        card_hover_ = -1;
        card_held_ = -1;
        card_armed_ = -1;
        return;
    }
    const float scale = scale_;
    const farlands::ui::launcher::Layout layout = state_.layout();
    const farlands::ui::launcher::CardLayout cards =
        farlands::ui::launcher::compute_cards(
            static_cast<float>(extent_.width) / scale,
            static_cast<float>(extent_.height) / scale, layout.margin,
            layout.wordmark.x + layout.wordmark.w, layout.wordmark.y,
            farlands::ui::title_wind::cell_size(static_cast<float>(extent_.height)) / scale);
    const farlands::ui::launcher::CardControls controls =
        farlands::ui::launcher::compute_card_controls(cards);
    int32_t hover = -1;
    for (int32_t i = 0; i < farlands::ui::launcher::kCardControlCount; ++i) {
        if (controls.rects[i].contains(input.x, input.y)) {
            hover = i;
            break;
        }
    }

    if (input.pressed) {
        card_armed_ = hover;
        if (hover == static_cast<int32_t>(
                farlands::ui::launcher::CardControl::kFriendsSearch)) {
            friends_search_focused_ = true;
        } else if (hover >= 0 || over_row(input)) {
            // Another control or a left-column row takes the focus, as a click on any
            // of the game's Buttons does; empty space leaves it where it was.
            friends_search_focused_ = false;
        }
    }
    if (input.released && card_armed_ >= 0) {
        if (card_armed_ == hover) activate_card(card_armed_);
        card_armed_ = -1;
    }
    card_hover_ = hover;
    card_held_ = input.down ? (hover >= 0 ? hover : card_armed_) : -1;

    // Backspace reaches the field on its own edge; the makers' cadence is the chat's,
    // and the search box is a LineEdit, so one press deletes one character for now.
    const bool backspace = window.key_down(Key::kBackspace);
    if (backspace && !backspace_prev_ && friends_search_focused_) field_backspace();
    backspace_prev_ = backspace;
}

// A point over one of the left column's rows, for the search field's blur rule.
bool Launcher::over_row(const farlands::ui::Input& input) const {
    const farlands::ui::launcher::Layout layout = state_.layout();
    for (int32_t i = 0; i < layout.count; ++i) {
        if (layout.rows[i].contains(input.x, input.y)) return true;
    }
    return false;
}

// What a card control answers with: the profile rows and Add Friend note why in the
// footer (the game's own notes), a tab switches the friends list, and the search box's
// press already took the focus above.
void Launcher::activate_card(int32_t control) {
    using farlands::ui::launcher::CardControl;
    switch (static_cast<CardControl>(control)) {
        case CardControl::kProfileSkin:
        case CardControl::kProfileCape:
        case CardControl::kProfileAccount:
            state_.flash(farlands::ui::launcher::kProfileRowNotes[control]);
            pending_ = farlands::ui::launcher::Action::kNotice;
            break;
        case CardControl::kFriendsSearch:
            break;
        case CardControl::kFriendsTabFriends:
        case CardControl::kFriendsTabRequests:
        case CardControl::kFriendsTabBlocked: {
            const int32_t tab =
                control - static_cast<int32_t>(CardControl::kFriendsTabFriends);
            if (tab != friends_tab_) friends_tab_ = tab;
            break;
        }
        case CardControl::kFriendsAdd:
            state_.flash(farlands::ui::launcher::kFriendsAddNote);
            pending_ = farlands::ui::launcher::Action::kNotice;
            break;
        case CardControl::kCount:
            break;
    }
}

void Launcher::type_char(uint32_t codepoint) {
    if (!friends_search_focused_) return;
    // The game's LineEdit takes printable text; the search is ASCII, capped so a paste
    // cannot grow the field past the card.
    if (codepoint < 32 || codepoint > 126 || friends_query_.size() >= 32) return;
    friends_query_.push_back(static_cast<char>(codepoint));
}

void Launcher::field_backspace() {
    if (!friends_search_focused_ || friends_query_.empty()) return;
    friends_query_.pop_back();
}

} // namespace detail
} // namespace vk1
