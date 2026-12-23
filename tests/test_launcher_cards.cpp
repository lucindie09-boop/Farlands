#include "doctest.h"

#include "ui/launcher_cards.hpp"

using farlands::ui::launcher::CardLayout;

TEST_CASE("launcher cards: the rail is right-aligned, stacked, and in the interface's units") {
    // A 1080p window at 2x: 960 x 540 units, the wordmark's line at 54, one 27-pixel scrim
    // cell (13.5 units) between two cards.
    const CardLayout cards =
        farlands::ui::launcher::compute_cards(960.0f, 540.0f, 40.0f, 240.0f, 54.0f, 13.5f);
    CHECK(cards.visible);
    // Right edge on the margin, left edge 240 to its left.
    CHECK(cards.profile.x + cards.profile.w == doctest::Approx(920.0f));
    CHECK(cards.profile.w == doctest::Approx(240.0f));
    // Top on the wordmark's line, and the art's own height in units.
    CHECK(cards.profile.y == doctest::Approx(54.0f));
    CHECK(cards.profile.h == doctest::Approx(100.0f));
    // The friends card is the tall one, then the log, each one gap under the last.
    CHECK(cards.friends.w == doctest::Approx(240.0f));
    CHECK(cards.friends.h == doctest::Approx(180.0f));
    CHECK(cards.friends.y == doctest::Approx(cards.profile.y + 100.0f + 13.5f));
    CHECK(cards.log.w == doctest::Approx(240.0f));
    CHECK(cards.log.h == doctest::Approx(100.0f));
    CHECK(cards.log.y == doctest::Approx(cards.friends.y + 180.0f + 13.5f));
    CHECK(cards.log.y + cards.log.h < 540.0f - 40.0f);
    // The three share the column's left edge.
    CHECK(cards.friends.x == doctest::Approx(cards.profile.x));
    CHECK(cards.log.x == doctest::Approx(cards.profile.x));
}

TEST_CASE("launcher cards: a rail that does not fit drops each card on its own") {
    // A narrow window: the card would land on the title column, so the whole rail is gone.
    const CardLayout narrow =
        farlands::ui::launcher::compute_cards(400.0f, 540.0f, 40.0f, 240.0f, 54.0f, 13.5f);
    CHECK_FALSE(narrow.visible);
    CHECK(narrow.profile.w == doctest::Approx(0.0f));
    // A short window: the log would pass the game's two-unit floor, so it alone is
    // dropped -- the profile and friends cards still draw, which is the game's own rule
    // (`position_log` early-returns; `position_profile`/`position_friends` do not).
    const CardLayout short_window =
        farlands::ui::launcher::compute_cards(960.0f, 400.0f, 40.0f, 240.0f, 54.0f, 13.5f);
    CHECK(short_window.visible);
    CHECK(short_window.profile.w == doctest::Approx(240.0f));
    CHECK(short_window.friends.w == doctest::Approx(240.0f));
    CHECK(short_window.log.w == doctest::Approx(0.0f));
    // A 720p window at 1x: the rail still fits under the wordmark, one 18-pixel cell apart.
    const CardLayout wide =
        farlands::ui::launcher::compute_cards(1280.0f, 720.0f, 40.0f, 240.0f, 54.0f, 18.0f);
    CHECK(wide.visible);
    CHECK(wide.friends.h == doctest::Approx(180.0f));
    CHECK(wide.log.y + wide.log.h < 720.0f);
}

TEST_CASE("launcher cards: the controls sit where the art's own boxes are") {
    const CardLayout cards =
        farlands::ui::launcher::compute_cards(960.0f, 540.0f, 40.0f, 240.0f, 54.0f, 13.5f);
    const auto controls = farlands::ui::launcher::compute_card_controls(cards);
    CHECK(controls.visible);
    using farlands::ui::launcher::CardControl;
    // The three profile rows are the art's bands, 24 units in and 6 more to the label.
    CHECK(controls[CardControl::kProfileSkin].y == doctest::Approx(54.0f + 47.0f));
    CHECK(controls[CardControl::kProfileSkin].x == doctest::Approx(680.0f + 24.0f));
    CHECK(controls[CardControl::kProfileSkin].w ==
          doctest::Approx(240.0f - 24.0f - 6.0f));
    CHECK(controls[CardControl::kProfileCape].y == doctest::Approx(54.0f + 62.5f));
    CHECK(controls[CardControl::kProfileAccount].y == doctest::Approx(54.0f + 78.0f));
    // The friends card's search box and tabs, one gap under the profile.
    const float fy = 54.0f + 100.0f + 13.5f;
    CHECK(controls[CardControl::kFriendsSearch].y == doctest::Approx(fy + 26.0f));
    CHECK(controls[CardControl::kFriendsSearch].h == doctest::Approx(15.0f));
    CHECK(controls[CardControl::kFriendsTabFriends].x == doctest::Approx(680.0f + 10.0f));
    CHECK(controls[CardControl::kFriendsTabRequests].x ==
          doctest::Approx(680.0f + 10.0f + 74.0f));
    CHECK(controls[CardControl::kFriendsTabBlocked].x ==
          doctest::Approx(680.0f + 10.0f + 148.0f));
    CHECK(controls[CardControl::kFriendsAdd].y == doctest::Approx(fy + 157.0f));
    // A rail with no profile has no controls at all.
    const CardLayout narrow =
        farlands::ui::launcher::compute_cards(400.0f, 540.0f, 40.0f, 240.0f, 54.0f, 13.5f);
    const auto none = farlands::ui::launcher::compute_card_controls(narrow);
    CHECK_FALSE(none.visible);
}

TEST_CASE("launcher cards: the changelog's lines fit the card's body at its own pitch") {
    // 100 tall: baselines 30, 39, ... 84, and 92 would pass the 8-unit floor.
    CHECK(farlands::ui::launcher::changelog_lines_that_fit(100.0f) == 7);
    CHECK(farlands::ui::launcher::changelog_lines_that_fit(50.0f) == 2);
    CHECK(farlands::ui::launcher::changelog_lines_that_fit(30.0f) == 0);
    CHECK(farlands::ui::launcher::changelog_lines_that_fit(0.0f) == 0);
}
